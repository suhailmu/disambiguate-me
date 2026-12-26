#include "reader.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#include "model.hpp"
#include "text.hpp"

namespace core {
namespace {

constexpr size_t BUCKETS = 1 << 16;
constexpr size_t LANES = 16;

[[noreturn]] void damaged() { throw Damaged("the reader in the model file is damaged"); }

// Rows of `n` numbers, each times `x`. A row is sixteen sums side by side: the compiler can use wide
// registers, which one sum of floats does not allow. Several rows at once keep the processor busy, and
// each row still adds up in the same order.
#if defined(__GNUC__)
using Lanes = float __attribute__((vector_size(LANES * sizeof(float))));
#else
struct Lanes {
    float all[LANES];
    float operator[](size_t i) const { return all[i]; }
    friend Lanes operator*(Lanes a, const Lanes& b) {
        for (size_t i = 0; i < LANES; ++i) a.all[i] *= b.all[i];
        return a;
    }
    Lanes& operator+=(const Lanes& b) {
        for (size_t i = 0; i < LANES; ++i) all[i] += b.all[i];
        return *this;
    }
};
#endif

template <size_t ROWS>
void dots(const float* rows, const float* x, size_t n, float* out) {
    Lanes lanes[ROWS] = {};
    size_t whole = n - n % LANES;
    for (size_t k = 0; k < whole; k += LANES) {
        Lanes to;
        std::memcpy(&to, x + k, sizeof(to));
        for (size_t r = 0; r < ROWS; ++r) {
            Lanes from;
            std::memcpy(&from, rows + r * n + k, sizeof(from));
            lanes[r] += from * to;
        }
    }
    for (size_t r = 0; r < ROWS; ++r) {
        float rest = -0.0f, sum = -0.0f;
        for (size_t i = whole; i < n; ++i) rest += rows[r * n + i] * x[i];
        for (size_t i = 0; i < LANES; ++i) sum += lanes[r][i];
        out[r] = rest + sum;
    }
}

void every_dot(const std::vector<float>& rows, const float* x, size_t n, float* out) {
    constexpr size_t AT_ONCE = 4;
    size_t count = rows.size() / n, r = 0;
    for (; r + AT_ONCE <= count; r += AT_ONCE) dots<AT_ONCE>(&rows[r * n], x, n, out + r);
    for (; r < count; ++r) dots<1>(&rows[r * n], x, n, out + r);
}

float dot(const float* a, const float* b, size_t n) {
    float out;
    dots<1>(a, b, n, &out);
    return out;
}

float softplus(float x) { return std::fmax(x, 0.0f) + std::log1p(std::exp(-std::fabs(x))); }

std::vector<float> floats(Bytes& bytes, size_t n) {
    auto all = bytes.many<float>(n);
    for (float v : all)
        if (!std::isfinite(v)) damaged();
    return all;
}

size_t whole(const Json& header, std::string_view name) {
    if (auto n = header[name].whole()) return *n;
    damaged();
}

size_t width(const Json& header) {
    size_t d = whole(header, "width");
    if (d < 1 || d > 4096) damaged();
    return d;
}

std::array<float, 4> four(const Json& header, std::string_view name) {
    auto& list = header[name].list();
    std::array<float, 4> out;
    if (list.size() != 4) damaged();
    for (size_t i = 0; i < 4; ++i) {
        out[i] = static_cast<float>(list[i].number().value_or(NAN_));
        if (!std::isfinite(out[i])) damaged();
    }
    return out;
}

// The row of a token. Row 0 is not used.
uint16_t bucket(uint64_t hash) { return static_cast<uint16_t>(1 + key(hash) % (BUCKETS - 1)); }

// "w word", "b begin", "p two words" or "t whole topic", before its text.
uint64_t start(Char kind) { return step(step(SEED, kind), U' '); }

template <class It>
uint64_t after(uint64_t h, It from, It to) {
    for (; from != to; ++from) h = step(h, *from);
    return h;
}

}  // namespace

ReaderRow with_sum(ReaderRow row) {
    double sum = 0;
    bool any = false;
    for (size_t i : {0, 2, 3, 4})
        if (!std::isnan(row[i])) sum = any ? sum + row[i] : row[i], any = true;
    row[5] = any ? sum : NAN_;
    return row;
}

Reader::Head::Head(Bytes& bytes, size_t d)
    : norm(floats(bytes, d)), norm_plus(floats(bytes, d)), hidden(floats(bytes, 2 * d * d)),
      hidden_plus(floats(bytes, 2 * d)), out(floats(bytes, 2 * d * d)), out_plus(floats(bytes, d)),
      length(floats(bytes, 2 * d)), length_plus(floats(bytes, 1)[0]) {}

void Reader::Head::apply(std::vector<float>& x) const {
    size_t d = x.size();
    float mean = -0.0f, spread = -0.0f;
    for (float v : x) mean += v;
    mean /= static_cast<float>(d);
    for (float v : x) spread += (v - mean) * (v - mean);
    spread /= static_cast<float>(d);
    float by = 1.0f / std::sqrt(spread + 1e-5f);
    std::vector<float> room(4 * d);
    float *normal = room.data(), *bent = normal + d, *add = bent + 2 * d;
    for (size_t i = 0; i < d; ++i) normal[i] = (x[i] - mean) * by * norm[i] + norm_plus[i];
    every_dot(hidden, normal, d, bent);
    for (size_t i = 0; i < 2 * d; ++i) bent[i] = std::fmax(bent[i] + hidden_plus[i], 0.0f);
    every_dot(out, bent, 2 * d, add);
    for (size_t i = 0; i < d; ++i) x[i] += add[i] + out_plus[i];
    float now = softplus(dot(length.data(), bent, 2 * d) + length_plus);
    by = now / std::fmax(std::sqrt(dot(x.data(), x.data(), d)), 1e-12f);
    for (float& v : x) v *= by;
}

Reader::Reader(Bytes& bytes, const Json& header)
    : width_(width(header)), place_tokens_(whole(header, "place_tokens")), topic_tokens_(whole(header, "topic_tokens")),
      scale_(four(header, "scale")), offset_(four(header, "offset")), rows_(bytes.many<int8_t>(BUCKETS * width_)),
      factors_(floats(bytes, BUCKETS)), place_(bytes, width_), topic_(bytes, width_),
      across_(floats(bytes, width_ * width_)) {}

size_t Reader::bytes() const { return rows_.size() + factors_.size() * 4 + (10 * width_ + 14) * width_ * 4; }

std::vector<float> Reader::sum(const uint16_t* from, const uint16_t* to) const {
    std::vector<float> out(width_);
    for (; from != to; ++from) {
        const int8_t* row = &rows_[*from * width_];
        float by = factors_[*from];
        for (size_t i = 0; i < width_; ++i) out[i] += static_cast<float>(row[i]) * by;
    }
    return out;
}

void Reader::add_place(std::string_view text, Read& read) const {
    Small<uint16_t, 64> tokens;
    Small<Char, 24> word, last;
    fold_with(text, [&](Char c) {
        if (tokens.size() >= place_tokens_) return;  // the rest of a long text does not count
        if (c != BREAK) return word.push_back(c);
        if (std::any_of(word.begin(), word.end(), [](Char c) { return !is_decimal(c); })) {
            tokens.push_back(bucket(finish(after(start(U'w'), word.begin(), word.end()))));
            if (word.size() > 5) tokens.push_back(bucket(finish(after(start(U'b'), word.begin(), word.begin() + 5))));
            if (!last.empty()) {
                uint64_t h = step(after(start(U'p'), last.begin(), last.end()), U' ');
                tokens.push_back(bucket(finish(after(h, word.begin(), word.end()))));
            }
            std::swap(word, last);
        }
        word.clear();
    });
    tokens.truncate(place_tokens_);
    if (tokens.empty()) return;
    auto x = sum(tokens.begin(), tokens.end());
    place_.apply(x);
    read.places.insert(read.places.end(), x.begin(), x.end());
}

void Reader::set_topics(const std::vector<std::string_view>& topics, Read& read) const {
    using Tokens = Small<uint16_t, 32>;
    // Each token once, and no more than count.
    auto add = [&](Tokens& list, uint16_t token) {
        if (list.size() < topic_tokens_ && std::find(list.begin(), list.end(), token) == list.end()) list.push_back(token);
    };
    Tokens tokens, words;
    for (std::string_view topic : topics) {
        if (tokens.size() >= topic_tokens_) break;
        words.clear();
        uint64_t whole = start(U't'), word = start(U'w');
        bool inside = false;
        fold_with(topic, [&](Char c) {
            if (c != BREAK) {
                if (!inside && !words.empty()) whole = step(whole, U' ');
                whole = step(whole, c), word = step(word, c), inside = true;
                return;
            }
            if (inside) add(words, bucket(finish(word)));
            word = start(U'w'), inside = false;
        });
        if (words.empty()) continue;
        add(tokens, bucket(finish(whole)));
        for (uint16_t w : words) add(tokens, w);
    }
    if (tokens.empty()) return;
    read.topic = sum(tokens.begin(), tokens.end());
    topic_.apply(read.topic);
    read.across.resize(width_);
    every_dot(across_, read.topic.data(), width_, read.across.data());
}

// For each vector of `a` any vector of `b` will do; then the mean over `a`. Also the best pair.
Reader::Said Reader::against(const std::vector<float>& a, const std::vector<float>& b, size_t kind) const {
    if (a.empty() || b.empty()) return {NAN_, NAN_};
    constexpr double LEAST = -std::numeric_limits<double>::infinity();
    size_t n = a.size() / width_, m = b.size() / width_;
    double sum = 0, best = LEAST;
    for (size_t i = 0; i < n; ++i) {
        Small<double, 8> says;
        double top = LEAST;
        for (size_t j = 0; j < m; ++j) {
            says.push_back(dot(&a[i * width_], &b[j * width_], width_) * scale_[kind] + offset_[kind]);
            top = std::fmax(top, says.back());
        }
        best = std::fmax(best, top);
        sum += top;
        if (m > 1) {
            double all = -0.0;
            for (double s : says) all += std::exp(s - top);
            sum += std::log(all) - std::log(static_cast<double>(m));
        }
    }
    return {sum / static_cast<double>(n), best};
}

ReaderRow Reader::facts(const Read& target, const Read& option) const {
    Said place = against(target.places, option.places, 0);
    double topic = against(target.topic, option.topic, 1).mean;
    double to_topic = against(target.places, option.across, 2).mean;
    double to_place = against(target.across, option.places, 3).mean;
    return with_sum({place.mean, place.best, topic, to_topic, to_place, 0.0});
}

}  // namespace core

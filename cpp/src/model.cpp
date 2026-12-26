#include "model.hpp"

#include <bit>
#include <cmath>
#include <limits>

#include "reader.hpp"

namespace core {

Table::Table(Bytes& bytes, uint8_t unknown_) : unknown(unknown_) {
    size_t n = bytes.one<uint32_t>();
    keys_ = bytes.many<uint32_t>(n);
    const unsigned char *more = bytes.take(n), *levels = bytes.take(n);
    values_.reserve(n);
    for (size_t i = 0; i < n; ++i) values_.push_back({more[i], levels[i]});
    if (!std::is_sorted(keys_.begin(), keys_.end())) throw Damaged("a table in the model file is not in order");
    int bits = std::max(static_cast<int>(std::bit_width(n / 4)), 1);
    shift_ = 32 - bits;
    places_.assign((size_t{1} << bits) + 1, 0);
    for (uint32_t k : keys_) ++places_[(k >> shift_) + 1];
    for (size_t i = 1; i < places_.size(); ++i) places_[i] += places_[i - 1];
}

namespace {

constexpr uint8_t LEAF = 255;

[[noreturn]] void damaged_trees() { throw Damaged("the trees in the model file are damaged"); }

// The facts are 32-bit numbers, so "at most the limit" is the same as "at most the 32-bit number below it".
float below(double limit) {
    float f = static_cast<float>(limit);
    return static_cast<double>(f) > limit ? std::nextafter(f, -std::numeric_limits<float>::infinity()) : f;
}

}  // namespace

Trees::Trees(Bytes& bytes, size_t facts_known) {
    size_t n = bytes.one<uint32_t>(), count = bytes.one<uint32_t>();
    start_ = bytes.one<double>();
    trees_ = n;
    auto roots = bytes.many<uint32_t>(n);
    auto facts = bytes.many<uint8_t>(count), unknown = bytes.many<uint8_t>(count);
    auto left = bytes.many<uint32_t>(count), right = bytes.many<uint32_t>(count);
    auto split = bytes.many<double>(count);
    // Children come after their parent, so every walk ends at a leaf, and each has one parent only.
    std::vector<uint8_t> parents(count);
    auto adopt = [&](size_t child) {
        if (child >= count || parents[child]++ > 0) damaged_trees();
    };
    for (uint32_t root : roots) adopt(root);
    for (size_t i = 0; i < count; ++i) {
        if (facts[i] == LEAF) continue;
        if (facts[i] >= facts_known || left[i] <= i || right[i] <= i) damaged_trees();
        adopt(left[i]), adopt(right[i]);
    }

    struct Todo {
        uint32_t from, to, depth;
    };
    std::vector<Todo> todo;
    nodes_.reserve(count), facts_.reserve(count), values_.reserve(count);
    for (size_t first = 0; first < n; first += SIDE_BY_SIDE) {
        Group group{};
        for (size_t k = 0; k < SIDE_BY_SIDE; ++k) {
            // A group that is not full walks its first tree again, and that does not count.
            if (first + k >= n) {
                group.roots[k] = group.roots[0];
                continue;
            }
            group.roots[k] = static_cast<uint32_t>(nodes_.size());
            nodes_.emplace_back(), facts_.emplace_back(), values_.emplace_back();
            todo.assign(1, {roots[first + k], group.roots[k], 0});
            for (size_t i = 0; i < todo.size(); ++i) {
                auto [from, to, depth] = todo[i];
                group.steps = std::max(group.steps, depth);
                if (facts[from] == LEAF) {
                    nodes_[to] = {std::numeric_limits<float>::infinity(), to};
                    facts_[to] = 1;
                    values_[to] = split[from];
                    continue;
                }
                auto child = static_cast<uint32_t>(nodes_.size());
                nodes_[to] = {below(split[from]), child};
                facts_[to] = static_cast<uint8_t>(facts[from] * 2 + (unknown[from] != 0));
                nodes_.resize(child + 2), facts_.resize(child + 2), values_.resize(child + 2);
                todo.push_back({left[from], child, depth + 1});
                todo.push_back({right[from], child + 1, depth + 1});
            }
        }
        groups_.push_back(group);
    }
}

double Trees::log_odds(const Row& facts, const ReaderRow& read) const {
    // The trees were trained on 32-bit facts. Next to each fact stands whether it is unknown.
    float row[N + R];
    uint8_t unknown[N + R];
    for (size_t i = 0; i < N; ++i) row[i] = static_cast<float>(facts.values[i]);
    for (size_t i = 0; i < R; ++i) row[N + i] = static_cast<float>(read[i]);
    for (size_t i = 0; i < N + R; ++i) unknown[i] = row[i] != row[i];
    const Node* nodes = nodes_.data();
    const uint8_t* asks = facts_.data();
    double sum = start_;
    size_t left = trees_;
    for (const Group& group : groups_) {
        uint32_t at[SIDE_BY_SIDE];
        std::copy_n(group.roots, SIDE_BY_SIDE, at);
        for (uint32_t step = 0; step < group.steps; ++step)
            for (uint32_t& i : at) {
                uint8_t ask = asks[i], fact = ask >> 1;
                bool goes_left = (row[fact] <= nodes[i].limit) | (unknown[fact] & ask & 1);
                i = nodes[i].child + !goes_left;
            }
        size_t some = std::min(left, SIDE_BY_SIDE);
        for (size_t k = 0; k < some; ++k) sum += values_[at[k]];
        left -= some;
    }
    return sum;
}

size_t Trees::bytes() const {
    return nodes_.size() * (sizeof(Node) + 1 + sizeof(double)) + groups_.size() * sizeof(Group);
}

namespace {

std::u32string letters(std::string_view text) {
    std::u32string out;
    each_char(text, [&](Char c) { out.push_back(c); });
    return out;
}

[[noreturn]] void missing(const char* what, std::string_view name) {
    throw Damaged("the model file has no " + std::string(what) + " \"" + std::string(name) + "\"");
}

double number(const Json& value, std::string_view name) {
    if (auto n = value.number()) return *n;
    missing("number", name);
}

std::vector<std::string> strings(const Json& header, std::string_view name) {
    const Json& list = header[name];
    if (list.kind() != Json::LIST) missing("list", name);
    std::vector<std::string> out;
    for (const Json& item : list.list()) {
        if (item.kind() != Json::TEXT) missing("list", name);
        out.push_back(item.text());
    }
    return out;
}

std::vector<std::string> sorted(std::vector<std::string> list) {
    std::sort(list.begin(), list.end());
    return list;
}

Words words(const std::vector<std::string>& list) {
    Words out(list.size());
    for (auto& word : list) out.set(hash(word), 1);
    return out;
}

const std::vector<std::pair<std::string, Json>>& pairs(const Json& header, std::string_view name) {
    if (header[name].kind() != Json::PAIRS) missing("pairs", name);
    return header[name].pairs();
}

Texts texts(const Json& header, std::string_view name) {
    auto& all = pairs(header, name);
    Texts out(all.size());
    for (auto& [word, value] : all) {
        if (value.kind() != Json::TEXT) missing("texts", name);
        out.set(hash(word), value.text());
    }
    return out;
}

bool same_name(std::string_view small, std::string_view capital) {
    return std::equal(small.begin(), small.end(), capital.begin(), capital.end(), [](char s, char c) {
        return s == (c >= 'A' && c <= 'Z' ? c + 32 : c);
    });
}

// A number below 256 for the first four letters. Every stem has at least four.
size_t four(std::u32string_view letters) {
    uint32_t packed = 0;
    for (size_t i = 0; i < 4; ++i) packed = packed << 8 | (letters[i] & 255);
    return packed * 0x9e3779b1u >> 24;
}

}  // namespace

Model::Model(std::string_view file) {
    Bytes bytes(file);
    if (std::memcmp(bytes.take(4), "DSM5", 4) != 0) throw Damaged("this is not a model file");
    size_t n = bytes.one<uint32_t>();
    const Json h = Json::read({reinterpret_cast<const char*>(bytes.take(n)), n});

    auto facts = strings(h, "facts");
    if (!std::equal(facts.begin(), facts.end(), std::begin(FACTS), std::end(FACTS), same_name))
        throw Damaged("the model file was made for other facts; train and export it again");
    auto table = [&](std::string_view name) {
        double level = number(h["unknown"][name], name);
        if (!(level >= 0 && level < 256)) missing("rarity of an unknown word in", name);
        return Table(bytes, static_cast<uint8_t>(level));
    };
    for (auto [to, name] : {std::pair(&names, "names"), {&places, "places"}, {&topics, "topics"},
                            {&topic_words, "topic_words"}, {&capitals, "capitals"}, {&addresses, "addresses"},
                            {&specialties, "specialties"}, {&topic_stems, "topic_stems"}, {&usual_sex, "usual_sex"}})
        *to = table(name);

    auto& all_weights = h["weights"].list();
    if (all_weights.size() < N) missing("number", "weights");
    for (size_t i = 0; i < N; ++i) weights[i] = number(all_weights[i], "weights");
    const Json& about_reader = h["reader"];
    bool has_reader = about_reader.kind() == Json::PAIRS;
    if (h["has_trees"].is_true()) trees.emplace(bytes, N + (has_reader ? R : 0));
    if (has_reader) reader = std::make_unique<const Reader>(bytes, about_reader);

    for (auto& text : strings(h, "endings")) {
        if (text.empty()) throw Damaged("an ending in the model file is empty");
        auto ending = letters(text);
        endings.push_back({ending.back(), ending});
    }
    street_words = texts(h, "street_words");
    state_names = texts(h, "state_names");
    unit_words = words(strings(h, "unit_words"));
    unclear_state = hash(h["unclear_state"].text());
    unclear_alone = words(strings(h, "unclear_alone"));
    unclear_end = words(strings(h, "unclear_end"));
    phrases = texts(h, "phrases");
    for (auto& [phrase, _] : pairs(h, "phrases"))
        longest_phrase = std::max<size_t>(longest_phrase, std::count(phrase.begin(), phrase.end(), ' ') + 1);
    number_words = texts(h, "number_words");
    street_types = words(strings(h, "street_types"));
    provinces = texts(h, "provinces");

    auto& all_suffixes = pairs(h, "suffixes");
    suffixes = Numbers(all_suffixes.size());
    for (auto& [word, value] : all_suffixes) suffixes.set(hash(word), static_cast<uint8_t>(value.whole().value_or(0)));
    auto& all_nicknames = pairs(h, "nicknames");
    nicknames = Dictionary<std::vector<uint16_t>>(all_nicknames.size());
    for (auto& [word, value] : all_nicknames) {
        std::vector<uint16_t> groups;
        bool fits = value.kind() == Json::LIST;
        for (auto& group : value.list()) {
            fits = fits && group.whole().value_or(65536) < 65536;
            groups.push_back(static_cast<uint16_t>(group.whole().value_or(0)));
        }
        if (!fits) throw Damaged("the nicknames of \"" + word + "\" are damaged");
        nicknames.set(hash(word), std::move(groups));
    }
    titles = words(strings(h, "titles"));
    unsure_titles = words(strings(h, "unsure_titles"));
    titles_in_front = words(strings(h, "titles_in_front"));
    after_doctor = words(strings(h, "after_doctor"));
    particles = words(strings(h, "particles"));

    // The number of a country is the place of its code among all codes.
    auto& all_countries = pairs(h, "countries");
    std::vector<std::string> codes;
    for (auto& [_, code] : all_countries)
        if (code.kind() == Json::TEXT) codes.push_back(code.text());
    std::sort(codes.begin(), codes.end());
    codes.erase(std::unique(codes.begin(), codes.end()), codes.end());
    auto id = [&](std::string_view code) {
        auto at = std::lower_bound(codes.begin(), codes.end(), code);
        return static_cast<uint8_t>(at != codes.end() && *at == code ? at - codes.begin() : 255);
    };
    canada = id("ca"), united_states = id("us");
    countries = Numbers(all_countries.size());
    country_ends = Words(all_countries.size());
    for (auto& [name, code] : all_countries) {
        countries.set(hash(name), id(code.text()));
        country_ends.set(hash(std::string_view(name).substr(name.rfind(' ') + 1)), 1);
    }
    for (auto& s : strings(h, "states"))
        if (s.size() == 2)
            states.push_back(static_cast<uint16_t>(static_cast<unsigned char>(s[0]) << 8 | static_cast<unsigned char>(s[1])));
    std::sort(states.begin(), states.end());
    for (auto& text : strings(h, "stems")) {
        auto stem = letters(text);
        if (stem.size() < 4) throw Damaged("a stem in the model file is shorter than four letters");
        size_t slot = four(stem);
        stem_starts_[slot / 64] |= uint64_t{1} << slot % 64;
        stems_.push_back(std::move(stem));
    }
    whole_stems_ = words(strings(h, "whole_stems"));
    webmail = sorted(strings(h, "webmail"));
    second_level = sorted(strings(h, "second_level"));
    option_prior_odds = number(h["option_prior_odds"], "option_prior_odds");
    temperature = number(h["temperature"], "temperature");
    crowding = number(h["crowding"], "crowding");
}

Model::~Model() = default;

double Model::log_odds(const Row& row, const ReaderRow& read) const {
    double sum = 0;
    for (size_t i = 0; i < N; ++i)
        if (!std::isnan(row.values[i])) sum += row.values[i] * weights[i];
    return (trees ? trees->log_odds(row, read) : 0.0) + sum;
}

std::u32string_view Model::stem(std::u32string_view word) const {
    for (auto& [last, all] : endings)
        if (last == word.back() && word.size() >= all.size() + 4 && word.ends_with(all)) return word.substr(0, word.size() - all.size());
    return word;
}

bool Model::marks_institution(uint64_t hash, std::u32string_view word) const {
    if (word.size() < 4) return whole_stems_.has(hash);
    for (size_t i = 0; i + 4 <= word.size(); ++i) {
        size_t slot = four(word.substr(i));
        if (!(stem_starts_[slot / 64] >> slot % 64 & 1)) continue;
        for (auto& stem : stems_)
            if (word[i] == stem[0] && word.substr(i).starts_with(stem)) return true;
    }
    return false;
}

size_t Model::bytes() const {
    size_t sum = (trees ? trees->bytes() : 0) + (reader ? reader->bytes() : 0);
    for (auto t : {&names, &places, &topics, &topic_words, &capitals, &addresses, &specialties, &topic_stems, &usual_sex})
        sum += t->bytes();
    return sum;
}

}  // namespace core

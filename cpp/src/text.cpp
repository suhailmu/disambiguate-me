#include "text.hpp"

#include "unicode_tables.inc"

namespace core {
namespace {

uint8_t flags(Char c) { return c < 0x110000 ? flags_of[flags_page[c >> 8]][c & 255] : 0; }

struct Run {
    const uint32_t* from;
    size_t n;
};

// What a character becomes, or nothing if it stays as it is.
template <size_t N>
Run changed(const uint8_t (&page)[4352], const uint16_t (&of)[N][256], Char c) {
    uint16_t at = c < 0x110000 ? of[page[c >> 8]][c & 255] : 0;
    if (at == 0) return {nullptr, 0};
    return {pool + (records[at] >> 5), records[at] & 31};
}

template <size_t N>
void add_changed(std::string& out, const uint8_t (&page)[4352], const uint16_t (&of)[N][256], Char c) {
    Run run = changed(page, of, c);
    if (!run.from) return add_char(out, c);
    for (size_t i = 0; i < run.n; ++i) add_char(out, run.from[i]);
}

constexpr Char SIGMA = 0x3a3, FINAL_SIGMA = 0x3c2, SMALL_SIGMA = 0x3c3;

Char last_char(std::string_view& text) {
    size_t at = text.size() - 1;
    while (at > 0 && (static_cast<unsigned char>(text[at]) & 0xc0) == 0x80) --at;
    std::string_view one = text.substr(at);
    text = text.substr(0, at);
    return take_char(one);
}

// Is the next character that counts a cased letter?
bool cased_before(std::string_view text) {
    while (!text.empty()) {
        uint8_t f = flags(last_char(text));
        if (!(f & IGNORED)) return f & CASED;
    }
    return false;
}

bool cased_after(std::string_view text) {
    while (!text.empty()) {
        uint8_t f = flags(take_char(text));
        if (!(f & IGNORED)) return f & CASED;
    }
    return false;
}

}  // namespace

void add_char(std::string& out, Char c) {
    auto add = [&](uint32_t b) { out.push_back(static_cast<char>(b)); };
    if (c < 0x80) return add(c);
    if (c < 0x800) {
        add(0xc0 | c >> 6);
    } else {
        if (c < 0x10000) {
            add(0xe0 | c >> 12);
        } else {
            add(0xf0 | c >> 18);
            add(0x80 | (c >> 12 & 63));
        }
        add(0x80 | (c >> 6 & 63));
    }
    add(0x80 | (c & 63));
}

uint8_t flags_of_rare(Char c) { return flags(c); }
bool stays_in_capitals(Char c) { return !changed(upper_page, upper_of, c).from; }

std::string to_upper(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    each_char(text, [&](Char c) { add_changed(out, upper_page, upper_of, c); });
    return out;
}

std::string to_lower(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::string_view rest = text; !rest.empty();) {
        std::string_view before = text.substr(0, text.size() - rest.size());
        Char c = take_char(rest);
        if (c == SIGMA)
            add_char(out, cased_before(before) && !cased_after(rest) ? FINAL_SIGMA : SMALL_SIGMA);
        else
            add_changed(out, lower_page, lower_of, c);
    }
    return out;
}

std::optional<std::string> lowered_for_sigma(std::string_view text) {
    if (text.find("\u03a3") == text.npos) return {};
    return to_lower(text);
}

Folded fold_rare(Char c) {
    if (c - 0xac00 < 11172u) {  // Korean syllables are two or three letters
        uint32_t s = c - 0xac00, last = s % 28;
        return {nullptr, nullptr, {0x1100 + s / 588, 0x1161 + s % 588 / 28, 0x11a7 + last}, last ? 3 : 2};
    }
    Run run = changed(fold_page, fold_of, c);
    if (run.from) return {run.from, run.from + run.n, {}, 0};
    return {nullptr, nullptr, {is_word(c) ? c : BREAK, 0, 0}, 1};
}

std::optional<uint64_t> hash_phrase(std::string_view text) {
    uint64_t h = SEED;
    bool any = false, gap = false;
    fold_with(text, [&](Char c) {
        if (c == BREAK) {
            gap = true;
            return;
        }
        if (gap && any) h = step(h, U' ');
        h = step(h, c);
        any = true, gap = false;
    });
    if (!any) return {};
    return finish(h);
}

}  // namespace core

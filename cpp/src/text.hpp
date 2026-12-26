// Folding, exactly as `disambiguate_me.text.fold` does it: lower case, no accents, no punctuation.
// Texts are UTF-8 and must be valid: Python makes sure of that.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace core {

using Char = char32_t;
inline constexpr uint64_t SEED = 0xcbf29ce484222325;

inline uint64_t step(uint64_t h, Char c) { return (h ^ c) * 0x00000100000001b3; }

inline uint64_t finish(uint64_t h) {
    uint64_t x = (h ^ (h >> 33)) * 0xff51afd7ed558ccd;
    return x ^ (x >> 33);
}

// Takes one character from the front of a text that is not empty.
inline Char take_char(std::string_view& text) {
    auto at = [&](size_t i) { return static_cast<Char>(static_cast<unsigned char>(text[i])); };
    Char c = at(0);
    size_t n = c < 0x80 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
    if (n > text.size()) n = 1;  // never with valid UTF-8
    if (n > 1) {
        c &= 0x7f >> n;
        for (size_t i = 1; i < n; ++i) c = c << 6 | (at(i) & 0x3f);
    }
    text.remove_prefix(n);
    return c;
}

void add_char(std::string& out, Char c);

template <class F>
inline void each_char(std::string_view text, F&& f) {
    while (!text.empty()) f(take_char(text));
}

inline size_t count_chars(std::string_view text) {
    size_t n = 0;
    for (char c : text) n += (static_cast<unsigned char>(c) & 0xc0) != 0x80;
    return n;
}

inline bool is_ascii(std::string_view text) {
    unsigned char all = 0;  // without a way out in the middle this takes many letters at once
    for (char c : text) all |= static_cast<unsigned char>(c);
    return all < 0x80;
}

inline uint64_t hash(std::string_view text) {
    uint64_t h = SEED;
    each_char(text, [&](Char c) { h = step(h, c); });
    return finish(h);
}

inline uint64_t hash(const Char* from, const Char* to) {
    uint64_t h = SEED;
    for (; from != to; ++from) h = step(h, *from);
    return finish(h);
}

enum Flag : uint8_t {
    LETTER = 1, DECIMAL = 2, NUMBER = 4, SMALL = 8, CAPITAL = 16, SPACE = 32, CASED = 64, IGNORED = 128
};
uint8_t flags_of_rare(Char c);

inline bool is_ascii_digit(Char c) { return c - U'0' < 10u; }
inline bool is_ascii_small(Char c) { return c - U'a' < 26u; }
inline bool is_ascii_capital(Char c) { return c - U'A' < 26u; }

inline bool is_letter(Char c) { return c < 0x80 ? is_ascii_small(c | 32) : flags_of_rare(c) & LETTER; }
inline bool is_decimal(Char c) { return c < 0x80 ? is_ascii_digit(c) : flags_of_rare(c) & DECIMAL; }
// A letter or a number of any kind.
inline bool is_word(Char c) { return c < 0x80 ? is_letter(c) || is_ascii_digit(c) : flags_of_rare(c) & (LETTER | NUMBER); }
inline bool is_small(Char c) { return c < 0x80 ? is_ascii_small(c) : flags_of_rare(c) & SMALL; }
inline bool is_capital(Char c) { return c < 0x80 ? is_ascii_capital(c) : flags_of_rare(c) & CAPITAL; }
inline bool is_space(Char c) { return c < 0x80 ? c == U' ' || c - 9 < 5u : flags_of_rare(c) & SPACE; }

std::string to_lower(std::string_view text);
std::string to_upper(std::string_view text);
bool stays_in_capitals(Char c);  // its capital form is the character itself

inline constexpr Char BREAK = 0xffffffff;  // between two words
struct Folded {
    const uint32_t* from;
    const uint32_t* to;
    uint32_t own[3];  // where there is no list: `from` is null and `to` too
    int n;
};
Folded fold_rare(Char c);
std::optional<std::string> lowered_for_sigma(std::string_view text);

// Calls `f` with every folded character, and with BREAK between words.
template <class F>
inline void fold_char(Char c, F&& f) {
    if (c < 0x80) {
        if (is_ascii_small(c) || is_ascii_digit(c))
            f(c);
        else if (is_ascii_capital(c))
            f(c | 32);
        else if (c != U'\'' && c != U'`')
            f(BREAK);
        return;
    }
    Folded all = fold_rare(c);
    if (all.from)
        for (auto p = all.from; p != all.to; ++p) f(static_cast<Char>(*p));
    else
        for (int i = 0; i < all.n; ++i) f(static_cast<Char>(all.own[i]));
}

// Folded text as words. A final Greek sigma depends on its neighbours, so it is lowered first.
template <class F>
inline void fold_with(std::string_view text, F&& f) {
    if (is_ascii(text)) {
        for (char c : text) fold_char(static_cast<unsigned char>(c), f);
    } else {
        auto lower = lowered_for_sigma(text);
        each_char(lower ? std::string_view(*lower) : text, [&](Char c) { fold_char(c, f); });
    }
    f(BREAK);
}

// One hash for a whole phrase, with single spaces between its words. Nothing if no word is left.
std::optional<uint64_t> hash_phrase(std::string_view text);

}  // namespace core

// Reading and comparing names: the rules for names and for capitals, on
// hashed words.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "facts.hpp"
#include "small.hpp"
#include "text.hpp"

namespace core {

struct Model;

// A folded word: its place in the character store, its hash, and which letters it holds.
struct Word {
    uint64_t hash = 0;
    uint32_t letters = 0;
    uint16_t at = 0;
    uint16_t len = 0;  // 0 is "no word"
};

using Chars = std::vector<Char>;

// One written word before it becomes a given name or a surname.
struct Raw {
    std::string_view text;
    Small<Word, 2> folded;
    size_t from, to;  // its letters in the character store
    uint64_t glued;
    bool is_initials;

    // Its letters go to the end of `chars`.
    Raw(std::string_view text, Chars& chars);
    std::u32string_view letters(const Chars& chars) const { return {chars.data() + from, to - from}; }
};

Small<Word, 2> fold_words(std::string_view text, Chars& chars);
bool is_initials(std::string_view word);
// One title, or several without a space, such as "MD/PhD".
bool is_title(const Chars& chars, const Raw& raw, const Model& model);

template <class F>
void each_part(std::string_view text, char at, F&& f) {
    for (size_t end; (end = text.find(at)) != text.npos; text.remove_prefix(end + 1)) f(text.substr(0, end));
    f(text);
}

template <class F>
void each_written_word(std::string_view text, F&& f) {
    size_t from = 0, at = 0;
    for (std::string_view rest = text; !rest.empty(); at = text.size() - rest.size()) {
        if (!is_space(take_char(rest))) continue;
        if (at > from) f(text.substr(from, at - from));
        from = text.size() - rest.size();
    }
    if (text.size() > from) f(text.substr(from));
}

// "ADA HOLT" becomes "Ada Holt", and "ALBAIN KS" stays "Albain KS". Nothing if nothing changes.
std::optional<std::string> natural_case(std::string_view text, const Model& model);
// Behind the first word of "Thornbury John A": a comma may be missing. U+E000, which no name has.
constexpr std::string_view MAYBE_COMMA = "\xEE\x80\x80";

double jaro_winkler(std::u32string_view a, std::u32string_view b);

class Name {
    // A word with its rarity. `longer` is 1 + the position of its expanded spelling, or 0: "joerg" for
    // "Jörg", whose plain form is "jorg".
    struct Part {
        Word word;
        uint8_t level = 0;
        uint8_t longer = 0;
    };
    // A range of `parts_`, `cores_` or `groups_`.
    struct Span {
        uint16_t from = 0, to = 0;
        size_t size() const { return to - from; }
    };
    struct Reading {
        Part surname;    // all its words as one
        Span nicknames;  // the groups of nicknames that the first given name is in
        uint64_t given_whole = 0;
        uint64_t given_two = 0;  // the first two given names as one word, or 0
        Span given;
        Span surname_words;
        Span core;  // surname words without particles and initials
        uint8_t suffix = 0;
        uint8_t usual_sex = 0;  // of the first given name: 1 a man's, 2 a woman's, 0 unknown
    };
    struct Spelling {
        uint64_t plain;
        uint8_t longer;
    };
    using Spellings = Small<Spelling, 1>;
    using Raws = Small<Raw, 6>;
    struct Parts {  // some of `parts_`
        const Part* from;
        const Part* to;
        const Part* begin() const { return from; }
        const Part* end() const { return to; }
        size_t size() const { return static_cast<size_t>(to - from); }
        bool empty() const { return from == to; }
        const Part& operator[](size_t i) const { return from[i]; }
    };
    struct Pair;
    struct Found;

    Small<Reading, 1> readings_;
    Chars chars_;
    std::vector<Part> parts_;
    std::vector<uint64_t> cores_;
    std::vector<uint16_t> groups_;
    std::vector<Word> longs_;
    uint8_t full_ = 0;  // rarity of surname and first name, 0 without a full first name

    void clear();
    void read(std::string_view text, const Model& model, bool only_key);
    void set_key(const Model& model, bool only_key);
    void note_spelling(const Raw& raw, Spellings& spellings);
    void add(const Raw* given, const Raw* given_end, const Raw* surname, const Raw* surname_end, uint8_t suffix,
             const Spellings& spellings, const Model& model, bool only_key);
    Part join(size_t from);
    static bool may_end_with_title(const Raws& words, const Small<Raws, 2>& parts, const Model& model);

    Parts parts(Span span) const { return {parts_.data() + span.from, parts_.data() + span.to}; }
    std::u32string_view text(const Word& w) const { return {chars_.data() + w.at, w.len}; }
    Char first(const Part& p) const { return chars_[p.word.at]; }
    const Word* longer(const Part& p) const { return p.longer ? &longs_[p.longer - 1] : nullptr; }

public:
    std::optional<uint64_t> key;  // surname and first initial, as in a citation
    uint8_t namesakes = 0;        // rarity of surname and initial, 0 without a given name

    Name() = default;
    // Every plausible reading, most likely first. For a co-author `only_key`: the first reading, without
    // the rarity of its words. The name is valid until
    // this thread reads the next one: a copy has no spare room, and a co-author needs no copy.
    static const Name& of(std::string_view text, const Model& model, bool only_key);

    // The hash of the whole surname, for the rarity of a co-author.
    uint64_t surname_hash() const { return readings_[0].surname.word.hash; }
    bool has_given() const { return readings_[0].given.size() > 0; }
    size_t bytes() const;

    template <class Sink>
    static void compare(const Name& a, const Name& b, Sink& out);
};

}  // namespace core

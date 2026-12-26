#include "names.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <tuple>

#include "model.hpp"

namespace core {
namespace {

Word word_of(const Chars& chars, size_t at) {
    uint64_t h = SEED;
    uint32_t letters = 0;
    for (size_t i = at; i < chars.size(); ++i) {
        Char c = chars[i];
        h = step(h, c);
        letters |= 1u << (c - U'a' < 26u ? c - U'a' : 26 + c % 6);
    }
    return {finish(h), letters, static_cast<uint16_t>(at), static_cast<uint16_t>(chars.size() - at)};
}

bool is_titlecase(Char c) {
    return c == 0x1c5 || c == 0x1c8 || c == 0x1cb || c == 0x1f2 || (c >= 0x1f88 && c <= 0x1f8f) ||
           (c >= 0x1f98 && c <= 0x1f9f) || (c >= 0x1fa8 && c <= 0x1faf) || c == 0x1fbc || c == 0x1fcc || c == 0x1ffc;
}

// "Döhler" as "Doehler". Nothing if no letter has a longer spelling.
std::optional<std::string> expand(std::string_view text) {
    if (is_ascii(text)) return {};
    std::string out;
    bool any = false;
    each_char(text, [&](Char c) {
        const char* longer = nullptr;
        switch (c) {
            case U'ä': case U'Ä': longer = "ae"; break;
            case U'ö': case U'Ö': case U'ø': case U'Ø': longer = "oe"; break;
            case U'ü': case U'Ü': longer = "ue"; break;
            case U'å': case U'Å': longer = "aa"; break;
        }
        if (longer)
            out += longer, any = true;
        else
            add_char(out, c);
    });
    if (!any) return {};
    return out;
}

template <class F>
bool every_char(std::string_view text, F&& f) {
    while (!text.empty())
        if (!f(take_char(text))) return false;
    return true;
}

// Python's `str.isupper`.
bool all_capitals(std::string_view text) {
    bool any = false;
    return every_char(text, [&](Char c) {
        any |= is_capital(c);
        return !is_small(c) && !is_titlecase(c);
    }) && any;
}

// "Dr. Thornbury" and "Dr Thornbury", but in "DR Thornbury" they are initials.
bool is_title_in_front(const Raw& raw, const Model& model) {
    return model.titles_in_front.has(raw.glued) &&
           (raw.text.find('.') != raw.text.npos || count_chars(raw.text) > 3 || !all_capitals(raw.text));
}

}  // namespace

Small<Word, 2> fold_words(std::string_view text, Chars& chars) {
    Small<Word, 2> out;
    size_t start = chars.size();
    fold_with(text, [&](Char c) {
        if (c != BREAK) {
            chars.push_back(c);
        } else if (chars.size() > start) {
            out.push_back(word_of(chars, start));
            start = chars.size();
        }
    });
    return out;
}

bool is_initials(std::string_view word) {
    int n = 0;
    bool dot = false, upper = false;
    bool all = every_char(word, [&](Char c) {
        if (c == U'.') {
            dot = true;
        } else if (c != U'-') {
            if (n == 4 || !is_letter(c) || is_small(c) || is_titlecase(c)) return false;
            upper |= is_capital(c);
            ++n;
        }
        return true;
    });
    return all && upper && n <= (dot ? 4 : 3);
}

Raw::Raw(std::string_view text_, Chars& chars)
    : text(text_), from(chars.size()), is_initials(core::is_initials(text_)) {
    folded = fold_words(text, chars);
    to = chars.size();
    glued = folded.size() == 1 ? folded[0].hash : hash(chars.data() + from, chars.data() + to);
}

bool is_title(const Chars& chars, const Raw& raw, const Model& model) {
    size_t capitals = 0;
    each_char(raw.text, [&](Char c) { capitals += is_capital(c); });
    if (model.titles.has(raw.glued)) return capitals > 1 || !model.unsure_titles.has(raw.glued);
    if (capitals < 2) return false;
    auto word = raw.letters(chars);
    if (!word.starts_with(U"md") && !word.starts_with(U"phd") && !word.starts_with(U"mb") && every_char(raw.text, is_letter))
        return false;
    Small<size_t, 16> ends;
    ends.push_back(0);
    for (size_t end = 2; end <= word.size(); ++end)
        if (std::any_of(ends.begin(), ends.end(), [&](size_t start) {
                return model.titles.has(hash(word.data() + start, word.data() + end));
            }))
            ends.push_back(end);
    return ends.back() == word.size() && !word.empty();
}

bool Name::may_end_with_title(const Raws& words, const Small<Raws, 2>& parts, const Model& model) {
    const Raw& last = words.back();
    bool unsure = model.unsure_titles.has(last.glued);
    if (!parts.empty()) {
        bool alone = words.size() == 1 && parts.size() == 1 && parts[0].size() == 1;
        return !(alone && (last.is_initials || unsure));
    }
    if (words.size() < 3 && last.is_initials) return false;
    if (!last.is_initials && !unsure) return true;
    return words.size() > 3 &&
           std::any_of(words.begin() + 1, words.end() - 1, [](const Raw& w) { return w.is_initials; });
}

void Name::clear() {
    readings_.clear(), chars_.clear(), parts_.clear(), cores_.clear(), groups_.clear(), longs_.clear();
    key = {}, namesakes = full_ = 0;
}

const Name& Name::of(std::string_view text, const Model& model, bool only_key) {
    thread_local Name name;
    name.clear();
    // Longer texts are not names, and positions must fit in 16 bits even after folding.
    constexpr size_t LONGEST = 2000;
    if (text.size() > LONGEST) {
        std::string_view rest = text;
        for (size_t n = 0; n < LONGEST && !rest.empty(); ++n) take_char(rest);
        text.remove_suffix(rest.size());
    }
    auto natural = natural_case(text, model);
    name.read(natural ? std::string_view(*natural) : text, model, only_key);
    return name;
}

void Name::read(std::string_view text, const Model& model, bool only_key) {
    std::string unmarked;
    bool maybe_comma = text.find(MAYBE_COMMA) != text.npos;
    if (maybe_comma) {
        unmarked = text;
        for (size_t at; (at = unmarked.find(MAYBE_COMMA)) != unmarked.npos;) unmarked.erase(at, MAYBE_COMMA.size());
        text = unmarked;
    }
    Small<Raws, 2> parts;
    uint8_t suffix = 0;
    each_part(text, ',', [&](std::string_view part) {
        Raws raws;
        each_written_word(part, [&](std::string_view w) { raws.push_back(Raw(w, chars_)); });
        size_t in_front = 0;
        while (in_front + 1 < raws.size() && is_title_in_front(raws[in_front], model)) ++in_front;
        if (in_front > 0 && model.after_doctor.has(raws[in_front].glued)) ++in_front;
        raws.erase_front(in_front);
        while (!raws.empty()) {
            if (const uint8_t* s = model.suffixes.get(raws.back().glued)) {
                if (raws.size() + parts.size() == 1) break;
                suffix = *s;
            } else if (!is_title(chars_, raws.back(), model) || !may_end_with_title(raws, parts, model)) {
                break;
            }
            raws.pop_back();
        }
        if (!raws.empty()) parts.push_back(std::move(raws));
    });
    if (parts.empty()) {
        readings_.push_back(Reading());
        readings_.back().suffix = suffix;
        return;
    }
    Spellings spellings;
    if (!is_ascii(text))
        for (auto& part : parts)
            for (auto& raw : part) note_spelling(raw, spellings);
    const Raw *words = parts[0].begin(), *end = parts[0].end();
    size_t n = parts[0].size();
    auto reading = [&](const Raw* given, const Raw* given_end, const Raw* surname, const Raw* surname_end) {
        add(given, given_end, surname, surname_end, suffix, spellings, model, only_key);
    };
    if (parts.size() > 1) {
        Raws given;
        for (size_t i = 1; i < parts.size(); ++i) given.append(parts[i].begin(), parts[i].end());
        reading(given.begin(), given.end(), words, end);
        return set_key(model, only_key);
    }
    if (n == 1) {
        reading(end, end, words, end);
        return set_key(model, only_key);
    }
    size_t letters = 0;
    each_char(words[n - 1].text, [&](Char c) { letters += c != U'.'; });
    bool shouting = letters > 2 && every_char(text, stays_in_capitals);
    size_t cut = n - 1;
    if (!shouting && words[n - 1].is_initials && !words[0].is_initials) {
        while (cut > 1 && words[cut - 1].is_initials) --cut;
        reading(words + cut, end, words, words + cut);
        // "Tamsin Thornbury MD": a degree, or the initials M and D behind two surnames.
        if (n > 2 && !only_key && is_title(chars_, words[n - 1], model))
            reading(words, words + n - 2, words + n - 2, words + n - 1);
        if (maybe_comma && !only_key) reading(words + 1, end, words, words + 1);
        return set_key(model, only_key);
    }
    while (cut > 1 && words[cut - 1].folded.size() == 1 && model.particles.has(words[cut - 1].glued)) --cut;
    reading(words, words + cut, words + cut, end);
    if (!only_key) {
        if (cut >= 2 && !words[cut - 1].is_initials) reading(words, words + cut - 1, words + cut - 1, end);
        if (!words[0].is_initials) reading(words + 1, end, words, words + 1);
    }
    set_key(model, only_key);
}

void Name::set_key(const Model& model, bool only_key) {
    const Reading& best = readings_[0];
    const Word& surname = best.surname.word;
    if (surname.len == 0) return;
    Parts given = parts(best.given);
    Char initial = given.empty() ? U' ' : first(given[0]);
    key = finish(step(surname.hash, initial));
    if (given.empty()) return;
    uint64_t begin = SEED;
    for (Char c : text(surname)) begin = step(begin, c);
    begin = step(begin, U' ');
    namesakes = model.names.get(finish(step(begin, initial)));
    if (given[0].word.len > 1 && !only_key) {
        for (Char c : text(given[0].word)) begin = step(begin, c);
        full_ = model.names.get(finish(begin));
    }
}

size_t Name::bytes() const {
    return chars_.capacity() * sizeof(Char) + parts_.capacity() * sizeof(Part) + cores_.capacity() * 8 +
           groups_.capacity() * 2 + longs_.capacity() * sizeof(Word) + readings_.bytes();
}

void Name::note_spelling(const Raw& raw, Spellings& spellings) {
    if (raw.folded.size() != 1) return;
    uint64_t plain = raw.folded[0].hash;
    Spellings others;
    for (auto& s : spellings)
        if (s.plain != plain) others.push_back(s);
    spellings = std::move(others);
    if (auto expanded = expand(raw.text)) {
        size_t start = chars_.size();
        fold_words(*expanded, chars_);
        Word longer = word_of(chars_, start);
        if (longer.hash != plain && longs_.size() < 200) {
            longs_.push_back(longer);
            spellings.push_back({plain, static_cast<uint8_t>(longs_.size())});
        }
    }
}

void Name::add(const Raw* given, const Raw* given_end, const Raw* surname, const Raw* surname_end, uint8_t suffix,
               const Spellings& spellings, const Model& model, bool only_key) {
    auto put = [&](const Word& word) {
        uint8_t longer = 0;
        for (auto& s : spellings)
            if (s.plain == word.hash) {
                longer = s.longer;
                break;
            }
        parts_.push_back({word, only_key ? uint8_t{0} : model.names.get(word.hash), longer});
    };
    auto span = [](size_t from, size_t to) { return Span{static_cast<uint16_t>(from), static_cast<uint16_t>(to)}; };
    size_t start = parts_.size();
    for (auto raw = given; raw != given_end; ++raw) {
        if (raw->is_initials)
            each_char(raw->text, [&](Char c) {
                if (c == U'.' || c == U'-') return;
                std::string letter;
                add_char(letter, c);
                for (auto& word : fold_words(letter, chars_)) put(word);
            });
        else
            for (auto& word : raw->folded) put(word);
    }
    size_t middle = parts_.size();
    for (auto raw = surname; raw != surname_end; ++raw)
        for (auto& word : raw->folded) put(word);
    size_t from = cores_.size();
    for (size_t i = middle; i < parts_.size(); ++i) {
        const Word& word = parts_[i].word;
        if (word.len > 1 && !model.particles.has(word.hash) &&
            std::find(cores_.begin() + static_cast<std::ptrdiff_t>(from), cores_.end(), word.hash) == cores_.end())
            cores_.push_back(word.hash);
    }
    auto together = [&](size_t from, size_t to) -> uint64_t {
        if (to == from) return 0;
        if (to - from == 1) return parts_[from].word.hash;
        uint64_t h = SEED;
        for (; from < to; ++from)
            for (Char c : text(parts_[from].word)) h = step(h, c);
        return finish(h);
    };
    Reading reading;
    reading.given_whole = together(start, middle);
    reading.given_two = middle - start > 1 ? together(start, start + 2) : 0;
    reading.given = span(start, middle);
    reading.surname_words = span(middle, parts_.size());
    reading.core = span(from, cores_.size());
    reading.suffix = suffix;
    size_t first_group = groups_.size();
    if (middle > start) {
        uint64_t first_name = parts_[start].word.hash;
        reading.usual_sex = model.usual_sex.get(first_name);
        if (auto groups = model.nicknames.get(first_name)) groups_.insert(groups_.end(), groups->begin(), groups->end());
    }
    reading.nicknames = span(first_group, groups_.size());
    reading.surname = join(middle);
    readings_.push_back(reading);
}

// All words of the surname as one, in both spellings.
Name::Part Name::join(size_t from) {
    size_t n = parts_.size() - from;
    if (n == 0) return {};
    if (n == 1) return parts_[from];
    auto glue = [&](bool expanded) {
        size_t start = chars_.size();
        for (size_t i = from; i < parts_.size(); ++i) {
            const Word* longer = expanded ? this->longer(parts_[i]) : nullptr;
            Word w = longer ? *longer : parts_[i].word;
            for (size_t k = 0; k < w.len; ++k) {
                Char c = chars_[w.at + k];
                chars_.push_back(c);
            }
        }
        return word_of(chars_, start);
    };
    Part out;
    out.word = glue(false);
    bool any = std::any_of(parts_.begin() + static_cast<std::ptrdiff_t>(from), parts_.end(), [](const Part& p) { return p.longer > 0; });
    if (any && longs_.size() < 200) {
        longs_.push_back(glue(true));
        out.longer = static_cast<uint8_t>(longs_.size());
    }
    return out;
}

namespace {

enum class Difference {
    SLIP,    // one letter too many or too few, or two letters swapped
    LETTER,  // another letter in one place
    ALIKE,   // Jaro-Winkler of 0.93 and more
    FAR,
};

Difference one_edit(std::u32string_view a, std::u32string_view b) {
    while (!a.empty() && !b.empty() && a.front() == b.front()) a.remove_prefix(1), b.remove_prefix(1);
    while (!a.empty() && !b.empty() && a.back() == b.back()) a.remove_suffix(1), b.remove_suffix(1);
    if (a.size() == 1 && b.size() == 1) return Difference::LETTER;
    if (a.size() <= 1 && b.size() <= 1) return Difference::SLIP;
    if (a.size() == 2 && b.size() == 2 && a[0] == b[1] && a[1] == b[0]) return Difference::SLIP;
    return Difference::FAR;
}

}  // namespace

double jaro_winkler(std::u32string_view a, std::u32string_view b) {
    size_t la = a.size(), lb = b.size();
    if (la == 0 || lb == 0) return la == lb ? 1.0 : 0.0;
    size_t half = std::max(la, lb) / 2, reach = half > 1 ? half - 1 : 0;
    Small<bool, 64> used(la, false);
    Small<Char, 64> matched;
    for (size_t j = 0; j < lb; ++j)
        for (size_t i = j > reach ? j - reach : 0; i < std::min(j + reach + 1, la); ++i)
            if (a[i] == b[j] && !used[i]) {
                used[i] = true;
                matched.push_back(b[j]);
                break;
            }
    if (matched.empty()) return 0.0;
    size_t swaps = 0, k = 0;
    for (size_t i = 0; i < la; ++i)
        if (used[i]) swaps += a[i] != matched[k++];
    swaps /= 2;
    double m = static_cast<double>(matched.size());
    double jaro = (m / static_cast<double>(la) + m / static_cast<double>(lb) + (m - static_cast<double>(swaps)) / m) / 3.0;
    if (jaro <= 0.7) return jaro;
    size_t prefix = 0;
    while (prefix < std::min({la, lb, size_t{4}}) && a[prefix] == b[prefix]) ++prefix;
    return jaro + static_cast<double>(prefix) * 0.1 * (1.0 - jaro);
}

namespace {

constexpr uint8_t NONE = 255;  // nothing to compare
// Twice the worth of a fact when choosing between readings; same order as the facts.
constexpr int WORTH[18] = {8, 4, 4, 4, -8, 6, 3, 2, 3, 3, 3, 3, 1, -4, -6, 2, 1, -2};
int worth(uint8_t fact) { return fact == NONE ? 0 : WORTH[fact]; }

}  // namespace

// What one pair of readings says.
struct Name::Found {
    uint8_t surname, given, middle;
    int rank;
};

// Two names side by side.
struct Name::Pair {
    const Name& a;
    const Name& b;

    bool same(const Part& x, const Part& y) const {
        if (x.word.hash == y.word.hash) return true;
        if (!(x.longer | y.longer)) return false;
        const Word *xl = a.longer(x), *yl = b.longer(y);
        return (xl && xl->hash == y.word.hash) || (yl && x.word.hash == yl->hash) || (xl && yl && xl->hash == yl->hash);
    }

    // The smallest difference between any two spellings.
    Difference closest(const Part& x, const Part& y) const {
        Difference least = difference(x.word, y.word);
        if (!(x.longer | y.longer)) return least;
        const Word *xl = a.longer(x), *yl = b.longer(y);
        if (xl) least = std::min(least, difference(*xl, y.word));
        if (yl) least = std::min(least, difference(x.word, *yl));
        if (xl && yl) least = std::min(least, difference(*xl, *yl));
        return least;
    }

    Difference difference(const Word& x, const Word& y) const {
        // 0.93 needs at least 65% of each word to match, and one edit changes one letter.
        auto far = [](uint32_t only, uint32_t len) {
            auto n = static_cast<uint32_t>(std::popcount(only));
            return n > 1 && n * 20 > len * 7;
        };
        if (far(x.letters & ~y.letters, x.len) || far(y.letters & ~x.letters, y.len)) return Difference::FAR;
        return difference_in_letters(x, y);
    }

    Difference difference_in_letters(const Word& x, const Word& y) const {
        auto [n, m] = std::minmax(x.len, y.len);
        if (n < 3) return Difference::FAR;
        auto found = m - n <= 1 ? one_edit(a.text(x), b.text(y)) : Difference::FAR;
        if (found == Difference::FAR && jaro_winkler(a.text(x), b.text(y)) >= 0.93) return Difference::ALIKE;
        return found;
    }

    uint8_t surnames(const Reading& x, const Reading& y) const {
        const Part &p = x.surname, &q = y.surname;
        if (p.word.len == 0 || q.word.len == 0) return NONE;
        if (same(p, q)) return SURNAME_SAME;
        auto core = [](const Name& name, Span s) {
            return std::pair(name.cores_.data() + s.from, name.cores_.data() + s.to);
        };
        auto few = core(a, x.core), many = core(b, y.core);
        if (x.core.size() > y.core.size()) std::swap(few, many);
        if (few.first != few.second && std::all_of(few.first, few.second, [&](uint64_t w) {
                return std::find(many.first, many.second, w) != many.second;
            }))
            return SURNAME_PART;
        Difference difference = closest(p, q);
        if (difference == Difference::SLIP) return SURNAME_SLIP;
        // Another first letter is almost never the same person. Longer spellings begin the same.
        if (difference != Difference::FAR && a.first(p) == b.first(q)) return SURNAME_CLOSE;
        return SURNAME_CONFLICT;
    }

    // Do the two first given names share a group?
    bool share_nickname(const Reading& x, const Reading& y) const {
        for (size_t i = x.nicknames.from; i < x.nicknames.to; ++i)
            for (size_t j = y.nicknames.from; j < y.nicknames.to; ++j)
                if (a.groups_[i] == b.groups_[j]) return true;
        return false;
    }

    std::pair<uint8_t, uint8_t> givens(const Reading& x, const Reading& y) const {
        Parts xs = a.parts(x.given), ys = b.parts(y.given);
        if (xs.empty() || ys.empty()) return {NONE, NONE};
        const Part &p = xs[0], &q = ys[0];
        bool same_initial = a.first(p) == b.first(q);
        // Somebody goes by a middle name. Two people who only share one are not that.
        auto shifted = [&] {
            auto later = [](const Part& one, Parts others) {
                return one.word.len > 2 && std::any_of(others.begin() + 1, others.end(), [&](const Part& other) {
                           return other.word.hash == one.word.hash;
                       });
            };
            return later(p, ys) || later(q, xs);
        };
        bool joined = (x.given_two != 0 && x.given_two == q.word.hash) || (y.given_two != 0 && y.given_two == p.word.hash);
        size_t la = p.word.len, lb = q.word.len;
        uint8_t kind;
        if (la == 1 || lb == 1) {
            if (!same_initial) return {shifted() ? GIVEN_SHIFTED : GIVEN_CONFLICT, NONE};
            kind = la == lb ? GIVEN_BOTH_INITIALS : GIVEN_INITIAL;
        } else if (same(p, q) || x.given_whole == y.given_whole || joined) {
            kind = GIVEN_SAME;
        } else if (share_nickname(x, y)) {
            kind = GIVEN_NICKNAME;
        } else {
            auto ta = a.text(p.word), tb = b.text(q.word);
            if (same_initial && std::min(la, lb) >= 3 && (ta.starts_with(tb) || tb.starts_with(ta))) {
                kind = GIVEN_LONGER;  // Paul and Paula, but also "Tams" for Tamsin
            } else if (Difference difference = closest(p, q); difference == Difference::SLIP) {
                kind = GIVEN_SLIP;
            } else if (difference != Difference::FAR) {
                kind = GIVEN_CLOSE;
            } else if (shifted()) {
                return {GIVEN_SHIFTED, NONE};
            } else {
                return {same_initial ? GIVEN_CONFLICT_SAME_INITIAL : GIVEN_CONFLICT, NONE};
            }
        }
        if (xs.size() < 2 || ys.size() < 2 || joined) return {kind, NONE};
        const Part &r = xs[1], &s = ys[1];
        if (a.first(r) != b.first(s)) return {kind, MIDDLE_CONFLICT};
        if (r.word.len == 1 || s.word.len == 1) return {kind, MIDDLE_INITIAL};
        return {kind, same(r, s) || closest(r, s) != Difference::FAR ? MIDDLE_SAME : MIDDLE_CONFLICT};
    }

    // Is this pair of readings better than `best`? Then it takes its place.
    bool improve(const Reading& x, const Reading& y, Found& best) const {
        uint8_t surname = surnames(x, y);
        // Given and middle names add at most 6 + 2, and another reading costs 2.
        if (worth(surname) + 6 <= best.rank) return false;
        auto [given, middle] = givens(x, y);
        int rank = worth(surname) + worth(given) + worth(middle) - 2;
        if (rank <= best.rank) return false;
        best = {surname, given, middle, rank};
        return true;
    }
};

template <class Sink>
void Name::compare(const Name& a, const Name& b, Sink& out) {
    Pair pair{a, b};
    const Reading &x = a.readings_[0], &y = b.readings_[0];
    uint8_t first_surname = pair.surnames(x, y);
    auto [first_given, first_middle] = pair.givens(x, y);
    Found best{first_surname, first_given, first_middle, worth(first_surname) + worth(first_given) + worth(first_middle)};
    const Reading *ours = &x, *theirs = &y;
    for (size_t i = 1; i < b.readings_.size(); ++i)
        if (pair.improve(x, b.readings_[i], best)) ours = &x, theirs = &b.readings_[i];
    for (size_t i = 1; i < a.readings_.size(); ++i)
        if (pair.improve(a.readings_[i], y, best)) ours = &a.readings_[i], theirs = &y;
    out.add(NAME_PRESENT, 1.0);
    for (uint8_t fact : {best.surname, best.given, best.middle})
        if (fact != NONE) out.add(static_cast<Fact>(fact), 1.0);
    if (ours != &x || theirs != &y) out.add(REORDERED, 1.0);
    if (x.suffix != 0 && y.suffix != 0) {
        // "Jr" (1) and "II" (2) are often the same person.
        bool same = x.suffix == y.suffix || static_cast<uint8_t>(x.suffix + y.suffix) == 3;
        out.add(same ? SUFFIX_SAME : SUFFIX_CONFLICT, 1.0);
    }
    if (x.surname.word.len > 0 && y.surname.word.len > 0 && best.surname != SURNAME_SAME &&
        best.surname != SURNAME_PART && a.first(x.surname) == b.first(y.surname))
        out.add(SURNAME_SAME_BEGINNING, 1.0);
    Parts surname = a.parts(x.surname_words), given = a.parts(x.given);
    Parts first = b.parts(y.given), last = b.parts(y.surname_words);
    if (!given.empty() && !first.empty()) {
        if (given[0].word.len > 1 && std::equal(given.begin(), given.end(), first.begin(), first.end(),
                                                [](const Part& p, const Part& q) { return p.word.hash == q.word.hash; }))
            out.add(GIVEN_NAMES_SAME, 1.0);
        bool ours_more = given.size() > 1, theirs_more = first.size() > 1;
        if (ours_more != theirs_more)
            out.add(ours_more ? MIDDLE_ONLY_IN_TARGET : MIDDLE_ONLY_IN_OPTION, 1.0);
        else if (!ours_more)
            out.add(MIDDLE_IN_NEITHER, 1.0);
    }
    out.add(NAMESAKE_RARITY, a.namesakes * STEP);
    out.add(TARGET_NAME_RARITY, a.full_ * STEP);
    out.add(OPTION_NAME_RARITY, b.full_ * STEP);
    // The rarest word that both have, or else the rarest word of the target.
    auto rarest = [&](Parts parts, size_t longer_than) {
        int shared = -1, any = 0;
        for (const Part& p : parts) {
            any = std::max<int>(any, p.level);
            auto same = [&](const Part& q) { return q.word.hash == p.word.hash; };
            if (p.word.len > longer_than && (std::any_of(last.begin(), last.end(), same) || std::any_of(first.begin(), first.end(), same)))
                shared = std::max<int>(shared, p.level);
        }
        return (shared >= 0 ? shared : any) * STEP;
    };
    double rarity = 0.0;
    if (best.surname != SURNAME_CONFLICT) {
        rarity = rarest(surname, 0);
        out.add(SURNAME_RARITY, rarity);
    }
    auto is = [](uint8_t fact, std::initializer_list<Fact> some) {
        return std::any_of(some.begin(), some.end(), [&](Fact f) { return f == fact; });
    };
    if (best.given == GIVEN_SAME) {
        out.add(GIVEN_RARITY, rarest(given, 1));
    } else if (is(best.given, {GIVEN_INITIAL, GIVEN_BOTH_INITIALS})) {
        out.add(INITIAL_AND_RARE_SURNAME, rarity);
    } else if (is(best.given, {GIVEN_CLOSE, GIVEN_SLIP, GIVEN_LONGER, GIVEN_NICKNAME})) {
        // A misspelling is a rare word. Two names that are both common are two names.
        out.add(GIVEN_RARER_RARITY, std::max(a.parts(ours->given)[0].level, b.parts(theirs->given)[0].level) * STEP);
    }
    // Not for a nickname: Sam is short for Samantha too.
    if (is(best.given, {GIVEN_CLOSE, GIVEN_SLIP, GIVEN_LONGER, GIVEN_CONFLICT, GIVEN_CONFLICT_SAME_INITIAL}) &&
        ours->usual_sex + theirs->usual_sex == 3)
        out.add(GIVEN_USUAL_SEX_DIFFERS, 1.0);
    if (is(best.surname, {SURNAME_SLIP, SURNAME_CLOSE})) {
        uint8_t level = 0;
        for (const Part& p : a.parts(ours->surname_words)) level = std::max(level, p.level);
        for (const Part& p : b.parts(theirs->surname_words)) level = std::max(level, p.level);
        out.add(SURNAME_RARER_RARITY, level * STEP);
    }
}

template void Name::compare<Row>(const Name&, const Name&, Row&);
template void Name::compare<Score>(const Name&, const Name&, Score&);

}  // namespace core

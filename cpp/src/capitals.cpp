// Names wholly in capitals or in small letters: which word is a surname, a first name or an initial.

#include <algorithm>
#include <climits>

#include "model.hpp"
#include "names.hpp"

namespace core {
namespace {

constexpr uint32_t UNKNOWN = 220, SURNAME_FIRST = 15, ONLY_INITIALS = 5, MORE_SURNAME = 10, DEGREE = 90, NOT_A_SURNAME = 400, CLEARLY = 30;

// A word with everything that a reading needs.
struct Weighed {
    std::optional<bool> is_initials;  // what it must be, if that is certain
    bool particle, unsure_title;
    uint32_t given;
    bool given_is_initials;
    uint32_t surname;
};

using Written = std::vector<std::string>;

std::string as_name(std::string_view word) {
    std::string lower = to_lower(word);
    std::string_view rest = lower;
    if (rest.empty()) return {};
    take_char(rest);
    std::string out = to_upper(std::string_view(lower).substr(0, lower.size() - rest.size()));
    return out.append(rest);
}

// Where the name itself starts and ends. Titles get the form in which the parser knows them.
std::pair<size_t, size_t> without_titles(Written& words, bool alone, const Model& model) {
    Chars chars;
    size_t start = 0, end = words.size();
    while (end - start > 1 && model.titles_in_front.has(Raw(words[start], chars).glued)) {
        if (end - start == 2 && count_chars(words[start]) < 3) break;  // "DR THORNBURY": more often initials
        words[start] = as_name(words[start]);
        ++start;
    }
    while (end > start && !(end - start == 1 && alone)) {
        chars.clear();
        Raw word(words[end - 1], chars);
        if (!model.suffixes.has(word.glued)) {
            bool unsure = word.is_initials && model.unsure_titles.has(word.glued);
            if (unsure || !is_title(chars, word, model)) break;
            if (word.letters(chars) == U"phd") words[end - 1] = "PhD";
        }
        --end;
    }
    return {start, end};
}

Weighed weigh(const std::string& word, const Model& model) {
    Chars chars;
    auto folded = fold_words(word, chars);
    uint64_t begin = SEED;
    for (Char c : chars) begin = step(begin, c);
    uint64_t whole = finish(begin);
    auto find = [&](Char kind, uint32_t unknown) -> uint32_t {
        uint8_t level = model.capitals.get(finish(step(step(begin, U'/'), kind)));
        return level == 255 ? unknown : level;
    };
    std::optional<bool> must;
    if (!is_initials(word)) {
        must = false;
    } else {
        bool single = true;
        each_part(word, '-', [&](std::string_view p) { single = single && count_chars(p) < 2; });
        if (single || word.find('.') != word.npos) must = true;
    }
    uint32_t name = find(U'g', UNKNOWN), initials = find(U'i', chars.size() == 2 ? 210 : 230);
    Weighed out{must, folded.size() == 1 && model.particles.has(whole), model.unsure_titles.has(whole), name, false, 0};
    if (must == true)
        out.given = 0, out.given_is_initials = true;
    else if (!must && initials < name)
        out.given = initials, out.given_is_initials = true;
    out.surname = must == true ? NOT_A_SURNAME : find(U's', UNKNOWN);
    return out;
}

uint32_t surname(const Weighed* from, const Weighed* to) {
    uint32_t sum = 0;
    for (auto w = from; w != to; ++w)
        if (w == to - 1 || !w->particle) sum += w->surname + (w != from ? MORE_SURNAME : 0);
    return sum;
}

uint32_t given(const Weighed* from, const Weighed* to) {
    uint32_t sum = 0;
    for (; from != to; ++from) sum += from->given;
    return sum;
}

struct Shown {
    uint32_t cost;
    std::vector<char> initials;  // which words are initials
};

// The most likely reading of a name without a comma.
Shown read(const Weighed* words, size_t n, bool degree) {
    if (n == 1) return {surname(words, words + 1), {0}};
    uint32_t best = UINT32_MAX;
    size_t best_cut = 0;
    bool surname_first = false;
    auto only_initials = [](const Weighed* from, const Weighed* to) {
        return std::all_of(from, to, [](const Weighed& w) { return w.given_is_initials; });
    };
    for (size_t at = 1; at < n; ++at) {
        const Weighed *cut = words + at, *end = words + n;
        uint32_t cost = given(words, cut) + surname(cut, end) + (only_initials(words, cut) ? ONLY_INITIALS : 0);
        if (cost < best) best = cost, best_cut = at, surname_first = false;
        cost = surname(words, cut) + given(cut, end) + (only_initials(cut, end) ? ONLY_INITIALS : SURNAME_FIRST);
        if (cost < best) best = cost, best_cut = at, surname_first = true;
    }
    if (degree && n > 2 && words[n - 1].unsure_title) {
        Shown without = read(words, n - 1, false);
        if (without.cost + DEGREE < best) {
            without.initials.push_back(1);
            return {without.cost + DEGREE, std::move(without.initials)};
        }
    }
    Shown out{best, {}};
    for (size_t i = 0; i < n; ++i) out.initials.push_back((i >= best_cut) == surname_first && words[i].given_is_initials);
    return out;
}

std::optional<std::string> in_natural_case(std::string_view text, const Model& model) {
    bool small = false, capital = false;
    for (std::string_view rest = text; !rest.empty();) {
        Char c = take_char(rest);
        small |= is_small(c), capital |= is_capital(c);
        if (small && capital) return {};
    }
    if (small == capital) return {};
    std::vector<Written> parts;
    each_part(text, ',', [&](std::string_view part) {
        std::string upper = to_upper(part);
        each_written_word(upper, [&, &words = parts.emplace_back()](std::string_view w) { words.emplace_back(w); });
    });
    bool more = std::any_of(parts.begin() + 1, parts.end(), [](const Written& p) { return !p.empty(); });
    struct Filled {
        Written* words;
        size_t start, end;
    };
    std::vector<Filled> filled;
    for (size_t i = 0; i < parts.size(); ++i) {
        auto [start, end] = without_titles(parts[i], i == 0 && !more, model);
        if (start < end) filled.push_back({&parts[i], start, end});
    }
    for (size_t i = 0; i < filled.size(); ++i) {
        auto [part, start, end] = filled[i];
        std::vector<Weighed> words;
        for (size_t k = start; k < end; ++k) words.push_back(weigh((*part)[k], model));
        std::vector<char> initials;
        if (filled.size() == 1)
            initials = read(words.data(), words.size(), true).initials;
        else
            for (auto& w : words) initials.push_back(i == 0 ? w.is_initials == true : w.given_is_initials);
        for (size_t k = start; k < end; ++k)
            if (!initials[k - start]) (*part)[k] = as_name((*part)[k]);
    }
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) out += ", ";
        for (size_t k = 0; k < parts[i].size(); ++k) (out += k > 0 ? " " : "") += parts[i][k];
    }
    return out;
}

// One letter, with or without dots.
bool is_one_initial(const std::string& word) {
    if (word.size() > 8 || !is_initials(word)) return false;
    Chars chars;
    return Raw(word, chars).letters(chars).size() == 1;
}

// "Thornbury John A" gets a mark, if the first word is clearly a surname and the second clearly a given name.
std::optional<std::string> marked(std::string_view text, const Model& model) {
    if (text.find(',') != text.npos) return {};
    Written words;
    each_written_word(text, [&](std::string_view w) { words.emplace_back(w); });
    if (words.size() < 3 || std::none_of(words.begin() + 2, words.end(), is_one_initial)) return {};
    Written spare = words;
    auto [start, end] = without_titles(spare, true, model);
    if (end - start != 3 || !is_one_initial(words[start + 2])) return {};
    Weighed first = weigh(words[start], model), second = weigh(words[start + 1], model);
    if (first.is_initials != false || second.is_initials != false || first.particle || second.particle) return {};
    uint32_t others = std::min(first.surname + second.surname + MORE_SURNAME, first.given + second.surname);
    if (first.surname + second.given + CLEARLY >= others) return {};
    words[start] += MAYBE_COMMA;
    std::string out;
    for (size_t k = 0; k < words.size(); ++k) (out += k > 0 ? " " : "") += words[k];
    return out;
}

}  // namespace

std::optional<std::string> natural_case(std::string_view text, const Model& model) {
    auto natural = in_natural_case(text, model);
    auto mark = marked(natural ? std::string_view(*natural) : text, model);
    return mark ? mark : natural;
}

}  // namespace core

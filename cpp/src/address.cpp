#include "address.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "model.hpp"
#include "names.hpp"

namespace core {
namespace {

using Text = std::string_view;
using Line = Small<Text, 6>;  // the words of one part of an address

struct Some {  // words of a line that stand next to each other
    const Text* from;
    const Text* to;
    Some(const Text* from, const Text* to) : from(from), to(to) {}
    Some(const Line& line) : from(line.begin()), to(line.end()) {}
    const Text* begin() const { return from; }
    const Text* end() const { return to; }
    size_t size() const { return static_cast<size_t>(to - from); }
    bool empty() const { return from == to; }
    Text operator[](size_t i) const { return from[i]; }
    Some first(size_t n) const { return {from, from + n}; }
    Some after(size_t n) const { return {from + n, to}; }
};

bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool has_digit(Text word) { return std::any_of(word.begin(), word.end(), is_digit); }
bool is_number(Text word) { return !word.empty() && std::all_of(word.begin(), word.end(), is_digit); }

template <size_t N>
bool one_of(Text word, const Text (&some)[N]) {
    return std::find(some, some + N, word) != some + N;
}

std::string joined(Some words) {
    std::string out;
    for (size_t i = 0; i < words.size(); ++i) (i > 0 ? out += ' ' : out) += words[i];
    return out;
}

using Found = std::optional<Text>;

Found find(const Texts& table, Text word) {
    if (auto text = table.get(hash(word))) return Text(*text);
    return {};
}

// "42nd" is "42".
Found ordinal(Text word) {
    if (word.size() < 3 || !one_of(word.substr(word.size() - 2), {"st", "nd", "rd", "th"})) return {};
    word.remove_suffix(2);
    if (!is_number(word)) return {};
    return word;
}

Text shorter(Text word, const Model& model) {
    if (auto number = ordinal(word)) return *number;
    return find(model.street_words, word).value_or(word);
}

std::string spelled(Some words, const Model& model) {
    Line out;
    for (Text w : words) out.push_back(shorter(w, model));
    return joined(out);
}

bool is_unit(Text word, const Model& model) { return model.unit_words.has(hash(word)); }

// Phrases in one spelling, "ste5" as two words, and "no 12" without "no".
Line tidy(const Line& words, const Model& model) {
    Line out;
    for (size_t i = 0; i < words.size();) {
        size_t size = std::min(model.longest_phrase, words.size() - i);
        Found phrase;
        for (; size > 0; --size)
            if ((phrase = find(model.phrases, joined(Some(words).after(i).first(size))))) break;
        if (phrase) {
            each_part(*phrase, ' ', [&](Text w) { out.push_back(w); });
            i += size;
            continue;
        }
        Text word = words[i++];
        size_t cut = static_cast<size_t>(std::find_if(word.begin(), word.end(), is_digit) - word.begin());
        if (cut > 0 && cut < word.size() && is_unit(word.substr(0, cut), model)) {
            out.push_back(word.substr(0, cut));
            out.push_back(word.substr(cut));
        } else {
            out.push_back(word);
        }
    }
    if (out.size() > 1 && out[0] == "no" && has_digit(out[1])) out.erase_front();
    return out;
}

// "5 b" and "5b" are the same, and so are "4th", "fourth" and "four".
std::string unit_of(Some words, const Model& model) {
    std::string out;
    for (Text w : words)
        if (!is_unit(w, model)) {
            Found number = find(model.number_words, w);
            out += number ? *number : shorter(w, model);
        }
    return out;
}

// "12 north st ste 500" and "12 north st 4th floor" without and with only the unit.
std::pair<Some, std::string> without_unit(Some words, const Model& model) {
    size_t at = 0;
    while (at < words.size() && !is_unit(words[at], model)) ++at;
    if (at == words.size()) return {words, {}};
    if (at > 0 && at == words.size() - 1 && has_digit(shorter(words[at - 1], model)))
        return {words.first(at - 1), unit_of(words.first(at).after(at - 1), model)};
    return {words.first(at), unit_of(words.after(at + 1), model)};
}

bool is_post_box(Some words) { return words.size() > 1 && words[0] == "po" && words[1] == "box"; }

// How much this looks like a street: 2 with a house number, 1 with "one" or "po box", else 0.
int rank(Some words, const Model& model) {
    if (words.size() < 2) return 0;
    if (has_digit(words[0]) && !ordinal(words[0])) return 2;
    return find(model.number_words, words[0]) || is_post_box(words);
}

// Where the city begins in "12 north st ste 5 vellmar", if something shows it.
std::optional<size_t> street_end(Some words, const Model& model) {
    size_t at = 3, n = words.size();
    if (!is_post_box(words)) {
        size_t first = n, last = n;
        for (size_t i = rank(words, model) > 0 ? 2 : 1; i < n; ++i) {
            if (!model.street_types.has(hash(words[i]))) continue;
            if (first == n) first = i;
            // "St" after another type is a saint: "12 quint ave st vellmar".
            if (words[i] != "st") last = i;
        }
        if (first == n) return {};
        at = (last < n ? last : first) + 1;
        if (at < n && one_of(shorter(words[at], model), {"ne", "nw", "se", "sw"})) ++at;
    }
    if ((at < n && is_unit(words[at], model)) ||
        (at + 1 < n && is_unit(words[at + 1], model) && has_digit(shorter(words[at], model))))
        at += 2;
    if (at >= n) return {};
    if (at + 1 == n && one_of(shorter(words[at], model), {"n", "s", "e", "w"})) return {};
    return at;
}

struct State {
    Text code;
    size_t from;  // where its name begins
};

// The state whose name ends just before `end`.
std::optional<State> state_before(Some words, size_t end, const Model& model) {
    for (size_t size = std::min<size_t>(end, 3); size > 0; --size)
        if (auto code = find(model.state_names, joined(words.first(end).after(end - size)))) return State{*code, end - size};
    return {};
}

struct American {
    size_t part, start;
    Text state;
    std::string postcode;
};

using Lines = Small<Line, 8>;

std::optional<American> american(const Lines& parts, const Model& model) {
    for (size_t i = parts.size(); i-- > 0;) {
        Some words = parts[i];
        for (size_t j = words.size(); j-- > 0;) {
            Text word = words[j];
            if (word.size() != 5 || !is_number(word)) continue;
            if (auto state = state_before(words, j, model)) return American{i, state->from, state->code, std::string(word)};
            if (auto code = find(model.state_names, joined(words.after(j + 1)))) return American{i, j, *code, std::string(word)};
            if (j == 0 && i > 0) {
                auto state = state_before(parts[i - 1], parts[i - 1].size(), model);
                if (state && state->from == 0) return American{i - 1, 0, state->code, std::string(word)};
            }
        }
    }
    // The first part is a street or a city, unless there is nothing else: "NJ".
    for (size_t i = parts.size(); i-- > (parts.size() > 1 ? 1 : 0);) {
        Some words = parts[i];
        auto state = state_before(words, words.size(), model);
        if (!state) continue;
        if (state->from == 0 || (i == parts.size() - 1 && !model.unclear_end.has(hash(joined(words.after(state->from)))) &&
                                 !is_unit(words[0], model)))
            return American{i, state->from, state->code, {}};
    }
    return {};
}

// House 98-76 in Queens is also 9876.
std::string without_hyphens(Text text) {
    auto digit = [&](size_t i) { return i < text.size() && is_digit(text[i]); };
    auto hyphen = [&](size_t i) { return i < text.size() && text[i] == '-'; };
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size();) {
        if (digit(i) && (i == 0 || (!digit(i - 1) && !hyphen(i - 1)))) {
            size_t at = i;
            while (digit(at)) ++at;
            if (at - i <= 3 && hyphen(at) && digit(at + 1) && digit(at + 2) && !digit(at + 3) && !hyphen(at + 3)) {
                out.append(text.substr(i, at - i)).append(text.substr(at + 1, 2));
                i = at + 3;
                continue;
            }
        }
        out += text[i++];
    }
    return out;
}

// At commas and the like, and at a dash or a slash between two spaces.
template <class F>
void each_piece(Text text, F&& f) {
    size_t from = 0;
    for (Text rest = text; !rest.empty();) {
        size_t at = text.size() - rest.size();
        Char c = take_char(rest);
        bool cut = c == U',' || c == U';' || c == U'|' || c == U'\n' || c == U'\t' || c == U'(' || c == U')';
        if (c == U' ' && !rest.empty()) {
            Text next = rest;
            Char dash = take_char(next);
            if ((dash == U'-' || dash == U'–' || dash == U'—' || dash == U'/') && next.starts_with(' ')) {
                cut = true;
                rest = next.substr(1);
            }
        }
        if (cut) {
            f(text.substr(from, at - from));
            from = text.size() - rest.size();
        }
    }
    f(text.substr(from));
}

uint64_t known(Text text) { return text.empty() ? 0 : std::max<uint64_t>(hash(text), 1); }

Text first_chars(Text text, size_t n) {
    Text rest = text;
    while (n-- > 0 && !rest.empty()) take_char(rest);
    return text.substr(0, text.size() - rest.size());
}

}  // namespace

std::optional<Address> Address::read(std::string_view text, const Model& model) {
    std::string changed;
    if (text.find('#') != text.npos) {
        each_part(text, '#', [&, first = true](Text part) mutable {
            if (!first) changed += " unit ";
            first = false;
            changed += part;
        });
        text = changed;
    }
    if (text.find('-') != text.npos) {
        changed = without_hyphens(text);
        text = changed;
    }
    std::vector<std::string> folded;  // complete before anything points into it
    each_piece(text, [&](Text part) {
        std::string& out = folded.emplace_back();
        fold_with(part, [&](Char c) { add_char(out, c == BREAK ? U' ' : c); });
    });
    Lines parts;
    for (auto& part : folded) {
        Line words;
        each_part(part, ' ', [&](Text w) {
            if (!w.empty()) words.push_back(w);
        });
        if (!words.empty()) parts.push_back(tidy(words, model));
    }
    std::optional<uint8_t> country;
    if (parts.size() > 1) {
        uint64_t last = hash(joined(parts.back()));
        const uint8_t* found = model.countries.get(last);
        if (last == model.unclear_state || (found && !model.state_names.has(last))) {
            if (found) country = *found;
            parts.pop_back();
        }
    }
    if (parts.size() > 1 && parts[0].size() == 1 && has_digit(parts[0][0]) && !has_digit(parts[1][0])) {
        Text number = parts[0][0];  // "12, North St"
        parts.erase_front();
        parts[0].insert_front(number);
    }
    bool is_us = country == model.united_states;
    size_t end = parts.size();  // the parts before this one can hold the street
    bool unclear = !country && parts.size() == 1 && model.unclear_alone.has(hash(joined(parts[0])));
    std::optional<American> found;
    if ((!country || is_us) && !unclear) found = american(parts, model);
    Text state;
    std::string postcode, city;
    Line before;  // the city, if it is in the same part as the state or the postcode
    if (found) {
        state = found->state, postcode = found->postcode, end = found->part;
        country = model.united_states;
        Some head = Some(parts[end]).first(found->start);
        before = Line(head.begin(), head.end());
        bool is_street = std::any_of(before.begin(), before.end(), has_digit) || street_end(before, model);
        if (end == 0 && (is_street || before.empty())) {  // the whole address without a comma
            parts.clear();
            parts.push_back(std::move(before));
            before = Line();
            end = 1;
        }
    } else {
        for (size_t i = parts.size(); i-- > 1;) {
            const Line& words = parts[i];
            std::string digits;
            for (Text w : words)
                if (has_digit(w)) digits += w;
            if (count_chars(digits) < 4 || !without_unit(words, model).second.empty()) continue;
            end = i;
            for (Text w : words)
                if (!has_digit(w)) before.push_back(w);
            if (before.size() > 1 && count_chars(words[0]) == 1 && has_digit(words[1])) before.erase_front();  // D-34246
            if (country == model.canada)
                for (size_t size = std::min<size_t>(before.size(), 3); size > 0; --size) {
                    size_t from = before.size() - size;
                    if (auto code = find(model.provinces, joined(Some(before).after(from)))) {
                        state = *code;
                        before.truncate(from);
                        break;
                    }
                }
            postcode = is_us ? std::string(first_chars(digits, 5)) : digits;
            break;
        }
    }
    if (!before.empty()) {
        city = spelled(before, model);
    } else if (end > 0 && (found || !postcode.empty() || end > 1)) {
        bool one_line = found && parts.size() == 1 && end == 1;
        Line& words = parts[end - 1];
        bool plain = !words.empty() && !has_digit(words[0]) && !is_unit(words[0], model);
        if (plain && !one_line && without_unit(words, model).second.empty()) {
            city = spelled(words, model);
            --end;
        } else if (found) {
            if (auto at = street_end(words, model)) {
                city = spelled(Some(words).after(*at), model);
                words.truncate(*at);
            }
        }
    }
    Line street;
    std::string unit;
    for (size_t i = 0; i < end; ++i) {
        auto [rest, here] = without_unit(parts[i], model);
        if (unit.empty()) unit = here;
        if (!rest.empty() && (street.empty() || rank(rest, model) > rank(street, model))) street = Line(rest.begin(), rest.end());
    }
    Text number;
    if (street.size() > 1) {
        Found as_word = find(model.number_words, street[0]);
        if (as_word || rank(street, model) == 2) {
            number = as_word.value_or(street[0]);
            street.erase_front();
        } else if (country && !is_us && !found && has_digit(street.back())) {
            number = street.back();  // "Lange Str. 12"
            street.pop_back();
        }
    }
    std::string road = spelled(street, model);
    if (road.empty() && city.empty() && state.empty() && postcode.empty()) return {};
    auto level = [&](std::initializer_list<Text> some) {
        if (country != model.united_states) return model.addresses.unknown;
        Line words;
        for (Text part : some)
            if (!part.empty()) words.push_back(part);
        return model.addresses.get(hash(joined(words)));
    };
    return Address{
        .number = known(number), .street = known(road), .unit = known(unit), .city = known(city), .state = known(state),
        .postcode = known(postcode), .area = known(first_chars(postcode, 3)), .country = country,
        .levels = {level({city, state}), level({postcode}), level({road, number, postcode})},
    };
}

template <class Sink>
void Address::compare(const Small<Address, 1>& ours, const Small<Address, 1>& theirs, Sink& out) {
    out.add(ADDRESS_PRESENT, 1.0);
    auto same = [](uint64_t x, uint64_t y) { return x != 0 && x == y; };
    bool found[8] = {};
    int closest = -1, rarity = 0;
    struct Compared {
        bool both = false, agree = false;  // did both give it, was it the same
    } states, cities, doors;
    for (const Address& a : ours)
        for (const Address& b : theirs) {
            if (a.country && b.country && *a.country != *b.country) continue;
            bool state = same(a.state, b.state), postcode = same(a.postcode, b.postcode);
            bool two_states = a.state != 0 && b.state != 0;
            bool city = same(a.city, b.city) && (state || !two_states);
            bool street = same(a.street, b.street) && a.number == b.number && (postcode || city);
            bool number = same(a.number, b.number) && postcode;
            bool same_door = same(a.street, b.street) && same(a.number, b.number);
            bool two_doors = a.street != 0 && b.street != 0 && a.number != 0 && b.number != 0;
            auto note = [](Compared& seen, bool both, bool agree) {
                seen.both |= both, seen.agree |= both && agree;
            };
            note(states, two_states, state);
            note(cities, a.city != 0 && b.city != 0, city || postcode);
            note(doors, two_doors, same_door);
            bool units = (street || number) && a.unit != 0 && b.unit != 0;
            bool now[8] = {street, number, postcode, same(a.area, b.area), city, state,
                           units && a.unit == b.unit, units && a.unit != b.unit};
            for (size_t i = 0; i < 8; ++i) found[i] |= now[i];
            if (!street && !postcode && !city) continue;
            size_t kind = street ? 2 : postcode ? 1 : 0;
            int level = std::min(a.levels[kind], b.levels[kind]);
            if (static_cast<int>(kind) > closest || (static_cast<int>(kind) == closest && level > rarity))
                closest = static_cast<int>(kind), rarity = level;
        }
    constexpr Fact facts[8] = {ADDRESS_STREET_SAME, ADDRESS_NUMBER_SAME, ADDRESS_POSTCODE_SAME, ADDRESS_AREA_SAME,
                               ADDRESS_CITY_SAME,   ADDRESS_STATE_SAME,  ADDRESS_UNIT_SAME,     ADDRESS_UNIT_DIFFERS};
    for (size_t i = 0; i < 8; ++i)
        if (found[i]) out.add(facts[i], 1.0);
    if (states.both && !states.agree) out.add(ADDRESS_STATE_DIFFERS, 1.0);
    if (cities.both && !cities.agree) out.add(ADDRESS_CITY_DIFFERS, 1.0);
    if (doors.both && !doors.agree) out.add(ADDRESS_STREET_DIFFERS, 1.0);
    out.add(ADDRESS_RARITY, rarity * STEP);
}

template void Address::compare<Row>(const Small<Address, 1>&, const Small<Address, 1>&, Row&);
template void Address::compare<Score>(const Small<Address, 1>&, const Small<Address, 1>&, Score&);

}  // namespace core

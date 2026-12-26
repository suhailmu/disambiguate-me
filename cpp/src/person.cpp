#include "person.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>

#include "model.hpp"

namespace core {
namespace {

constexpr size_t MOST_INSTITUTIONS = 16;
constexpr uint8_t EVERYDAY = 34;  // topics on more than a tenth of all papers

struct Written {
    uint64_t hash;
    size_t from;
    bool has_digit, all_digits;
};

// The country at the end of a segment: a name of up to five words, or the code of a US state.
std::optional<uint8_t> country_of(std::string_view raw, const Small<Written, 16>& written, const Chars& chars,
                                  const Model& model) {
    Small<size_t, 16> plain;
    for (size_t i = 0; i < written.size(); ++i)
        if (!written[i].has_digit) plain.push_back(i);
    if (!plain.empty() && model.country_ends.has(written[plain.back()].hash))
        for (size_t size = std::min<size_t>(plain.size(), 5); size > 0; --size) {
            uint64_t h = SEED;
            for (size_t n = plain.size() - size; n < plain.size(); ++n) {
                if (n > plain.size() - size) h = step(h, U' ');
                size_t i = plain[n], end = i + 1 < written.size() ? written[i + 1].from : chars.size();
                for (size_t k = written[i].from; k < end; ++k) h = step(h, chars[k]);
            }
            if (auto id = model.countries.get(finish(h))) return *id;
        }
    size_t tokens = 0, letters = 0;
    Char token[2] = {};
    bool inside = false;
    each_char(raw, [&](Char c) {
        bool letter = is_word(c) && !is_decimal(c);
        if (letter) {
            if (!inside) ++tokens, letters = 0;
            if (letters < 2) token[letters] = c;
            ++letters;
        }
        inside = letter;
    });
    if (tokens > 3 || letters != 2 || token[0] > 127 || token[1] > 127) return {};
    auto code = static_cast<uint16_t>((token[0] & 0xdf) << 8 | (token[1] & 0xdf));
    if (!std::binary_search(model.states.begin(), model.states.end(), code)) return {};
    return model.united_states;
}

// Calls `f` with the positions of every key that both sorted lists hold.
template <class F>
void intersect(const uint32_t* a, size_t n, const uint32_t* b, size_t m, F&& f) {
    for (size_t i = 0, j = 0; i < n && j < m;) {
        uint32_t x = a[i], y = b[j];
        if (x == y) f(i, j);
        i += x <= y;
        j += y <= x;
    }
}

double cosine(uint64_t shared, uint64_t a, uint64_t b) {
    return shared == 0 ? 0.0 : static_cast<double>(shared) / std::sqrt(static_cast<double>(a * b));
}

std::optional<int64_t> closest(const Person::Years& a, const Person::Years& b) {
    std::optional<int64_t> least;
    for (int64_t x : a)
        for (int64_t y : b) least = std::min(least.value_or(INT64_MAX), std::abs(x - y));
    return least;
}

}  // namespace

Person::Set::Set(Entries& entries) {
    std::sort(entries.begin(), entries.end());
    auto end = std::unique(entries.begin(), entries.end(), [](uint64_t a, uint64_t b) { return a >> 8 == b >> 8; });
    entries.truncate(static_cast<size_t>(end - entries.begin()));
    keys.reserve(entries.size()), levels.reserve(entries.size());
    for (uint64_t e : entries) {
        uint64_t level = e & 255;
        keys.push_back(static_cast<uint32_t>(e >> 8)), levels.push_back(static_cast<uint8_t>(level));
        size += level * level;
    }
}

Person::Shared::Shared(Leveled a, Leveled b) {
    intersect(a.keys, a.size, b.keys, b.size, [&](size_t i, size_t) {
        uint8_t level = a.levels[i];
        if (level > first)
            second = first, first = level;
        else
            second = std::max(second, level);
        sum += level;
        ++count;
    });
}

Person::Person(std::string_view name, const Model& model) : name_(Name::of(name, model, false)) {
    if (name_.key) own_key_ = key(*name_.key);
}

void Person::add_affiliation(std::string_view text, const Years& years, const Model& model) {
    add_place(text, years, model);
    if (model.reader) model.reader->add_place(text, read_);
}

// The reader never sees an address of the field "addresses".
void Person::add_address(std::string_view text, const Years& years, const Model& model) {
    add_place(text, years, model);
    if (auto address = Address::read(text, model)) addresses_.push_back(*address);
}

void Person::add_place(std::string_view text, const Years& years, const Model& model) {
    struct Inside {
        uint64_t turned;  // the hash with its key in front
        uint16_t institutions;
        uint64_t hash() const { return std::rotr(turned, 32); }
    };
    Small<Inside, 32> words;
    size_t institutions = 0;
    std::optional<uint8_t> before_last, last;  // the countries of the last two segments
    Chars chars;
    chars.reserve(64);
    Small<Written, 16> written;
    auto segment = [&](std::string_view raw) {
        chars.clear(), written.clear();
        uint64_t h = SEED;
        size_t from = 0;
        fold_with(raw, [&](Char c) {
            if (c != BREAK) {
                h = step(h, c);
                chars.push_back(c);
            } else if (chars.size() > from) {
                size_t digits = 0;
                for (size_t i = from; i < chars.size(); ++i) digits += is_decimal(chars[i]);
                written.push_back({core::finish(h), from, digits > 0, digits == chars.size() - from});
                h = SEED, from = chars.size();
            }
        });
        if (written.empty()) return;
        auto letters = [&](size_t i) {
            size_t end = i + 1 < written.size() ? written[i + 1].from : chars.size();
            return std::u32string_view(chars.data() + written[i].from, end - written[i].from);
        };
        uint16_t inside = 0;
        for (size_t i = 0; i < written.size() && institutions < MOST_INSTITUTIONS; ++i)
            if (model.marks_institution(written[i].hash, letters(i))) {
                inside = static_cast<uint16_t>(1u << institutions++);
                break;
            }
        for (size_t i = 0; i < written.size(); ++i)
            if (letters(i).size() > 1 && !written[i].all_digits) words.push_back({uint64_t{key(written[i].hash)} << 32 | written[i].hash >> 32, inside});
        before_last = last;
        last = country_of(raw, written, chars, model);
    };
    for (size_t end; (end = text.find_first_of(",;|")) != text.npos; text.remove_prefix(end + 1)) segment(text.substr(0, end));
    segment(text);
    if (words.empty()) return;

    // Two words with one key are one word, and then the smaller hash gives the rarity.
    std::sort(words.begin(), words.end(), [](const Inside& a, const Inside& b) { return a.turned < b.turned; });
    size_t from = words_.size(), most = from + words.size();
    words_.reserve(most), levels_.reserve(most), inside_.reserve(most);
    Place place{static_cast<uint32_t>(from), 0, 0, 0, Small<uint32_t, 4>(institutions, 0), years};
    for (const Inside& w : words) {
        auto k = static_cast<uint32_t>(w.turned >> 32);
        if (words_.size() > from && words_.back() == k) {
            inside_.back() |= w.institutions;
            continue;
        }
        words_.push_back(k), levels_.push_back(model.places.get(w.hash())), inside_.push_back(w.institutions);
    }
    for (size_t i = from; i < words_.size(); ++i) {
        uint32_t square = uint32_t{levels_[i]} * levels_[i];
        place.size += square;
        if (inside_[i] == 0) place.department += square;
        for (size_t n = 0; n < institutions; ++n) place.institutions[n] += square * (inside_[i] >> n & 1u);
    }
    place.to = static_cast<uint32_t>(words_.size());
    if (auto country = last ? last : before_last) countries_[*country / 64] |= uint64_t{1} << *country % 64;
    years_.append(years.begin(), years.end());
    places_.push_back(std::move(place));
}

void Person::set_domain(std::string_view domain, const Model& model) {
    std::string lower = to_lower(domain);
    std::string_view name = lower;
    while (name.starts_with('.')) name.remove_prefix(1);
    while (name.ends_with('.')) name.remove_suffix(1);
    Small<std::string_view, 6> labels;
    each_part(name, '.', [&](std::string_view label) { labels.push_back(label); });
    size_t n = labels.size();
    size_t keep = n > 2 && count_chars(labels[n - 1]) == 2 && holds(model.second_level, labels[n - 2]) ? 3 : 2;
    if (n > keep) name.remove_prefix(static_cast<size_t>(labels[n - keep].data() - name.data()));
    if (!holds(model.webmail, name)) domain_ = std::max<uint64_t>(hash(name), 1);
}

void Person::set_work(const std::vector<std::string_view>& coauthors, const std::vector<std::string_view>& topics,
                      const Model& model) {
    if (model.reader) model.reader->set_topics(topics, read_);
    struct Coauthor {
        uint32_t key;
        uint8_t surname, whole;
        auto operator<=>(const Coauthor&) const = default;
    };
    std::vector<Coauthor> people;
    people.reserve(coauthors.size());
    for (auto text : coauthors) {
        const Name& name = Name::of(text, model, true);
        if (!name.key) continue;
        uint8_t whole = name.has_given() ? name.namesakes : model.names.unknown;
        people.push_back({key(*name.key), model.names.get(name.surname_hash()), whole});
    }
    std::sort(people.begin(), people.end());
    people.erase(std::unique(people.begin(), people.end(), [](auto& a, auto& b) { return a.key == b.key; }), people.end());
    log_coauthors_ = std::log10(static_cast<double>(people.size()));
    coauthors_.reserve(people.size()), surname_levels_.reserve(people.size()), coauthor_levels_.reserve(people.size());
    for (auto& p : people) {
        coauthor_letters_ |= uint64_t{1} << (p.key >> 26);
        coauthors_.push_back(p.key), surname_levels_.push_back(p.surname), coauthor_levels_.push_back(p.whole);
    }
    Entries all, words, stems, specialties, in_places;
    Small<Char, 24> written;
    for (auto topic : topics) {
        auto whole = hash_phrase(topic);
        if (!whole) continue;
        uint8_t level = model.topics.get(*whole), rarity = model.specialties.get(*whole);
        all.push_back(entry(key(*whole), level));
        if (rarity != model.specialties.unknown) specialties.push_back(entry(key(*whole), rarity));
        uint64_t h = SEED;
        fold_with(topic, [&](Char c) {
            if (c != BREAK) {
                h = step(h, c);
                written.push_back(c);
                return;
            }
            uint64_t word = core::finish(h);
            if (written.size() > 2) {
                words.push_back(entry(key(word), model.topic_words.get(word)));
                auto cut = model.stem({written.data(), written.size()});
                uint64_t stem = hash(cut.data(), cut.data() + cut.size());
                stems.push_back(entry(key(stem), model.topic_stems.get(stem)));
            }
            if (written.size() > 3 && level >= EVERYDAY) in_places.push_back(entry(key(word), model.places.get(word)));
            h = SEED;
            written.clear();
        });
    }
    topics_ = Set(all), topic_words_ = Set(words), topic_stems_ = Set(stems);
    specialties_ = Set(specialties), topic_place_words_ = Set(in_places);
}

void Person::finish() {
    std::sort(years_.begin(), years_.end());
    years_.truncate(static_cast<size_t>(std::unique(years_.begin(), years_.end()) - years_.begin()));
    if (places_.size() < 2) return;
    Entries all;
    for (size_t i = 0; i < words_.size(); ++i) all.push_back(entry(words_[i], levels_[i]));
    everywhere_ = Set(all);
}

template <class Sink>
void Person::compare_places(const Person& other, Sink& out) const {
    out.add(PLACE_PRESENT, 1.0);
    if (domain_ != 0 && other.domain_ != 0) out.add(domain_ == other.domain_ ? DOMAIN_SAME : DOMAIN_DIFFERS, 1.0);
    if (places_.empty() || other.places_.empty()) return;
    double best = 0, institution = 0, department = 0;
    std::optional<int64_t> gap;
    for (const Place& a : places_)
        for (const Place& b : other.places_) {
            size_t na = a.institutions.size(), nb = b.institutions.size();
            uint64_t shared = 0, outside = 0;
            uint32_t parts[MOST_INSTITUTIONS * MOST_INSTITUTIONS];
            std::fill_n(parts, na * nb, 0);
            intersect(&words_[a.from], a.to - a.from, &other.words_[b.from], b.to - b.from, [&](size_t i, size_t j) {
                uint32_t level = levels_[a.from + i], square = level * level;
                uint32_t x = inside_[a.from + i], ys = other.inside_[b.from + j];
                shared += square;
                if (x == 0 && ys == 0) outside += square;
                for (; x != 0; x &= x - 1)
                    for (uint32_t y = ys; y != 0; y &= y - 1)
                        parts[static_cast<size_t>(std::countr_zero(x)) * nb + static_cast<size_t>(std::countr_zero(y))] += square;
            });
            department = std::fmax(department, cosine(outside, a.department, b.department));
            double similarity = cosine(shared, a.size, b.size);
            if (similarity > best || !gap) {
                best = std::fmax(best, similarity);
                if (auto years = closest(a.years, b.years)) gap = years;
            }
            for (size_t x = 0; x < na; ++x)
                for (size_t y = 0; y < nb; ++y)
                    institution = std::fmax(institution, cosine(parts[x * nb + y], a.institutions[x], b.institutions[y]));
        }
    out.add(PLACE_SIMILARITY, best);
    out.add(INSTITUTION_SIMILARITY, institution);
    Shared words(all_words(), other.all_words());
    out.add(SHARED_WORD_RARITY, words.first * STEP);
    out.add(SECOND_WORD_RARITY, words.second * STEP);
    out.add(WORD_RARITY_SUM, words.sum * STEP);
    out.add(SHARED_WORDS, words.count);
    out.add(DEPARTMENT_SIMILARITY, department);
    out.add(PLACE_CHANCES, static_cast<double>(places_.size() * other.places_.size()));
    auto every_gap = closest(years_, other.years_);
    if (every_gap)
        out.add(YEARS_APART, static_cast<double>(*every_gap));
    else
        out.add(YEARS_UNKNOWN, 1.0);
    double level = std::fmax(best, institution);
    if (level >= 0.6) {
        out.add(PLACE_SAME, 1.0);
        if (gap && *gap <= 2) out.add(SAME_WITHIN_2_YEARS, 1.0);
    } else if (level >= 0.3) {
        out.add(PLACE_PARTLY, 1.0);
    } else {
        out.add(PLACE_DIFFERS, 1.0);
        if (every_gap)
            out.add(*every_gap <= 2 ? DIFFERS_WITHIN_2_YEARS : *every_gap <= 9 ? DIFFERS_AFTER_3_TO_9_YEARS : DIFFERS_AFTER_10_YEARS, 1.0);
    }
    uint64_t ours = 0, theirs = 0, both = 0;
    for (size_t i = 0; i < 4; ++i)
        ours |= countries_[i], theirs |= other.countries_[i], both |= countries_[i] & other.countries_[i];
    if (ours && theirs) out.add(both ? COUNTRY_SAME : COUNTRY_CONFLICT, 1.0);
    if (!addresses_.empty() && !other.addresses_.empty()) Address::compare(addresses_, other.addresses_, out);
}

template <class Sink>
void Person::compare_work(const Person& other, Sink& out) const {
    out.add(WORK_PRESENT, 1.0);
    if (!coauthors_.empty() && !other.coauthors_.empty()) {
        size_t n = 0;
        uint8_t surname = 0, name = 0;
        uint32_t sum = 0;
        if (coauthor_letters_ & other.coauthor_letters_)
            intersect(coauthors_.data(), coauthors_.size(), other.coauthors_.data(), other.coauthors_.size(), [&](size_t i, size_t) {
                uint32_t k = coauthors_[i];
                if (k == own_key_ || k == other.own_key_) return;
                ++n;
                surname = std::max(surname, surname_levels_[i]);
                name = std::max(name, coauthor_levels_[i]);
                sum += coauthor_levels_[i];
            });
        constexpr Fact amount[] = {COAUTHORS_NONE_SHARED, COAUTHORS_ONE_SHARED, COAUTHORS_TWO_SHARED, COAUTHORS_MANY_SHARED};
        out.add(COAUTHORS_PRESENT, 1.0);
        out.add(amount[std::min<size_t>(n, 3)], 1.0);
        out.add(COAUTHOR_CHANCES, log_coauthors_ + other.log_coauthors_);
        out.add(COAUTHOR_RARITY, surname * STEP);
        out.add(COAUTHOR_NAME_RARITY, name * STEP);
        out.add(COAUTHOR_RARITY_SUM, sum * STEP);
        out.add(COAUTHORS_SHARED, static_cast<double>(n));
        size_t fewest = std::min(coauthors_.size(), other.coauthors_.size());
        out.add(COAUTHOR_SHARE, static_cast<double>(n) / static_cast<double>(fewest));
    }
    if (!topics_.keys.empty() && !other.topics_.keys.empty()) {
        uint64_t shared = 0;
        size_t n = topics_.keys.size(), m = other.topics_.keys.size();
        intersect(topics_.keys.data(), n, other.topics_.keys.data(), m,
                  [&](size_t i, size_t) { shared += uint64_t{topics_.levels[i]} * topics_.levels[i]; });
        Shared topics(topics_.all(), other.topics_.all());
        out.add(TOPICS_PRESENT, 1.0);
        if (topics.first < EVERYDAY)
            out.add(TOPICS_NONE_SHARED, 1.0);
        else
            out.add(TOPIC_RARITY, topics.first * STEP);
        out.add(TOPIC_SIMILARITY, cosine(shared, topics_.size, other.topics_.size));
        out.add(SECOND_TOPIC_RARITY, topics.second * STEP);
        out.add(TOPIC_RARITY_SUM, topics.sum * STEP);
        out.add(TOPICS_SHARED, topics.count);
        out.add(TOPIC_CHANCES, static_cast<double>(n * m));
        out.add(TOPIC_WORD_RARITY, Shared(topic_words_.all(), other.topic_words_.all()).first * STEP);
        out.add(TOPIC_SHARE_OF_SHORTER, topics.count / static_cast<double>(std::min(n, m)));
        out.add(TOPIC_STEM_RARITY, Shared(topic_stems_.all(), other.topic_stems_.all()).first * STEP);
        if (!specialties_.keys.empty() && !other.specialties_.keys.empty()) {
            Shared both(specialties_.all(), other.specialties_.all());
            out.add(SPECIALTIES_KNOWN, 1.0);
            if (both.count == 0) out.add(SPECIALTIES_NONE_SHARED, 1.0);
            out.add(SPECIALTY_RARITY, both.first * STEP);
        }
    }
    out.add(TARGET_TOPIC_IN_PLACE, Shared(topic_place_words_.all(), other.all_words()).first * STEP);
    out.add(OPTION_TOPIC_IN_PLACE, Shared(other.topic_place_words_.all(), all_words()).first * STEP);
}

Row Person::facts(const Person& other) const {
    Row row;
    Name::compare(name_, other.name_, row);
    if (shares_place(other))
        compare_places(other, row);
    else
        row.drop_place();
    if (shares_work(other))
        compare_work(other, row);
    else
        row.drop_work();
    return row;
}

ReaderRow Person::read_facts(const Person& other, const Model& model) const {
    return model.reader ? model.reader->facts(read_, other.read_) : NOTHING;
}

double Person::score(const Person& other, const Model& model) const {
    if (model.trees) return model.log_odds(facts(other), read_facts(other, model));
    Score score{model.weights};
    Name::compare(name_, other.name_, score);
    if (shares_place(other)) compare_places(other, score);
    if (shares_work(other)) compare_work(other, score);
    return score.sum;
}

Evidence Person::evidence(const Person& other, const Model& model) const {
    Row all = facts(other), places = all;
    places.drop_work();
    Row names = places;
    names.drop_place();
    ReaderRow read = read_facts(other, model);
    ReaderRow only_places = with_sum({read[0], read[1], NAN_, NAN_, NAN_, 0.0});
    double name = model.log_odds(names, NOTHING), place = model.log_odds(places, only_places), every = model.log_odds(all, read);
    Evidence out{name, {}, {}};
    if (shares_place(other)) out.place = place - name;
    if (shares_work(other)) out.work = every - place;
    return out;
}

size_t Person::bytes() const {
    size_t sum = sizeof(Person) + name_.bytes() + read_.bytes() + words_.capacity() * 4 + levels_.capacity() +
                 inside_.capacity() * 2 + coauthors_.capacity() * 4 + surname_levels_.capacity() + coauthor_levels_.capacity() +
                 places_.bytes() + years_.bytes() + addresses_.bytes();
    for (const Place& p : places_) sum += p.institutions.bytes() + p.years.bytes();
    for (auto set : {&everywhere_, &topics_, &topic_words_, &topic_stems_, &specialties_, &topic_place_words_}) sum += set->bytes();
    return sum;
}

}  // namespace core

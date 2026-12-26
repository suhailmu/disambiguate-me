// The model file: a JSON header with weights and word lists, then the tables of word rarities, the trees
// and the reader.
#pragma once

#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "facts.hpp"
#include "json.hpp"
#include "text.hpp"

namespace core {

static_assert(std::endian::native == std::endian::little, "the model file is little-endian");

// The rest of the file. Taking more than there is refuses the file.
class Bytes {
    const unsigned char* at_;
    size_t left_;

public:
    explicit Bytes(std::string_view all) : at_(reinterpret_cast<const unsigned char*>(all.data())), left_(all.size()) {}

    const unsigned char* take(size_t n) {
        if (n > left_) throw Damaged("the model file is cut short");
        const unsigned char* from = at_;
        at_ += n, left_ -= n;
        return from;
    }
    template <class T>
    std::vector<T> many(size_t n) {
        if (n > left_ / sizeof(T)) throw Damaged("the model file is cut short");
        const unsigned char* from = take(n * sizeof(T));
        std::vector<T> out(n);
        if (n > 0) std::memcpy(out.data(), from, n * sizeof(T));
        return out;
    }
    template <class T>
    T one() {
        T out;
        std::memcpy(&out, take(sizeof(T)), sizeof(T));
        return out;
    }
};

// The key of a hash in a table: 32 bits, never 0.
inline uint32_t key(uint64_t hash) {
    uint32_t k = static_cast<uint32_t>(hash);
    return k ? k : 1;
}

// Rarity levels by 40 bits of the word hash. The keys stay in rising order, as in the file, and the first
// bits of a key say where to look: a place holds two to four keys.
class Table {
    std::vector<uint32_t> keys_;
    struct Value {
        uint8_t more;  // eight more bits of the hash
        uint8_t level;
    };
    std::vector<Value> values_;
    std::vector<uint32_t> places_;
    int shift_ = 31;

public:
    uint8_t unknown = 0;

    Table() = default;
    Table(Bytes& bytes, uint8_t unknown);
    uint8_t get(uint64_t hash) const {
        uint32_t k = key(hash), place = k >> shift_;
        uint8_t more = static_cast<uint8_t>(hash >> 32);
        for (size_t i = places_[place], end = places_[place + 1]; i < end; ++i)
            if (keys_[i] == k && values_[i].more == more) return values_[i].level;
        return unknown;
    }
    size_t bytes() const { return keys_.size() * 6 + places_.size() * 4; }
};

// Values by the whole hash of a word. Open addressing, at most half full.
template <class V>
class Dictionary {
    std::vector<uint64_t> keys_ = std::vector<uint64_t>(2);
    std::vector<V> values_ = std::vector<V>(2);
    size_t mask_ = 1;

    size_t slot(uint64_t k) const {
        size_t i = k & mask_;
        while (keys_[i] != 0 && keys_[i] != k) i = (i + 1) & mask_;
        return i;
    }

public:
    Dictionary() = default;
    explicit Dictionary(size_t most) {
        size_t size = std::bit_ceil(most * 2 + 2);
        keys_.assign(size, 0), values_.assign(size, V{}), mask_ = size - 1;
    }
    // Only for as many words as the constructor was told.
    void set(uint64_t hash, V value) {
        size_t i = slot(hash ? hash : 1);
        keys_[i] = hash ? hash : 1, values_[i] = std::move(value);
    }
    const V* get(uint64_t hash) const {
        size_t i = slot(hash ? hash : 1);
        return keys_[i] ? &values_[i] : nullptr;
    }
    bool has(uint64_t hash) const { return get(hash) != nullptr; }
};

using Words = Dictionary<char>;
using Numbers = Dictionary<uint8_t>;
using Texts = Dictionary<std::string>;

// Boosted trees. A node has eight bytes, and its right child stands next to its left child. A leaf
// leads to itself, so that several trees can be walked side by side for the same number of steps.
class Trees {
    struct Node {
        float limit;
        uint32_t child;  // position of the left child
    };
    static constexpr size_t SIDE_BY_SIDE = 8;
    struct Group {
        uint32_t roots[SIDE_BY_SIDE];
        uint32_t steps;
    };
    double start_ = 0;
    size_t trees_ = 0;
    std::vector<Node> nodes_;
    std::vector<uint8_t> facts_;  // twice the fact, and 1 more if an unknown value goes left
    std::vector<double> values_;  // of the leaves
    std::vector<Group> groups_;

public:
    Trees(Bytes& bytes, size_t facts_known);
    double log_odds(const Row& facts, const ReaderRow& read) const;
    size_t bytes() const;
};

class Reader;

struct Model {
    std::array<double, N> weights{};  // with trees, only the facts that the data almost never shows have one
    std::optional<Trees> trees;
    std::unique_ptr<const Reader> reader;
    Table names, places, topics, topic_words;
    Table capitals;     // words as a given name ("ada/g"), a surname ("/s") and initials ("/i")
    Table addresses;    // offices, postcodes and cities of US clinicians
    Table specialties;  // which topics are specialties, and how rare
    Table topic_stems;
    Table usual_sex;  // first names that are nearly always a man's (1) or a woman's (2)
    Numbers suffixes;
    struct Ending {
        Char last;
        std::u32string all;
    };
    std::vector<Ending> endings;  // of topic words; the first that fits is cut off
    Texts street_words;                   // "street" is written "st"
    Texts state_names;                    // "ohio" and "oh" are "oh"
    Words unit_words;                     // "suite"
    uint64_t unclear_state = 0;           // "georgia"
    Words unclear_alone;                  // also "washington"
    Words unclear_end;                    // also "new york"
    Texts phrases;                        // "post office box" is written "po box"
    size_t longest_phrase = 0;            // in words
    Texts number_words;                   // "one" is "1"
    Words street_types;                   // "avenue"
    Texts provinces;                      // of Canada
    uint8_t canada = 255, united_states = 255;
    Dictionary<std::vector<uint16_t>> nicknames;  // groups in rising order
    Words titles, unsure_titles, titles_in_front;
    Words after_doctor;  // "Dr. med."
    Words particles;
    Numbers countries;
    Words country_ends;            // last words of country names
    std::vector<uint16_t> states;  // two letters each, in rising order
    std::vector<std::string> webmail, second_level;  // in rising order
    double option_prior_odds = 1, temperature = 1, crowding = 0;

    explicit Model(std::string_view file);
    Model(const Model&) = delete;
    ~Model();

    // From every fact at once; a missing block is a run of not-a-number.
    double log_odds(const Row& row, const ReaderRow& read) const;
    // "oncologist" and "oncology" without their endings.
    std::u32string_view stem(std::u32string_view word) const;
    // "University", "Klinikum" and also "Inc".
    bool marks_institution(uint64_t hash, std::u32string_view word) const;
    // The memory of the tables, the trees and the reader.
    size_t bytes() const;

private:
    std::vector<std::u32string> stems_;       // parts of words that mark an institution
    std::array<uint64_t, 4> stem_starts_{};  // which hashes of four letters can start one
    Words whole_stems_;
};

inline bool holds(const std::vector<std::string>& sorted, std::string_view word) {
    return std::binary_search(sorted.begin(), sorted.end(), word);
}

}  // namespace core

// A person, prepared once: hashed, sorted and weighed, so that a comparison never reads text.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "address.hpp"
#include "facts.hpp"
#include "names.hpp"
#include "reader.hpp"
#include "small.hpp"

namespace core {

struct Evidence {
    double name;
    std::optional<double> place, work;
};

class Person {
public:
    using Years = Small<int32_t, 4>;

private:
    // Keys in rising order, each with its rarity level.
    struct Leveled {
        const uint32_t* keys;
        const uint8_t* levels;
        size_t size;
    };
    using Entries = Small<uint64_t, 48>;  // a key and its level in one number, which sorts fast
    static uint64_t entry(uint32_t key, uint8_t level) { return uint64_t{key} << 8 | level; }
    struct Set {
        std::vector<uint32_t> keys;
        std::vector<uint8_t> levels;
        uint64_t size = 0;  // the sum of the squared levels

        Set() = default;
        explicit Set(Entries& entries);  // sorts them
        Leveled all() const { return {keys.data(), levels.data(), keys.size()}; }
        size_t bytes() const { return keys.capacity() * 4 + levels.capacity(); }
    };
    // The levels of shared words: the highest, the second, their sum and their number.
    struct Shared {
        uint8_t first = 0, second = 0;
        uint32_t sum = 0, count = 0;
        Shared(Leveled a, Leveled b);
    };
    struct Place {
        uint32_t from, to;
        uint64_t size;
        uint64_t department;  // the part of `size` from words outside every institution
        Small<uint32_t, 4> institutions;
        Years years;
    };

    Name name_;
    Small<Place, 1> places_;
    // Words of all places, one place after the other, each in rising order of the key.
    std::vector<uint32_t> words_;
    std::vector<uint8_t> levels_;
    std::vector<uint16_t> inside_;  // which institutions of the place hold this word, one bit each
    Years years_;
    std::array<uint64_t, 4> countries_{};
    uint64_t domain_ = 0;  // 0 is unknown
    Set everywhere_;       // the words of all places together, only if there are several places
    std::vector<uint32_t> coauthors_;
    std::vector<uint8_t> surname_levels_;   // of the co-authors, in the same order
    std::vector<uint8_t> coauthor_levels_;  // of surname and initial together
    uint64_t coauthor_letters_ = 0;
    double log_coauthors_ = 0;
    uint32_t own_key_ = 0;
    Set topics_, topic_words_, topic_stems_, specialties_;
    Small<Address, 1> addresses_;
    Set topic_place_words_;  // words of telling topics, with their rarity in affiliations
    Read read_;              // empty without a reader

    Leveled all_words() const {
        if (places_.size() > 1) return everywhere_.all();
        return {words_.data(), levels_.data(), words_.size()};
    }
    void add_place(std::string_view text, const Years& years, const Model& model);
    template <class Sink>
    void compare_places(const Person& other, Sink& out) const;
    template <class Sink>
    void compare_work(const Person& other, Sink& out) const;

public:
    Person(std::string_view name, const Model& model);
    void add_affiliation(std::string_view text, const Years& years, const Model& model);
    void add_address(std::string_view text, const Years& years, const Model& model);
    void set_domain(std::string_view domain, const Model& model);
    void set_work(const std::vector<std::string_view>& coauthors, const std::vector<std::string_view>& topics,
                  const Model& model);
    void finish();  // after the last place

    bool shares_place(const Person& other) const {
        return (!places_.empty() && !other.places_.empty()) || (domain_ != 0 && other.domain_ != 0);
    }
    bool shares_work(const Person& other) const {
        bool topics = !topics_.keys.empty(), others = !other.topics_.keys.empty();
        return (!coauthors_.empty() && !other.coauthors_.empty()) || (topics && (others || !other.places_.empty())) ||
               (others && !places_.empty());
    }
    // Every fact, with not-a-number for a missing block.
    Row facts(const Person& other) const;
    // What the reader says, not-a-number without one.
    ReaderRow read_facts(const Person& other, const Model& model) const;
    // Log-odds of a match. A block that is missing on one side adds exactly nothing.
    double score(const Person& other, const Model& model) const;
    // What name, place and work add, in this order: place is what it adds once the name is known.
    Evidence evidence(const Person& other, const Model& model) const;
    size_t bytes() const;
};

}  // namespace core

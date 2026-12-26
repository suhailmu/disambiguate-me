// The facts, in the order of the model file. The model file repeats the names, in
// small letters, and loading fails if they differ.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>

namespace core {

#define EVERY_FACT(X) \
    X(SURNAME_SAME) X(SURNAME_PART) X(SURNAME_SLIP) X(SURNAME_CLOSE) X(SURNAME_CONFLICT) X(GIVEN_SAME) \
    X(GIVEN_INITIAL) X(GIVEN_BOTH_INITIALS) X(GIVEN_CLOSE) X(GIVEN_SLIP) X(GIVEN_LONGER) X(GIVEN_NICKNAME) \
    X(GIVEN_SHIFTED) X(GIVEN_CONFLICT_SAME_INITIAL) X(GIVEN_CONFLICT) X(MIDDLE_SAME) X(MIDDLE_INITIAL) \
    X(MIDDLE_CONFLICT) X(SUFFIX_SAME) X(SUFFIX_CONFLICT) X(REORDERED) X(NAME_PRESENT) X(SURNAME_RARITY) \
    X(GIVEN_RARITY) X(INITIAL_AND_RARE_SURNAME) X(SURNAME_SAME_BEGINNING) X(GIVEN_NAMES_SAME) \
    X(MIDDLE_ONLY_IN_TARGET) X(MIDDLE_ONLY_IN_OPTION) X(MIDDLE_IN_NEITHER) X(NAMESAKE_RARITY) \
    X(TARGET_NAME_RARITY) X(OPTION_NAME_RARITY) X(GIVEN_RARER_RARITY) X(SURNAME_RARER_RARITY) \
    X(GIVEN_USUAL_SEX_DIFFERS) X(PLACE_PRESENT) X(PLACE_SIMILARITY) X(PLACE_SAME) X(PLACE_PARTLY) \
    X(PLACE_DIFFERS) X(INSTITUTION_SIMILARITY) X(SHARED_WORD_RARITY) X(COUNTRY_SAME) X(COUNTRY_CONFLICT) \
    X(DIFFERS_WITHIN_2_YEARS) X(DIFFERS_AFTER_3_TO_9_YEARS) X(DIFFERS_AFTER_10_YEARS) X(SAME_WITHIN_2_YEARS) \
    X(DOMAIN_SAME) X(DOMAIN_DIFFERS) X(SHARED_WORDS) X(SECOND_WORD_RARITY) X(WORD_RARITY_SUM) \
    X(DEPARTMENT_SIMILARITY) X(PLACE_CHANCES) X(YEARS_APART) X(YEARS_UNKNOWN) X(ADDRESS_PRESENT) \
    X(ADDRESS_STREET_SAME) X(ADDRESS_NUMBER_SAME) X(ADDRESS_POSTCODE_SAME) X(ADDRESS_AREA_SAME) \
    X(ADDRESS_CITY_SAME) X(ADDRESS_STATE_SAME) X(ADDRESS_STATE_DIFFERS) X(ADDRESS_CITY_DIFFERS) \
    X(ADDRESS_STREET_DIFFERS) X(ADDRESS_UNIT_SAME) X(ADDRESS_UNIT_DIFFERS) X(ADDRESS_RARITY) X(WORK_PRESENT) \
    X(COAUTHORS_PRESENT) X(COAUTHORS_NONE_SHARED) X(COAUTHORS_ONE_SHARED) X(COAUTHORS_TWO_SHARED) \
    X(COAUTHORS_MANY_SHARED) X(COAUTHOR_RARITY) X(COAUTHOR_CHANCES) X(TOPICS_PRESENT) X(TOPICS_NONE_SHARED) \
    X(TOPIC_SIMILARITY) X(TOPIC_RARITY) X(COAUTHORS_SHARED) X(COAUTHOR_RARITY_SUM) X(COAUTHOR_NAME_RARITY) \
    X(COAUTHOR_SHARE) X(TOPICS_SHARED) X(TOPIC_RARITY_SUM) X(SECOND_TOPIC_RARITY) X(TOPIC_CHANCES) \
    X(TOPIC_WORD_RARITY) X(TARGET_TOPIC_IN_PLACE) X(OPTION_TOPIC_IN_PLACE) X(TOPIC_SHARE_OF_SHORTER) \
    X(TOPIC_STEM_RARITY) X(SPECIALTIES_KNOWN) X(SPECIALTIES_NONE_SHARED) X(SPECIALTY_RARITY)

enum Fact : uint8_t {
#define X(name) name,
    EVERY_FACT(X)
#undef X
};

inline constexpr std::string_view FACTS[] = {
#define X(name) #name,
    EVERY_FACT(X)
#undef X
};

inline constexpr size_t N = std::size(FACTS);
inline constexpr double STEP = 0.03;
inline constexpr double NAN_ = std::numeric_limits<double>::quiet_NaN();

// What the text reader says about a pair, after the facts: place, best pair of places, topic, place to
// topic, topic to place, and the sum of all but the second. Not a number is unknown.
inline constexpr size_t R = 6;
using ReaderRow = std::array<double, R>;
inline constexpr ReaderRow NOTHING = {NAN_, NAN_, NAN_, NAN_, NAN_, NAN_};

// The same comparison code fills a row of facts or adds up a score. Both have `add(fact, value)`.
struct Row {
    std::array<double, N> values{};

    void add(Fact fact, double value) { values[fact] = value; }
    // A missing block is a run of not-a-number, for training and for the trees alike.
    void drop_place() { std::fill(values.begin() + PLACE_PRESENT, values.begin() + WORK_PRESENT, NAN_); }
    void drop_work() { std::fill(values.begin() + WORK_PRESENT, values.end(), NAN_); }
};

struct Score {
    const std::array<double, N>& weights;
    double sum = 0;

    void add(Fact fact, double value) { sum += weights[fact] * value; }
};

}  // namespace core

// The text reader: places and topics as short vectors.
#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

#include "facts.hpp"
#include "small.hpp"

namespace core {

class Bytes;
class Json;

// The vectors of one person.
struct Read {
    std::vector<float> places;  // one after the other
    std::vector<float> topic;   // empty is unknown
    std::vector<float> across;  // the topic, to be compared with places

    size_t bytes() const { return (places.capacity() + topic.capacity() + across.capacity()) * sizeof(float); }
};

ReaderRow with_sum(ReaderRow row);

class Reader {
    // Turns the sum of the token rows into a direction, and a length that says how telling the text is.
    struct Head {
        std::vector<float> norm, norm_plus, hidden, hidden_plus, out, out_plus, length;
        float length_plus;

        Head(Bytes& bytes, size_t d);
        void apply(std::vector<float>& x) const;
    };

    size_t width_, place_tokens_, topic_tokens_;
    std::array<float, 4> scale_, offset_;
    std::vector<int8_t> rows_;
    std::vector<float> factors_;
    Head place_, topic_;
    std::vector<float> across_;

    std::vector<float> sum(const uint16_t* from, const uint16_t* to) const;
    struct Said {
        double mean, best;
    };
    Said against(const std::vector<float>& a, const std::vector<float>& b, size_t kind) const;

public:
    Reader(Bytes& bytes, const Json& header);
    void add_place(std::string_view text, Read& read) const;
    void set_topics(const std::vector<std::string_view>& topics, Read& read) const;
    ReaderRow facts(const Read& target, const Read& option) const;
    size_t bytes() const;
};

}  // namespace core

// Street addresses: kept as hashes.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

#include "small.hpp"

namespace core {

struct Model;

// A part that is not known is 0.
struct Address {
    uint64_t number, street, unit, city, state, postcode;
    uint64_t area;  // the first three characters of the postcode
    std::optional<uint8_t> country;
    std::array<uint8_t, 3> levels;  // how rare the city, the postcode and the office are

    // Nothing if nothing could be read.
    static std::optional<Address> read(std::string_view text, const Model& model);

    // Which parts are the same in some pair of addresses, and how rare the closest shared part is.
    // A part differs only if both sides give it: "NJ" says nothing about the city.
    template <class Sink>
    static void compare(const Small<Address, 1>& ours, const Small<Address, 1>& theirs, Sink& out);
};

}  // namespace core

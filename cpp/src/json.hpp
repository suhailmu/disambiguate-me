// Reads the header of a model file. Strict JSON: anything else is refused.
#pragma once

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace core {

struct Damaged : std::invalid_argument {
    using std::invalid_argument::invalid_argument;
};

class Json {
public:
    enum Kind { NOTHING, TRUTH, NUMBER, TEXT, LIST, PAIRS };

    static Json read(std::string_view text);

    Kind kind() const { return kind_; }
    bool is_true() const { return kind_ == TRUTH && number_ != 0; }
    std::optional<double> number() const { return kind_ == NUMBER ? std::optional(number_) : std::nullopt; }
    std::optional<uint64_t> whole() const { return whole_; }  // a number from 0 without a point or an exponent
    const std::string& text() const { return text_; }
    const std::vector<Json>& list() const { return list_; }
    // In the order of their names. Of two pairs with one name only the last is kept.
    const std::vector<std::pair<std::string, Json>>& pairs() const { return pairs_; }
    const Json& operator[](std::string_view name) const;

private:
    friend struct JsonReader;
    Kind kind_ = NOTHING;
    double number_ = 0;
    std::optional<uint64_t> whole_;
    std::string text_;
    std::vector<Json> list_;
    std::vector<std::pair<std::string, Json>> pairs_;
};

}  // namespace core

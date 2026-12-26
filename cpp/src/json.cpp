#include "json.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <locale.h>
#if defined(__APPLE__)
#include <xlocale.h>
#endif

#include "text.hpp"

namespace core {
namespace {

[[noreturn]] void fail() { throw Damaged("the header of the model file is damaged"); }

// The nearest 64-bit number. The language of the program must not change what "1.5" means.
double nearest(const std::string& digits) {
#if defined(_WIN32)
    static const _locale_t plain = _create_locale(LC_ALL, "C");
    return _strtod_l(digits.c_str(), nullptr, plain);
#else
    static const locale_t plain = newlocale(LC_ALL_MASK, "C", nullptr);
    return strtod_l(digits.c_str(), nullptr, plain);
#endif
}

bool valid_utf8(std::string_view s) {
    auto at = [&](size_t i) { return i < s.size() ? static_cast<unsigned char>(s[i]) : 0u; };
    for (size_t i = 0; i < s.size();) {
        unsigned a = at(i), b = at(i + 1);
        size_t n = a < 0x80 ? 1 : a >= 0xc2 && a < 0xe0 ? 2 : a >= 0xe0 && a < 0xf0 ? 3 : a >= 0xf0 && a < 0xf5 ? 4 : 0;
        if (n == 0) return false;
        for (size_t k = 1; k < n; ++k)
            if ((at(i + k) & 0xc0) != 0x80) return false;
        if ((a == 0xe0 && b < 0xa0) || (a == 0xed && b > 0x9f) || (a == 0xf0 && b < 0x90) || (a == 0xf4 && b > 0x8f))
            return false;
        i += n;
    }
    return true;
}

}  // namespace

struct JsonReader {
    std::string_view rest;

    char next() const { return rest.empty() ? '\0' : rest.front(); }
    char take() {
        if (rest.empty()) fail();
        char c = rest.front();
        rest.remove_prefix(1);
        return c;
    }
    void expect(std::string_view word) {
        if (!rest.starts_with(word)) fail();
        rest.remove_prefix(word.size());
    }
    void blanks() {
        while (next() == ' ' || next() == '\n' || next() == '\t' || next() == '\r') take();
    }

    Char four_digits() {
        Char c = 0;
        for (int i = 0; i < 4; ++i) {
            char d = take();
            int v = d >= '0' && d <= '9' ? d - '0' : d >= 'a' && d <= 'f' ? d - 'a' + 10 : d >= 'A' && d <= 'F' ? d - 'A' + 10 : -1;
            if (v < 0) fail();
            c = c << 4 | static_cast<Char>(v);
        }
        return c;
    }

    std::string text() {
        expect("\"");
        std::string out;
        for (;;) {
            char c = take();
            if (c == '"') return out;
            if (static_cast<unsigned char>(c) < 0x20) fail();
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            switch (c = take()) {
                case '"': case '\\': case '/': out.push_back(c); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    Char high = four_digits();
                    if (high >= 0xd800 && high < 0xe000) {  // half of a character
                        expect("\\u");
                        Char low = four_digits();
                        if (high >= 0xdc00 || low < 0xdc00 || low >= 0xe000) fail();
                        high = 0x10000 + ((high - 0xd800) << 10) + (low - 0xdc00);
                    }
                    add_char(out, high);
                    break;
                }
                default: fail();
            }
        }
    }

    size_t digits() {
        size_t n = 0;
        while (is_ascii_digit(static_cast<unsigned char>(next()))) take(), ++n;
        return n;
    }

    Json number() {
        std::string_view from = rest;
        bool whole = next() != '-';
        if (!whole) take();
        bool zero = next() == '0';
        size_t n = digits();
        if (n == 0 || (zero && n > 1)) fail();
        if (next() == '.') {
            take(), whole = false;
            if (digits() == 0) fail();
        }
        if (next() == 'e' || next() == 'E') {
            take(), whole = false;
            if (next() == '+' || next() == '-') take();
            if (digits() == 0) fail();
        }
        std::string all(from.substr(0, from.size() - rest.size()));
        Json out;
        out.kind_ = Json::NUMBER;
        out.number_ = nearest(all);
        if (!std::isfinite(out.number_)) fail();
        uint64_t value = 0;
        if (whole && std::from_chars(all.data(), all.data() + all.size(), value).ec == std::errc()) out.whole_ = value;
        return out;
    }

    static void keep_the_last(std::vector<std::pair<std::string, Json>>& pairs) {
        std::stable_sort(pairs.begin(), pairs.end(), [](auto& a, auto& b) { return a.first < b.first; });
        size_t kept = 0;
        for (size_t i = 0; i < pairs.size(); ++i) {
            if (i + 1 < pairs.size() && pairs[i].first == pairs[i + 1].first) continue;
            if (kept != i) pairs[kept] = std::move(pairs[i]);
            ++kept;
        }
        pairs.erase(pairs.begin() + static_cast<std::ptrdiff_t>(kept), pairs.end());
    }

    Json value(int depth) {
        if (depth > 100) fail();
        blanks();
        Json out;
        char c = next();
        if (c == '{' || c == '[') {
            char end = c == '{' ? '}' : ']';
            out.kind_ = c == '{' ? Json::PAIRS : Json::LIST;
            take(), blanks();
            if (next() == end) {
                take();
                return out;
            }
            for (;;) {
                if (c == '{') {
                    blanks();
                    std::string name = text();
                    blanks(), expect(":");
                    out.pairs_.emplace_back(std::move(name), value(depth + 1));
                } else {
                    out.list_.push_back(value(depth + 1));
                }
                blanks();
                char after = take();
                if (after == end) {
                    keep_the_last(out.pairs_);
                    return out;
                }
                if (after != ',') fail();
            }
        }
        if (c == '"') {
            out.kind_ = Json::TEXT;
            out.text_ = text();
        } else if (c == 't' || c == 'f') {
            expect(c == 't' ? "true" : "false");
            out.kind_ = Json::TRUTH;
            out.number_ = c == 't';
        } else if (c == 'n') {
            expect("null");
        } else {
            return number();
        }
        return out;
    }
};

Json Json::read(std::string_view text) {
    if (!valid_utf8(text)) fail();
    JsonReader reader{text};
    Json out = reader.value(0);
    reader.blanks();
    if (!reader.rest.empty()) fail();
    return out;
}

const Json& Json::operator[](std::string_view name) const {
    static const Json nothing;
    auto at = std::lower_bound(pairs_.begin(), pairs_.end(), name, [](auto& pair, std::string_view n) { return pair.first < n; });
    return at != pairs_.end() && at->first == name ? at->second : nothing;
}

}  // namespace core

// One decision from many log-odds: the formula of `disambiguate_me.decision`.
#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace core {

struct Decision {
    std::vector<size_t> leading;  // none is "no match", two or more is a tie
    double confidence;
};

// `crowding`: with 0 every option has the same prior odds, with 1 they share them.
inline Decision decide(const std::vector<double>& log_odds, double option_prior_odds, double temperature, double crowding) {
    double shared = crowding * std::log(static_cast<double>(log_odds.size()));
    double log_prior = std::log(option_prior_odds) - shared;
    auto weight = [&](double l) { return (log_prior + l) / temperature; };
    double top = -std::numeric_limits<double>::infinity();
    for (double l : log_odds) top = std::fmax(top, weight(l));
    double shift = std::fmax(top, 0.0), total = -0.0;
    for (double l : log_odds) total += std::exp(weight(l) - shift);
    total = std::exp(-shift) + total;
    if (top <= 0.0) return {{}, std::exp(-shift) / total};
    Decision out{{}, 0};
    double sum = -0.0;
    for (size_t i = 0; i < log_odds.size(); ++i)
        if (weight(log_odds[i]) == top) {
            out.leading.push_back(i);
            sum += std::exp(weight(log_odds[i]) - shift) / total;
        }
    double n = static_cast<double>(out.leading.size());
    out.confidence = std::fmin(sum / n, 1.0 / n);
    return out;
}

}  // namespace core

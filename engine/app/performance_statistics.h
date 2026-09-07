#pragma once
#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>
namespace metroplex::app {
struct PerformanceStatistics {
    double fps{}, p95_ms{}, p99_ms{}, one_percent_low{};
};
inline PerformanceStatistics performance_statistics(std::vector<double> milliseconds) {
    if (milliseconds.empty()) return {};
    std::sort(milliseconds.begin(), milliseconds.end());
    const double total = std::accumulate(milliseconds.begin(), milliseconds.end(), 0.0);
    const auto rank = [&](double p) { return milliseconds[static_cast<std::size_t>(std::ceil(p * milliseconds.size())) - 1]; };
    const auto slow_count = static_cast<std::size_t>(std::ceil(milliseconds.size() * 0.01));
    const double slow_total = std::accumulate(milliseconds.end() - slow_count, milliseconds.end(), 0.0);
    return {total > 0 ? milliseconds.size() * 1000.0 / total : 0,
        rank(.95), rank(.99), slow_total > 0 ? slow_count * 1000.0 / slow_total : 0};
}
}

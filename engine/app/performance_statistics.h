#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <vector>
namespace metroplex::app {
// Actual completed simulation time / monotonic wall time. Independent of FPS,
// requested tick budgets and worker submissions. One-second windows include
// stalls; speed changes and world loads must not mix different denominators.
class SimulationSpeedMeter {
public:
    void reset() noexcept { *this = {}; }
    void update(double now, std::uint64_t tick, unsigned requested, double tick_seconds) noexcept {
        if (!std::isfinite(now) || !std::isfinite(tick_seconds) || tick_seconds <= 0) {
            reset(); return;
        }
        if (!initialized_ || requested != requested_ || now < last_time_ || tick < last_tick_) {
            initialized_ = true;
            requested_ = requested;
            start_time_ = now;
            start_tick_ = tick;
            effective_ = 0;
            ready_ = requested == 0;
        }
        last_time_ = now;
        last_tick_ = tick;
        if (requested == 0) { effective_ = 0; ready_ = true; return; }
        const auto elapsed = now - start_time_;
        if (elapsed >= 1.0) {
            effective_ = static_cast<double>(tick-start_tick_) * tick_seconds / elapsed;
            ready_ = true;
            start_time_ = now;
            start_tick_ = tick;
        }
    }
    [[nodiscard]] bool ready() const noexcept { return ready_; }
    [[nodiscard]] double effective() const noexcept { return effective_; }
    [[nodiscard]] unsigned requested() const noexcept { return requested_; }
    [[nodiscard]] double percent() const noexcept { return requested_ ? effective_ * 100.0 / requested_ : 0; }
private:
    bool initialized_ = false, ready_ = false;
    unsigned requested_ = 0;
    double start_time_ = 0, last_time_ = 0, effective_ = 0;
    std::uint64_t start_tick_ = 0, last_tick_ = 0;
};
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

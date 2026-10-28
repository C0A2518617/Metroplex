#include "engine/statistics/history.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>

namespace metroplex::statistics {
namespace {
std::uint64_t next_history_revision() noexcept {
    static std::atomic<std::uint64_t> next{0};
    return ++next;
}
} // namespace

HistoryStore::HistoryStore(std::size_t capacity, std::uint64_t cadence) : capacity_(std::max<std::size_t>(capacity, 2U)), cadence_(std::max<std::uint64_t>(cadence, 1U)) {
    revision_ = next_history_revision();
    samples_.reserve(capacity_);
}

bool HistoryStore::record(std::uint64_t tick, std::span<const double, HistoryMetricCount> values) {
    if ((has_tick_ && (tick <= last_tick_ || tick - last_tick_ < cadence_)) ||
        std::any_of(values.begin(), values.end(),
            [](double value) { return !std::isfinite(value); })) return false;
    HistorySnapshot snapshot{}; snapshot.tick = tick;
    std::copy(values.begin(), values.end(), snapshot.values.begin());
    if (samples_.size() == capacity_) samples_.erase(samples_.begin());
    samples_.push_back(snapshot); last_tick_ = tick; has_tick_ = true;
    revision_ = next_history_revision(); return true;
}

bool HistoryStore::record_month(std::uint64_t tick, std::uint64_t year,
    std::uint8_t month, std::span<const double, HistoryMetricCount> values) {
    if (year == 0U || month == 0U || month > 12U ||
        (has_tick_ && tick < last_tick_) ||
        std::any_of(values.begin(), values.end(),
            [](double value) { return !std::isfinite(value); })) return false;
    if (!samples_.empty() && samples_.back().year != 0U) {
        auto& latest = samples_.back();
        if (year < latest.year || (year == latest.year && month < latest.month)) return false;
        if (year == latest.year && month == latest.month) {
            const bool changed = !std::equal(values.begin(),values.end(),latest.values.begin());
            latest.tick = tick;
            std::copy(values.begin(), values.end(), latest.values.begin());
            last_tick_ = tick;
            has_tick_ = true;
            if (changed) revision_ = next_history_revision();
            return true;
        }
    }
    HistorySnapshot snapshot{};
    snapshot.tick = tick;
    snapshot.year = year;
    snapshot.month = month;
    std::copy(values.begin(), values.end(), snapshot.values.begin());
    if (samples_.size() == capacity_) samples_.erase(samples_.begin());
    samples_.push_back(snapshot);
    last_tick_ = tick;
    has_tick_ = true;
    revision_ = next_history_revision();
    return true;
}

HistoryPersistentState HistoryStore::capture_persistent_state() const {
    return {samples_};
}

bool HistoryStore::restore_persistent_state(const HistoryPersistentState& state) {
    if (state.samples.size() > 2'400U) return false;
    const HistorySnapshot* previous = nullptr;
    for (const auto& sample : state.samples) {
        // record() uses the legacy undated sentinel. Calendar samples must have
        // both fields set; compare lexicographically to avoid year overflow.
        const bool undated = sample.year == 0U && sample.month == 0U;
        if ((!undated && (sample.year == 0U || sample.month == 0U || sample.month > 12U)) ||
            (previous && (sample.tick < previous->tick ||
                (undated && sample.tick == previous->tick) ||
                (!undated && previous->year != 0U &&
                    (sample.year < previous->year ||
                        (sample.year == previous->year && sample.month <= previous->month))))) ||
            std::any_of(sample.values.begin(), sample.values.end(),
                [](double value) { return !std::isfinite(value); })) return false;
        previous = &sample;
    }
    samples_ = state.samples;
    if (samples_.size() > capacity_)
        samples_.erase(samples_.begin(), samples_.end() - static_cast<std::ptrdiff_t>(capacity_));
    has_tick_ = !samples_.empty();
    last_tick_ = has_tick_ ? samples_.back().tick : 0U;
    revision_ = next_history_revision();
    return true;
}

void HistoryStore::clear() noexcept { samples_.clear(); last_tick_ = 0U; has_tick_ = false; revision_ = next_history_revision(); }

std::vector<double> HistoryStore::series(HistoryMetric metric) const {
    std::vector<double> result; result.reserve(samples_.size());
    const auto index = static_cast<std::size_t>(metric);
    if (index >= HistoryMetricCount) return result;
    for (const auto& sample : samples_) result.push_back(sample.values[index]);
    return result;
}

SeriesRange HistoryStore::range(std::span<const HistoryMetric> metrics, bool include_zero) const noexcept {
    SeriesRange result{include_zero ? 0.0 : std::numeric_limits<double>::infinity(),
        include_zero ? 0.0 : -std::numeric_limits<double>::infinity()};
    for (const auto& sample : samples_) for (const auto metric : metrics) {
        const auto index = static_cast<std::size_t>(metric);
        if (index >= HistoryMetricCount || !std::isfinite(sample.values[index])) continue;
        result.minimum = std::min(result.minimum, sample.values[index]); result.maximum = std::max(result.maximum, sample.values[index]);
    }
    if (!std::isfinite(result.minimum) || !std::isfinite(result.maximum)) return {0.0, 1.0};
    if (result.maximum <= result.minimum) result.maximum = result.minimum + 1.0;
    return result;
}


} // namespace metroplex::statistics

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace metroplex::transport {

// Numerical/work guardrails, not traffic admission or jam recovery rules.
// The largest shipped fixture has 80M residents; this allows over 12,000
// times that demand per mode while keeping all flow/cost products finite.
inline constexpr double maximum_assignment_volume = 1.0e12;
inline constexpr double maximum_traffic_cost = 1.0e12;
inline constexpr double maximum_volume_capacity_ratio = 1.0e6;
inline constexpr std::uint32_t maximum_congestion_iterations = 64U;
inline constexpr std::size_t maximum_transport_workers = 64U;

[[nodiscard]] inline std::size_t bounded_transport_workers(std::size_t workers) noexcept {
    return std::clamp(workers, std::size_t{1U}, maximum_transport_workers);
}

// Retain overload information far beyond gridlock without overflowing on a
// positive subnormal capacity. Zero/invalid capacities are unroutable.
[[nodiscard]] inline double bounded_volume_capacity(double flow, double capacity) noexcept {
    if (!std::isfinite(capacity) || capacity <= 0.0 || std::isnan(flow) || flow <= 0.0)
        return 0.0;
    if (flow / maximum_volume_capacity_ratio >= capacity)
        return maximum_volume_capacity_ratio;
    return flow / capacity;
}

} // namespace metroplex::transport

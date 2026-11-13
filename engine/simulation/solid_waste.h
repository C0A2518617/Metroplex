#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <span>
#include <vector>

namespace metroplex::simulation {

// Physical reporting calibration shared with the network demand models:
// one resident produces 1 kg/day of household waste. Treatment specifications
// retain resident equivalents internally; all inventory is stored in tonnes.
inline constexpr double waste_tonnes_per_resident_day = 0.001;
inline constexpr double landfill_storage_days = 365.0 * 20.0;
struct WasteFacility {
    std::uint64_t id = 0;
    double tonnes_per_day = 0.0;
    bool landfill = false;
    bool connected = true;
    double residual_fraction = 0.10;
};
struct LandfillInventory { std::uint64_t id = 0; double used_tonnes = 0.0; };
struct SolidWasteState {
    std::uint64_t last_tick = 0;
    bool initialized = false;
    double uncollected_tonnes = 0.0, collected_stock_tonnes = 0.0, ash_tonnes = 0.0;
    double generated_tonnes = 0.0, collected_tonnes = 0.0;
    double destroyed_tonnes = 0.0, landfilled_tonnes = 0.0;
    double generated_per_day = 0.0, collected_per_day = 0.0, disposed_per_day = 0.0;
    double landfill_per_day = 0.0, incinerator_per_day = 0.0, landfill_remaining_tonnes = 0.0;
    std::vector<LandfillInventory> landfills;
};

inline bool valid_solid_waste(const SolidWasteState& state) noexcept {
    for (const auto value : {state.uncollected_tonnes, state.collected_stock_tonnes, state.ash_tonnes,
        state.generated_tonnes, state.collected_tonnes, state.destroyed_tonnes, state.landfilled_tonnes,
        state.generated_per_day, state.collected_per_day, state.disposed_per_day,
        state.landfill_per_day, state.incinerator_per_day, state.landfill_remaining_tonnes})
        if (!std::isfinite(value) || value < 0.0) return false;
    for (const auto& landfill : state.landfills)
        if (landfill.id == 0U || !std::isfinite(landfill.used_tonnes) || landfill.used_tonnes < 0.0) return false;
    const auto residual = state.generated_tonnes - state.uncollected_tonnes - state.collected_stock_tonnes - state.ash_tonnes -
        state.destroyed_tonnes - state.landfilled_tonnes;
    return std::abs(residual) <= std::max(1.0e-7, state.generated_tonnes * 1.0e-9);
}

inline void advance_solid_waste(SolidWasteState& state, std::uint64_t tick,
    double generated_per_day, double reachable_fraction, std::span<const WasteFacility> facilities,
    std::uint32_t ticks_per_month = 2400U) {
    if (tick <= state.last_tick || ticks_per_month == 0U) return;
    // Legacy adoption starts now, without fabricating years of landfill use.
    const auto elapsed = state.initialized ? tick - state.last_tick : std::min<std::uint64_t>(tick, ticks_per_month / 12U);
    const auto days = static_cast<double>(elapsed) * 30.0 / ticks_per_month;
    state.last_tick = tick; state.initialized = true;
    if (days <= 0.0) return;
    state.generated_per_day = std::max(0.0, generated_per_day);
    const auto generated = state.generated_per_day * days;
    state.generated_tonnes += generated;
    state.uncollected_tonnes += generated;
    double fleet_capacity = 0.0;
    for (const auto& facility : facilities) if (facility.connected)
        fleet_capacity += std::max(0.0, facility.tonnes_per_day);
    const auto collected = std::min(state.uncollected_tonnes,
        fleet_capacity * days * std::clamp(reachable_fraction, 0.0, 1.0));
    state.uncollected_tonnes -= collected;
    state.collected_stock_tonnes += collected;
    state.collected_tonnes += collected;
    state.collected_per_day = collected / days;
    state.landfill_per_day = state.incinerator_per_day = state.landfill_remaining_tonnes = 0.0;
    double destroyed = 0.0, disposed = 0.0;
    for (const auto& facility : facilities) if (!facility.landfill && facility.connected) {
        state.incinerator_per_day += facility.tonnes_per_day;
        const auto burned = std::min(state.collected_stock_tonnes, facility.tonnes_per_day * days);
        // Residual ash or sorting waste remains in inventory for final disposal.
        const auto reduction = burned * (1.0 - std::clamp(facility.residual_fraction, 0.0, 1.0));
        state.collected_stock_tonnes -= burned;
        state.ash_tonnes += burned - reduction;
        destroyed += reduction;
    }
    for (const auto& facility : facilities) if (facility.landfill) {
        auto record = std::find_if(state.landfills.begin(), state.landfills.end(),
            [&](const auto& value) { return value.id == facility.id; });
        if (record == state.landfills.end()) {
            state.landfills.push_back({facility.id, 0.0}); record = std::prev(state.landfills.end());
        }
        const auto total_storage = facility.tonnes_per_day * landfill_storage_days;
        const auto remaining = std::max(0.0, total_storage - record->used_tonnes);
        if (facility.connected) {
            const auto accepted = std::min({state.collected_stock_tonnes + state.ash_tonnes, facility.tonnes_per_day * days, remaining});
            record->used_tonnes += accepted;
            const auto ash = std::min(state.ash_tonnes, accepted);
            state.ash_tonnes -= ash;
            state.collected_stock_tonnes -= accepted - ash;
            disposed += accepted;
            state.landfill_per_day += std::min(facility.tonnes_per_day, std::max(0.0, remaining - accepted) / days);
        }
        state.landfill_remaining_tonnes += std::max(0.0, total_storage - record->used_tonnes);
    }
    state.destroyed_tonnes += destroyed;
    state.landfilled_tonnes += disposed;
    state.disposed_per_day = (destroyed + disposed) / days;
}

} // namespace metroplex::simulation

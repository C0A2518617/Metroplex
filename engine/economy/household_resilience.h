#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace metroplex::economy {

enum class HouseholdAdaptation : std::uint8_t {
    SolarStorage, WaterFilter, Septic, WasteCompost, Security,
    Well, Sprinkler,
};
inline constexpr std::size_t HouseholdAdaptationCount = 7U;

struct HouseholdResilienceState {
    std::array<double, HouseholdAdaptationCount> installed{};
    std::array<double, HouseholdAdaptationCount> pending{};
    std::array<std::uint64_t, HouseholdAdaptationCount> ready_tick{};
    std::uint64_t last_update_tick = 0U;
    bool initialized = false;
    double investment_cost = 0.0;
    double maintenance_cost = 0.0;
    double materials_consumed = 0.0;
    std::array<double, HouseholdAdaptationCount> available_capacity{};
};

struct HouseholdResilienceInput {
    std::array<double, HouseholdAdaptationCount> shortage{};
    double disposable_income = 0.0;
    double manufacturing_inventory = 0.0;
    double unemployed_labor = 0.0;
    double manufacturing_price = 1.0;
    std::uint64_t tick = 0U;
};

// Advances one city month at most. Installed equipment is a physical stock;
// new capacity needs household cash, manufacturing inventory, labor and time.
void advance_household_resilience(HouseholdResilienceState& state,
    const HouseholdResilienceInput& input) noexcept;

} // namespace metroplex::economy

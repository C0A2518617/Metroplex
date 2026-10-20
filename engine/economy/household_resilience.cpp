#include "engine/economy/household_resilience.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace metroplex::economy {
namespace {
constexpr std::uint64_t MonthTicks = 2'400U;
constexpr std::array<double, HouseholdAdaptationCount> CashPerCapacity{
    12.0, 5.0, 9.0, 3.0, 4.0, 8.0, 10.0};
constexpr std::array<double, HouseholdAdaptationCount> GoodsPerCapacity{
    4.0, 1.5, 3.0, 0.8, 1.0, 2.5, 3.0};
constexpr std::array<double, HouseholdAdaptationCount> LaborPerCapacity{
    1.0, 0.5, 1.0, 0.4, 0.5, 1.0, 1.0};
constexpr std::array<std::uint64_t, HouseholdAdaptationCount> DelayMonths{
    3U, 1U, 3U, 1U, 2U, 2U, 2U};
double valid_nonnegative(double value) noexcept {
    return std::isfinite(value) ? std::max(0.0, value) : 0.0;
}
} // namespace

void advance_household_resilience(HouseholdResilienceState& state,
    const HouseholdResilienceInput& input) noexcept {
    if (state.initialized && input.tick <= state.last_update_tick) return;
    const auto income = valid_nonnegative(input.disposable_income);
    const auto price = std::clamp(valid_nonnegative(input.manufacturing_price),
        0.25, 8.0);
    state.investment_cost = 0.0;
    state.maintenance_cost = 0.0;
    state.materials_consumed = 0.0;
    auto goods = valid_nonnegative(input.manufacturing_inventory);
    auto labor = valid_nonnegative(input.unemployed_labor);
    for (std::size_t kind = 0; kind < HouseholdAdaptationCount; ++kind) {
        if (state.pending[kind] > 0.0 && input.tick >= state.ready_tick[kind]) {
            state.installed[kind] += state.pending[kind];
            state.pending[kind] = 0.0;
            state.ready_tick[kind] = 0U;
        }
    }
    double required_maintenance = 0.0;
    for (std::size_t kind = 0; kind < HouseholdAdaptationCount; ++kind)
        required_maintenance += state.installed[kind] * CashPerCapacity[kind] *
            price * 0.005;
    state.maintenance_cost = std::min(required_maintenance, income * 0.03);
    const auto maintenance_ratio = required_maintenance > 0.0 ?
        state.maintenance_cost / required_maintenance : 1.0;
    for (std::size_t kind = 0; kind < HouseholdAdaptationCount; ++kind) {
        // Neglected systems wear out faster and lose immediate output.
        state.installed[kind] *= 1.0 - (0.001 + 0.009 * (1.0 - maintenance_ratio));
        state.available_capacity[kind] = state.installed[kind] *
            maintenance_ratio;
    }
    double budget = std::max(0.0, income * 0.05 - state.maintenance_cost);
    std::size_t eligible = 0U;
    for (std::size_t kind = 0; kind < HouseholdAdaptationCount; ++kind)
        if (state.pending[kind] == 0.0 &&
            valid_nonnegative(input.shortage[kind]) >
                state.available_capacity[kind] * 1.10 + 1.0)
            ++eligible;
    if (eligible > 0U && goods > 0.0 && labor > 0.0) {
        const auto per_solution_budget = budget / static_cast<double>(eligible);
        for (std::size_t kind = 0; kind < HouseholdAdaptationCount; ++kind) {
            const auto shortage = valid_nonnegative(input.shortage[kind]);
            const auto deficit = shortage - state.available_capacity[kind];
            // Fund only the same eligible solutions counted for this budget.
            if (state.pending[kind] > 0.0 || shortage <=
                    state.available_capacity[kind] * 1.10 + 1.0) continue;
            const auto unit_cash = CashPerCapacity[kind] * price;
            const auto units = std::min({deficit, per_solution_budget / unit_cash,
                budget / unit_cash, goods / GoodsPerCapacity[kind],
                labor / LaborPerCapacity[kind]});
            if (units <= 0.0) continue;
            const auto cash_spent = units * unit_cash;
            const auto goods_spent = units * GoodsPerCapacity[kind];
            budget -= cash_spent;
            goods -= goods_spent;
            labor -= units * LaborPerCapacity[kind];
            state.investment_cost += cash_spent;
            state.materials_consumed += goods_spent;
            state.pending[kind] = units;
            state.ready_tick[kind] = input.tick + DelayMonths[kind] * MonthTicks;
        }
    }
    state.last_update_tick = input.tick;
    state.initialized = true;
}

} // namespace metroplex::economy

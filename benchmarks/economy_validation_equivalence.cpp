// Standalone /O2 probe for AggregateEconomy invariant-validator changes.
// This deliberately retains the pre-optimization initializer_list scan only
// in test code so production never pays for two validation passes.
#include "engine/economy/aggregate_economy.h"

#include <array>
#include <cstdlib>
#include <cmath>
#include <limits>
#include <type_traits>
#include <vector>

using metroplex::economy::EconomyChunkState;

namespace {
void require(bool condition) noexcept {
    if (!condition) std::abort();
}

template <typename... Values>
bool all_finite(Values... values) noexcept { return (... && std::isfinite(values)); }

bool reference_changed_fields(const EconomyChunkState& chunk) noexcept {
    for (const auto& cohort : chunk.household_cohorts) {
        for (const auto value : {cohort.labor_force, cohort.employed, cohort.unemployed, cohort.wage_income,
                cohort.disposable_income, cohort.consumption_capacity, cohort.housing_cost_burden, cohort.tax_burden})
            if (!std::isfinite(value) || value < 0.0) return false;
    }
    for (const auto& firm : chunk.firms) {
        for (const auto value : {firm.establishment_activity, firm.jobs_available, firm.jobs_filled, firm.vacancies,
                firm.wage_level, firm.wage_expenditure, firm.revenue, firm.operating_cost, firm.profitability,
                firm.viability, firm.closure_pressure, firm.expansion_pressure, firm.external_demand, firm.exports, firm.imports})
            if (!std::isfinite(value)) return false;
    }
    for (const auto value : {chunk.disposable_income, chunk.consumption_capacity, chunk.housing_cost_burden, chunk.tax_burden,
            chunk.commercial_activity, chunk.industrial_activity, chunk.office_activity, chunk.office_demand,
            chunk.office_jobs_available, chunk.office_jobs_filled, chunk.office_vacancies, chunk.office_tax_base,
            chunk.jobs_available, chunk.jobs_filled, chunk.vacancies, chunk.average_wage, chunk.firm_revenue,
            chunk.firm_costs, chunk.economic_output, chunk.tax_base, chunk.external_demand, chunk.external_exports,
            chunk.external_imports}) if (!std::isfinite(value) || value < 0.0) return false;
    return true;
}

bool optimized_changed_fields(const EconomyChunkState& chunk) noexcept {
    for (const auto& cohort : chunk.household_cohorts) {
        if (!all_finite(cohort.labor_force, cohort.employed, cohort.unemployed, cohort.wage_income,
                cohort.disposable_income, cohort.consumption_capacity, cohort.housing_cost_burden, cohort.tax_burden) ||
            cohort.labor_force < 0.0 || cohort.employed < 0.0 || cohort.unemployed < 0.0 || cohort.wage_income < 0.0 ||
            cohort.disposable_income < 0.0 || cohort.consumption_capacity < 0.0 ||
            cohort.housing_cost_burden < 0.0 || cohort.tax_burden < 0.0) return false;
    }
    for (const auto& firm : chunk.firms) {
        if (!all_finite(firm.establishment_activity, firm.jobs_available, firm.jobs_filled, firm.vacancies,
                firm.wage_level, firm.wage_expenditure, firm.revenue, firm.operating_cost, firm.profitability,
                firm.viability, firm.closure_pressure, firm.expansion_pressure, firm.external_demand,
                firm.exports, firm.imports)) return false;
    }
    if (!all_finite(chunk.disposable_income, chunk.consumption_capacity, chunk.housing_cost_burden, chunk.tax_burden,
            chunk.commercial_activity, chunk.industrial_activity, chunk.office_activity, chunk.office_demand,
            chunk.office_jobs_available, chunk.office_jobs_filled, chunk.office_vacancies, chunk.office_tax_base,
            chunk.jobs_available, chunk.jobs_filled, chunk.vacancies, chunk.average_wage, chunk.firm_revenue,
            chunk.firm_costs, chunk.economic_output, chunk.tax_base, chunk.external_demand, chunk.external_exports,
            chunk.external_imports)) return false;
    const std::array values{chunk.disposable_income, chunk.consumption_capacity, chunk.housing_cost_burden, chunk.tax_burden,
        chunk.commercial_activity, chunk.industrial_activity, chunk.office_activity, chunk.office_demand,
        chunk.office_jobs_available, chunk.office_jobs_filled, chunk.office_vacancies, chunk.office_tax_base,
        chunk.jobs_available, chunk.jobs_filled, chunk.vacancies, chunk.average_wage, chunk.firm_revenue,
        chunk.firm_costs, chunk.economic_output, chunk.tax_base, chunk.external_demand, chunk.external_exports,
        chunk.external_imports};
    for (const auto value : values) if (value < 0.0) return false;
    return true;
}

bool reference_firm_input(const metroplex::economy::FirmInput& input) noexcept {
    for (const auto value : {input.tax_burden, input.office_tax_burden, input.residential_tax_burden,
            input.commercial_tax_burden, input.industrial_tax_burden})
        if (!std::isfinite(value) || value < 0.0 || value > 1.0) return false;
    return true;
}

bool optimized_firm_input(const metroplex::economy::FirmInput& input) noexcept {
    return all_finite(input.tax_burden, input.office_tax_burden, input.residential_tax_burden,
               input.commercial_tax_burden, input.industrial_tax_burden) &&
        input.tax_burden >= 0.0 && input.tax_burden <= 1.0 &&
        input.office_tax_burden >= 0.0 && input.office_tax_burden <= 1.0 &&
        input.residential_tax_burden >= 0.0 && input.residential_tax_burden <= 1.0 &&
        input.commercial_tax_burden >= 0.0 && input.commercial_tax_burden <= 1.0 &&
        input.industrial_tax_burden >= 0.0 && input.industrial_tax_burden <= 1.0;
}

bool reference_external(const metroplex::economy::ExternalEconomyState& input) noexcept {
    for (const auto value : {input.consumer_demand_index, input.industrial_demand_index, input.labor_supply_index,
            input.goods_supply_index, input.capital_availability, input.import_capacity, input.export_capacity,
            input.regional_wage_reference, input.regional_condition, input.interest_rate, input.currency_index})
        if (!std::isfinite(value) || value < 0.0) return false;
    return input.regional_condition <= 1.0 && input.interest_rate <= 1.0;
}

bool optimized_external(const metroplex::economy::ExternalEconomyState& input) noexcept {
    return all_finite(input.consumer_demand_index, input.industrial_demand_index, input.labor_supply_index,
               input.goods_supply_index, input.capital_availability, input.import_capacity, input.export_capacity,
               input.regional_wage_reference, input.regional_condition, input.interest_rate, input.currency_index) &&
        input.consumer_demand_index >= 0.0 && input.industrial_demand_index >= 0.0 && input.labor_supply_index >= 0.0 &&
        input.goods_supply_index >= 0.0 && input.capital_availability >= 0.0 && input.import_capacity >= 0.0 &&
        input.export_capacity >= 0.0 && input.regional_wage_reference >= 0.0 && input.regional_condition >= 0.0 &&
        input.regional_condition <= 1.0 && input.interest_rate >= 0.0 && input.interest_rate <= 1.0 &&
        input.currency_index >= 0.0;
}

template <typename Object, std::size_t N>
void exhaust(const std::array<double Object::*, N>& fields, const EconomyChunkState& seed) {
    constexpr std::array special{std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(), -1.0, 0.0, 1.0, 2.0};
    for (const auto field : fields) for (const auto value : special) {
        auto candidate = seed;
        auto& target = [&]() -> Object& {
            if constexpr (std::is_same_v<Object, metroplex::economy::HouseholdCohortState>) return candidate.household_cohorts[0];
            else if constexpr (std::is_same_v<Object, metroplex::economy::FirmAggregateState>) return candidate.firms[0];
            else return candidate;
        }();
        target.*field = value;
        require(reference_changed_fields(candidate) == optimized_changed_fields(candidate));
    }
}
}

int main() {
    using namespace metroplex::economy;
    EconomyChunkState seed{};
    for (auto& firm : seed.firms) firm.viability = 1.0;
    constexpr std::array cohort_fields{&HouseholdCohortState::labor_force, &HouseholdCohortState::employed,
        &HouseholdCohortState::unemployed, &HouseholdCohortState::wage_income, &HouseholdCohortState::disposable_income,
        &HouseholdCohortState::consumption_capacity, &HouseholdCohortState::housing_cost_burden, &HouseholdCohortState::tax_burden};
    constexpr std::array firm_fields{&FirmAggregateState::establishment_activity, &FirmAggregateState::jobs_available,
        &FirmAggregateState::jobs_filled, &FirmAggregateState::vacancies, &FirmAggregateState::wage_level,
        &FirmAggregateState::wage_expenditure, &FirmAggregateState::revenue, &FirmAggregateState::operating_cost,
        &FirmAggregateState::profitability, &FirmAggregateState::viability, &FirmAggregateState::closure_pressure,
        &FirmAggregateState::expansion_pressure, &FirmAggregateState::external_demand, &FirmAggregateState::exports,
        &FirmAggregateState::imports};
    constexpr std::array chunk_fields{&EconomyChunkState::disposable_income, &EconomyChunkState::consumption_capacity,
        &EconomyChunkState::housing_cost_burden, &EconomyChunkState::tax_burden, &EconomyChunkState::commercial_activity,
        &EconomyChunkState::industrial_activity, &EconomyChunkState::office_activity, &EconomyChunkState::office_demand,
        &EconomyChunkState::office_jobs_available, &EconomyChunkState::office_jobs_filled, &EconomyChunkState::office_vacancies,
        &EconomyChunkState::office_tax_base, &EconomyChunkState::jobs_available, &EconomyChunkState::jobs_filled,
        &EconomyChunkState::vacancies, &EconomyChunkState::average_wage, &EconomyChunkState::firm_revenue,
        &EconomyChunkState::firm_costs, &EconomyChunkState::economic_output, &EconomyChunkState::tax_base,
        &EconomyChunkState::external_demand, &EconomyChunkState::external_exports, &EconomyChunkState::external_imports};
    exhaust(cohort_fields, seed);
    exhaust(firm_fields, seed);
    exhaust(chunk_fields, seed);

    constexpr std::array firm_input_fields{&FirmInput::tax_burden, &FirmInput::office_tax_burden,
        &FirmInput::residential_tax_burden, &FirmInput::commercial_tax_burden, &FirmInput::industrial_tax_burden};
    constexpr std::array external_fields{&ExternalEconomyState::consumer_demand_index,
        &ExternalEconomyState::industrial_demand_index, &ExternalEconomyState::labor_supply_index,
        &ExternalEconomyState::goods_supply_index, &ExternalEconomyState::capital_availability,
        &ExternalEconomyState::import_capacity, &ExternalEconomyState::export_capacity,
        &ExternalEconomyState::regional_wage_reference, &ExternalEconomyState::regional_condition,
        &ExternalEconomyState::interest_rate, &ExternalEconomyState::currency_index};
    constexpr std::array special{std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(),
        -std::numeric_limits<double>::infinity(), -1.0, 0.0, 1.0, 2.0};
    for (const auto field : firm_input_fields) for (const auto value : special) {
        FirmInput input{}; input.*field = value;
        require(reference_firm_input(input) == optimized_firm_input(input));
    }
    for (const auto field : external_fields) for (const auto value : special) {
        ExternalEconomyState input{}; input.*field = value;
        require(reference_external(input) == optimized_external(input));
    }

    metroplex::world::ChunkWorld world({80'000'000, 192, 0x80EC0ULL});
    AggregateEconomy live(world);
    for (std::uint64_t tick = 0; tick < 24; ++tick) {
        const auto metrics = live.tick(tick, EconomyMode::Lod);
        require(metrics.stable);
    }
    for (const auto& chunk : live.chunks())
        require(reference_changed_fields(chunk) == optimized_changed_fields(chunk));
    const auto saved = live.capture_persistent_state();
    AggregateEconomy restored(world);
    const auto restored_ok = restored.restore_persistent_state(saved);
    require(restored_ok);
    require(restored.state_hash() == live.state_hash());
    for (std::uint64_t tick = 24; tick < 48; ++tick) {
        const auto live_metrics = live.tick(tick, EconomyMode::Lod);
        const auto restored_metrics = restored.tick(tick, EconomyMode::Lod);
        require(live_metrics.stable && restored_metrics.stable);
        require(restored.state_hash() == live.state_hash());
    }
}

#include "engine/land_use/land_value.h"
#include "engine/land_use/generalized_land_use.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>

namespace metroplex::land_use {
namespace {

double ratio(double numerator, double denominator, double fallback = 0.0) noexcept {
    if (!std::isfinite(numerator) || !std::isfinite(denominator) || denominator <= 0.0) return fallback;
    return numerator / denominator;
}

double finite_clamp(double value, double minimum, double maximum, double fallback) noexcept {
    return std::isfinite(value) ? std::clamp(value, minimum, maximum) : fallback;
}

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash * 0x100000001B3ULL;
}

std::uint64_t bits(double value) noexcept { return std::bit_cast<std::uint64_t>(value); }

} // namespace

LandValueSystem::LandValueSystem(
    const world::ChunkWorld& world,
    const economy::AggregateEconomy& economy,
    const ResidentialHousingSystem& housing,
    LandValueConfig config)
    : world_(world), economy_(economy), housing_(housing), config_(config),
      states_(world.chunks().size()), external_inputs_(world.chunks().size()) {
    config_.update_period = std::max<std::uint32_t>(1U, config_.update_period);
    config_.smoothing_rate = finite_clamp(config_.smoothing_rate, 0.0, 1.0, 0.20);
    config_.minimum_development_modifier = finite_clamp(config_.minimum_development_modifier, 0.0, 1.0, 0.45);
    config_.maximum_development_modifier = std::max(config_.minimum_development_modifier,
        finite_clamp(config_.maximum_development_modifier, config_.minimum_development_modifier, 2.0, 1.30));
    config_.density_modifier_strength = finite_clamp(config_.density_modifier_strength, 0.0, 1.0, 0.20);
    config_.minimum_density_preference = finite_clamp(config_.minimum_density_preference, 0.25, 1.0, 0.85);
    config_.maximum_density_preference = std::max(config_.minimum_density_preference,
        finite_clamp(config_.maximum_density_preference, config_.minimum_density_preference, 2.0, 1.25));
    for (auto& price : config_.base_price_per_square_metre)
        price = finite_clamp(price, 0.01, 1.0e9, 0.75);
    config_.minimum_market_price_index = finite_clamp(config_.minimum_market_price_index, 0.01, 1.0, 0.10);
    config_.maximum_market_price_index = std::max(config_.minimum_market_price_index,
        finite_clamp(config_.maximum_market_price_index, config_.minimum_market_price_index, 100.0, 12.0));
    config_.fundamental_smoothing = finite_clamp(config_.fundamental_smoothing, 0.0, 1.0, 0.08);
    config_.quality_price_elasticity = finite_clamp(config_.quality_price_elasticity, 0.0, 4.0, 1.10);
    config_.demand_price_elasticity = finite_clamp(config_.demand_price_elasticity, 0.0, 4.0, 0.45);
    config_.income_price_elasticity = finite_clamp(config_.income_price_elasticity, 0.0, 4.0, 0.30);
    config_.rent_price_elasticity = finite_clamp(config_.rent_price_elasticity, 0.0, 2.0, 0.12);
    config_.fundamental_price_response = finite_clamp(config_.fundamental_price_response, 0.0, 1.0, 0.10);
    config_.momentum_retention = finite_clamp(config_.momentum_retention, 0.0, 0.99, 0.65);
    config_.credit_price_sensitivity = finite_clamp(config_.credit_price_sensitivity, 0.0, 1.0, 0.025);
    config_.speculation_price_sensitivity = finite_clamp(config_.speculation_price_sensitivity, 0.0, 1.0, 0.055);
    config_.speculation_smoothing = finite_clamp(config_.speculation_smoothing, 0.0, 1.0, 0.15);
    config_.bubble_threshold = finite_clamp(config_.bubble_threshold, 1.0, 4.0, 1.15);
    config_.fragility_threshold = finite_clamp(config_.fragility_threshold, 0.05, 1.0, 0.70);
    config_.fragility_recovery = finite_clamp(config_.fragility_recovery, 0.0, 0.25, 0.005);
    config_.distress_recovery = finite_clamp(config_.distress_recovery, 0.001, 0.25, 0.025);
    config_.crash_price_drag = finite_clamp(config_.crash_price_drag, 0.0, 1.0, 0.18);
    config_.maximum_price_return = finite_clamp(config_.maximum_price_return, 0.01, 1.0, 0.20);
}

double LandValueSystem::clamp01(double value, double fallback) noexcept {
    return finite_clamp(value, 0.0, 1.0, fallback);
}

double LandValueSystem::weighted_sum(const LandValueContribution& contribution) noexcept {
    return contribution.accessibility + contribution.employment + contribution.demand + contribution.income +
        contribution.infrastructure + contribution.housing_pressure + contribution.congestion + contribution.terrain +
        contribution.road + contribution.freight + contribution.civic;
}

LandValueContribution LandValueSystem::contribution_for(
    std::size_t chunk_index, LandValueUse use, double income_signal, double employment_signal,
    double residential_demand_signal, double housing_pressure, double commercial_pressure,
    double industrial_pressure, double office_pressure) const noexcept {
    const auto& input = external_inputs_[chunk_index];
    const auto& weights = config_.weights[static_cast<std::size_t>(use)];
    const auto infrastructure = clamp01(economy_.chunk_at(chunk_index).infrastructure_condition, 1.0);
    const auto utility_reliability = std::sqrt(std::clamp(input.water_service_reliability * input.sewage_service_reliability, 0.0, 1.0));
    const auto terrain = clamp01(input.terrain_suitability, 1.0);
    const auto road = clamp01(input.road_access, 0.5);
    const auto congestion = 1.0 - clamp01(input.congestion);
    const auto passenger = clamp01(input.passenger_accessibility, 0.5);
    const auto customer = clamp01(input.customer_accessibility, 0.5);
    const auto freight = clamp01(input.freight_accessibility, 0.5);
    const auto civic = clamp01(input.civic_quality, 0.5);
    LandValueContribution contribution{};
    switch (use) {
    case LandValueUse::Residential:
        contribution.accessibility = weights.accessibility * passenger;
        contribution.employment = weights.employment * employment_signal;
        contribution.demand = weights.demand * residential_demand_signal;
        contribution.income = weights.income * income_signal;
        contribution.infrastructure = weights.infrastructure * infrastructure * utility_reliability;
        contribution.housing_pressure = weights.housing_pressure * housing_pressure;
        contribution.congestion = weights.congestion * congestion;
        contribution.terrain = weights.terrain * terrain;
        contribution.road = weights.road * road;
        contribution.civic = weights.civic * civic;
        break;
    case LandValueUse::Commercial:
        contribution.accessibility = weights.accessibility * customer;
        contribution.employment = weights.employment * employment_signal;
        contribution.demand = weights.demand * commercial_pressure;
        contribution.income = weights.income * income_signal;
        contribution.infrastructure = weights.infrastructure * infrastructure * utility_reliability;
        contribution.congestion = weights.congestion * congestion;
        contribution.terrain = weights.terrain * terrain;
        contribution.road = weights.road * road;
        contribution.civic = weights.civic * civic;
        break;
    case LandValueUse::Industrial:
        contribution.accessibility = weights.accessibility * road;
        contribution.employment = weights.employment * employment_signal;
        contribution.demand = weights.demand * industrial_pressure;
        contribution.income = weights.income * income_signal;
        contribution.infrastructure = weights.infrastructure * infrastructure * utility_reliability;
        contribution.congestion = weights.congestion * (0.50 + 0.50 * congestion);
        contribution.terrain = weights.terrain * terrain;
        contribution.road = weights.road * road;
        contribution.freight = weights.freight * freight;
        contribution.civic = weights.civic * civic;
        break;
    case LandValueUse::Office: {
        const auto office_access = clamp01(input.office_accessibility, passenger);
        const auto education = clamp01(input.education_signal, 0.5);
        const auto rent_penalty = 1.0 - clamp01((input.office_rent - 1.0) / 3.0);
        contribution.accessibility = weights.accessibility * office_access;
        contribution.employment = weights.employment * employment_signal * (0.55 + 0.45 * education);
        contribution.demand = weights.demand * office_pressure;
        contribution.income = weights.income * income_signal;
        contribution.infrastructure = weights.infrastructure * infrastructure * utility_reliability;
        contribution.congestion = weights.congestion * congestion * rent_penalty;
        contribution.terrain = weights.terrain * terrain;
        contribution.road = weights.road * road;
        contribution.civic = weights.civic * civic;
        break;
    }
    case LandValueUse::Mixed: {
        const auto mixed_access = std::sqrt(passenger * customer);
        const auto residential_value = states_[chunk_index].instantaneous_signal[static_cast<std::size_t>(LandValueUse::Residential)];
        const auto commercial_value = states_[chunk_index].instantaneous_signal[static_cast<std::size_t>(LandValueUse::Commercial)];
        contribution.accessibility = weights.accessibility * mixed_access;
        contribution.demand = weights.demand * std::sqrt(std::max(0.0, residential_value * commercial_value));
        contribution.infrastructure = weights.infrastructure * infrastructure * utility_reliability;
        contribution.terrain = weights.terrain * terrain;
        contribution.road = weights.road * road;
        contribution.civic = weights.civic * civic;
        break;
    }
    }
    return contribution;
}

void LandValueSystem::update_market(
    LandValueChunkState& state, LandValueUse use, double demand, double vacancy,
    double income_signal, double rent_index, double plan_expectation) const noexcept {
    const auto slot = static_cast<std::size_t>(use);
    demand = clamp01(demand, 0.5);
    vacancy = clamp01(vacancy);
    income_signal = clamp01(income_signal, 0.5);
    rent_index = finite_clamp(rent_index, 0.25, 4.0, 1.0);

    const auto exponent = config_.quality_price_elasticity * (state.value[slot] - 0.5) * 2.0 +
        config_.demand_price_elasticity * (demand - 0.5) * 2.0 +
        config_.income_price_elasticity * (income_signal - 0.5) * 2.0;
    const auto fundamental_target = finite_clamp(
        std::exp(std::clamp(exponent, -8.0, 8.0)) *
            std::pow(rent_index, config_.rent_price_elasticity),
        0.20, 5.0, 1.0);
    auto& fundamental = state.fundamental_price_index[slot];
    fundamental = finite_clamp(fundamental, 0.20, 5.0, fundamental_target);
    fundamental += (fundamental_target - fundamental) * config_.fundamental_smoothing;

    auto& price = state.market_price_index[slot];
    auto& momentum = state.price_return[slot];
    auto& speculation = state.speculative_pressure[slot];
    auto& stress = state.credit_stress[slot];
    auto& crash = state.crash_active[slot];
    price = finite_clamp(price, config_.minimum_market_price_index,
        config_.maximum_market_price_index, fundamental);
    momentum = finite_clamp(momentum, -config_.maximum_price_return,
        config_.maximum_price_return, 0.0);
    speculation = clamp01(speculation);
    stress = clamp01(stress);
    crash = crash == 0U ? 0U : 1U;

    const auto external = economy_.external_economy();
    const auto interest_rate = finite_clamp(external.interest_rate, 0.0, 1.0, 0.035);
    const auto regional_condition = clamp01(external.regional_condition, 1.0);
    const auto easy_credit = clamp01(external.capital_availability / 2.0) *
        clamp01(1.0 - interest_rate / 0.12);
    const auto valuation_ratio = price / std::max(0.01, fundamental);
    auto speculation_target = clamp01(easy_credit *
        (0.15 + 4.0 * std::max(0.0, momentum) +
            0.35 * std::max(0.0, valuation_ratio - 1.0)) *
        (0.40 + 0.60 * demand));
    if (crash != 0U) speculation_target = 0.0;
    speculation += (speculation_target - speculation) * config_.speculation_smoothing;

    const auto rate_shock = clamp01((interest_rate - 0.055) / 0.065);
    if (crash == 0U) {
        const auto fragility_change =
            0.035 * std::max(0.0, valuation_ratio - config_.bubble_threshold) +
            0.025 * speculation + 0.012 * std::max(0.0, demand - 0.75) +
            0.015 * std::max(0.0, vacancy - 0.18) +
            0.030 * rate_shock + 0.040 * (1.0 - regional_condition) -
            config_.fragility_recovery;
        stress = clamp01(stress + fragility_change);
        if (stress >= config_.fragility_threshold) {
            // Crossing the threshold represents lenders simultaneously
            // tightening credit. Resetting to one gives the contraction
            // persistence instead of a one-tick price correction.
            stress = 1.0;
            crash = 1U;
        }
    } else {
        const auto recovery = valuation_ratio < 0.90 ?
            config_.distress_recovery : config_.distress_recovery * 0.32;
        stress = std::max(0.0, stress - recovery);
        if (stress <= 0.05 && valuation_ratio <= 1.05) {
            stress = 0.0;
            crash = 0U;
        }
    }

    auto price_change =
        config_.fundamental_price_response * std::log(std::max(0.01, fundamental) / std::max(0.01, price)) +
        0.025 * (demand - 0.5) +
        config_.credit_price_sensitivity * (easy_credit - 0.25) +
        config_.momentum_retention * momentum +
        config_.speculation_price_sensitivity * speculation +
        0.020 * std::clamp(plan_expectation, -1.0, 1.0) -
        0.030 * vacancy - 0.080 * (1.0 - regional_condition) -
        0.060 * rate_shock;
    if (crash != 0U)
        price_change -= 0.04 + config_.crash_price_drag * stress;
    price_change = finite_clamp(price_change, -config_.maximum_price_return,
        config_.maximum_price_return, 0.0);
    price = finite_clamp(price * std::exp(price_change),
        config_.minimum_market_price_index, config_.maximum_market_price_index,
        fundamental);
    momentum = price_change;
}

void LandValueSystem::refresh_diagnostics(LandValueChunkState& state) const noexcept {
    state.general_value = 0.0;
    state.general_market_price_index = 0.0;
    state.general_market_stress = 0.0;
    state.dominant_use = LandValueUse::Residential;
    for (std::size_t use = 0; use < LandValueUseCount; ++use) {
        state.value[use] = clamp01(state.value[use], 0.5);
        if (state.value[use] > state.general_value) {
            state.general_value = state.value[use];
            state.dominant_use = static_cast<LandValueUse>(use);
        }
        state.fundamental_price_index[use] = finite_clamp(
            state.fundamental_price_index[use], 0.20, 5.0, 1.0);
        state.market_price_index[use] = finite_clamp(state.market_price_index[use],
            config_.minimum_market_price_index, config_.maximum_market_price_index,
            state.fundamental_price_index[use]);
        state.price_return[use] = finite_clamp(state.price_return[use],
            -config_.maximum_price_return, config_.maximum_price_return, 0.0);
        state.speculative_pressure[use] = clamp01(state.speculative_pressure[use]);
        state.credit_stress[use] = clamp01(state.credit_stress[use]);
        state.crash_active[use] = state.crash_active[use] == 0U ? 0U : 1U;
        state.general_market_price_index += state.market_price_index[use];
        state.general_market_stress = std::max(state.general_market_stress,
            state.credit_stress[use]);
    }
    state.general_value = clamp01(state.general_value, 0.5);
    state.general_market_price_index /= static_cast<double>(LandValueUseCount);
}

void LandValueSystem::set_plan_chunk_world_size(double metres) noexcept {
    if (std::isfinite(metres) && metres > 0.0)
        plan_chunk_world_size_ = metres;
}

std::uint64_t LandValueSystem::announce_plan(InfrastructurePlanKind kind,
    double x, double z, double radius, double impact, std::uint64_t tick) {
    if ((kind != InfrastructurePlanKind::Road && kind != InfrastructurePlanKind::Rail) ||
        !std::isfinite(x) || !std::isfinite(z) || !std::isfinite(radius) ||
        !std::isfinite(impact) || radius <= 0.0 || radius > 20'000.0 ||
        impact <= 0.0 || impact > 1.0 || next_plan_id_ == 0U ||
        plans_.size() >= 10'000U)
        return 0U;
    for (const auto& plan : plans_) {
        if (plan.kind == kind &&
            plan.status == InfrastructurePlanStatus::Announced &&
            std::hypot(plan.x - x, plan.z - z) <
                std::min(plan.radius, radius) * 0.25 &&
            std::abs(plan.radius - radius) <
                std::max(plan.radius, radius) * 0.25)
            return 0U;
    }
    const auto id = next_plan_id_++;
    plans_.push_back({id, kind, InfrastructurePlanStatus::Announced,
        x, z, radius, impact, tick, 0U});
    return id;
}

bool LandValueSystem::cancel_plan(std::uint64_t id,
    std::uint64_t tick) noexcept {
    const auto found = std::find_if(plans_.begin(), plans_.end(),
        [id](const InfrastructurePlan& plan) { return plan.id == id; });
    if (found == plans_.end() ||
        found->status != InfrastructurePlanStatus::Announced ||
        tick < found->announced_tick) return false;
    found->status = InfrastructurePlanStatus::Cancelled;
    found->resolved_tick = tick;
    return true;
}

std::size_t LandValueSystem::complete_near(InfrastructurePlanKind kind,
    double x, double z, std::uint64_t tick) noexcept {
    if (!std::isfinite(x) || !std::isfinite(z)) return 0U;
    std::size_t completed = 0U;
    for (auto& plan : plans_) {
        if (plan.kind != kind ||
            plan.status != InfrastructurePlanStatus::Announced ||
            tick < plan.announced_tick ||
            std::hypot(plan.x - x, plan.z - z) > plan.radius)
            continue;
        plan.status = InfrastructurePlanStatus::Completed;
        plan.resolved_tick = tick;
        ++completed;
    }
    return completed;
}

std::size_t LandValueSystem::complete_segment(InfrastructurePlanKind kind,
    double x1, double z1, double x2, double z2,
    std::uint64_t tick) noexcept {
    if (!std::isfinite(x1) || !std::isfinite(z1) ||
        !std::isfinite(x2) || !std::isfinite(z2)) return 0U;
    const auto dx = x2 - x1;
    const auto dz = z2 - z1;
    const auto length_squared = dx * dx + dz * dz;
    std::size_t completed = 0U;
    for (auto& plan : plans_) {
        if (plan.kind != kind ||
            plan.status != InfrastructurePlanStatus::Announced ||
            tick < plan.announced_tick) continue;
        const auto along = length_squared > 0.0 ?
            std::clamp(((plan.x - x1) * dx +
                (plan.z - z1) * dz) / length_squared, 0.0, 1.0) : 0.0;
        const auto closest_x = x1 + dx * along;
        const auto closest_z = z1 + dz * along;
        if (std::hypot(plan.x - closest_x,
                plan.z - closest_z) > plan.radius) continue;
        plan.status = InfrastructurePlanStatus::Completed;
        plan.resolved_tick = tick;
        ++completed;
    }
    return completed;
}

void LandValueSystem::set_external_inputs(std::span<const LandValueExternalInput> inputs) {
    if (inputs.size() != external_inputs_.size()) return;
    external_inputs_.assign(inputs.begin(), inputs.end());
    for (auto& input : external_inputs_) {
        input.passenger_accessibility = clamp01(input.passenger_accessibility, 0.5);
        input.customer_accessibility = clamp01(input.customer_accessibility, 0.5);
        input.freight_accessibility = clamp01(input.freight_accessibility, 0.5);
        input.road_access = clamp01(input.road_access, 0.5);
        input.terrain_suitability = clamp01(input.terrain_suitability, 1.0);
        input.congestion = clamp01(input.congestion);
        input.commercial_rent = finite_clamp(input.commercial_rent, 0.25, 4.0, 1.0);
        input.industrial_rent = finite_clamp(input.industrial_rent, 0.25, 4.0, 1.0);
        input.commercial_pressure = clamp01(input.commercial_pressure);
        input.industrial_pressure = clamp01(input.industrial_pressure);
        input.office_rent = finite_clamp(input.office_rent, 0.25, 4.0, 1.0);
        input.office_pressure = clamp01(input.office_pressure);
        input.office_accessibility = clamp01(input.office_accessibility, 0.5);
        input.education_signal = clamp01(input.education_signal, 0.5);
        input.water_service_reliability = clamp01(input.water_service_reliability, 1.0);
        input.sewage_service_reliability = clamp01(input.sewage_service_reliability, 1.0);
        input.civic_quality = clamp01(input.civic_quality, 0.5);
    }
}

LandValueTickMetrics LandValueSystem::update(std::uint64_t tick) {
    LandValueTickMetrics metrics{};
    if (!config_.enabled || tick % config_.update_period != 0U) return metrics;
    metrics.minimum_market_price_index = config_.maximum_market_price_index;
    metrics.maximum_market_price_index = config_.minimum_market_price_index;
    metrics.mean_market_price_index = 0.0;
    const auto start = std::chrono::steady_clock::now();
    double regional_income_per_household = 0.0;
    double income_households = 0.0;
    for (std::size_t index = 0; index < states_.size() && index < economy_.chunk_count(); ++index) {
        const auto households = world_.chunks()[index].aggregate().households;
        if (households == 0U) continue;
        regional_income_per_household += economy_.chunk_at(index).household_income;
        income_households += static_cast<double>(households);
    }
    regional_income_per_household = ratio(regional_income_per_household, income_households);

    for (std::size_t index = 0; index < states_.size(); ++index) {
        const auto& aggregate = world_.chunks()[index].aggregate();
        const auto& economy_state = economy_.chunk_at(index);
        const auto& housing_state = housing_.chunks()[index];
        const auto& input = external_inputs_[index];
        const auto employment_signal = aggregate.working_age_population > 0U ?
            clamp01(ratio(static_cast<double>(aggregate.employed), static_cast<double>(aggregate.working_age_population)), 0.0) :
            (economy_state.jobs_available > 0.0 ?
                clamp01(ratio(economy_state.jobs_filled, economy_state.jobs_available), 0.0) : 0.0);
        const auto income_per_household = ratio(economy_state.household_income, static_cast<double>(std::max<std::uint64_t>(1ULL, aggregate.households)), regional_income_per_household);
        const auto income_signal = regional_income_per_household > 0.0 ?
            clamp01(0.5 + 0.5 * (income_per_household / regional_income_per_household - 1.0), 0.5) : 0.5;
        const auto capacity = static_cast<double>(std::max<std::uint64_t>(1ULL, housing_state.residential_capacity));
        const auto vacancy = clamp01(ratio(static_cast<double>(housing_state.vacant_units), capacity), 0.0);
        const auto demand_ratio = clamp01(ratio(housing_state.residential_demand, capacity), 0.0);
        const auto housing_pressure = clamp01(0.55 * demand_ratio + 0.45 * (1.0 - vacancy), 0.0);
        const auto& services = economy_state.sectors[static_cast<std::size_t>(economy::Sector::Services)];
        const auto& manufacturing = economy_state.sectors[static_cast<std::size_t>(economy::Sector::Manufacturing)];
        const auto commercial_pressure = clamp01(std::max(input.commercial_pressure,
            clamp01(
            0.55 * ratio(services.unmet_demand, services.demand + 1.0) +
            0.45 * ratio(services.demand, services.demand + services.employment + services.inventory + 1.0), 0.0)) *
            (0.85 + 0.15 * input.commercial_rent), 0.0);
        const auto industrial_pressure = clamp01(std::max(input.industrial_pressure,
            clamp01(
            0.55 * ratio(manufacturing.unmet_demand, manufacturing.demand + 1.0) +
            0.45 * ratio(manufacturing.demand, manufacturing.demand + manufacturing.production + manufacturing.inventory + 1.0), 0.0)) *
            (0.85 + 0.15 * input.industrial_rent), 0.0);
        const auto office_pressure = clamp01(std::max(input.office_pressure,
            clamp01(0.60 * ratio(services.unmet_demand, services.demand + 1.0) +
                0.40 * ratio(services.employment, services.employment + services.demand + 1.0), 0.0)) *
            (0.85 + 0.15 * input.office_rent), 0.0);

        auto& state = states_[index];
        for (std::size_t use = 0; use < LandValueUseCount; ++use) {
            if (use == static_cast<std::size_t>(LandValueUse::Mixed)) continue;
            const auto component = static_cast<LandValueUse>(use);
            state.contributions[use] = contribution_for(index, component, income_signal, employment_signal,
                demand_ratio, housing_pressure, commercial_pressure, industrial_pressure, office_pressure);
            state.instantaneous_signal[use] = clamp01(weighted_sum(state.contributions[use]), 0.5);
        }
        state.contributions[static_cast<std::size_t>(LandValueUse::Mixed)] = contribution_for(index, LandValueUse::Mixed,
            income_signal, employment_signal, demand_ratio, housing_pressure, commercial_pressure, industrial_pressure, office_pressure);
        state.instantaneous_signal[static_cast<std::size_t>(LandValueUse::Mixed)] = clamp01(
            weighted_sum(state.contributions[static_cast<std::size_t>(LandValueUse::Mixed)]), 0.5);
        for (std::size_t use = 0; use < LandValueUseCount; ++use) {
            state.value[use] = clamp01(state.value[use] +
                (state.instantaneous_signal[use] - state.value[use]) * config_.smoothing_rate, 0.5);
        }
        const std::array<double, LandValueUseCount> market_demand{
            housing_pressure, commercial_pressure, industrial_pressure,
            std::sqrt(std::max(0.0, housing_pressure * commercial_pressure)),
            office_pressure};
        const auto property_vacancy = [](const PropertyMarketState& property) {
            // No completed supply is an unobserved market, not a full market.
            return property.floor_space > 0.0 ?
                clamp01(property.vacant_space / property.floor_space) : 0.5;
        };
        const auto* properties = property_market_ && index < property_market_->chunks().size() ?
            &property_market_->chunks()[index] : nullptr;
        const auto commercial_vacancy = properties ? property_vacancy(properties->commercial) : 0.5;
        const std::array<double, LandValueUseCount> market_vacancy{
            vacancy, commercial_vacancy, properties ? property_vacancy(properties->industrial) : 0.5,
            (vacancy + commercial_vacancy) * 0.5, properties ? property_vacancy(properties->office) : 0.5};
        const std::array<double, LandValueUseCount> market_rent{
            finite_clamp(housing_state.rent_index, 0.25, 4.0, 1.0),
            input.commercial_rent, input.industrial_rent,
            std::sqrt(std::max(0.0625, housing_state.rent_index * input.commercial_rent)),
            input.office_rent};
        std::array<double, LandValueUseCount> plan_expectation{};
        const auto coord = world_.chunks()[index].coord();
        const auto chunk_x = (static_cast<double>(coord.x) + 0.5) *
            plan_chunk_world_size_;
        const auto chunk_z = (static_cast<double>(coord.y) + 0.5) *
            plan_chunk_world_size_;
        for (const auto& plan : plans_) {
            const auto distance = std::hypot(chunk_x - plan.x, chunk_z - plan.z);
            if (distance >= plan.radius) continue;
            auto expectation = plan.impact * (1.0 - distance / plan.radius);
            if (plan.status == InfrastructurePlanStatus::Completed) continue;
            if (plan.status == InfrastructurePlanStatus::Cancelled) {
                const auto elapsed = tick >= plan.resolved_tick ?
                    tick - plan.resolved_tick : 0U;
                expectation *= -std::exp(-static_cast<double>(elapsed) /
                    28'800.0);
            }
            constexpr std::array<double, LandValueUseCount> road_weight{
                1.0, 1.0, 1.1, 1.0, 0.8};
            constexpr std::array<double, LandValueUseCount> rail_weight{
                1.0, 1.2, 0.5, 1.1, 1.3};
            const auto& weights = plan.kind == InfrastructurePlanKind::Rail ?
                rail_weight : road_weight;
            for (std::size_t use = 0; use < LandValueUseCount; ++use)
                plan_expectation[use] += expectation * weights[use];
        }
        for (std::size_t use = 0; use < LandValueUseCount; ++use)
            update_market(state, static_cast<LandValueUse>(use), market_demand[use],
                market_vacancy[use], income_signal, market_rent[use],
                plan_expectation[use]);
        refresh_diagnostics(state);
        ++state.update_count;
        ++metrics.chunks_processed;
        for (const auto value : state.value) {
            metrics.minimum_value = std::min(metrics.minimum_value, value);
            metrics.maximum_value = std::max(metrics.maximum_value, value);
            metrics.mean_value += value;
        }
        for (const auto price : state.market_price_index) {
            metrics.minimum_market_price_index = std::min(
                metrics.minimum_market_price_index, price);
            metrics.maximum_market_price_index = std::max(
                metrics.maximum_market_price_index, price);
            metrics.mean_market_price_index += price;
        }
        metrics.maximum_market_stress = std::max(metrics.maximum_market_stress,
            state.general_market_stress);
    }
    last_update_tick_ = tick;
    metrics.updated = true;
    metrics.mean_value = states_.empty() ? 0.0 : metrics.mean_value / static_cast<double>(states_.size() * LandValueUseCount);
    metrics.mean_market_price_index = states_.empty() ? 0.0 :
        metrics.mean_market_price_index /
            static_cast<double>(states_.size() * LandValueUseCount);
    metrics.update_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return metrics;
}

double LandValueSystem::value(std::size_t chunk_index, LandValueUse use) const noexcept {
    return chunk_index < states_.size() ? states_[chunk_index].value[static_cast<std::size_t>(use)] : 0.0;
}

double LandValueSystem::instantaneous_signal(std::size_t chunk_index, LandValueUse use) const noexcept {
    return chunk_index < states_.size() ? states_[chunk_index].instantaneous_signal[static_cast<std::size_t>(use)] : 0.0;
}

double LandValueSystem::fundamental_price_index(
    std::size_t chunk_index, LandValueUse use) const noexcept {
    return chunk_index < states_.size() ?
        states_[chunk_index].fundamental_price_index[static_cast<std::size_t>(use)] : 1.0;
}

double LandValueSystem::market_price_index(
    std::size_t chunk_index, LandValueUse use) const noexcept {
    return chunk_index < states_.size() ?
        states_[chunk_index].market_price_index[static_cast<std::size_t>(use)] : 1.0;
}

double LandValueSystem::market_price_per_square_metre(
    std::size_t chunk_index, LandValueUse use) const noexcept {
    const auto slot = static_cast<std::size_t>(use);
    const auto currency = finite_clamp(economy_.external_economy().currency_index,
        0.0, 4.0, 1.0);
    return config_.base_price_per_square_metre[slot] *
        market_price_index(chunk_index, use) * currency;
}

double LandValueSystem::market_stress(
    std::size_t chunk_index, LandValueUse use) const noexcept {
    return chunk_index < states_.size() ?
        states_[chunk_index].credit_stress[static_cast<std::size_t>(use)] : 0.0;
}

LandMarketPhase LandValueSystem::market_phase(
    std::size_t chunk_index, LandValueUse use) const noexcept {
    if (chunk_index >= states_.size()) return LandMarketPhase::Stable;
    const auto slot = static_cast<std::size_t>(use);
    const auto& state = states_[chunk_index];
    const auto ratio = state.market_price_index[slot] /
        std::max(0.01, state.fundamental_price_index[slot]);
    const auto momentum = state.price_return[slot];
    const auto stress = state.credit_stress[slot];
    if (state.crash_active[slot] != 0U) {
        if (ratio < 0.80 && stress >= 0.45) return LandMarketPhase::Depression;
        if (stress < 0.45 && momentum > 0.005) return LandMarketPhase::Recovery;
        return LandMarketPhase::Crash;
    }
    if (ratio >= config_.bubble_threshold && momentum >= 0.0)
        return LandMarketPhase::Bubble;
    if (momentum > 0.012) return LandMarketPhase::Boom;
    if (momentum < -0.012) return LandMarketPhase::Correction;
    return LandMarketPhase::Stable;
}

double LandValueSystem::development_modifier(std::size_t chunk_index, LandValueUse use) const noexcept {
    const auto normalized = value(chunk_index, use);
    const auto fundamental = fundamental_price_index(chunk_index, use);
    const auto market = market_price_index(chunk_index, use);
    const auto valuation_ratio = market / std::max(0.01, fundamental);
    const auto cycle = chunk_index < states_.size() ?
        std::clamp(states_[chunk_index].price_return[static_cast<std::size_t>(use)], -0.20, 0.20) : 0.0;
    const auto market_adjustment = 0.60 * std::max(0.0, cycle) -
        0.16 * std::max(0.0, valuation_ratio - 1.20) -
        0.48 * market_stress(chunk_index, use);
    return std::clamp(1.0 + config_.development_modifier_strength * (normalized * 2.0 - 1.0) +
        market_adjustment,
        config_.minimum_development_modifier, config_.maximum_development_modifier);
}

double LandValueSystem::density_preference(std::size_t chunk_index, LandValueUse use) const noexcept {
    const auto normalized = value(chunk_index, use);
    const auto valuation_ratio = market_price_index(chunk_index, use) /
        std::max(0.01, fundamental_price_index(chunk_index, use));
    return std::clamp(1.0 + config_.density_modifier_strength * (normalized * 2.0 - 1.0) +
        0.08 * std::log(std::max(0.25, valuation_ratio)) -
        0.20 * market_stress(chunk_index, use),
        config_.minimum_density_preference, config_.maximum_density_preference);
}

void LandValueSystem::apply_economy_feedback(
    economy::AggregateEconomy& economy) const {
    if (economy.chunk_count() != states_.size()) return;
    std::vector<economy::FirmInput> inputs(
        economy.firm_inputs().begin(), economy.firm_inputs().end());
    if (inputs.size() != states_.size()) inputs.assign(states_.size(), {});
    for (std::size_t chunk = 0; chunk < states_.size(); ++chunk) {
        const auto& state = states_[chunk];
        constexpr std::array market_uses{LandValueUse::Commercial,
            LandValueUse::Industrial, LandValueUse::Office};
        double market_price = 0.0;
        double fundamental = 0.0;
        double stress = 0.0;
        for (const auto use : market_uses) {
            const auto slot = static_cast<std::size_t>(use);
            market_price += state.market_price_index[slot];
            fundamental += state.fundamental_price_index[slot];
            stress = std::max(stress, state.credit_stress[slot]);
        }
        market_price /= static_cast<double>(market_uses.size());
        fundamental /= static_cast<double>(market_uses.size());
        const auto overvaluation = std::max(0.0,
            market_price / std::max(0.01, fundamental) - 1.0);
        inputs[chunk].land_value = finite_clamp(market_price, 0.0, 4.0, 1.0);
        inputs[chunk].rent_pressure = clamp01(0.35 * overvaluation + 0.75 * stress);
    }
    economy.set_firm_inputs(inputs);
}

LandValuePersistentState LandValueSystem::capture_persistent_state() const {
    return {config_, states_, external_inputs_, last_update_tick_, plans_,
        next_plan_id_, plan_chunk_world_size_};
}

bool LandValueSystem::restore_persistent_state(const LandValuePersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) {
        if (error != nullptr) *error = message;
        return false;
    };
    if (state.states.size() != world_.chunks().size() || state.external_inputs.size() != state.states.size()) return fail("land-value state size mismatch");
    config_ = state.config;
    states_ = state.states;
    external_inputs_ = state.external_inputs;
    last_update_tick_ = state.last_update_tick;
    plans_ = state.plans;
    next_plan_id_ = state.next_plan_id;
    plan_chunk_world_size_ = state.plan_chunk_world_size;
    return validate_invariants() ? true : fail("restored land-value invariant failure");
}

std::uint64_t LandValueSystem::state_hash() const noexcept {
    std::uint64_t hash = config_.seed ^ 0x4C414E4456414C55ULL;
    hash = mix(hash, config_.update_period);
    hash = mix(hash, bits(config_.smoothing_rate));
    hash = mix(hash, bits(config_.development_modifier_strength));
    hash = mix(hash, bits(config_.density_modifier_strength));
    hash = mix(hash, bits(config_.minimum_development_modifier));
    hash = mix(hash, bits(config_.maximum_development_modifier));
    hash = mix(hash, bits(config_.minimum_density_preference));
    hash = mix(hash, bits(config_.maximum_density_preference));
    for (const auto& weights : config_.weights) {
        hash = mix(hash, bits(weights.accessibility));
        hash = mix(hash, bits(weights.employment));
        hash = mix(hash, bits(weights.demand));
        hash = mix(hash, bits(weights.income));
        hash = mix(hash, bits(weights.infrastructure));
        hash = mix(hash, bits(weights.housing_pressure));
        hash = mix(hash, bits(weights.congestion));
        hash = mix(hash, bits(weights.terrain));
        hash = mix(hash, bits(weights.road));
        hash = mix(hash, bits(weights.freight));
        hash = mix(hash, bits(weights.civic));
    }
    for (const auto value : config_.base_price_per_square_metre)
        hash = mix(hash, bits(value));
    for (const auto value : {config_.minimum_market_price_index,
            config_.maximum_market_price_index, config_.fundamental_smoothing,
            config_.quality_price_elasticity, config_.demand_price_elasticity,
            config_.income_price_elasticity, config_.rent_price_elasticity,
            config_.fundamental_price_response, config_.momentum_retention,
            config_.credit_price_sensitivity,
            config_.speculation_price_sensitivity,
            config_.speculation_smoothing, config_.bubble_threshold,
            config_.fragility_threshold, config_.fragility_recovery,
            config_.distress_recovery, config_.crash_price_drag,
            config_.maximum_price_return}) hash = mix(hash, bits(value));
    hash = mix(hash, last_update_tick_);
    for (const auto& input : external_inputs_) {
        hash = mix(hash, bits(input.passenger_accessibility));
        hash = mix(hash, bits(input.customer_accessibility));
        hash = mix(hash, bits(input.freight_accessibility));
        hash = mix(hash, bits(input.road_access));
        hash = mix(hash, bits(input.terrain_suitability));
        hash = mix(hash, bits(input.congestion));
        hash = mix(hash, bits(input.commercial_rent));
        hash = mix(hash, bits(input.industrial_rent));
        hash = mix(hash, bits(input.commercial_pressure));
        hash = mix(hash, bits(input.industrial_pressure));
        hash = mix(hash, bits(input.office_rent));
        hash = mix(hash, bits(input.office_pressure));
        hash = mix(hash, bits(input.office_accessibility));
        hash = mix(hash, bits(input.education_signal));
        hash = mix(hash, bits(input.water_service_reliability));
        hash = mix(hash, bits(input.sewage_service_reliability));
        hash = mix(hash, bits(input.civic_quality));
    }
    for (const auto& state : states_) {
        for (const auto value : state.instantaneous_signal) hash = mix(hash, bits(value));
        for (const auto value : state.value) hash = mix(hash, bits(value));
        hash = mix(hash, bits(state.general_value));
        hash = mix(hash, static_cast<std::uint64_t>(state.dominant_use));
        hash = mix(hash, state.update_count);
        for (const auto value : state.fundamental_price_index)
            hash = mix(hash, bits(value));
        for (const auto value : state.market_price_index)
            hash = mix(hash, bits(value));
        for (const auto value : state.price_return)
            hash = mix(hash, bits(value));
        for (const auto value : state.speculative_pressure)
            hash = mix(hash, bits(value));
        for (const auto value : state.credit_stress)
            hash = mix(hash, bits(value));
        for (const auto value : state.crash_active) hash = mix(hash, value);
        hash = mix(hash, bits(state.general_market_price_index));
        hash = mix(hash, bits(state.general_market_stress));
    }
    if (!plans_.empty()) {
        hash = mix(hash, next_plan_id_);
        hash = mix(hash, bits(plan_chunk_world_size_));
        for (const auto& plan : plans_) {
            hash = mix(hash, plan.id);
            hash = mix(hash, static_cast<std::uint8_t>(plan.kind));
            hash = mix(hash, static_cast<std::uint8_t>(plan.status));
            for (const auto value : {plan.x, plan.z, plan.radius, plan.impact})
                hash = mix(hash, bits(value));
            hash = mix(hash, plan.announced_tick);
            hash = mix(hash, plan.resolved_tick);
        }
    }
    return hash;
}

bool LandValueSystem::validate_invariants() const noexcept {
    if (states_.size() != world_.chunks().size() || external_inputs_.size() != states_.size()) return false;
    if (!std::isfinite(plan_chunk_world_size_) || plan_chunk_world_size_ <= 0.0 ||
        next_plan_id_ == 0U) return false;
    std::uint64_t last_plan_id = 0U;
    for (const auto& plan : plans_) {
        if (plan.id <= last_plan_id || plan.id >= next_plan_id_ ||
            plan.kind > InfrastructurePlanKind::Rail ||
            plan.status > InfrastructurePlanStatus::Cancelled ||
            !std::isfinite(plan.x) || !std::isfinite(plan.z) ||
            !std::isfinite(plan.radius) || plan.radius <= 0.0 ||
            plan.radius > 20'000.0 || !std::isfinite(plan.impact) ||
            plan.impact <= 0.0 || plan.impact > 1.0 ||
            (plan.status != InfrastructurePlanStatus::Announced &&
                plan.resolved_tick < plan.announced_tick)) return false;
        last_plan_id = plan.id;
    }
    if (config_.update_period == 0U ||
        !std::isfinite(config_.minimum_market_price_index) ||
        !std::isfinite(config_.maximum_market_price_index) ||
        config_.minimum_market_price_index < 0.01 ||
        config_.maximum_market_price_index < config_.minimum_market_price_index ||
        config_.maximum_market_price_index > 100.0 ||
        !std::isfinite(config_.fundamental_smoothing) ||
        config_.fundamental_smoothing < 0.0 || config_.fundamental_smoothing > 1.0 ||
        !std::isfinite(config_.maximum_price_return) ||
        config_.maximum_price_return < 0.01 || config_.maximum_price_return > 1.0)
        return false;
    for (const auto price : config_.base_price_per_square_metre)
        if (!std::isfinite(price) || price < 0.01 || price > 1.0e9) return false;
    for (const auto& input : external_inputs_) {
        if (!std::isfinite(input.passenger_accessibility) || !std::isfinite(input.customer_accessibility) ||
            !std::isfinite(input.freight_accessibility) || !std::isfinite(input.road_access) ||
            !std::isfinite(input.terrain_suitability) || !std::isfinite(input.congestion) ||
            input.passenger_accessibility < 0.0 || input.passenger_accessibility > 1.0 ||
            input.customer_accessibility < 0.0 || input.customer_accessibility > 1.0 ||
            input.freight_accessibility < 0.0 || input.freight_accessibility > 1.0 ||
            input.road_access < 0.0 || input.road_access > 1.0 ||
            input.terrain_suitability < 0.0 || input.terrain_suitability > 1.0 ||
            input.congestion < 0.0 || input.congestion > 1.0 ||
            !std::isfinite(input.commercial_rent) || input.commercial_rent < 0.25 || input.commercial_rent > 4.0 ||
            !std::isfinite(input.industrial_rent) || input.industrial_rent < 0.25 || input.industrial_rent > 4.0 ||
            !std::isfinite(input.commercial_pressure) || input.commercial_pressure < 0.0 || input.commercial_pressure > 1.0 ||
            !std::isfinite(input.industrial_pressure) || input.industrial_pressure < 0.0 || input.industrial_pressure > 1.0 ||
            !std::isfinite(input.office_rent) || input.office_rent < 0.25 || input.office_rent > 4.0 ||
            !std::isfinite(input.office_pressure) || input.office_pressure < 0.0 || input.office_pressure > 1.0 ||
            !std::isfinite(input.office_accessibility) || input.office_accessibility < 0.0 || input.office_accessibility > 1.0 ||
            !std::isfinite(input.education_signal) || input.education_signal < 0.0 || input.education_signal > 1.0 ||
            !std::isfinite(input.water_service_reliability) || input.water_service_reliability < 0.0 || input.water_service_reliability > 1.0 ||
            !std::isfinite(input.sewage_service_reliability) || input.sewage_service_reliability < 0.0 || input.sewage_service_reliability > 1.0 ||
            !std::isfinite(input.civic_quality) || input.civic_quality < 0.0 || input.civic_quality > 1.0) return false;
    }
    for (const auto& state : states_) {
        for (const auto value : state.instantaneous_signal) if (!std::isfinite(value) || value < 0.0 || value > 1.0) return false;
        for (const auto value : state.value) if (!std::isfinite(value) || value < 0.0 || value > 1.0) return false;
        if (!std::isfinite(state.general_value) || state.general_value < 0.0 || state.general_value > 1.0) return false;
        for (const auto value : state.fundamental_price_index)
            if (!std::isfinite(value) || value < 0.20 || value > 5.0) return false;
        for (const auto value : state.market_price_index)
            if (!std::isfinite(value) || value < config_.minimum_market_price_index ||
                value > config_.maximum_market_price_index) return false;
        for (const auto value : state.price_return)
            if (!std::isfinite(value) || std::abs(value) > config_.maximum_price_return) return false;
        for (const auto value : state.speculative_pressure)
            if (!std::isfinite(value) || value < 0.0 || value > 1.0) return false;
        for (const auto value : state.credit_stress)
            if (!std::isfinite(value) || value < 0.0 || value > 1.0) return false;
        for (const auto value : state.crash_active) if (value > 1U) return false;
        if (!std::isfinite(state.general_market_price_index) ||
            state.general_market_price_index < config_.minimum_market_price_index ||
            state.general_market_price_index > config_.maximum_market_price_index ||
            !std::isfinite(state.general_market_stress) ||
            state.general_market_stress < 0.0 || state.general_market_stress > 1.0) return false;
        for (const auto& contribution : state.contributions) {
            if (!std::isfinite(contribution.accessibility) || !std::isfinite(contribution.employment) ||
                !std::isfinite(contribution.demand) || !std::isfinite(contribution.income) ||
                !std::isfinite(contribution.infrastructure) || !std::isfinite(contribution.housing_pressure) ||
                !std::isfinite(contribution.congestion) || !std::isfinite(contribution.terrain) ||
                !std::isfinite(contribution.road) || !std::isfinite(contribution.freight) || !std::isfinite(contribution.civic) ||
                !std::isfinite(weighted_sum(contribution))) return false;
        }
    }
    return true;
}

} // namespace metroplex::land_use

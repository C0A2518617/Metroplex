#include "engine/land_use/land_value.h"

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
    config_.minimum_development_modifier = finite_clamp(config_.minimum_development_modifier, 0.0, 1.0, 0.70);
    config_.maximum_development_modifier = std::max(config_.minimum_development_modifier,
        finite_clamp(config_.maximum_development_modifier, config_.minimum_development_modifier, 2.0, 1.30));
    config_.density_modifier_strength = finite_clamp(config_.density_modifier_strength, 0.0, 1.0, 0.20);
    config_.minimum_density_preference = finite_clamp(config_.minimum_density_preference, 0.25, 1.0, 0.85);
    config_.maximum_density_preference = std::max(config_.minimum_density_preference,
        finite_clamp(config_.maximum_density_preference, config_.minimum_density_preference, 2.0, 1.25));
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

void LandValueSystem::refresh_diagnostics(LandValueChunkState& state) const noexcept {
    state.general_value = 0.0;
    state.dominant_use = LandValueUse::Residential;
    for (std::size_t use = 0; use < LandValueUseCount; ++use) {
        state.value[use] = clamp01(state.value[use], 0.5);
        if (state.value[use] > state.general_value) {
            state.general_value = state.value[use];
            state.dominant_use = static_cast<LandValueUse>(use);
        }
    }
    state.general_value = clamp01(state.general_value, 0.5);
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
    const auto start = std::chrono::steady_clock::now();
    double regional_income_per_household = 0.0;
    std::size_t income_chunks = 0;
    for (std::size_t index = 0; index < states_.size() && index < economy_.chunk_count(); ++index) {
        const auto households = world_.chunks()[index].aggregate().households;
        if (households == 0U) continue;
        regional_income_per_household += ratio(economy_.chunk_at(index).household_income, static_cast<double>(households));
        ++income_chunks;
    }
    regional_income_per_household = income_chunks > 0 ? regional_income_per_household / static_cast<double>(income_chunks) : 0.0;

    for (std::size_t index = 0; index < states_.size(); ++index) {
        const auto& aggregate = world_.chunks()[index].aggregate();
        const auto& economy_state = economy_.chunk_at(index);
        const auto& housing_state = housing_.chunks()[index];
        const auto& input = external_inputs_[index];
        const auto employment_signal = clamp01(ratio(static_cast<double>(aggregate.employed), static_cast<double>(std::max<std::uint64_t>(1ULL, aggregate.working_age_population))), 0.0);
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
        refresh_diagnostics(state);
        ++state.update_count;
        ++metrics.chunks_processed;
        for (const auto value : state.value) {
            metrics.minimum_value = std::min(metrics.minimum_value, value);
            metrics.maximum_value = std::max(metrics.maximum_value, value);
            metrics.mean_value += value;
        }
    }
    last_update_tick_ = tick;
    metrics.updated = true;
    metrics.mean_value = states_.empty() ? 0.0 : metrics.mean_value / static_cast<double>(states_.size() * LandValueUseCount);
    metrics.update_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return metrics;
}

double LandValueSystem::value(std::size_t chunk_index, LandValueUse use) const noexcept {
    return chunk_index < states_.size() ? states_[chunk_index].value[static_cast<std::size_t>(use)] : 0.0;
}

double LandValueSystem::instantaneous_signal(std::size_t chunk_index, LandValueUse use) const noexcept {
    return chunk_index < states_.size() ? states_[chunk_index].instantaneous_signal[static_cast<std::size_t>(use)] : 0.0;
}

double LandValueSystem::development_modifier(std::size_t chunk_index, LandValueUse use) const noexcept {
    const auto normalized = value(chunk_index, use);
    return std::clamp(1.0 + config_.development_modifier_strength * (normalized * 2.0 - 1.0),
        config_.minimum_development_modifier, config_.maximum_development_modifier);
}

double LandValueSystem::density_preference(std::size_t chunk_index, LandValueUse use) const noexcept {
    const auto normalized = value(chunk_index, use);
    return std::clamp(1.0 + config_.density_modifier_strength * (normalized * 2.0 - 1.0),
        config_.minimum_density_preference, config_.maximum_density_preference);
}

LandValuePersistentState LandValueSystem::capture_persistent_state() const {
    return {config_, states_, external_inputs_, last_update_tick_};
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
    }
    return hash;
}

bool LandValueSystem::validate_invariants() const noexcept {
    if (states_.size() != world_.chunks().size() || external_inputs_.size() != states_.size()) return false;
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

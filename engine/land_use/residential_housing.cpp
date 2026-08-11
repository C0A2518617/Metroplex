#include "engine/land_use/residential_housing.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

namespace metroplex::land_use {
namespace {

double clamp01(double value, double fallback = 0.0) noexcept {
    if (!std::isfinite(value)) return fallback;
    return std::clamp(value, 0.0, 1.0);
}

std::uint64_t ceil_to_u64(double value) noexcept {
    if (!std::isfinite(value) || value <= 0.0) return 0;
    constexpr auto maximum = static_cast<double>(std::numeric_limits<std::uint64_t>::max());
    if (value >= maximum) return std::numeric_limits<std::uint64_t>::max();
    return static_cast<std::uint64_t>(std::ceil(value));
}

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash * 0x100000001B3ULL;
}

std::uint64_t double_bits(double value) noexcept {
    return std::bit_cast<std::uint64_t>(value);
}

} // namespace

ResidentialHousingSystem::ResidentialHousingSystem(
    const world::ChunkWorld& world,
    ResidentialHousingConfig config)
    : world_(world), config_(config), states_(world.chunks().size()),
      suitability_inputs_(world.chunks().size()), receiving_capacity_people_(world.chunks().size()),
      last_desired_inbound_(world.chunks().size()), last_housing_blocked_inbound_(world.chunks().size()) {
    config_.update_period = std::max<std::uint32_t>(1U, config_.update_period);
    config_.initial_capacity_per_household = std::max(0.0, std::isfinite(config_.initial_capacity_per_household) ? config_.initial_capacity_per_household : 1.15);
    config_.base_capacity_per_chunk = std::max<std::uint64_t>(1ULL, config_.base_capacity_per_chunk);
    config_.maximum_capacity_per_household = std::max(1.0, std::isfinite(config_.maximum_capacity_per_household) ? config_.maximum_capacity_per_household : 3.0);
    config_.density_capacity_multiplier_low = std::max(0.1, config_.density_capacity_multiplier_low);
    config_.density_capacity_multiplier_medium = std::max(0.1, config_.density_capacity_multiplier_medium);
    config_.density_capacity_multiplier_high = std::max(0.1, config_.density_capacity_multiplier_high);
    config_.residents_per_unit = std::max(1.0, std::isfinite(config_.residents_per_unit) ? config_.residents_per_unit : 3.0);
    config_.development_pressure_smoothing = clamp01(config_.development_pressure_smoothing, 0.20);
    config_.development_threshold = clamp01(config_.development_threshold, 0.60);
    config_.development_rate = clamp01(config_.development_rate, 0.04);

    for (std::size_t index = 0; index < states_.size(); ++index) {
        auto& state = states_[index];
        state.density_class = static_cast<DensityClass>(index % 3U);
        const auto households = world_.chunks()[index].aggregate().households;
        state.suitability = 1.0;
        state.max_developable_capacity = calculate_max_capacity(index, households, state.suitability);
        state.residential_capacity = std::min(
            state.max_developable_capacity,
            std::max(config_.base_capacity_per_chunk, ceil_to_u64(static_cast<double>(households) * config_.initial_capacity_per_household)));
        refresh_chunk(index);
    }
    refresh_receiving_capacity();
}

double ResidentialHousingSystem::density_multiplier(DensityClass density) const noexcept {
    switch (density) {
    case DensityClass::Medium: return config_.density_capacity_multiplier_medium;
    case DensityClass::High: return config_.density_capacity_multiplier_high;
    case DensityClass::Low:
    default: return config_.density_capacity_multiplier_low;
    }
}

std::uint64_t ResidentialHousingSystem::calculate_max_capacity(
    std::size_t chunk_index,
    std::uint64_t households,
    double suitability) const noexcept {
    const auto land_capacity = static_cast<double>(config_.base_capacity_per_chunk) *
        density_multiplier(states_[chunk_index].density_class) * std::max(0.25, clamp01(suitability, 1.0));
    const auto population_capacity = static_cast<double>(households) * config_.maximum_capacity_per_household;
    return std::max({households, config_.base_capacity_per_chunk, ceil_to_u64(land_capacity), ceil_to_u64(population_capacity)});
}

void ResidentialHousingSystem::refresh_chunk(std::size_t chunk_index) noexcept {
    auto& state = states_[chunk_index];
    state.occupied_units = world_.chunks()[chunk_index].aggregate().households;
    if (!config_.allow_overcrowding && state.residential_capacity < state.occupied_units) {
        state.residential_capacity = state.occupied_units;
    }
    state.vacant_units = state.residential_capacity > state.occupied_units ?
        state.residential_capacity - state.occupied_units : 0;
    state.developed_fraction = state.max_developable_capacity > 0 ?
        std::clamp(static_cast<double>(state.residential_capacity) / static_cast<double>(state.max_developable_capacity), 0.0, 1.0) : 0.0;
}

void ResidentialHousingSystem::refresh_receiving_capacity() noexcept {
    for (std::size_t index = 0; index < states_.size(); ++index) {
        const auto people = static_cast<double>(states_[index].vacant_units) * config_.residents_per_unit;
        receiving_capacity_people_[index] = ceil_to_u64(people);
    }
}

void ResidentialHousingSystem::set_suitability_inputs(std::span<const HousingSuitabilityInput> inputs) {
    if (inputs.size() != suitability_inputs_.size()) return;
    suitability_inputs_.assign(inputs.begin(), inputs.end());
    for (std::size_t index = 0; index < states_.size(); ++index) {
        const auto& input = suitability_inputs_[index];
        const auto terrain = clamp01(input.terrain_suitability, 1.0);
        const auto road = clamp01(input.road_access, 1.0);
        const auto utility = clamp01(input.utility_service, 1.0);
        states_[index].suitability = clamp01(0.40 * terrain + 0.30 * road + 0.30 * utility, 1.0);
        const auto households = world_.chunks()[index].aggregate().households;
        states_[index].max_developable_capacity = std::max(
            states_[index].residential_capacity,
            calculate_max_capacity(index, households, states_[index].suitability));
        refresh_chunk(index);
    }
    refresh_receiving_capacity();
}

bool ResidentialHousingSystem::set_residential_capacity(std::size_t chunk_index, std::uint64_t capacity) {
    if (chunk_index >= states_.size()) return false;
    auto& state = states_[chunk_index];
    state.residential_capacity = std::min(capacity, state.max_developable_capacity);
    if (!config_.allow_overcrowding) state.residential_capacity = std::max(state.residential_capacity, state.occupied_units);
    refresh_chunk(chunk_index);
    refresh_receiving_capacity();
    return true;
}

bool ResidentialHousingSystem::set_density_class(std::size_t chunk_index, DensityClass density) {
    if (chunk_index >= states_.size()) return false;
    states_[chunk_index].density_class = density;
    const auto households = world_.chunks()[chunk_index].aggregate().households;
    states_[chunk_index].max_developable_capacity = std::max(
        states_[chunk_index].residential_capacity,
        calculate_max_capacity(chunk_index, households, states_[chunk_index].suitability));
    refresh_chunk(chunk_index);
    refresh_receiving_capacity();
    return true;
}

HousingTickMetrics ResidentialHousingSystem::update(
    std::uint64_t tick,
    const economy::AggregateEconomy& economy,
    std::span<const simulation::MigrationChunkState> attractiveness,
    std::span<const std::uint64_t> desired_inbound,
    std::span<const std::uint64_t> housing_blocked_inbound) {
    return update(tick, economy, attractiveness, desired_inbound, housing_blocked_inbound, {});
}

HousingTickMetrics ResidentialHousingSystem::update(
    std::uint64_t tick,
    const economy::AggregateEconomy& economy,
    std::span<const simulation::MigrationChunkState> attractiveness,
    std::span<const std::uint64_t> desired_inbound,
    std::span<const std::uint64_t> housing_blocked_inbound,
    std::span<const double> development_permissions) {
    HousingTickMetrics metrics{};
    if (economy.chunks().size() != states_.size() ||
        (!attractiveness.empty() && attractiveness.size() != states_.size()) ||
        (!desired_inbound.empty() && desired_inbound.size() != states_.size()) ||
        (!housing_blocked_inbound.empty() && housing_blocked_inbound.size() != states_.size()) ||
        (!development_permissions.empty() && development_permissions.size() != states_.size())) {
        return metrics;
    }
    const auto have_desired = desired_inbound.size() == states_.size();
    const auto have_blocked = housing_blocked_inbound.size() == states_.size();
    for (std::size_t index = 0; index < states_.size(); ++index) {
        auto& state = states_[index];
        const auto& input = suitability_inputs_[index];
        const auto utility = std::min(clamp01(input.utility_service, 1.0), clamp01(economy.chunks()[index].infrastructure_condition, 1.0));
        state.suitability = clamp01(0.40 * clamp01(input.terrain_suitability, 1.0) +
            0.30 * clamp01(input.road_access, 1.0) + 0.30 * utility, 1.0);
        const auto households = world_.chunks()[index].aggregate().households;
        state.max_developable_capacity = std::max(
            state.residential_capacity,
            calculate_max_capacity(index, households, state.suitability));
        const auto desired = have_desired ? desired_inbound[index] : 0ULL;
        const auto blocked = have_blocked ? housing_blocked_inbound[index] : 0ULL;
        last_desired_inbound_[index] = desired;
        last_housing_blocked_inbound_[index] = blocked;
        const auto demand_units = static_cast<double>(households) + static_cast<double>(desired) / config_.residents_per_unit;
        state.residential_demand = std::max(0.0, demand_units);
        refresh_chunk(index);

        const auto capacity = static_cast<double>(state.residential_capacity);
        const auto max_capacity = static_cast<double>(std::max<std::uint64_t>(1ULL, state.max_developable_capacity));
        const auto occupancy_ratio = capacity > 0.0 ? std::clamp(static_cast<double>(state.occupied_units) / capacity, 0.0, 1.0) :
            state.residential_demand > 0.0 ? 1.0 : 0.0;
        const auto demand_gap = std::clamp((state.residential_demand - capacity) / max_capacity, 0.0, 1.0);
        const auto blocked_signal = std::clamp(static_cast<double>(blocked) /
            static_cast<double>(std::max<std::uint64_t>(1ULL, world_.chunks()[index].aggregate().population)), 0.0, 1.0);
        const auto attractiveness_signal = attractiveness.empty() ? 0.5 : clamp01(attractiveness[index].smoothed_attractiveness, 0.5);
        const auto raw_pressure = std::clamp(0.30 * occupancy_ratio + 0.30 * demand_gap +
            0.25 * blocked_signal + 0.15 * attractiveness_signal, 0.0, 1.0);
        state.development_pressure += (raw_pressure - state.development_pressure) * config_.development_pressure_smoothing;
        metrics.maximum_development_pressure = std::max(metrics.maximum_development_pressure, state.development_pressure);

        const auto development_due = config_.enabled && tick % config_.update_period == 0;
        if (development_due && state.development_pressure > config_.development_threshold &&
            state.residential_capacity < state.max_developable_capacity) {
            const auto headroom = state.max_developable_capacity - state.residential_capacity;
            const auto requested = ceil_to_u64(static_cast<double>(state.max_developable_capacity) * config_.development_rate *
                state.development_pressure * (development_permissions.empty() ? 1.0 :
                    std::clamp(std::isfinite(development_permissions[index]) ? development_permissions[index] : 0.0, 0.0, 1.0)));
            const auto growth = std::min(headroom, std::min<std::uint64_t>(
                config_.maximum_development_units_per_update, std::max<std::uint64_t>(1ULL, requested)));
            state.residential_capacity += growth;
            state.development_update_count += growth > 0 ? 1ULL : 0ULL;
            metrics.capacity_growth += growth;
        }
        refresh_chunk(index);
        ++metrics.chunks_processed;
        metrics.occupied_units += state.occupied_units;
        metrics.vacant_units += state.vacant_units;
        metrics.housing_blocked_population += blocked;
    }
    metrics.updated = config_.enabled && tick % config_.update_period == 0;
    refresh_receiving_capacity();
    return metrics;
}

void ResidentialHousingSystem::sync_after_migration() noexcept {
    for (std::size_t index = 0; index < states_.size(); ++index) refresh_chunk(index);
    refresh_receiving_capacity();
}

ResidentialHousingPersistentState ResidentialHousingSystem::capture_persistent_state() const {
    return {config_, states_, suitability_inputs_, receiving_capacity_people_, last_desired_inbound_, last_housing_blocked_inbound_};
}

bool ResidentialHousingSystem::restore_persistent_state(const ResidentialHousingPersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) {
        if (error != nullptr) *error = message;
        return false;
    };
    const auto count = world_.chunks().size();
    if (state.states.size() != count || state.suitability_inputs.size() != count || state.receiving_capacity_people.size() != count ||
        state.last_desired_inbound.size() != count || state.last_housing_blocked_inbound.size() != count) return fail("housing state size mismatch");
    config_ = state.config;
    states_ = state.states;
    suitability_inputs_ = state.suitability_inputs;
    receiving_capacity_people_ = state.receiving_capacity_people;
    last_desired_inbound_ = state.last_desired_inbound;
    last_housing_blocked_inbound_ = state.last_housing_blocked_inbound;
    return validate_invariants() ? true : fail("restored housing invariant failure");
}

HousingDebugColor ResidentialHousingSystem::debug_color(std::size_t chunk_index) const noexcept {
    if (chunk_index >= states_.size()) return {};
    const auto& state = states_[chunk_index];
    const auto occupancy = state.residential_capacity > 0 ?
        std::clamp(static_cast<double>(state.occupied_units) / static_cast<double>(state.residential_capacity), 0.0, 1.0) : 0.0;
    const auto pressure = clamp01(state.development_pressure);
    const auto vacancy = state.residential_capacity > 0 ?
        std::clamp(static_cast<double>(state.vacant_units) / static_cast<double>(state.residential_capacity), 0.0, 1.0) : 0.0;
    return {std::clamp(0.70 * pressure + 0.30 * occupancy, 0.0, 1.0),
        std::clamp(0.80 * vacancy + 0.20 * (1.0 - pressure), 0.0, 1.0),
        std::clamp(0.35 + 0.65 * state.developed_fraction, 0.0, 1.0)};
}

std::uint64_t ResidentialHousingSystem::state_hash() const noexcept {
    auto hash = 1469598103934665603ULL;
    for (const auto& state : states_) {
        hash = mix(hash, state.residential_capacity);
        hash = mix(hash, state.occupied_units);
        hash = mix(hash, state.vacant_units);
        hash = mix(hash, state.max_developable_capacity);
        hash = mix(hash, double_bits(state.residential_demand));
        hash = mix(hash, double_bits(state.development_pressure));
        hash = mix(hash, double_bits(state.developed_fraction));
        hash = mix(hash, double_bits(state.suitability));
        hash = mix(hash, static_cast<std::uint64_t>(state.density_class));
        hash = mix(hash, state.development_update_count);
    }
    return hash;
}

bool ResidentialHousingSystem::validate_invariants() const noexcept {
    if (states_.size() != world_.chunks().size() || receiving_capacity_people_.size() != states_.size()) return false;
    for (const auto& state : states_) {
        if (state.vacant_units != (state.residential_capacity > state.occupied_units ? state.residential_capacity - state.occupied_units : 0) ||
            state.residential_capacity > state.max_developable_capacity ||
            !std::isfinite(state.residential_demand) || state.residential_demand < 0.0 ||
            !std::isfinite(state.development_pressure) || state.development_pressure < 0.0 || state.development_pressure > 1.0 ||
            !std::isfinite(state.developed_fraction) || state.developed_fraction < 0.0 || state.developed_fraction > 1.0 ||
            !std::isfinite(state.suitability) || state.suitability < 0.0 || state.suitability > 1.0) return false;
    }
    return true;
}

} // namespace metroplex::land_use

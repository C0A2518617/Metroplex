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

std::vector<std::uint64_t> cap_receiving_capacity_to_completed_housing(
    std::span<const std::uint64_t> estimated_people,
    std::span<const std::uint64_t> completed_dwelling_units,
    const world::ChunkWorld& world,
    double residents_per_unit) {
    std::vector<std::uint64_t> result(world.chunks().size(), 0U);
    if (estimated_people.size() != completed_dwelling_units.size() ||
        estimated_people.size() != world.chunks().size()) return result;
    // The regional 20/65/15 age mix needs 0.4 dwellings per resident in
    // estimated_households(). Occupied homes are not spare homes for arrivals.
    const auto household_size = std::isfinite(residents_per_unit) ?
        std::clamp(residents_per_unit, 1.0, 2.5) : 1.0;
    for (std::size_t index = 0; index < result.size(); ++index) {
        const auto occupied = world.chunks()[index].aggregate().households;
        const auto vacant = completed_dwelling_units[index] > occupied ?
            completed_dwelling_units[index] - occupied : 0U;
        const auto authored_spare = ceil_to_u64(std::floor(
            static_cast<double>(vacant) * household_size));
        // An average 2.5 people per vacancy can overfill a small group after
        // age-based household rounding. Bound incoming ages against the
        // all-senior case for the current aggregate. Concurrent outgoing
        // moves can also alter household demand and require separate checks.
        const auto& existing = world.chunks()[index].aggregate();
        auto upper = std::min(estimated_people[index], authored_spare);
        upper = std::min(upper, std::numeric_limits<std::uint64_t>::max() - existing.population);
        upper = std::min(upper, std::numeric_limits<std::uint64_t>::max() - existing.senior_population);
        std::uint64_t lower=0;
        while (lower < upper) {
            const auto middle=lower+(upper-lower)/2U+(upper-lower)%2U;
            auto projected=existing;
            projected.population+=middle;
            projected.senior_population+=middle;
            if (world::estimated_households(projected)<=completed_dwelling_units[index]) lower=middle;
            else upper=middle-1U;
        }
        result[index] = lower;
    }
    return result;
}

std::vector<std::uint64_t> completed_housing_dwelling_units(
    std::span<const std::uint64_t> completed_dwelling_units,
    double residents_per_unit) {
    (void)residents_per_unit;
    return {completed_dwelling_units.begin(), completed_dwelling_units.end()};
}

ResidentialHousingSystem::ResidentialHousingSystem(
    const world::ChunkWorld& world,
    ResidentialHousingConfig config)
    : world_(world), config_(config), states_(world.chunks().size()),
      suitability_inputs_(world.chunks().size()), receiving_capacity_people_(world.chunks().size()),
      last_desired_inbound_(world.chunks().size()), last_housing_blocked_inbound_(world.chunks().size()),
      market_inputs_(world.chunks().size()), construction_batches_(world.chunks().size()) {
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
    config_.construction_duration_ticks = std::max<std::uint32_t>(1U, config_.construction_duration_ticks);
    config_.maximum_construction_units_per_update = std::max<std::uint64_t>(1ULL, config_.maximum_construction_units_per_update);
    config_.initial_price_index = std::clamp(std::isfinite(config_.initial_price_index) ? config_.initial_price_index : 1.0, 0.25, 4.0);
    config_.initial_rent_index = std::clamp(std::isfinite(config_.initial_rent_index) ? config_.initial_rent_index : 1.0, 0.25, 4.0);
    config_.price_smoothing = clamp01(config_.price_smoothing, 0.12);
    config_.rent_smoothing = clamp01(config_.rent_smoothing, 0.10);
    config_.price_demand_sensitivity = clamp01(config_.price_demand_sensitivity, 0.55);
    config_.price_land_value_sensitivity = clamp01(config_.price_land_value_sensitivity, 0.35);
    config_.price_accessibility_sensitivity = clamp01(config_.price_accessibility_sensitivity, 0.20);
    config_.affordability_income_reference = std::max(0.01, std::isfinite(config_.affordability_income_reference) ? config_.affordability_income_reference : 1.0);
    config_.demand_realization_floor = clamp01(config_.demand_realization_floor, 0.25);
    config_.demand_realization_rate = clamp01(config_.demand_realization_rate, 0.20);

    for (std::size_t index = 0; index < states_.size(); ++index) {
        auto& state = states_[index];
        state.density_class = static_cast<DensityClass>(index % 3U);
        const auto households = world_.chunks()[index].aggregate().households;
        state.suitability = 1.0;
        state.max_developable_capacity = calculate_max_capacity(index, households, state.suitability);
        state.residential_capacity = std::min(
            state.max_developable_capacity,
            std::max(config_.base_capacity_per_chunk, ceil_to_u64(static_cast<double>(households) * config_.initial_capacity_per_household)));
        state.housing_price_index = config_.initial_price_index;
        state.rent_index = config_.initial_rent_index;
        state.affordability = 1.0;
        state.demand_realization = 1.0;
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
    const auto households = world_.chunks()[chunk_index].aggregate().households;
    // Existing households remain population/demand even when homes are lost.
    // Count only occupied physical units; never invent dwellings to absorb an
    // age-driven increase in household demand or a demolished building.
    state.occupied_units = std::min(households, state.residential_capacity);
    state.potential_housing_demand = std::max(state.potential_housing_demand,
        static_cast<double>(households));
    state.vacant_units = state.residential_capacity > state.occupied_units ?
        state.residential_capacity - state.occupied_units : 0;
    state.developed_fraction = state.max_developable_capacity > 0 ?
        std::clamp(static_cast<double>(state.residential_capacity) / static_cast<double>(state.max_developable_capacity), 0.0, 1.0) : 0.0;
}

void ResidentialHousingSystem::refresh_receiving_capacity() noexcept {
    for (std::size_t index = 0; index < states_.size(); ++index) {
        const auto occupied = world_.chunks()[index].aggregate().households;
        const auto capacity = states_[index].residential_capacity;
        const auto vacant = capacity > occupied ? capacity - occupied : 0U;
        receiving_capacity_people_[index] = ceil_to_u64(std::floor(
            static_cast<double>(vacant) * std::min(config_.residents_per_unit, 2.5)));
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

void ResidentialHousingSystem::set_market_inputs(std::span<const HousingMarketInput> inputs) {
    if (inputs.size() != market_inputs_.size()) return;
    for (std::size_t index = 0; index < inputs.size(); ++index) {
        market_inputs_[index].residential_land_value = clamp01(inputs[index].residential_land_value, 0.5);
        market_inputs_[index].accessibility = clamp01(inputs[index].accessibility, 0.5);
        market_inputs_[index].civic_outcome = clamp01(inputs[index].civic_outcome, 0.5);
        market_inputs_[index].property_tax_burden = clamp01(inputs[index].property_tax_burden, 0.0);
        market_inputs_[index].water_service_reliability = clamp01(inputs[index].water_service_reliability, 1.0);
        market_inputs_[index].sewage_service_reliability = clamp01(inputs[index].sewage_service_reliability, 1.0);
    }
}

bool ResidentialHousingSystem::set_residential_capacity(std::size_t chunk_index, std::uint64_t capacity) {
    if (chunk_index >= states_.size()) return false;
    assign_residential_capacity(chunk_index, capacity);
    refresh_receiving_capacity();
    return true;
}

bool ResidentialHousingSystem::set_residential_capacities(std::span<const std::uint64_t> capacities) {
    if (capacities.size() != states_.size()) return false;
    for (std::size_t index = 0; index < capacities.size(); ++index) {
        assign_residential_capacity(index, capacities[index]);
    }
    refresh_receiving_capacity();
    return true;
}

void ResidentialHousingSystem::assign_residential_capacity(
    std::size_t chunk_index, std::uint64_t capacity) noexcept {
    auto& state = states_[chunk_index];
    state.residential_capacity = capacity;
    state.max_developable_capacity = std::max(state.max_developable_capacity, capacity);
    refresh_chunk(chunk_index);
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
    if (economy.chunk_count() != states_.size() ||
        (!attractiveness.empty() && attractiveness.size() != states_.size()) ||
        (!desired_inbound.empty() && desired_inbound.size() != states_.size()) ||
        (!housing_blocked_inbound.empty() && housing_blocked_inbound.size() != states_.size()) ||
        (!development_permissions.empty() && development_permissions.size() != states_.size())) {
        return metrics;
    }
    const auto have_desired = desired_inbound.size() == states_.size();
    const auto have_blocked = housing_blocked_inbound.size() == states_.size();
    const auto permission_for = [&](std::size_t index) {
        return development_permissions.empty() ? 1.0 : std::clamp(
            std::isfinite(development_permissions[index]) ? development_permissions[index] : 0.0, 0.0, 1.0);
    };
    for (std::size_t index = 0; index < states_.size(); ++index) {
        auto& batches = construction_batches_[index];
        std::uint64_t completed = 0;
        for (auto batch = batches.begin(); batch != batches.end();) {
            if (batch->completion_tick > tick) { ++batch; continue; }
            if (batch->units > std::numeric_limits<std::uint64_t>::max() - states_[index].residential_capacity) {
                batch->units = std::numeric_limits<std::uint64_t>::max() - states_[index].residential_capacity;
            }
            const auto required_capacity = states_[index].residential_capacity + batch->units;
            states_[index].max_developable_capacity = std::max(states_[index].max_developable_capacity, required_capacity);
            const auto growth = batch->units;
            states_[index].residential_capacity += growth;
            completed += growth;
            batch = batches.erase(batch);
        }
        metrics.capacity_growth += completed;
        states_[index].construction_completed_units += completed;
        states_[index].housing_under_construction = 0;
        for (const auto& batch : batches) states_[index].housing_under_construction += batch.units;
    }
    const auto due = config_.enabled && config_.update_period > 0U && tick % config_.update_period == 0U;
    for (std::size_t index = 0; index < states_.size(); ++index) {
        auto& state = states_[index];
        const auto& input = suitability_inputs_[index];
        const auto utility = std::min(clamp01(input.utility_service, 1.0), clamp01(economy.chunk_at(index).infrastructure_condition, 1.0));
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
        state.potential_housing_demand = std::max(0.0, demand_units);
        const auto& market = market_inputs_[index];
        const auto utility_reliability = std::sqrt(std::clamp(market.water_service_reliability * market.sewage_service_reliability, 0.0, 1.0));
        const auto utility_penalty = 1.0 - utility_reliability;
        const auto economy_income = index < economy.chunk_count() ? economy.chunk_at(index).household_income : 0.0;
        const auto income_per_household = households > 0U ? economy_income / static_cast<double>(households) : 1.0;
        const auto vacancy_before = state.residential_capacity > 0U ?
            static_cast<double>(state.vacant_units) / static_cast<double>(state.residential_capacity) : 0.0;
        const auto demand_gap = state.max_developable_capacity > 0U ?
            std::clamp((state.potential_housing_demand - static_cast<double>(state.residential_capacity)) /
                static_cast<double>(state.max_developable_capacity), 0.0, 1.0) : 0.0;
        const auto price_target = std::clamp(0.65 + config_.price_land_value_sensitivity * market.residential_land_value +
            config_.price_accessibility_sensitivity * market.accessibility + config_.price_demand_sensitivity * demand_gap -
            0.25 * vacancy_before + 0.10 * market.civic_outcome - 0.18 * market.property_tax_burden - 0.12 * utility_penalty, 0.25, 4.0);
        state.housing_price_index += (price_target - state.housing_price_index) * config_.price_smoothing;
        const auto rent_target = std::clamp(0.45 + 0.70 * state.housing_price_index + 0.10 * market.civic_outcome + 0.08 * market.property_tax_burden + 0.05 * utility_penalty, 0.25, 4.0);
        state.rent_index += (rent_target - state.rent_index) * config_.rent_smoothing;
        state.affordability = std::clamp(income_per_household /
            std::max(0.01, state.rent_index * config_.affordability_income_reference), 0.0, 1.0);
        const auto demand_realization_target = std::clamp(config_.demand_realization_floor +
            (1.0 - config_.demand_realization_floor) * state.affordability, 0.0, 1.0);
        state.demand_realization += (demand_realization_target - state.demand_realization) * config_.demand_realization_rate;
        state.residential_demand = state.potential_housing_demand * state.demand_realization;
        refresh_chunk(index);

        const auto capacity = static_cast<double>(state.residential_capacity);
        const auto max_capacity = static_cast<double>(std::max<std::uint64_t>(1ULL, state.max_developable_capacity));
        const auto occupancy_ratio = capacity > 0.0 ? std::clamp(static_cast<double>(state.occupied_units) / capacity, 0.0, 1.0) :
            state.residential_demand > 0.0 ? 1.0 : 0.0;
        const auto realized_gap = std::clamp((state.residential_demand - capacity) / max_capacity, 0.0, 1.0);
        const auto potential_gap = std::clamp((state.potential_housing_demand - capacity) / max_capacity, 0.0, 1.0);
        const auto blocked_signal = std::clamp(static_cast<double>(blocked) /
            static_cast<double>(std::max<std::uint64_t>(1ULL, world_.chunks()[index].aggregate().population)), 0.0, 1.0);
        const auto attractiveness_signal = attractiveness.empty() ? 0.5 : clamp01(attractiveness[index].smoothed_attractiveness, 0.5);
        const auto raw_pressure = std::clamp(0.30 * occupancy_ratio + 0.30 * potential_gap +
            0.15 * realized_gap + 0.15 * blocked_signal + 0.10 * attractiveness_signal, 0.0, 1.0);
        state.potential_development_pressure += (raw_pressure - state.potential_development_pressure) * config_.development_pressure_smoothing;
        const auto permission = permission_for(index);
        state.realized_development_pressure = state.potential_development_pressure * permission;
        const auto utility_block = state.potential_development_pressure * utility_penalty;
        state.blocked_by_water = state.potential_development_pressure * (1.0 - market.water_service_reliability);
        state.blocked_by_sewage = state.potential_development_pressure * (1.0 - market.sewage_service_reliability);
        state.blocked_development_pressure = std::clamp(state.potential_development_pressure * (1.0 - permission) + utility_block * permission, 0.0, 1.0);
        state.development_pressure = state.realized_development_pressure;
        metrics.maximum_development_pressure = std::max(metrics.maximum_development_pressure, state.potential_development_pressure);

        if (due && state.realized_development_pressure > config_.development_threshold &&
            state.residential_capacity + state.housing_under_construction < state.max_developable_capacity) {
            const auto headroom = state.max_developable_capacity - state.residential_capacity - state.housing_under_construction;
            const auto requested = ceil_to_u64(static_cast<double>(state.max_developable_capacity) * config_.development_rate *
                state.realized_development_pressure);
            const auto starts = std::min(headroom, std::min(config_.maximum_development_units_per_update,
                std::min(config_.maximum_construction_units_per_update, std::max<std::uint64_t>(1ULL, requested))));
            if (starts > 0U) {
                const auto completion_tick = tick > std::numeric_limits<std::uint64_t>::max() - config_.construction_duration_ticks ?
                    std::numeric_limits<std::uint64_t>::max() : tick + config_.construction_duration_ticks;
                construction_batches_[index].push_back({starts, completion_tick});
                state.housing_under_construction += starts;
                state.construction_started_units += starts;
                ++state.development_update_count;
            }
        }
        refresh_chunk(index);
        ++metrics.chunks_processed;
        metrics.occupied_units += state.occupied_units;
        metrics.vacant_units += state.vacant_units;
        metrics.housing_blocked_population += blocked;
    }
    metrics.updated = due;
    has_update_tick_ = true;
    last_update_tick_ = tick;
    refresh_receiving_capacity();
    return metrics;
}

void ResidentialHousingSystem::sync_after_migration() noexcept {
    for (std::size_t index = 0; index < states_.size(); ++index) refresh_chunk(index);
    refresh_receiving_capacity();
}

ResidentialHousingPersistentState ResidentialHousingSystem::capture_persistent_state() const {
    return {config_, states_, suitability_inputs_, receiving_capacity_people_, last_desired_inbound_, last_housing_blocked_inbound_,
        market_inputs_, construction_batches_, last_update_tick_, has_update_tick_};
}

bool ResidentialHousingSystem::restore_persistent_state(const ResidentialHousingPersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) {
        if (error != nullptr) *error = message;
        return false;
    };
    const auto count = world_.chunks().size();
    if (state.states.size() != count || state.suitability_inputs.size() != count || state.receiving_capacity_people.size() != count ||
        state.last_desired_inbound.size() != count || state.last_housing_blocked_inbound.size() != count || state.market_inputs.size() != count ||
        state.construction_batches.size() != count) return fail("housing state size mismatch");
    config_ = state.config;
    states_ = state.states;
    suitability_inputs_ = state.suitability_inputs;
    receiving_capacity_people_ = state.receiving_capacity_people;
    last_desired_inbound_ = state.last_desired_inbound;
    last_housing_blocked_inbound_ = state.last_housing_blocked_inbound;
    market_inputs_ = state.market_inputs;
    construction_batches_ = state.construction_batches;
    last_update_tick_ = state.last_update_tick;
    has_update_tick_ = state.has_update_tick;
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
        hash = mix(hash, double_bits(state.potential_housing_demand));
        hash = mix(hash, double_bits(state.demand_realization));
        hash = mix(hash, double_bits(state.housing_price_index));
        hash = mix(hash, double_bits(state.rent_index));
        hash = mix(hash, double_bits(state.affordability));
        hash = mix(hash, double_bits(state.potential_development_pressure));
        hash = mix(hash, double_bits(state.realized_development_pressure));
        hash = mix(hash, double_bits(state.blocked_development_pressure));
        hash = mix(hash, double_bits(state.blocked_by_water));
        hash = mix(hash, double_bits(state.blocked_by_sewage));
        hash = mix(hash, double_bits(state.development_pressure));
        hash = mix(hash, state.housing_under_construction);
        hash = mix(hash, state.construction_started_units);
        hash = mix(hash, state.construction_completed_units);
        hash = mix(hash, double_bits(state.developed_fraction));
        hash = mix(hash, double_bits(state.suitability));
        hash = mix(hash, static_cast<std::uint64_t>(state.density_class));
        hash = mix(hash, state.development_update_count);
    }
    hash = mix(hash, has_update_tick_ ? 1U : 0U);
    hash = mix(hash, last_update_tick_);
    for (const auto& input : market_inputs_) {
        hash = mix(hash, double_bits(input.residential_land_value));
        hash = mix(hash, double_bits(input.accessibility));
        hash = mix(hash, double_bits(input.civic_outcome));
        hash = mix(hash, double_bits(input.property_tax_burden));
        hash = mix(hash, double_bits(input.water_service_reliability));
        hash = mix(hash, double_bits(input.sewage_service_reliability));
    }
    for (const auto& batches : construction_batches_) {
        hash = mix(hash, static_cast<std::uint64_t>(batches.size()));
        for (const auto& batch : batches) {
            hash = mix(hash, batch.units);
            hash = mix(hash, batch.completion_tick);
        }
    }
    return hash;
}

bool ResidentialHousingSystem::validate_invariants() const noexcept {
    if (states_.size() != world_.chunks().size() || receiving_capacity_people_.size() != states_.size() ||
        suitability_inputs_.size() != states_.size() || market_inputs_.size() != states_.size() || construction_batches_.size() != states_.size()) return false;
    for (std::size_t index = 0; index < states_.size(); ++index) {
        const auto& state = states_[index];
        if (state.occupied_units > state.residential_capacity ||
            state.vacant_units != state.residential_capacity - state.occupied_units ||
            state.residential_capacity > state.max_developable_capacity ||
            !std::isfinite(state.residential_demand) || state.residential_demand < 0.0 ||
            !std::isfinite(state.potential_housing_demand) || state.potential_housing_demand < 0.0 ||
            !std::isfinite(state.demand_realization) || state.demand_realization < 0.0 || state.demand_realization > 1.0 ||
            !std::isfinite(state.housing_price_index) || state.housing_price_index < 0.25 || state.housing_price_index > 4.0 ||
            !std::isfinite(state.rent_index) || state.rent_index < 0.25 || state.rent_index > 4.0 ||
            !std::isfinite(state.affordability) || state.affordability < 0.0 || state.affordability > 1.0 ||
            !std::isfinite(state.potential_development_pressure) || state.potential_development_pressure < 0.0 || state.potential_development_pressure > 1.0 ||
            !std::isfinite(state.realized_development_pressure) || state.realized_development_pressure < 0.0 || state.realized_development_pressure > 1.0 ||
            !std::isfinite(state.blocked_development_pressure) || state.blocked_development_pressure < 0.0 || state.blocked_development_pressure > 1.0 ||
            !std::isfinite(state.blocked_by_water) || state.blocked_by_water < 0.0 || state.blocked_by_water > 1.0 ||
            !std::isfinite(state.blocked_by_sewage) || state.blocked_by_sewage < 0.0 || state.blocked_by_sewage > 1.0 ||
            !std::isfinite(state.development_pressure) || state.development_pressure < 0.0 || state.development_pressure > 1.0 ||
            !std::isfinite(state.developed_fraction) || state.developed_fraction < 0.0 || state.developed_fraction > 1.0 ||
            !std::isfinite(state.suitability) || state.suitability < 0.0 || state.suitability > 1.0) return false;
        std::uint64_t pending = 0;
        for (const auto& batch : construction_batches_[index]) {
            if (batch.units == 0U || (has_update_tick_ && batch.completion_tick < last_update_tick_)) return false;
            if (std::numeric_limits<std::uint64_t>::max() - pending < batch.units) return false;
            pending += batch.units;
        }
        if (pending != state.housing_under_construction) return false;
        for (const auto value : {market_inputs_[index].residential_land_value, market_inputs_[index].accessibility, market_inputs_[index].civic_outcome, market_inputs_[index].property_tax_burden, market_inputs_[index].water_service_reliability, market_inputs_[index].sewage_service_reliability}) {
            if (!std::isfinite(value) || value < 0.0 || value > 1.0) return false;
        }
    }
    return true;
}

} // namespace metroplex::land_use

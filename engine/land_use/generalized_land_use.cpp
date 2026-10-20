#include "engine/land_use/generalized_land_use.h"
#include "engine/land_use/land_value.h"
#include "engine/land_use/zoning.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <chrono>
#include <limits>

namespace metroplex::land_use {
namespace {

double clamp01(double value, double fallback = 0.0) noexcept { return std::isfinite(value) ? std::clamp(value, 0.0, 1.0) : fallback; }

std::uint64_t splitmix64(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

} // namespace

double LandUseComposition::total() const noexcept {
    double total = 0.0;
    for (const auto share : shares) total += share;
    return total;
}

double LandUseComposition::undeveloped() const noexcept { return std::max(0.0, 1.0 - total()); }

bool LandUseComposition::is_mixed(double minimum_share) const noexcept {
    return (*this)[LandUseComponent::Residential] >= minimum_share &&
        (*this)[LandUseComponent::Commercial] >= minimum_share;
}

void LandUseComposition::normalize(double maximum_total) noexcept {
    maximum_total = clamp01(maximum_total);
    for (auto& share : shares) share = std::isfinite(share) ? std::max(0.0, share) : 0.0;
    const auto sum = total();
    if (sum > maximum_total && sum > 0.0) {
        const auto scale = maximum_total / sum;
        for (auto& share : shares) share *= scale;
    }
}

GeneralizedLandUseSystem::GeneralizedLandUseSystem(
    const world::ChunkWorld& world,
    const ResidentialHousingSystem& housing,
    const economy::AggregateEconomy& economy,
    GeneralizedLandUseConfig config)
    : world_(world), housing_(housing), economy_(economy), config_(config),
      states_(world.chunks().size()), suitability_inputs_(world.chunks().size()), logistics_inputs_(world.chunks().size()), dirty_chunks_(world.chunks().size(), 1U) {
    config_.max_developable_fraction = clamp01(config_.max_developable_fraction);
    config_.development_rate = clamp01(config_.development_rate);
    config_.conversion_rate = clamp01(config_.conversion_rate);
    config_.redevelopment_hysteresis = clamp01(config_.redevelopment_hysteresis);
    config_.redevelopment_transition_cost = clamp01(config_.redevelopment_transition_cost, 0.35);
    config_.pressure_smoothing = clamp01(config_.pressure_smoothing);
    config_.land_value_density_rate = clamp01(config_.land_value_density_rate);
    config_.commercial_space_per_job = std::max(0.10, std::isfinite(config_.commercial_space_per_job) ? config_.commercial_space_per_job : 1.0);
    config_.industrial_space_per_job = std::max(0.10, std::isfinite(config_.industrial_space_per_job) ? config_.industrial_space_per_job : 1.25);
    config_.office_space_per_job = std::max(0.10, std::isfinite(config_.office_space_per_job) ? config_.office_space_per_job : 1.40);
    config_.property_demand_employment_factor = clamp01(config_.property_demand_employment_factor, 0.20);
    config_.property_rent_smoothing = clamp01(config_.property_rent_smoothing, 0.10);
    config_.property_rent_demand_sensitivity = clamp01(config_.property_rent_demand_sensitivity, 0.60);
    config_.property_rent_land_value_sensitivity = clamp01(config_.property_rent_land_value_sensitivity, 0.25);
    config_.property_rent_accessibility_sensitivity = clamp01(config_.property_rent_accessibility_sensitivity, 0.15);
    config_.property_affordability_floor = clamp01(config_.property_affordability_floor, 0.20);
    config_.property_development_threshold = clamp01(config_.property_development_threshold, 0.25);
    config_.property_development_rate = clamp01(config_.property_development_rate, 0.08);
    config_.maximum_property_capacity_per_update = std::max(1.0, std::isfinite(config_.maximum_property_capacity_per_update) ? config_.maximum_property_capacity_per_update : 128.0);
    config_.property_construction_duration_ticks = std::max<std::uint32_t>(1U, config_.property_construction_duration_ticks);
    config_.commercial_density_multiplier = std::max(0.1, std::isfinite(config_.commercial_density_multiplier) ? config_.commercial_density_multiplier : 1.0);
    config_.industrial_density_multiplier = std::max(0.1, std::isfinite(config_.industrial_density_multiplier) ? config_.industrial_density_multiplier : 1.0);
    config_.office_density_multiplier = std::max(0.1, std::isfinite(config_.office_density_multiplier) ? config_.office_density_multiplier : 1.25);
    for (std::size_t index = 0; index < states_.size(); ++index) {
        auto& state = states_[index];
        const auto noise = static_cast<double>(splitmix64(config_.seed ^ static_cast<std::uint64_t>(index)) & 0xFFFFU) / 65535.0;
        state.desired.shares = {0.50 + noise * 0.18, 0.13 + (1.0 - noise) * 0.08,
            0.18 + noise * 0.08, config_.civic_reserve_share, 0.06 + noise * 0.04};
        state.desired.normalize(config_.max_developable_fraction);
        state.existing = state.desired;
        state.max_developable_fraction = config_.max_developable_fraction;
        state.suitability = 1.0;
        // Synthetic initial stock belongs only to constructor fixtures. A later
        // explicit completed-building capacity of zero must remain authoritative.
        const auto scale = density_multiplier(housing_.chunks()[index].density_class) *
            state.suitability * state.land_value_density_feedback;
        state.commercial.floor_space = static_cast<double>(config_.base_non_residential_capacity_per_chunk) *
            state.existing[LandUseComponent::Commercial] * scale * config_.commercial_density_multiplier;
        state.industrial.floor_space = static_cast<double>(config_.base_non_residential_capacity_per_chunk) * 0.85 *
            state.existing[LandUseComponent::Industrial] * scale * config_.industrial_density_multiplier;
        state.office.floor_space = static_cast<double>(config_.base_non_residential_capacity_per_chunk) * 0.90 *
            state.existing[LandUseComponent::Office] * scale * config_.office_density_multiplier;
        refresh_capacity(index);
        state.commercial.floor_space = state.capacity[static_cast<std::size_t>(LandUseComponent::Commercial)];
        state.industrial.floor_space = state.capacity[static_cast<std::size_t>(LandUseComponent::Industrial)];
        state.office.floor_space = state.capacity[static_cast<std::size_t>(LandUseComponent::Office)];
        state.commercial.vacant_space = state.commercial.floor_space;
        state.industrial.vacant_space = state.industrial.floor_space;
        state.office.vacant_space = state.office.floor_space;
    }
}

double GeneralizedLandUseSystem::density_multiplier(DensityClass density) const noexcept {
    switch (density) {
    case DensityClass::Low: return 0.75;
    case DensityClass::Medium: return 1.50;
    case DensityClass::High: return 3.00;
    }
    return 1.0;
}

double GeneralizedLandUseSystem::pressure_signal(std::size_t chunk_index, LandUseComponent component) const noexcept {
    if (chunk_index >= states_.size() || chunk_index >= economy_.chunk_count()) return 0.0;
    const auto& state = states_[chunk_index];
    switch (component) {
    case LandUseComponent::Residential:
        return clamp01(housing_.chunks()[chunk_index].development_pressure);
    case LandUseComponent::Commercial: {
        return clamp01(state.commercial.potential_development_pressure);
    }
    case LandUseComponent::Industrial: {
        return clamp01(state.industrial.potential_development_pressure);
    }
    case LandUseComponent::Office: {
        return clamp01(state.office.potential_development_pressure);
    }
    case LandUseComponent::Civic:
        return clamp01(config_.civic_reserve_share + 0.10 * state.suitability);
    }
    return 0.0;
}

void GeneralizedLandUseSystem::refresh_capacity(std::size_t chunk_index) noexcept {
    auto& state = states_[chunk_index];
    const auto& housing_state = housing_.chunks()[chunk_index];
    state.capacity[static_cast<std::size_t>(LandUseComponent::Residential)] =
        static_cast<double>(housing_state.residential_capacity);
    const auto scale = density_multiplier(housing_state.density_class) * state.suitability * state.land_value_density_feedback;
    state.capacity[static_cast<std::size_t>(LandUseComponent::Commercial)] = std::max(0.0, state.commercial.floor_space);
    state.capacity[static_cast<std::size_t>(LandUseComponent::Industrial)] = std::max(0.0, state.industrial.floor_space);
    state.capacity[static_cast<std::size_t>(LandUseComponent::Office)] = std::max(0.0, state.office.floor_space);
    state.capacity[static_cast<std::size_t>(LandUseComponent::Civic)] =
        static_cast<double>(config_.base_non_residential_capacity_per_chunk) * 0.25 * state.existing[LandUseComponent::Civic] * scale;
    state.occupied[static_cast<std::size_t>(LandUseComponent::Residential)] = static_cast<double>(housing_state.occupied_units);
    state.occupied[static_cast<std::size_t>(LandUseComponent::Commercial)] = std::clamp(state.commercial.occupied_space, 0.0, state.capacity[static_cast<std::size_t>(LandUseComponent::Commercial)]);
    state.occupied[static_cast<std::size_t>(LandUseComponent::Industrial)] = std::clamp(state.industrial.occupied_space, 0.0, state.capacity[static_cast<std::size_t>(LandUseComponent::Industrial)]);
    state.commercial.vacant_space = std::max(0.0, state.commercial.floor_space - state.commercial.occupied_space);
    state.industrial.vacant_space = std::max(0.0, state.industrial.floor_space - state.industrial.occupied_space);
    state.occupied[static_cast<std::size_t>(LandUseComponent::Office)] = std::clamp(state.office.occupied_space, 0.0, state.capacity[static_cast<std::size_t>(LandUseComponent::Office)]);
    state.office.vacant_space = std::max(0.0, state.office.floor_space - state.office.occupied_space);
    state.occupied[static_cast<std::size_t>(LandUseComponent::Civic)] = 0.0;
    state.developed_fraction = std::min(state.max_developable_fraction, state.existing.total());
}

void GeneralizedLandUseSystem::set_suitability_inputs(std::span<const LandUseSuitabilityInput> inputs) {
    const auto count = std::min(inputs.size(), suitability_inputs_.size());
    for (std::size_t index = 0; index < count; ++index) {
        suitability_inputs_[index] = inputs[index];
        states_[index].suitability = clamp01(inputs[index].terrain_suitability) * clamp01(inputs[index].road_access) *
            (1.0 - clamp01(inputs[index].structural_exclusion));
        states_[index].max_developable_fraction = config_.max_developable_fraction * states_[index].suitability;
        states_[index].desired.normalize(states_[index].max_developable_fraction);
        states_[index].existing.normalize(states_[index].max_developable_fraction);
        refresh_capacity(index);
        dirty_chunks_[index] = 1U;
    }
}

void GeneralizedLandUseSystem::set_logistics_inputs(std::span<const LandUseLogisticsInput> inputs) {
    const auto count = std::min(inputs.size(), logistics_inputs_.size());
    for (std::size_t index = 0; index < count; ++index) {
        logistics_inputs_[index].industrial_logistics_accessibility = clamp01(inputs[index].industrial_logistics_accessibility, 1.0);
        logistics_inputs_[index].commercial_goods_accessibility = clamp01(inputs[index].commercial_goods_accessibility, 1.0);
        logistics_inputs_[index].freight_cost_modifier = std::clamp(
            std::isfinite(inputs[index].freight_cost_modifier) ? inputs[index].freight_cost_modifier : 1.0, 0.25, 4.0);
        logistics_inputs_[index].commercial_tax_burden = clamp01(inputs[index].commercial_tax_burden, 0.0);
        logistics_inputs_[index].industrial_tax_burden = clamp01(inputs[index].industrial_tax_burden, 0.0);
        logistics_inputs_[index].office_tax_burden = clamp01(inputs[index].office_tax_burden, 0.0);
        logistics_inputs_[index].commercial_water_reliability = clamp01(inputs[index].commercial_water_reliability, 1.0);
        logistics_inputs_[index].commercial_sewage_reliability = clamp01(inputs[index].commercial_sewage_reliability, 1.0);
        logistics_inputs_[index].industrial_water_reliability = clamp01(inputs[index].industrial_water_reliability, 1.0);
        logistics_inputs_[index].industrial_sewage_reliability = clamp01(inputs[index].industrial_sewage_reliability, 1.0);
        logistics_inputs_[index].office_water_reliability = clamp01(inputs[index].office_water_reliability, 1.0);
        logistics_inputs_[index].office_sewage_reliability = clamp01(inputs[index].office_sewage_reliability, 1.0);
        logistics_inputs_[index].office_accessibility = clamp01(inputs[index].office_accessibility, 1.0);
        dirty_chunks_[index] = 1U;
    }
}

bool GeneralizedLandUseSystem::set_composition(std::size_t chunk_index, LandUseComposition composition) {
    if (chunk_index >= states_.size()) return false;
    composition.normalize(states_[chunk_index].max_developable_fraction);
    states_[chunk_index].desired = composition;
    states_[chunk_index].existing.normalize(states_[chunk_index].max_developable_fraction);
    dirty_chunks_[chunk_index] = 1U;
    return true;
}

bool GeneralizedLandUseSystem::set_built_capacity(std::size_t chunk_index, LandUseComponent component, double capacity) {
    if (chunk_index >= states_.size() || (component != LandUseComponent::Commercial && component != LandUseComponent::Industrial && component != LandUseComponent::Office) ||
        !std::isfinite(capacity) || capacity < 0.0) return false;
    auto& state = states_[chunk_index];
    auto& property = component == LandUseComponent::Commercial ? state.commercial :
        component == LandUseComponent::Industrial ? state.industrial : state.office;
    property.floor_space = capacity;
    const auto space_per_job = component == LandUseComponent::Commercial ? config_.commercial_space_per_job :
        component == LandUseComponent::Industrial ? config_.industrial_space_per_job : config_.office_space_per_job;
    property.realized_employment = std::min(property.realized_employment,
        property.floor_space / std::max(0.10, space_per_job));
    property.occupied_space = std::min(property.occupied_space, property.floor_space);
    property.vacant_space = std::max(0.0, property.floor_space - property.occupied_space);
    const auto current = state.existing[component];
    const auto target = std::max(current, capacity > 0.0 ? std::min(state.max_developable_fraction, current + 0.01) : current);
    state.existing[component] = target;
    state.existing.normalize(state.max_developable_fraction);
    refresh_capacity(chunk_index);
    dirty_chunks_[chunk_index] = 1U;
    return true;
}

void GeneralizedLandUseSystem::complete_property_construction(
    std::uint64_t tick, GeneralizedLandUseTickMetrics&) noexcept {
    for (auto batch = construction_batches_.begin(); batch != construction_batches_.end();) {
        if (batch->completion_tick > tick || batch->chunk_index >= states_.size() ||
            (batch->component != LandUseComponent::Commercial && batch->component != LandUseComponent::Industrial && batch->component != LandUseComponent::Office)) {
            ++batch;
            continue;
        }
        auto& state = states_[batch->chunk_index];
        auto& property = batch->component == LandUseComponent::Commercial ? state.commercial :
            batch->component == LandUseComponent::Industrial ? state.industrial : state.office;
        property.floor_space = std::max(0.0, property.floor_space + batch->capacity);
        property.under_construction = std::max(0.0, property.under_construction - batch->capacity);
        property.construction_completed_units += static_cast<std::uint64_t>(std::ceil(batch->capacity));
        refresh_capacity(batch->chunk_index);
        batch = construction_batches_.erase(batch);
    }
}

void GeneralizedLandUseSystem::update_property_market(
    std::size_t chunk_index, std::uint64_t, const ZoningChunkPolicy& policy) noexcept {
    auto& state = states_[chunk_index];
    const auto& economy_state = economy_.chunk_at(chunk_index);
    const auto update = [&](LandUseComponent component, PropertyMarketState& property, economy::Sector sector_kind,
        double space_per_job, double accessibility, double density_multiplier) {
        const auto& sector = economy_state.sectors[static_cast<std::size_t>(sector_kind)];
        const auto allowed = clamp01(policy.allowed_fraction[static_cast<std::size_t>(component)]);
        const auto land_value = land_value_ == nullptr ? 0.5 : land_value_->value(chunk_index,
            component == LandUseComponent::Commercial ? LandValueUse::Commercial :
            component == LandUseComponent::Industrial ? LandValueUse::Industrial : LandValueUse::Office);
        // Physical job capacity is zero before the first office is built, but
        // AggregateEconomy already publishes a capacity-independent office
        // demand index. Convert that latent demand into prospective jobs so an
        // office-zoned district can issue its first permit instead of waiting
        // for an office building that the same zero-capacity signal prevents.
        const auto latent_office_jobs = static_cast<double>(
            world_.chunks()[chunk_index].aggregate().working_age_population) *
            economy_.config().office_job_share * economy_state.office_demand;
        const auto desired_jobs = component == LandUseComponent::Office ?
            std::max({0.0, economy_state.office_jobs_available,
                latent_office_jobs}) :
            std::max(0.0, sector.employment +
                std::max(0.0, sector.unmet_demand) * config_.property_demand_employment_factor +
                std::max(0.0, sector.demand - sector.employment) * 0.10);
        property.desired_employment = desired_jobs;
        property.property_demand = desired_jobs * space_per_job;
        property.vacant_space = std::max(0.0, property.floor_space - property.occupied_space);
        const auto vacancy = property.floor_space > 1.0e-9 ? clamp01(property.vacant_space / property.floor_space) : 0.0;
        const auto shortage = clamp01((property.property_demand - property.floor_space) /
            std::max(1.0, property.property_demand));
        const auto& logistics = logistics_inputs_[chunk_index];
        const auto logistics_accessibility = component == LandUseComponent::Commercial ?
            logistics.commercial_goods_accessibility : component == LandUseComponent::Industrial ?
            logistics.industrial_logistics_accessibility : logistics.office_accessibility;
        const auto freight_cost_modifier = component == LandUseComponent::Industrial ? logistics.freight_cost_modifier : 1.0;
        const auto tax_burden = component == LandUseComponent::Commercial ? logistics.commercial_tax_burden :
            component == LandUseComponent::Industrial ? logistics.industrial_tax_burden : logistics.office_tax_burden;
        const auto water_reliability = component == LandUseComponent::Commercial ? logistics.commercial_water_reliability :
            component == LandUseComponent::Industrial ? logistics.industrial_water_reliability : logistics.office_water_reliability;
        const auto sewage_reliability = component == LandUseComponent::Commercial ? logistics.commercial_sewage_reliability :
            component == LandUseComponent::Industrial ? logistics.industrial_sewage_reliability : logistics.office_sewage_reliability;
        const auto utility_reliability = std::sqrt(std::clamp(water_reliability * sewage_reliability, 0.0, 1.0));
        const auto utility_penalty = 1.0 - utility_reliability;
        const auto productivity = clamp01((0.50 + 0.50 * sector.effective_productivity) * logistics_accessibility / freight_cost_modifier, 0.50);
        const auto rent_target = std::clamp(0.55 + config_.property_rent_demand_sensitivity * shortage +
            config_.property_rent_land_value_sensitivity * land_value +
            config_.property_rent_accessibility_sensitivity * clamp01(accessibility, 0.5) +
            0.10 * productivity - 0.25 * vacancy - 0.16 * tax_burden, 0.25, 4.0);
        property.rent_index += (rent_target - property.rent_index) * config_.property_rent_smoothing;
        const auto affordability = clamp01((config_.property_affordability_floor + productivity * 0.80) /
            std::max(0.25, property.rent_index), config_.property_affordability_floor);
        property.occupancy_feasibility = property.property_demand > 1.0e-9 ?
            clamp01(property.floor_space / property.property_demand) * affordability : 1.0;
        property.realized_employment = std::min(property.desired_employment,
            property.floor_space / space_per_job * affordability * logistics_accessibility * (1.0 - 0.18 * tax_burden) * (0.35 + 0.65 * utility_reliability));
        property.occupied_space = std::clamp(property.realized_employment * space_per_job, 0.0, property.floor_space);
        property.vacant_space = std::max(0.0, property.floor_space - property.occupied_space);
        property.unmet_property_demand = std::max(0.0, property.property_demand - property.floor_space);
        const auto economic_signal = clamp01(0.55 * productivity + 0.45 * clamp01(
            sector.demand / std::max(1.0, sector.demand + sector.inventory + 1.0), 0.5), 0.5);
        const auto raw_pressure = clamp01(0.35 * shortage + 0.20 * (1.0 - vacancy) +
            0.15 * clamp01(land_value, 0.5) + 0.15 * clamp01(accessibility, 0.5) + 0.15 * economic_signal);
        property.potential_development_pressure += (raw_pressure - property.potential_development_pressure) * config_.pressure_smoothing;
        property.permitted_density = allowed * density_multiplier;
        property.realized_development_pressure = property.potential_development_pressure * allowed;
        property.blocked_by_water = property.potential_development_pressure * (1.0 - water_reliability);
        property.blocked_by_sewage = property.potential_development_pressure * (1.0 - sewage_reliability);
        property.blocked_development_pressure = std::clamp(property.potential_development_pressure * (1.0 - allowed) +
            property.potential_development_pressure * utility_penalty * allowed, 0.0, 1.0);
    };
    double commercial_accessibility = 0.5;
    double industrial_accessibility = 0.5;
    double office_accessibility = 0.5;
    if (land_value_ != nullptr && chunk_index < land_value_->external_inputs().size()) {
        const auto& input = land_value_->external_inputs()[chunk_index];
        commercial_accessibility = input.customer_accessibility;
        industrial_accessibility = input.freight_accessibility;
        office_accessibility = input.office_accessibility;
    }
    update(LandUseComponent::Commercial, state.commercial, economy::Sector::Services,
        config_.commercial_space_per_job, commercial_accessibility, config_.commercial_density_multiplier);
    update(LandUseComponent::Industrial, state.industrial, economy::Sector::Manufacturing,
        config_.industrial_space_per_job, industrial_accessibility, config_.industrial_density_multiplier);
    update(LandUseComponent::Office, state.office, economy::Sector::Services,
        config_.office_space_per_job, office_accessibility, config_.office_density_multiplier);
    state.occupied[static_cast<std::size_t>(LandUseComponent::Commercial)] = state.commercial.occupied_space;
    state.occupied[static_cast<std::size_t>(LandUseComponent::Industrial)] = state.industrial.occupied_space;
    state.occupied[static_cast<std::size_t>(LandUseComponent::Office)] = state.office.occupied_space;
}

void GeneralizedLandUseSystem::start_property_construction(
    std::size_t chunk_index, LandUseComponent component, std::uint64_t tick) noexcept {
    if (component != LandUseComponent::Commercial && component != LandUseComponent::Industrial && component != LandUseComponent::Office) return;
    auto& state = states_[chunk_index];
    auto& property = component == LandUseComponent::Commercial ? state.commercial :
        component == LandUseComponent::Industrial ? state.industrial : state.office;
    if (property.realized_development_pressure <= config_.property_development_threshold ||
        property.permitted_density <= 0.0) return;
    const auto scale = density_multiplier(housing_.chunks()[chunk_index].density_class) * state.suitability * state.land_value_density_feedback;
    const auto base = static_cast<double>(config_.base_non_residential_capacity_per_chunk) *
        (component == LandUseComponent::Industrial ? 0.85 : component == LandUseComponent::Office ? 0.90 : 1.0);
    const auto target_capacity = base * state.desired[component] * scale * property.permitted_density;
    const auto headroom = std::max(0.0, target_capacity - property.floor_space - property.under_construction);
    if (headroom <= 1.0e-9) {
        property.blocked_development_pressure = std::max(property.blocked_development_pressure,
            property.potential_development_pressure * 0.50);
        return;
    }
    const auto capacity = std::min(headroom, std::min(config_.maximum_property_capacity_per_update,
        headroom * config_.property_development_rate * property.realized_development_pressure));
    if (!std::isfinite(capacity) || capacity <= 1.0e-9) return;
    const auto completion_tick = tick > std::numeric_limits<std::uint64_t>::max() - config_.property_construction_duration_ticks ?
        std::numeric_limits<std::uint64_t>::max() : tick + config_.property_construction_duration_ticks;
    construction_batches_.push_back({static_cast<std::uint32_t>(chunk_index), component, capacity, completion_tick});
    property.under_construction += capacity;
    property.construction_started_units += static_cast<std::uint64_t>(std::ceil(capacity));
}

GeneralizedLandUseTickMetrics GeneralizedLandUseSystem::update(std::uint64_t tick) {
    GeneralizedLandUseTickMetrics metrics{};
    complete_property_construction(tick, metrics);
    if (!config_.enabled || config_.update_period == 0U || tick % config_.update_period != 0U) return metrics;
    const auto start = std::chrono::steady_clock::now();
    metrics.updated = true;
    for (std::size_t index = 0; index < states_.size(); ++index) {
        auto& state = states_[index];
        if (land_value_ != nullptr && config_.land_value_density_rate > 0.0) {
            double weighted_preference = 0.0;
            double weighted_share = 0.0;
            for (std::size_t component = 0; component < LandUseComponentCount; ++component) {
                if (component == static_cast<std::size_t>(LandUseComponent::Civic)) continue;
                weighted_preference += state.existing.shares[component] *
                    land_value_->density_preference(index, static_cast<LandValueUse>(component));
                weighted_share += state.existing.shares[component];
            }
            const auto target = weighted_share > 1.0e-9 ? weighted_preference / weighted_share : 1.0;
            state.land_value_density_feedback += std::clamp(target - state.land_value_density_feedback,
                -config_.land_value_density_rate, config_.land_value_density_rate);
        }
        const auto old_existing = state.existing;
        const ZoningChunkPolicy unrestricted_policy{};
        const auto& policy = zoning_ != nullptr && index < zoning_->policies().size() ? zoning_->policies()[index] : unrestricted_policy;
        state.zoned_fraction = policy.designated_fraction;
        state.no_development_fraction = policy.no_development_fraction;
        double zoned_occupied_fraction = 0.0;
        for (std::size_t component = 0; component < LandUseComponentCount; ++component) {
            zoned_occupied_fraction += std::min(state.existing.shares[component], policy.preferred_shares[component]);
        }
        state.unused_zoned_fraction = std::max(0.0, policy.designated_fraction - zoned_occupied_fraction);
        state.zoning_saturation = policy.designated_fraction > 1.0e-9 ?
            clamp01(zoned_occupied_fraction / policy.designated_fraction) : 0.0;
        update_property_market(index, tick, policy);
        LandUseShares target{};
        const std::array<double, LandUseComponentCount> weights{
            config_.residential_weight, config_.commercial_weight, config_.industrial_weight, config_.civic_weight, config_.office_weight};
        double total = 0.0;
        double preferred_total = 0.0;
        for (const auto value : policy.preferred_shares) preferred_total += value;
        for (std::size_t component = 0; component < LandUseComponentCount; ++component) {
            const auto pressure = pressure_signal(index, static_cast<LandUseComponent>(component));
            state.development_pressure[component] = state.development_pressure[component] * (1.0 - config_.pressure_smoothing) +
                pressure * config_.pressure_smoothing;
            const auto allowed = clamp01(policy.allowed_fraction[component]);
            state.blocked_development_pressure[component] = state.development_pressure[component] * (1.0 - allowed);
            metrics.blocked_development_pressure[component] = std::max(metrics.blocked_development_pressure[component],
                state.blocked_development_pressure[component]);
            const auto land_value_modifier = land_value_ != nullptr && component != static_cast<std::size_t>(LandUseComponent::Civic) ?
                land_value_->development_modifier(index, static_cast<LandValueUse>(component)) : 1.0;
            const auto signal = std::max(0.0, state.development_pressure[component] - config_.pressure_threshold) *
                weights[component] * land_value_modifier;
            if (zoning_ != nullptr && policy.designated_fraction > 0.0) {
                const auto preference = preferred_total > 1.0e-9 ?
                    clamp01(policy.preferred_shares[component] / preferred_total) : 0.25;
                target[component] = signal * allowed * (0.25 + 0.75 * preference);
                if (component == static_cast<std::size_t>(LandUseComponent::Civic)) {
                    target[component] += config_.civic_reserve_share * policy.civic_reservation_fraction;
                }
            } else {
                target[component] = signal +
                    (component == static_cast<std::size_t>(LandUseComponent::Civic) ? config_.civic_reserve_share : 0.01);
            }
            total += target[component];
        }
        if (total > 0.0) for (auto& share : target) share = share / total * state.max_developable_fraction;
        state.desired.shares = target;
        state.desired.normalize(state.max_developable_fraction);
        const auto conversion_step = config_.conversion_rate * (1.0 - config_.redevelopment_transition_cost * 0.25);
        for (std::size_t component = 0; component < LandUseComponentCount; ++component) {
            const auto delta = state.desired.shares[component] - state.existing.shares[component];
            if (std::abs(delta) > config_.redevelopment_hysteresis) {
                state.existing.shares[component] += std::clamp(delta, -conversion_step, conversion_step);
            }
        }
        state.existing.normalize(state.max_developable_fraction);
        start_property_construction(index, LandUseComponent::Commercial, tick);
        start_property_construction(index, LandUseComponent::Industrial, tick);
        start_property_construction(index, LandUseComponent::Office, tick);
        refresh_capacity(index);
        state.development_update_count += 1U;
        if (std::abs(state.existing.total() - old_existing.total()) > 1.0e-12) {
            state.conversion_update_count += 1U;
            ++metrics.converted_chunks;
            dirty_chunks_[index] = 1U;
        }
        ++metrics.chunks_processed;
        metrics.unused_zoned_fraction += state.unused_zoned_fraction;
        metrics.maximum_residential_pressure = std::max(metrics.maximum_residential_pressure,
            state.development_pressure[static_cast<std::size_t>(LandUseComponent::Residential)]);
        metrics.maximum_commercial_pressure = std::max(metrics.maximum_commercial_pressure,
            state.development_pressure[static_cast<std::size_t>(LandUseComponent::Commercial)]);
        metrics.maximum_industrial_pressure = std::max(metrics.maximum_industrial_pressure,
            state.development_pressure[static_cast<std::size_t>(LandUseComponent::Industrial)]);
    }
    has_update_tick_ = true;
    last_update_tick_ = tick;
    metrics.update_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return metrics;
}

void GeneralizedLandUseSystem::set_zoning_system(const ZoningSystem* zoning) noexcept {
    zoning_ = zoning;
    std::fill(dirty_chunks_.begin(), dirty_chunks_.end(), static_cast<std::uint8_t>(1U));
}

void GeneralizedLandUseSystem::set_land_value_system(const LandValueSystem* land_value) noexcept {
    land_value_ = land_value;
    std::fill(dirty_chunks_.begin(), dirty_chunks_.end(), static_cast<std::uint8_t>(1U));
}

GeneralizedLandUsePersistentState GeneralizedLandUseSystem::capture_persistent_state() const {
    return {config_, states_, suitability_inputs_, logistics_inputs_, construction_batches_, last_update_tick_, has_update_tick_};
}

bool GeneralizedLandUseSystem::restore_persistent_state(const GeneralizedLandUsePersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) {
        if (error != nullptr) *error = message;
        return false;
    };
    if (state.states.size() != world_.chunks().size() || state.suitability_inputs.size() != state.states.size() ||
        state.logistics_inputs.size() != state.states.size()) return fail("land-use state size mismatch");
    config_ = state.config;
    states_ = state.states;
    suitability_inputs_ = state.suitability_inputs;
    logistics_inputs_ = state.logistics_inputs;
    construction_batches_ = state.construction_batches;
    last_update_tick_ = state.last_update_tick;
    has_update_tick_ = state.has_update_tick;
    dirty_chunks_.assign(states_.size(), static_cast<std::uint8_t>(1U));
    return validate_invariants() ? true : fail("restored land-use invariant failure");
}

bool GeneralizedLandUseSystem::dirty(std::size_t chunk_index) const noexcept {
    return chunk_index < dirty_chunks_.size() && dirty_chunks_[chunk_index] != 0U;
}

std::size_t GeneralizedLandUseSystem::dirty_chunk_count() const noexcept {
    return static_cast<std::size_t>(std::count(dirty_chunks_.begin(), dirty_chunks_.end(), static_cast<std::uint8_t>(1U)));
}

void GeneralizedLandUseSystem::clear_dirty() noexcept { std::fill(dirty_chunks_.begin(), dirty_chunks_.end(), static_cast<std::uint8_t>(0U)); }

bool GeneralizedLandUseSystem::validate_invariants() const noexcept {
    if (states_.size() != world_.chunks().size()) return false;
    if (suitability_inputs_.size() != states_.size() || logistics_inputs_.size() != states_.size()) return false;
    for (const auto& batch : construction_batches_) {
        if (batch.chunk_index >= states_.size() || !std::isfinite(batch.capacity) || batch.capacity <= 0.0 ||
            (batch.component != LandUseComponent::Commercial && batch.component != LandUseComponent::Industrial && batch.component != LandUseComponent::Office) ||
            (has_update_tick_ && batch.completion_tick < last_update_tick_)) return false;
    }
    for (std::size_t index = 0; index < states_.size(); ++index) {
        const auto& state = states_[index];
        if (!std::isfinite(state.developed_fraction) || state.developed_fraction < 0.0 ||
            state.developed_fraction > state.max_developable_fraction + 1.0e-9 ||
            state.desired.total() > state.max_developable_fraction + 1.0e-9 ||
            state.existing.total() > state.max_developable_fraction + 1.0e-9) return false;
        for (std::size_t component = 0; component < LandUseComponentCount; ++component) {
            if (!std::isfinite(state.capacity[component]) || state.capacity[component] < 0.0 ||
                !std::isfinite(state.occupied[component]) || state.occupied[component] < 0.0 ||
                state.occupied[component] > state.capacity[component] + 1.0e-6 ||
                !std::isfinite(state.blocked_development_pressure[component]) ||
                state.blocked_development_pressure[component] < 0.0) return false;
        }
        const auto valid_property = [](const PropertyMarketState& property) {
            return std::isfinite(property.floor_space) && property.floor_space >= 0.0 &&
                std::isfinite(property.occupied_space) && property.occupied_space >= 0.0 && property.occupied_space <= property.floor_space + 1.0e-6 &&
                std::isfinite(property.vacant_space) && property.vacant_space >= -1.0e-6 &&
                std::isfinite(property.desired_employment) && property.desired_employment >= 0.0 &&
                std::isfinite(property.realized_employment) && property.realized_employment >= 0.0 &&
                std::isfinite(property.property_demand) && property.property_demand >= 0.0 &&
                std::isfinite(property.unmet_property_demand) && property.unmet_property_demand >= 0.0 &&
                std::isfinite(property.rent_index) && property.rent_index >= 0.25 && property.rent_index <= 4.0 &&
                std::isfinite(property.occupancy_feasibility) && property.occupancy_feasibility >= 0.0 && property.occupancy_feasibility <= 1.0 &&
                std::isfinite(property.potential_development_pressure) && property.potential_development_pressure >= 0.0 && property.potential_development_pressure <= 1.0 &&
                std::isfinite(property.realized_development_pressure) && property.realized_development_pressure >= 0.0 && property.realized_development_pressure <= 1.0 &&
                std::isfinite(property.blocked_development_pressure) && property.blocked_development_pressure >= 0.0 && property.blocked_development_pressure <= 1.0 &&
                std::isfinite(property.blocked_by_water) && property.blocked_by_water >= 0.0 && property.blocked_by_water <= 1.0 &&
                std::isfinite(property.blocked_by_sewage) && property.blocked_by_sewage >= 0.0 && property.blocked_by_sewage <= 1.0 &&
                std::isfinite(property.under_construction) && property.under_construction >= 0.0 &&
                std::isfinite(property.permitted_density) && property.permitted_density >= 0.0;
        };
        if (!valid_property(state.commercial) || !valid_property(state.industrial) || !valid_property(state.office)) return false;
        double queued_commercial = 0.0;
        double queued_industrial = 0.0;
        double queued_office = 0.0;
        for (const auto& batch : construction_batches_) {
            if (batch.chunk_index != index) continue;
            if (batch.component == LandUseComponent::Commercial) queued_commercial += batch.capacity;
            else if (batch.component == LandUseComponent::Industrial) queued_industrial += batch.capacity;
            else if (batch.component == LandUseComponent::Office) queued_office += batch.capacity;
            else return false;
        }
        if (std::abs(state.commercial.vacant_space - (state.commercial.floor_space - state.commercial.occupied_space)) > 1.0e-5 ||
            std::abs(state.industrial.vacant_space - (state.industrial.floor_space - state.industrial.occupied_space)) > 1.0e-5 ||
            std::abs(state.office.vacant_space - (state.office.floor_space - state.office.occupied_space)) > 1.0e-5 ||
            std::abs(state.commercial.under_construction - queued_commercial) > 1.0e-5 ||
            std::abs(state.industrial.under_construction - queued_industrial) > 1.0e-5 ||
            std::abs(state.office.under_construction - queued_office) > 1.0e-5) return false;
        if (!std::isfinite(state.land_value_density_feedback) || state.land_value_density_feedback < 0.5 ||
            state.land_value_density_feedback > 1.5 ||
            !std::isfinite(state.zoned_fraction) || state.zoned_fraction < 0.0 || state.zoned_fraction > 1.0 ||
            !std::isfinite(state.no_development_fraction) || state.no_development_fraction < 0.0 || state.no_development_fraction > 1.0 ||
            !std::isfinite(state.unused_zoned_fraction) || state.unused_zoned_fraction < 0.0 ||
            !std::isfinite(state.zoning_saturation) || state.zoning_saturation < 0.0 || state.zoning_saturation > 1.0) return false;
        const auto& logistics = logistics_inputs_[index];
        if (!std::isfinite(logistics.industrial_logistics_accessibility) || logistics.industrial_logistics_accessibility < 0.0 || logistics.industrial_logistics_accessibility > 1.0 ||
            !std::isfinite(logistics.commercial_goods_accessibility) || logistics.commercial_goods_accessibility < 0.0 || logistics.commercial_goods_accessibility > 1.0 ||
            !std::isfinite(logistics.freight_cost_modifier) || logistics.freight_cost_modifier < 0.25 || logistics.freight_cost_modifier > 4.0 ||
            !std::isfinite(logistics.commercial_tax_burden) || logistics.commercial_tax_burden < 0.0 || logistics.commercial_tax_burden > 1.0 ||
            !std::isfinite(logistics.industrial_tax_burden) || logistics.industrial_tax_burden < 0.0 || logistics.industrial_tax_burden > 1.0 ||
            !std::isfinite(logistics.office_tax_burden) || logistics.office_tax_burden < 0.0 || logistics.office_tax_burden > 1.0 ||
            !std::isfinite(logistics.office_accessibility) || logistics.office_accessibility < 0.0 || logistics.office_accessibility > 1.0) return false;
        if (!std::isfinite(logistics.commercial_water_reliability) || logistics.commercial_water_reliability < 0.0 || logistics.commercial_water_reliability > 1.0 ||
            !std::isfinite(logistics.commercial_sewage_reliability) || logistics.commercial_sewage_reliability < 0.0 || logistics.commercial_sewage_reliability > 1.0 ||
            !std::isfinite(logistics.industrial_water_reliability) || logistics.industrial_water_reliability < 0.0 || logistics.industrial_water_reliability > 1.0 ||
            !std::isfinite(logistics.industrial_sewage_reliability) || logistics.industrial_sewage_reliability < 0.0 || logistics.industrial_sewage_reliability > 1.0) return false;
        if (!std::isfinite(logistics.office_water_reliability) || logistics.office_water_reliability < 0.0 || logistics.office_water_reliability > 1.0 ||
            !std::isfinite(logistics.office_sewage_reliability) || logistics.office_sewage_reliability < 0.0 || logistics.office_sewage_reliability > 1.0) return false;
    }
    return true;
}

std::uint64_t GeneralizedLandUseSystem::state_hash() const noexcept {
    std::uint64_t hash = config_.seed ^ 0x4C414E445553455FULL;
    for (const auto& state : states_) {
        for (const auto value : state.desired.shares) hash ^= std::bit_cast<std::uint64_t>(value) + (hash << 6U) + (hash >> 2U);
        for (const auto value : state.existing.shares) hash ^= std::bit_cast<std::uint64_t>(value) + (hash << 6U) + (hash >> 2U);
        for (const auto value : state.capacity) hash ^= std::bit_cast<std::uint64_t>(value) + (hash << 6U) + (hash >> 2U);
        for (const auto value : state.blocked_development_pressure) hash ^= std::bit_cast<std::uint64_t>(value) + (hash << 6U) + (hash >> 2U);
        hash ^= std::bit_cast<std::uint64_t>(state.zoned_fraction) + (hash << 6U) + (hash >> 2U);
        hash ^= std::bit_cast<std::uint64_t>(state.land_value_density_feedback) + (hash << 6U) + (hash >> 2U);
        hash ^= state.development_update_count + (hash << 6U) + (hash >> 2U);
        for (const auto* property : {&state.commercial, &state.industrial, &state.office}) {
            for (const auto value : {property->floor_space, property->occupied_space, property->vacant_space,
                property->desired_employment, property->realized_employment, property->property_demand,
                property->unmet_property_demand, property->rent_index, property->occupancy_feasibility,
                property->potential_development_pressure, property->realized_development_pressure,
                property->blocked_development_pressure, property->under_construction, property->permitted_density}) {
                hash ^= std::bit_cast<std::uint64_t>(value) + (hash << 6U) + (hash >> 2U);
            }
            hash ^= property->construction_started_units + (hash << 6U) + (hash >> 2U);
            hash ^= property->construction_completed_units + (hash << 6U) + (hash >> 2U);
            hash ^= std::bit_cast<std::uint64_t>(property->blocked_by_water) + (hash << 6U) + (hash >> 2U);
            hash ^= std::bit_cast<std::uint64_t>(property->blocked_by_sewage) + (hash << 6U) + (hash >> 2U);
        }
    }
    for (const auto& logistics : logistics_inputs_) {
        hash ^= std::bit_cast<std::uint64_t>(logistics.industrial_logistics_accessibility) + (hash << 6U) + (hash >> 2U);
        hash ^= std::bit_cast<std::uint64_t>(logistics.commercial_goods_accessibility) + (hash << 6U) + (hash >> 2U);
        hash ^= std::bit_cast<std::uint64_t>(logistics.freight_cost_modifier) + (hash << 6U) + (hash >> 2U);
        hash ^= std::bit_cast<std::uint64_t>(logistics.commercial_tax_burden) + (hash << 6U) + (hash >> 2U);
        hash ^= std::bit_cast<std::uint64_t>(logistics.industrial_tax_burden) + (hash << 6U) + (hash >> 2U);
        hash ^= std::bit_cast<std::uint64_t>(logistics.office_tax_burden) + (hash << 6U) + (hash >> 2U);
        hash ^= std::bit_cast<std::uint64_t>(logistics.commercial_water_reliability) + (hash << 6U) + (hash >> 2U);
        hash ^= std::bit_cast<std::uint64_t>(logistics.commercial_sewage_reliability) + (hash << 6U) + (hash >> 2U);
        hash ^= std::bit_cast<std::uint64_t>(logistics.industrial_water_reliability) + (hash << 6U) + (hash >> 2U);
        hash ^= std::bit_cast<std::uint64_t>(logistics.industrial_sewage_reliability) + (hash << 6U) + (hash >> 2U);
        hash ^= std::bit_cast<std::uint64_t>(logistics.office_water_reliability) + (hash << 6U) + (hash >> 2U);
        hash ^= std::bit_cast<std::uint64_t>(logistics.office_sewage_reliability) + (hash << 6U) + (hash >> 2U);
        hash ^= std::bit_cast<std::uint64_t>(logistics.office_accessibility) + (hash << 6U) + (hash >> 2U);
    }
    hash ^= last_update_tick_ + (hash << 6U) + (hash >> 2U);
    hash ^= has_update_tick_ ? 0xBADC0FFEEULL : 0ULL;
    for (const auto& batch : construction_batches_) {
        hash ^= batch.chunk_index + (hash << 6U) + (hash >> 2U);
        hash ^= static_cast<std::uint64_t>(batch.component) + (hash << 6U) + (hash >> 2U);
        hash ^= std::bit_cast<std::uint64_t>(batch.capacity) + (hash << 6U) + (hash >> 2U);
        hash ^= batch.completion_tick + (hash << 6U) + (hash >> 2U);
    }
    return hash;
}

} // namespace metroplex::land_use

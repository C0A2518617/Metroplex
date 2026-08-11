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

double clamp01(double value) noexcept { return std::clamp(value, 0.0, 1.0); }

std::uint64_t splitmix64(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

} // namespace

double LandUseComposition::total() const noexcept {
    return shares[0] + shares[1] + shares[2] + shares[3];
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
      states_(world.chunks().size()), suitability_inputs_(world.chunks().size()), dirty_chunks_(world.chunks().size(), 1U) {
    config_.max_developable_fraction = clamp01(config_.max_developable_fraction);
    config_.development_rate = clamp01(config_.development_rate);
    config_.conversion_rate = clamp01(config_.conversion_rate);
    config_.pressure_smoothing = clamp01(config_.pressure_smoothing);
    config_.land_value_density_rate = clamp01(config_.land_value_density_rate);
    for (std::size_t index = 0; index < states_.size(); ++index) {
        auto& state = states_[index];
        const auto noise = static_cast<double>(splitmix64(config_.seed ^ static_cast<std::uint64_t>(index)) & 0xFFFFU) / 65535.0;
        state.desired.shares = {0.50 + noise * 0.18, 0.13 + (1.0 - noise) * 0.08,
            0.18 + noise * 0.08, config_.civic_reserve_share};
        state.desired.normalize(config_.max_developable_fraction);
        state.existing = state.desired;
        state.max_developable_fraction = config_.max_developable_fraction;
        state.suitability = 1.0;
        refresh_capacity(index);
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
    if (chunk_index >= states_.size() || chunk_index >= economy_.chunks().size()) return 0.0;
    const auto& state = states_[chunk_index];
    const auto& economy_state = economy_.chunks()[chunk_index];
    switch (component) {
    case LandUseComponent::Residential:
        return clamp01(housing_.chunks()[chunk_index].development_pressure);
    case LandUseComponent::Commercial: {
        const auto& services = economy_state.sectors[static_cast<std::size_t>(economy::Sector::Services)];
        return clamp01((services.unmet_demand + 0.25 * services.demand) / (1.0 + services.demand + services.employment));
    }
    case LandUseComponent::Industrial: {
        const auto& manufacturing = economy_state.sectors[static_cast<std::size_t>(economy::Sector::Manufacturing)];
        return clamp01((manufacturing.unmet_demand + 0.20 * manufacturing.production) /
            (1.0 + manufacturing.demand + manufacturing.production + manufacturing.inventory));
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
    state.capacity[static_cast<std::size_t>(LandUseComponent::Commercial)] =
        static_cast<double>(config_.base_non_residential_capacity_per_chunk) * state.existing[LandUseComponent::Commercial] * scale;
    state.capacity[static_cast<std::size_t>(LandUseComponent::Industrial)] =
        static_cast<double>(config_.base_non_residential_capacity_per_chunk) * 0.85 * state.existing[LandUseComponent::Industrial] * scale;
    state.capacity[static_cast<std::size_t>(LandUseComponent::Civic)] =
        static_cast<double>(config_.base_non_residential_capacity_per_chunk) * 0.25 * state.existing[LandUseComponent::Civic] * scale;
    state.occupied[static_cast<std::size_t>(LandUseComponent::Residential)] = static_cast<double>(housing_state.occupied_units);
    state.occupied[static_cast<std::size_t>(LandUseComponent::Commercial)] = std::min(
        state.capacity[static_cast<std::size_t>(LandUseComponent::Commercial)],
        economy_.chunks()[chunk_index].sectors[static_cast<std::size_t>(economy::Sector::Services)].employment);
    state.occupied[static_cast<std::size_t>(LandUseComponent::Industrial)] = std::min(
        state.capacity[static_cast<std::size_t>(LandUseComponent::Industrial)],
        economy_.chunks()[chunk_index].sectors[static_cast<std::size_t>(economy::Sector::Manufacturing)].employment);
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

bool GeneralizedLandUseSystem::set_composition(std::size_t chunk_index, LandUseComposition composition) {
    if (chunk_index >= states_.size()) return false;
    composition.normalize(states_[chunk_index].max_developable_fraction);
    states_[chunk_index].desired = composition;
    states_[chunk_index].existing.normalize(states_[chunk_index].max_developable_fraction);
    dirty_chunks_[chunk_index] = 1U;
    return true;
}

GeneralizedLandUseTickMetrics GeneralizedLandUseSystem::update(std::uint64_t tick) {
    GeneralizedLandUseTickMetrics metrics{};
    if (!config_.enabled || config_.update_period == 0U || tick % config_.update_period != 0U) return metrics;
    const auto start = std::chrono::steady_clock::now();
    metrics.updated = true;
    for (std::size_t index = 0; index < states_.size(); ++index) {
        auto& state = states_[index];
        if (land_value_ != nullptr && config_.land_value_density_rate > 0.0) {
            double weighted_preference = 0.0;
            double weighted_share = 0.0;
            for (std::size_t component = 0; component < 3U; ++component) {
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
        LandUseShares target{};
        const std::array<double, LandUseComponentCount> weights{
            config_.residential_weight, config_.commercial_weight, config_.industrial_weight, config_.civic_weight};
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
            const auto land_value_modifier = land_value_ != nullptr && component < 3U ?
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
        const auto conversion_step = config_.conversion_rate;
        for (std::size_t component = 0; component < LandUseComponentCount; ++component) {
            const auto delta = state.desired.shares[component] - state.existing.shares[component];
            state.existing.shares[component] += std::clamp(delta, -conversion_step, conversion_step);
        }
        state.existing.normalize(state.max_developable_fraction);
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
    return {config_, states_, suitability_inputs_};
}

bool GeneralizedLandUseSystem::restore_persistent_state(const GeneralizedLandUsePersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) {
        if (error != nullptr) *error = message;
        return false;
    };
    if (state.states.size() != world_.chunks().size() || state.suitability_inputs.size() != state.states.size()) return fail("land-use state size mismatch");
    config_ = state.config;
    states_ = state.states;
    suitability_inputs_ = state.suitability_inputs;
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
    for (const auto& state : states_) {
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
        if (!std::isfinite(state.land_value_density_feedback) || state.land_value_density_feedback < 0.5 ||
            state.land_value_density_feedback > 1.5 ||
            !std::isfinite(state.zoned_fraction) || state.zoned_fraction < 0.0 || state.zoned_fraction > 1.0 ||
            !std::isfinite(state.no_development_fraction) || state.no_development_fraction < 0.0 || state.no_development_fraction > 1.0 ||
            !std::isfinite(state.unused_zoned_fraction) || state.unused_zoned_fraction < 0.0 ||
            !std::isfinite(state.zoning_saturation) || state.zoning_saturation < 0.0 || state.zoning_saturation > 1.0) return false;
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
    }
    return hash;
}

} // namespace metroplex::land_use

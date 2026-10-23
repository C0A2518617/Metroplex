#include "engine/building/building_development.h"
#include "engine/building/parcel_building.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>
#include <numeric>
#include <queue>

namespace metroplex::building {
namespace {

double nonnegative(double value) noexcept { return std::isfinite(value) ? std::max(0.0, value) : 0.0; }
std::uint64_t bits(double value) noexcept { return std::bit_cast<std::uint64_t>(value); }

std::size_t use_index(BuildingUse use) noexcept { return static_cast<std::size_t>(use); }
land_use::LandUseComponent land_use_component(BuildingUse use) noexcept {
    switch (use) {
    case BuildingUse::Residential: return land_use::LandUseComponent::Residential;
    case BuildingUse::Commercial: return land_use::LandUseComponent::Commercial;
    case BuildingUse::Industrial: return land_use::LandUseComponent::Industrial;
    case BuildingUse::Mixed: return land_use::LandUseComponent::Residential;
    case BuildingUse::Office: return land_use::LandUseComponent::Office;
    }
    return land_use::LandUseComponent::Residential;
}

} // namespace

std::uint64_t BuildingDevelopmentSystem::mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash * 0x100000001B3ULL;
}

double BuildingDevelopmentSystem::clamp01(double value, double fallback) noexcept {
    return std::isfinite(value) ? std::clamp(value, 0.0, 1.0) : fallback;
}

double BuildingDevelopmentSystem::density_multiplier(DevelopmentDensity density) noexcept {
    switch (density) {
    case DevelopmentDensity::Low: return 0.75;
    case DevelopmentDensity::Medium: return 1.50;
    case DevelopmentDensity::High: return 3.00;
    }
    return 1.0;
}

std::uint32_t BuildingDevelopmentSystem::construction_duration(const BuildingDevelopmentConfig& config, DevelopmentDensity density) noexcept {
    switch (density) {
    case DevelopmentDensity::Low: return std::max(1U, config.construction_duration_low);
    case DevelopmentDensity::Medium: return std::max(1U, config.construction_duration_medium);
    case DevelopmentDensity::High: return std::max(1U, config.construction_duration_high);
    }
    return 1U;
}

BuildingDevelopmentSystem::BuildingDevelopmentSystem(const world::ChunkWorld& world, BuildingDevelopmentConfig config)
    : world_(world), config_(config), units_(world.chunks().size()), buildings_(world.chunks().size() * BuildingUseCount),
      dirty_chunks_(world.chunks().size(), 1U) {
    config_.update_period = std::max(1U, config_.update_period);
    config_.max_evaluations_per_update = std::max(1U, config_.max_evaluations_per_update);
    config_.max_starts_per_update = std::max(1U, config_.max_starts_per_update);
    config_.max_redevelopments_per_update = std::max(1U, config_.max_redevelopments_per_update);
    config_.pressure_threshold = clamp01(config_.pressure_threshold, 0.28);
    config_.viability_threshold = clamp01(config_.viability_threshold, 0.45);
    config_.redevelopment_threshold = clamp01(config_.redevelopment_threshold, 0.62);
    config_.redevelopment_hysteresis = clamp01(config_.redevelopment_hysteresis, 0.10);
    config_.decline_threshold = clamp01(config_.decline_threshold, 0.30);
    config_.abandonment_threshold = clamp01(config_.abandonment_threshold, 0.18);
    config_.vacancy_threshold = clamp01(config_.vacancy_threshold, 0.72);
    config_.pressure_smoothing = clamp01(config_.pressure_smoothing, 0.20);
    config_.viability_smoothing = clamp01(config_.viability_smoothing, 0.20);
    config_.condition_smoothing = clamp01(config_.condition_smoothing, 0.08);
    config_.rate_limit_capacity_per_update = std::max(1.0, nonnegative(config_.rate_limit_capacity_per_update));
    config_.max_capacity_per_chunk = std::max(1.0, nonnegative(config_.max_capacity_per_chunk));
    for (std::size_t index = 0; index < units_.size(); ++index) {
        units_[index].stable_id = mix(config_.seed, static_cast<std::uint64_t>(index) + 1U);
        units_[index].chunk_index = static_cast<std::uint32_t>(index);
        for (std::size_t use = 0; use < BuildingUseCount; ++use) {
            auto& building = buildings_[index * BuildingUseCount + use];
            building.id = mix(config_.seed ^ 0xB01D1AULL, (static_cast<std::uint64_t>(index) << 8U) | use);
            building.generation = 1;
            building.chunk_index = static_cast<std::uint32_t>(index);
            building.use = static_cast<BuildingUse>(use);
            building.state = DevelopmentState::Vacant;
            building.condition = 1.0;
        }
    }
}

BuildingRecord& BuildingDevelopmentSystem::record(std::size_t chunk_index, BuildingUse use) noexcept {
    return buildings_[chunk_index * BuildingUseCount + use_index(use)];
}

const BuildingRecord& BuildingDevelopmentSystem::record(std::size_t chunk_index, BuildingUse use) const noexcept {
    return buildings_[chunk_index * BuildingUseCount + use_index(use)];
}

void BuildingDevelopmentSystem::sync_record_from_capacity(std::size_t chunk_index, BuildingUse use, std::uint64_t tick) {
    auto& unit = units_[chunk_index];
    auto& building = record(chunk_index, use);
    const auto component = land_use_component(use);
    double capacity = 0.0;
    double occupancy = 0.0;
    if (use == BuildingUse::Residential) {
        const auto& state = unit.chunk_index < world_.chunks().size() ? world_.chunks()[chunk_index] : world_.chunks()[0];
        (void)state;
        capacity = 0.0;
    }
    (void)component;
    // The authoritative capacities are copied by tick() from Housing/Land Use;
    // this helper only initializes identity and transition timestamps.
    if (building.last_transition_tick == 0 && (capacity > 0.0 || occupancy > 0.0)) {
        building.last_transition_tick = tick;
        building.creation_tick = tick;
    }
}

void BuildingDevelopmentSystem::apply_record_capacity(std::size_t chunk_index, BuildingUse use, double capacity,
    land_use::ResidentialHousingSystem& housing, land_use::GeneralizedLandUseSystem& land_use_system) {
    capacity = std::clamp(nonnegative(capacity), 0.0, config_.max_capacity_per_chunk);
    if (use == BuildingUse::Residential) {
        (void)housing.set_residential_capacity(chunk_index, static_cast<std::uint64_t>(std::llround(capacity)));
    } else if (use == BuildingUse::Commercial || use == BuildingUse::Industrial || use == BuildingUse::Office) {
        (void)land_use_system.set_built_capacity(chunk_index, land_use_component(use), capacity);
    }
}

void BuildingDevelopmentSystem::complete_record(std::size_t chunk_index, BuildingUse use, std::uint64_t tick,
    land_use::ResidentialHousingSystem& housing, land_use::GeneralizedLandUseSystem& land_use_system) {
    auto& building = record(chunk_index, use);
    if (building.under_construction_capacity <= 0.0 || building.completion_tick > tick) return;
    const auto completed = building.under_construction_capacity;
    building.capacity[use_index(use)] = std::min(config_.max_capacity_per_chunk,
        building.capacity[use_index(use)] + completed);
    building.under_construction_capacity = 0.0;
    building.planned_capacity = 0.0;
    building.construction_progress = 1.0;
    building.generation = std::max(1U, building.generation + 1U);
    building.last_transition_tick = tick;
    building.state = DevelopmentState::Occupied;
    apply_record_capacity(chunk_index, use, building.capacity[use_index(use)], housing, land_use_system);
    ++metrics_.construction_completions;
}

void BuildingDevelopmentSystem::refresh_metrics(std::uint64_t tick) {
    metrics_.total_development_units = units_.size();
    metrics_.active_buildings = 0;
    metrics_.capacity = {};
    metrics_.occupancy = {};
    metrics_.vacancy = {};
    metrics_.density_counts = {};
    metrics_.vacant = metrics_.developing = metrics_.occupied = metrics_.underutilized = metrics_.declining = metrics_.abandoned = 0;
    double land_sum = 0.0;
    double pressure_sum = 0.0;
    double redevelopment_sum = 0.0;
    double condition_sum = 0.0;
    double age_sum = 0.0;
    for (std::size_t index = 0; index < units_.size(); ++index) {
        const auto& unit = units_[index];
        land_sum += unit.average_land_value;
        for (std::size_t use = 0; use < BuildingUseCount; ++use) {
            metrics_.capacity[use] += unit.capacity[use];
            metrics_.occupancy[use] += unit.occupancy[use];
            metrics_.vacancy[use] += unit.vacancy[use];
            pressure_sum += unit.pressure[use];
            redevelopment_sum += unit.redevelopment_pressure[use];
        }
        for (std::size_t use = 0; use < BuildingUseCount; ++use) {
            if (static_cast<BuildingUse>(use) == BuildingUse::Mixed) continue;
            const auto& building = record(index, static_cast<BuildingUse>(use));
            const auto active_capacity = building.capacity[use] + building.under_construction_capacity;
            if (active_capacity <= 0.0) continue;
            ++metrics_.active_buildings;
            ++metrics_.density_counts[static_cast<std::size_t>(building.density)];
            condition_sum += building.condition;
            age_sum += tick >= building.creation_tick ? static_cast<double>(tick - building.creation_tick) : 0.0;
            switch (building.state) {
            case DevelopmentState::Vacant: ++metrics_.vacant; break;
            case DevelopmentState::Developing:
            case DevelopmentState::Redeveloping: ++metrics_.developing; break;
            case DevelopmentState::Occupied: ++metrics_.occupied; break;
            case DevelopmentState::Underutilized: ++metrics_.underutilized; break;
            case DevelopmentState::Declining: ++metrics_.declining; break;
            case DevelopmentState::Abandoned: ++metrics_.abandoned; break;
            }
        }
    }
    const auto units = static_cast<double>(std::max<std::size_t>(1, units_.size()));
    metrics_.average_land_value = land_sum / units;
    metrics_.average_development_pressure = pressure_sum / (units * static_cast<double>(BuildingUseCount));
    metrics_.average_redevelopment_pressure = redevelopment_sum / (units * static_cast<double>(BuildingUseCount));
    metrics_.average_density = metrics_.active_buildings > 0 ?
        (static_cast<double>(metrics_.density_counts[1]) + 2.0 * static_cast<double>(metrics_.density_counts[2])) / static_cast<double>(metrics_.active_buildings) : 0.0;
    metrics_.average_condition = metrics_.active_buildings > 0 ? condition_sum / static_cast<double>(metrics_.active_buildings) : 1.0;
    metrics_.average_building_age = metrics_.active_buildings > 0 ? age_sum / static_cast<double>(metrics_.active_buildings) : 0.0;
    for (std::size_t use = 0; use < BuildingUseCount; ++use) {
        metrics_.vacancy[use] = metrics_.capacity[use] > 0.0 ?
            std::clamp((metrics_.capacity[use] - metrics_.occupancy[use]) / metrics_.capacity[use], 0.0, 1.0) : 0.0;
    }
}

BuildingDevelopmentMetrics BuildingDevelopmentSystem::tick(
    std::uint64_t tick,
    const land_use::ZoningSystem& zoning,
    land_use::ResidentialHousingSystem& housing,
    land_use::GeneralizedLandUseSystem& land_use_system,
    const land_use::LandValueSystem& land_value,
    const economy::AggregateEconomy& economy,
    const transport::AggregateTransportDemand& transport,
    const transport::AggregateGoodsFlow& goods,
    std::span<const water::ChunkUtilityService> utilities,
    std::span<const power::ChunkPowerService> power_services,
    const civic::CivicServiceSystem& civic) {
    const auto start = std::chrono::steady_clock::now();
    metrics_.tick = tick;
    metrics_.updated = false;
    metrics_.blocked_reason_counts = {};
    if (!config_.enabled || tick % config_.update_period != 0U || units_.size() != world_.chunks().size() ||
        housing.chunks().size() != units_.size() || land_use_system.chunks().size() != units_.size() ||
        zoning.policies().size() != units_.size() || land_value.chunks().size() != units_.size()) return metrics_;

    for (std::size_t index = 0; index < units_.size(); ++index) {
        auto& unit = units_[index];
        const auto& policy = zoning.policies()[index];
        const auto& land = land_value.chunks()[index];
        const auto utility = index < utilities.size() ? utilities[index].combined_reliability : 1.0;
        const auto power_ratio = index < power_services.size() ? power_services[index].service_ratio : 1.0;
        const auto utility_signal = std::min({clamp01(utility, 1.0), clamp01(power_ratio, 1.0), clamp01(economy.chunk_at(index).infrastructure_condition, 1.0)});
        const auto civic_signal = index < civic.chunks().size() ?
            std::accumulate(civic.chunks()[index].coverage_ratio.begin(), civic.chunks()[index].coverage_ratio.end(), 0.0) / static_cast<double>(civic.chunks()[index].coverage_ratio.size()) : 0.5;
        const auto& transport_state = index < transport.chunks().size() ? transport.chunks()[index] : transport::TransportChunkState{};
        const auto& goods_state = index < goods.chunks().size() ? goods.chunks()[index] : transport::GoodsChunkState{};
        const auto& economy_state = economy.chunk_at(index);
        const auto residential_demand = housing.chunks()[index].potential_housing_demand;
        const auto residential_capacity = static_cast<double>(housing.chunks()[index].residential_capacity);
        const auto residential_vacancy = residential_capacity > 0.0 ? static_cast<double>(housing.chunks()[index].vacant_units) / residential_capacity : 1.0;
        const auto residential_pressure = clamp01(0.30 * std::clamp((residential_demand - residential_capacity) / std::max(1.0, residential_demand), 0.0, 1.0) +
            0.18 * (1.0 - residential_vacancy) + 0.16 * land.value[static_cast<std::size_t>(land_use::LandValueUse::Residential)] +
            0.12 * clamp01(transport_state.employment_accessibility, 0.5) + 0.10 * utility_signal + 0.08 * civic_signal +
            0.06 * clamp01(economy.external_economy().capital_availability, 1.0));
        const auto commercial_demand = std::max(0.0, economy_state.commercial_activity + economy_state.sectors[static_cast<std::size_t>(economy::Sector::Services)].unmet_demand * 0.15);
        const auto commercial_capacity = land_use_system.chunks()[index].capacity[static_cast<std::size_t>(land_use::LandUseComponent::Commercial)];
        const auto commercial_vacancy = commercial_capacity > 0.0 ? land_use_system.chunks()[index].commercial.vacant_space / commercial_capacity : 1.0;
        const auto commercial_pressure = clamp01(0.30 * std::clamp((commercial_demand - land_use_system.chunks()[index].commercial.floor_space) / std::max(1.0, commercial_demand), 0.0, 1.0) +
            0.15 * (1.0 - commercial_vacancy) + 0.18 * land.value[static_cast<std::size_t>(land_use::LandValueUse::Commercial)] +
            0.12 * clamp01(transport_state.worker_accessibility, 0.5) + 0.10 * clamp01(goods_state.commercial_goods_accessibility, 0.5) + 0.10 * utility_signal + 0.05 * civic_signal);
        const auto industrial_demand = std::max(0.0, economy_state.industrial_activity + economy_state.sectors[static_cast<std::size_t>(economy::Sector::Manufacturing)].unmet_demand * 0.20);
        const auto industrial_capacity = land_use_system.chunks()[index].capacity[static_cast<std::size_t>(land_use::LandUseComponent::Industrial)];
        const auto industrial_vacancy = industrial_capacity > 0.0 ? land_use_system.chunks()[index].industrial.vacant_space / industrial_capacity : 1.0;
        const auto industrial_pressure = clamp01(0.30 * std::clamp((industrial_demand - land_use_system.chunks()[index].industrial.floor_space) / std::max(1.0, industrial_demand), 0.0, 1.0) +
            0.12 * (1.0 - industrial_vacancy) + 0.17 * land.value[static_cast<std::size_t>(land_use::LandValueUse::Industrial)] +
            0.16 * clamp01(goods_state.industrial_logistics_accessibility, 0.5) + 0.10 * clamp01(goods_state.external_gateway_accessibility, 0.5) +
            0.10 * utility_signal + 0.05 * clamp01(economy.external_economy().industrial_demand_index, 1.0));
        const auto office_demand = std::max(0.0, economy_state.office_demand);
        const auto office_capacity = land_use_system.chunks()[index].capacity[static_cast<std::size_t>(land_use::LandUseComponent::Office)];
        const auto office_vacancy = office_capacity > 0.0 ? land_use_system.chunks()[index].office.vacant_space / office_capacity : 1.0;
        const auto office_pressure = clamp01(0.34 * office_demand +
            0.18 * std::clamp((office_demand * std::max(1.0, office_capacity) - land_use_system.chunks()[index].office.floor_space) /
                std::max(1.0, office_demand * std::max(1.0, office_capacity)), 0.0, 1.0) +
            0.14 * (1.0 - office_vacancy) + 0.16 * land.value[static_cast<std::size_t>(land_use::LandValueUse::Office)] +
            0.10 * clamp01(transport_state.worker_accessibility, 0.5) + 0.08 * utility_signal);
        const std::array<double, BuildingUseCount> raw_pressure{residential_pressure, commercial_pressure, industrial_pressure,
            0.5 * (residential_pressure + commercial_pressure), office_pressure};
        unit.average_land_value = (land.value[0] + land.value[1] + land.value[2] + land.value[4]) * 0.25;
        for (std::size_t use = 0; use < BuildingUseCount; ++use) {
            const auto allowed = use == use_index(BuildingUse::Mixed) ? std::min(policy.allowed_fraction[0], policy.allowed_fraction[1]) :
                use == use_index(BuildingUse::Office) ? policy.allowed_fraction[static_cast<std::size_t>(land_use::LandUseComponent::Office)] : policy.allowed_fraction[use];
            const auto access = use == 0 ? transport_state.employment_accessibility : use == 1 || use == use_index(BuildingUse::Office) ? transport_state.worker_accessibility : goods_state.industrial_logistics_accessibility;
            const auto freight = use == 2 ? goods_state.external_gateway_accessibility : goods_state.commercial_goods_accessibility;
            const auto cost = use == 2 ? std::clamp(goods_state.freight_transport_cost / 20.0, 0.0, 1.0) : 0.0;
            const auto raw_viability = clamp01(0.32 * raw_pressure[use] + 0.18 * clamp01(access, 0.5) + 0.14 * clamp01(freight, 0.5) +
                0.14 * utility_signal + 0.12 * (1.0 - cost) + 0.10 * (1.0 - unit.average_land_value * 0.35));
            unit.pressure[use] += (raw_pressure[use] - unit.pressure[use]) * config_.pressure_smoothing;
            unit.viability[use] += (std::min(allowed, raw_viability) - unit.viability[use]) * config_.viability_smoothing;
            unit.redevelopment_pressure[use] += (clamp01(unit.pressure[use] + unit.viability[use] - 0.50) - unit.redevelopment_pressure[use]) * config_.pressure_smoothing;
            unit.blocked_reason[use] = allowed <= 0.0 ? DevelopmentBlockedReason::Zoning : utility < config_.utility_hard_constraint ? DevelopmentBlockedReason::Utility :
                use == 2 && goods_state.industrial_logistics_accessibility < 0.30 ? DevelopmentBlockedReason::Freight :
                unit.pressure[use] < config_.pressure_threshold ? DevelopmentBlockedReason::NoDemand :
                unit.viability[use] < config_.viability_threshold ? DevelopmentBlockedReason::Viability : DevelopmentBlockedReason::None;
        }
        unit.last_evaluated_tick = tick;
        unit.evaluation_count++;
        dirty_chunks_[index] = 0U;
        for (std::size_t use = 0; use < BuildingUseCount; ++use) {
            if (static_cast<BuildingUse>(use) == BuildingUse::Mixed) continue;
            auto& building = record(index, static_cast<BuildingUse>(use));
            const auto allowed = policy.allowed_fraction[use];
            building.nonconforming_use = building.capacity[use] > 0.0 && allowed <= 0.0;
            if (building.capacity[use] <= 0.0) {
                const auto source_capacity = use == 0 ? residential_capacity : use == 1 ? commercial_capacity :
                    use == 2 ? industrial_capacity : office_capacity;
                building.capacity[use] = std::clamp(source_capacity, 0.0, config_.max_capacity_per_chunk);
                if (building.capacity[use] > 0.0) { building.creation_tick = tick; building.last_transition_tick = tick; building.state = DevelopmentState::Occupied; }
            }
            unit.capacity[use] = building.capacity[use];
            const auto source_occupancy = use == 0 ? static_cast<double>(housing.chunks()[index].occupied_units) :
                use == 1 ? land_use_system.chunks()[index].commercial.occupied_space :
                use == 2 ? land_use_system.chunks()[index].industrial.occupied_space : land_use_system.chunks()[index].office.occupied_space;
            unit.occupancy[use] = std::min(unit.capacity[use], nonnegative(source_occupancy));
            unit.vacancy[use] = unit.capacity[use] > 0.0 ? std::clamp(1.0 - unit.occupancy[use] / unit.capacity[use], 0.0, 1.0) : 0.0;
            building.occupancy[use] = unit.occupancy[use];
            building.development_pressure = unit.pressure[use];
            building.viability = unit.viability[use];
            building.condition += (std::clamp(unit.viability[use] - unit.vacancy[use] * 0.35, 0.0, 1.0) - building.condition) * config_.condition_smoothing;
            if (building.state != DevelopmentState::Abandoned) {
                const auto decline_step = std::max<std::uint32_t>(1U, config_.update_period);
                if ((building.capacity[use] > 0.0 && unit.vacancy[use] > config_.vacancy_threshold) ||
                    unit.viability[use] < config_.decline_threshold) {
                    building.decline_ticks = std::min<std::uint32_t>(
                        std::numeric_limits<std::uint32_t>::max() - decline_step,
                        building.decline_ticks) + decline_step;
                    building.recovery_ticks = 0;
                    building.state = building.decline_ticks >= config_.decline_persistence_ticks ? DevelopmentState::Declining : DevelopmentState::Underutilized;
                } else if (building.decline_ticks > 0) {
                    building.decline_ticks = building.decline_ticks > decline_step ? building.decline_ticks - decline_step : 0;
                    if (building.state == DevelopmentState::Declining) {
                        building.recovery_ticks = std::min<std::uint32_t>(
                            std::numeric_limits<std::uint32_t>::max() - decline_step,
                            building.recovery_ticks) + decline_step;
                        if (building.recovery_ticks >= config_.recovery_persistence_ticks) building.state = DevelopmentState::Occupied;
                    }
                }
                if (building.state == DevelopmentState::Declining && building.decline_ticks >= config_.abandonment_persistence_ticks) {
                    building.state = DevelopmentState::Abandoned;
                    building.capacity[use] *= config_.abandonment_capacity_factor;
                    apply_record_capacity(index, static_cast<BuildingUse>(use), building.capacity[use], housing, land_use_system);
                    ++metrics_.abandonments;
                }
            } else if (building.decline_ticks >= config_.abandonment_persistence_ticks * 2U) {
                building.capacity[use] *= config_.demolition_capacity_factor;
                apply_record_capacity(index, static_cast<BuildingUse>(use), building.capacity[use], housing, land_use_system);
                building.state = DevelopmentState::Vacant;
                building.generation = std::max(1U, building.generation + 1U);
                building.last_transition_tick = tick;
                ++metrics_.demolitions;
            }
        }
        const auto primary_total = unit.capacity[0] + unit.capacity[1] + unit.capacity[2] + unit.capacity[4];
        const auto mixed_capacity = std::min(unit.capacity[0], unit.capacity[1]) * 0.25;
        const auto share_denominator = std::max(1.0, primary_total + mixed_capacity);
        unit.use_shares[0] = unit.capacity[0] / share_denominator;
        unit.use_shares[1] = unit.capacity[1] / share_denominator;
        unit.use_shares[2] = unit.capacity[2] / share_denominator;
        unit.use_shares[3] = mixed_capacity / share_denominator;
        unit.use_shares[4] = unit.capacity[4] / share_denominator;
        unit.selected_density = unit.pressure[0] + unit.pressure[1] + unit.pressure[2] + unit.pressure[4] > 2.6 ? DevelopmentDensity::High :
            unit.pressure[0] + unit.pressure[1] + unit.pressure[2] + unit.pressure[4] > 1.55 ? DevelopmentDensity::Medium : DevelopmentDensity::Low;
    }

    const auto candidate_start = std::chrono::steady_clock::now();
    metrics_.pressure_update_ms = std::chrono::duration<double, std::milli>(candidate_start - start).count();
    struct Candidate { double score; std::size_t chunk; BuildingUse use; };
    struct WorstFirst {
        bool operator()(const Candidate& left, const Candidate& right) const noexcept {
            if (left.score != right.score) return left.score > right.score;
            if (left.chunk != right.chunk) return left.chunk > right.chunk;
            return left.use > right.use;
        }
    };
    std::vector<Candidate> candidates;
    std::priority_queue<Candidate, std::vector<Candidate>, WorstFirst> candidate_heap;
    metrics_.total_possible_candidates = units_.size() * BuildingUseCount;
    const auto candidate_limit = std::min<std::size_t>(metrics_.total_possible_candidates, config_.max_evaluations_per_update);
    for (std::size_t chunk = 0; chunk < units_.size(); ++chunk) for (std::size_t use = 0; use < BuildingUseCount; ++use) {
        const Candidate candidate{units_[chunk].pressure[use] * units_[chunk].viability[use], chunk, static_cast<BuildingUse>(use)};
        const auto better = [](const Candidate& left, const Candidate& right) {
            if (left.score != right.score) return left.score > right.score;
            if (left.chunk != right.chunk) return left.chunk < right.chunk;
            return left.use < right.use;
        };
        if (candidate_heap.size() < candidate_limit) candidate_heap.push(candidate);
        else if (better(candidate, candidate_heap.top())) { candidate_heap.pop(); candidate_heap.push(candidate); }
    }
    candidates.reserve(candidate_heap.size());
    while (!candidate_heap.empty()) { candidates.push_back(candidate_heap.top()); candidate_heap.pop(); }
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& left, const Candidate& right) {
        if (left.score != right.score) return left.score > right.score;
        if (left.chunk != right.chunk) return left.chunk < right.chunk;
        return left.use < right.use;
    });
    const auto evaluation_count = std::min<std::size_t>(candidates.size(), config_.max_evaluations_per_update);
    metrics_.actual_evaluated_candidates = evaluation_count;
    metrics_.candidate_generation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - candidate_start).count();
    std::uint32_t starts = 0;
    double started_capacity = 0.0;
    for (std::size_t candidate_index = 0; candidate_index < evaluation_count; ++candidate_index) {
        const auto candidate = candidates[candidate_index];
        auto& unit = units_[candidate.chunk];
        auto& building = record(candidate.chunk, candidate.use);
        const auto use = candidate.use;
        if (use == BuildingUse::Mixed) {
            unit.use_shares[3] = std::min(unit.use_shares[3], 0.45);
            continue;
        }
        if (unit.blocked_reason[use_index(use)] == DevelopmentBlockedReason::Zoning ||
            unit.blocked_reason[use_index(use)] == DevelopmentBlockedReason::Utility ||
            unit.blocked_reason[use_index(use)] == DevelopmentBlockedReason::Freight ||
            unit.blocked_reason[use_index(use)] == DevelopmentBlockedReason::Accessibility ||
            unit.blocked_reason[use_index(use)] == DevelopmentBlockedReason::LandCost ||
            unit.blocked_reason[use_index(use)] == DevelopmentBlockedReason::NoDemand ||
            unit.blocked_reason[use_index(use)] == DevelopmentBlockedReason::Viability) continue;
        if (starts >= config_.max_starts_per_update) { unit.blocked_reason[use_index(use)] = DevelopmentBlockedReason::RateLimited; continue; }
        if (building.under_construction_capacity > 0.0 || unit.pressure[use_index(use)] < config_.pressure_threshold ||
            unit.viability[use_index(use)] < config_.viability_threshold) continue;
        if (unit.vacancy[use_index(use)] > config_.vacancy_threshold && building.capacity[use_index(use)] > 0.0) {
            unit.blocked_reason[use_index(use)] = DevelopmentBlockedReason::ExcessVacancy;
            continue;
        }
        const auto density_signal = 0.45 * unit.pressure[use_index(use)] + 0.30 * unit.viability[use_index(use)] + 0.25 * unit.average_land_value;
        const auto density = density_signal >= config_.high_density_threshold ? DevelopmentDensity::High :
            density_signal >= config_.medium_density_threshold ? DevelopmentDensity::Medium : DevelopmentDensity::Low;
        const auto target = std::min(config_.max_capacity_per_chunk, 256.0 * density_multiplier(density) * (0.75 + unit.viability[use_index(use)]));
        const auto headroom = std::max(0.0, target - building.capacity[use_index(use)] - building.under_construction_capacity);
        if (headroom <= 1.0e-6) {
            if (building.capacity[use_index(use)] > 0.0 && density > building.density && unit.redevelopment_pressure[use_index(use)] >= config_.redevelopment_threshold + config_.redevelopment_hysteresis) {
                building.density = density;
                building.state = DevelopmentState::Redeveloping;
                ++metrics_.redevelopments;
            } else unit.blocked_reason[use_index(use)] = DevelopmentBlockedReason::RedevelopmentThreshold;
            continue;
        }
        const auto amount = std::min({headroom, config_.rate_limit_capacity_per_update - started_capacity,
            std::max(1.0, headroom * 0.20 * unit.pressure[use_index(use)])});
        if (amount <= 0.0) { unit.blocked_reason[use_index(use)] = DevelopmentBlockedReason::RateLimited; continue; }
        building.density = density;
        building.planned_capacity = amount;
        building.under_construction_capacity = amount;
        building.construction_progress = 0.0;
        building.completion_tick = tick + construction_duration(config_, density);
        building.state = building.capacity[use_index(use)] > 0.0 ? DevelopmentState::Redeveloping : DevelopmentState::Developing;
        building.creation_tick = building.capacity[use_index(use)] > 0.0 ? building.creation_tick : tick;
        ++starts;
        ++metrics_.construction_starts;
        started_capacity += amount;
    }
    for (const auto& unit : units_) {
        for (const auto reason : unit.blocked_reason) {
            ++metrics_.blocked_reason_counts[static_cast<std::size_t>(reason)];
        }
    }
    const auto construction_start = std::chrono::steady_clock::now();
    for (std::size_t chunk = 0; chunk < units_.size(); ++chunk) {
        for (std::size_t use = 0; use < BuildingUseCount; ++use) {
            if (static_cast<BuildingUse>(use) != BuildingUse::Mixed) complete_record(chunk, static_cast<BuildingUse>(use), tick, housing, land_use_system);
        }
    }
    metrics_.construction_update_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - construction_start).count();
    metrics_.updated = true;
    has_update_tick_ = true;
    last_update_tick_ = tick;
    refresh_metrics(tick);
    metrics_.stable = validate_invariants();
    std::uint64_t hash = config_.seed;
    for (const auto& unit : units_) {
        hash = mix(hash, unit.stable_id);
        for (const auto value : unit.pressure) hash = mix(hash, bits(value));
        for (const auto value : unit.capacity) hash = mix(hash, bits(value));
        for (const auto value : unit.occupancy) hash = mix(hash, bits(value));
    }
    for (const auto& building : buildings_) {
        hash = mix(hash, building.id); hash = mix(hash, building.generation); hash = mix(hash, static_cast<std::uint64_t>(building.state));
        hash = mix(hash, bits(building.condition)); hash = mix(hash, bits(building.under_construction_capacity)); hash = mix(hash, building.completion_tick);
    }
    metrics_.state_hash = hash;
    metrics_.full_update_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return metrics_;
}

BuildingDevelopmentPersistentState BuildingDevelopmentSystem::capture_persistent_state() const {
    return {config_, units_, buildings_, metrics_, dirty_chunks_, background_cursor_, last_update_tick_, has_update_tick_};
}

BuildingDevelopmentMetrics BuildingDevelopmentSystem::plan_parcels(std::uint64_t tick_value,
    const ParcelBuildingSystem& parcels, std::span<ParcelDevelopmentInput> inputs) {
    metrics_.updated = false;
    if (!config_.enabled || inputs.size() != units_.size()) return metrics_;
    if (!has_update_tick_ || (tick_value > last_update_tick_ &&
        tick_value - last_update_tick_ >= std::max(120U,config_.update_period))) {
        std::vector<double> conditions(units_.size()), counts(units_.size());
        for (auto& summary : buildings_) {
            summary.capacity = {}; summary.occupancy = {};
            summary.planned_capacity = summary.under_construction_capacity = 0.0;
            summary.state = DevelopmentState::Vacant;
            summary.condition = 1.0; summary.construction_progress = 0.0;
            summary.density = DevelopmentDensity::Low; summary.completion_tick = 0;
        }
        for (const auto& source : parcels.buildings()) {
            const auto* parcel = parcels.find(source.parcel);
            if (!parcel || parcel->chunk_index >= units_.size() ||
                source.lifecycle == BuildingLifecycleState::Demolished) continue;
            const auto chunk = parcel->chunk_index;
            conditions[chunk] += source.condition; counts[chunk] += 1.0;
            const std::array capacity{source.residential_capacity, source.commercial_capacity,
                source.industrial_capacity, 0.0, source.office_capacity};
            const std::array occupancy{source.residential_occupancy, source.commercial_occupancy,
                source.industrial_occupancy, 0.0, source.office_occupancy};
            for (std::size_t use = 0; use < BuildingUseCount; ++use) {
                if (capacity[use] <= 0.0) continue;
                auto& summary = record(chunk, static_cast<BuildingUse>(use));
                summary.capacity[use] += capacity[use];
                summary.occupancy[use] += occupancy[use];
                summary.condition = std::min(summary.condition, source.condition);
                summary.density = std::max(summary.density, source.development_level);
                const auto state = source.lifecycle == BuildingLifecycleState::UnderConstruction ? DevelopmentState::Developing :
                    source.lifecycle == BuildingLifecycleState::Abandoned ? DevelopmentState::Abandoned :
                    source.lifecycle == BuildingLifecycleState::Declining ? DevelopmentState::Declining :
                    source.lifecycle == BuildingLifecycleState::RedevelopmentCandidate ? DevelopmentState::Redeveloping : DevelopmentState::Occupied;
                if (summary.state == DevelopmentState::Vacant || state > summary.state) summary.state = state;
                if (source.lifecycle == BuildingLifecycleState::UnderConstruction) {
                    summary.under_construction_capacity += capacity[use];
                    summary.completion_tick = source.construction_started_tick + source.construction_duration;
                }
            }
        }
        metrics_.blocked_reason_counts = {};
        std::uint64_t hash = config_.seed;
        for (std::size_t chunk = 0; chunk < units_.size(); ++chunk) {
            auto& unit = units_[chunk]; const auto& input = inputs[chunk];
            unit.average_condition = counts[chunk] > 0.0 ? conditions[chunk] / counts[chunk] : 1.0;
            unit.average_land_value = clamp01(input.land_value);
            unit.last_evaluated_tick = tick_value; ++unit.evaluation_count;
            double capacity_sum = 0.0;
            for (std::size_t use = 0; use < BuildingUseCount; ++use) {
                const auto kind = static_cast<BuildingUse>(use);
                const double access = kind == BuildingUse::Industrial ? input.freight_accessibility : input.accessibility;
                const double viability = clamp01(0.45 * (1.0 - input.vacancy[use]) +
                    0.20 * input.utility_capacity + 0.15 * access +
                    0.10 * input.civic_quality + 0.10 * input.land_value_for(kind) -
                    0.15 * input.tax_burden_for(kind));
                // Keep observed demand necessary: infrastructure cannot invent
                // tenants or financing for an empty, unconnected district.
                const double pressure = clamp01(input.demand[use]) *
                    clamp01(0.50 + 0.25 * access + 0.25 * viability);
                unit.pressure[use] += (pressure - unit.pressure[use]) * config_.pressure_smoothing;
                unit.viability[use] += (viability - unit.viability[use]) * config_.viability_smoothing;
                unit.redevelopment_pressure[use] = clamp01(0.40 * input.land_value_for(kind) +
                    0.30 * access + 0.20 * input.rail_accessibility + 0.10 * (1.0 - unit.average_condition));
                unit.capacity[use] = record(chunk,kind).capacity[use];
                config_.max_capacity_per_chunk = std::max(config_.max_capacity_per_chunk,unit.capacity[use]);
                unit.occupancy[use] = std::min(unit.capacity[use],record(chunk,kind).occupancy[use]);
                unit.vacancy[use] = clamp01(input.vacancy[use]);
                capacity_sum += unit.capacity[use];
                unit.blocked_reason[use] = input.utility_capacity < config_.utility_hard_constraint ? DevelopmentBlockedReason::Utility :
                    access < 0.10 ? DevelopmentBlockedReason::Accessibility :
                    input.demand[use] < config_.pressure_threshold ? DevelopmentBlockedReason::NoDemand :
                    unit.vacancy[use] > config_.vacancy_threshold && unit.capacity[use] > 0.0 ? DevelopmentBlockedReason::ExcessVacancy :
                    DevelopmentBlockedReason::None;
                ++metrics_.blocked_reason_counts[static_cast<std::size_t>(unit.blocked_reason[use])];
                auto& summary = record(chunk, kind);
                summary.development_pressure = unit.pressure[use]; summary.viability = unit.viability[use];
                summary.redevelopment_pressure = unit.redevelopment_pressure[use];
                summary.blocked_reason = unit.blocked_reason[use];
                hash = mix(hash, bits(unit.pressure[use])); hash = mix(hash, bits(unit.viability[use]));
                hash = mix(hash, bits(unit.capacity[use])); hash = mix(hash, bits(unit.occupancy[use]));
            }
            for (std::size_t use = 0; use < BuildingUseCount; ++use)
                unit.use_shares[use] = capacity_sum > 0.0 ? unit.capacity[use] / capacity_sum : 0.0;
            dirty_chunks_[chunk] = 0U;
        }
        has_update_tick_ = true; last_update_tick_ = tick_value;
        metrics_.tick = tick_value; refresh_metrics(tick_value);
        metrics_.updated = true; metrics_.state_hash = hash;
        metrics_.stable = validate_invariants();
    }
    for (std::size_t chunk = 0; chunk < inputs.size(); ++chunk) {
        auto& input = inputs[chunk];
        if (input.starter_bootstrap) continue;
        for (std::size_t use = 0; use < BuildingUseCount; ++use)
            input.demand[use] = clamp01(input.demand[use] * (0.85 + 0.30 * units_[chunk].pressure[use]));
    }
    return metrics_;
}

bool BuildingDevelopmentSystem::restore_persistent_state(const BuildingDevelopmentPersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) { if (error != nullptr) *error = message; return false; };
    const auto count = world_.chunks().size();
    if (state.units.size() != count || state.buildings.size() != count * BuildingUseCount || state.dirty_chunks.size() != count) return fail("building state size mismatch");
    config_ = state.config; units_ = state.units; buildings_ = state.buildings; metrics_ = state.metrics; dirty_chunks_ = state.dirty_chunks;
    background_cursor_ = state.background_cursor; last_update_tick_ = state.last_update_tick; has_update_tick_ = state.has_update_tick;
    return validate_invariants() ? true : fail("building invariant failure");
}

bool BuildingDevelopmentSystem::validate_invariants() const noexcept {
    const auto finite01 = [](double value) { return std::isfinite(value) && value >= 0.0 && value <= 1.0; };
    if (units_.size() != world_.chunks().size() || buildings_.size() != units_.size() * BuildingUseCount || dirty_chunks_.size() != units_.size() ||
        config_.update_period == 0U || config_.max_evaluations_per_update == 0U || config_.max_starts_per_update == 0U || config_.max_redevelopments_per_update == 0U ||
        !std::isfinite(config_.rate_limit_capacity_per_update) || config_.rate_limit_capacity_per_update <= 0.0 ||
        !std::isfinite(config_.max_capacity_per_chunk) || config_.max_capacity_per_chunk <= 0.0 ||
        !finite01(config_.pressure_threshold) || !finite01(config_.viability_threshold) || !finite01(config_.redevelopment_threshold) ||
        !finite01(config_.redevelopment_hysteresis) || !finite01(config_.decline_threshold) || !finite01(config_.abandonment_threshold) ||
        !finite01(config_.vacancy_threshold) || !finite01(config_.pressure_smoothing) || !finite01(config_.viability_smoothing) ||
        !finite01(config_.condition_smoothing) || !finite01(config_.medium_density_threshold) || !finite01(config_.high_density_threshold) ||
        !finite01(config_.utility_hard_constraint) || !finite01(config_.abandonment_capacity_factor) || !finite01(config_.demolition_capacity_factor)) return false;
    for (std::size_t index = 0; index < units_.size(); ++index) {
        const auto& unit = units_[index];
        double shares = 0.0;
        if (unit.stable_id == 0 || unit.chunk_index != index || !finite01(unit.average_land_value) || !finite01(unit.average_condition) ||
            static_cast<std::uint8_t>(unit.selected_density) > static_cast<std::uint8_t>(DevelopmentDensity::High)) return false;
        for (std::size_t use = 0; use < BuildingUseCount; ++use) {
            if (!std::isfinite(unit.pressure[use]) || unit.pressure[use] < 0.0 || unit.pressure[use] > 1.0 ||
                !std::isfinite(unit.viability[use]) || unit.viability[use] < 0.0 || unit.viability[use] > 1.0 ||
                !std::isfinite(unit.capacity[use]) || unit.capacity[use] < 0.0 || !std::isfinite(unit.occupancy[use]) || unit.occupancy[use] < 0.0 ||
                unit.capacity[use] > config_.max_capacity_per_chunk + 1.0e-5 || unit.occupancy[use] > unit.capacity[use] + 1.0e-5 ||
                !finite01(unit.vacancy[use]) || !finite01(unit.use_shares[use]) || static_cast<std::uint8_t>(unit.blocked_reason[use]) > static_cast<std::uint8_t>(DevelopmentBlockedReason::RedevelopmentThreshold)) return false;
            shares += unit.use_shares[use];
        }
        if (shares > 1.0 + 1.0e-5) return false;
        for (std::size_t use = 0; use < BuildingUseCount; ++use) {
            if (static_cast<BuildingUse>(use) == BuildingUse::Mixed) continue;
            const auto& building = record(index, static_cast<BuildingUse>(use));
            if (building.id == 0 || building.generation == 0 || building.chunk_index != index || building.use != static_cast<BuildingUse>(use) ||
                static_cast<std::uint8_t>(building.density) > static_cast<std::uint8_t>(DevelopmentDensity::High) ||
                static_cast<std::uint8_t>(building.state) > static_cast<std::uint8_t>(DevelopmentState::Redeveloping) ||
                static_cast<std::uint8_t>(building.blocked_reason) > static_cast<std::uint8_t>(DevelopmentBlockedReason::RedevelopmentThreshold) ||
                !std::isfinite(building.condition) || building.condition < 0.0 || building.condition > 1.0 ||
                !std::isfinite(building.construction_progress) || building.construction_progress < 0.0 || building.construction_progress > 1.0 ||
                !std::isfinite(building.under_construction_capacity) || building.under_construction_capacity < 0.0 || building.under_construction_capacity > config_.max_capacity_per_chunk + 1.0e-5 ||
                !std::isfinite(building.capacity[use]) || building.capacity[use] < 0.0 || building.capacity[use] > config_.max_capacity_per_chunk + 1.0e-5) return false;
        }
    }
    return true;
}

} // namespace metroplex::building

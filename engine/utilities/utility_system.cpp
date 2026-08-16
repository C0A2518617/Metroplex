#include "engine/utilities/utility_system.h"

#include "engine/finance/municipal_finance.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace metroplex::utilities {
namespace {
constexpr std::uint64_t HashOffset = 1469598103934665603ULL;
constexpr std::uint64_t HashPrime = 1099511628211ULL;
std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept { hash ^= value; return hash * HashPrime; }
std::uint64_t bits(double value) noexcept { return std::bit_cast<std::uint64_t>(value); }
std::size_t index(UtilityKind kind) noexcept { return static_cast<std::size_t>(kind); }
bool finite_nonnegative(double value) noexcept { return std::isfinite(value) && value >= 0.0; }
double ratio(double supplied, double demand) noexcept { return demand > 0.0 ? std::clamp(supplied / demand, 0.0, 1.0) : 1.0; }
bool covers(const UtilityFacility& facility, std::size_t chunk_index) noexcept {
    const auto a = static_cast<std::int64_t>(facility.anchor_chunk);
    const auto b = static_cast<std::int64_t>(chunk_index);
    return std::abs(a - b) <= static_cast<std::int64_t>(facility.coverage_radius);
}
}

UtilitySystem::UtilitySystem(std::size_t chunk_count, UtilityConfig config)
    : config_(config), chunks_(chunk_count) {
    if (config_.update_period == 0U) config_.update_period = 1U;
    config_.shortage_penalty_floor = std::clamp(config_.shortage_penalty_floor, 0.05, 1.0);
    config_.service_smoothing = std::clamp(config_.service_smoothing, 0.0, 1.0);
    recompute_hash();
}

bool UtilitySystem::add_facility(UtilityFacility facility) {
    if (facility.id == 0U || facility.anchor_chunk >= chunks_.size() || !finite_nonnegative(facility.capacity) ||
        !finite_nonnegative(facility.secondary_capacity) || !finite_nonnegative(facility.construction_cost) ||
        !finite_nonnegative(facility.operating_cost_per_tick) || !finite_nonnegative(facility.maintenance_cost_per_tick) ||
        static_cast<std::size_t>(facility.kind) >= UtilityKindCount ||
        std::any_of(facilities_.begin(), facilities_.end(), [&](const auto& value) { return value.id == facility.id; })) return false;
    facilities_.push_back(facility);
    std::sort(facilities_.begin(), facilities_.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
    recompute_hash();
    return true;
}

bool UtilitySystem::set_facility_active(std::uint64_t id, bool active) noexcept {
    const auto it = std::lower_bound(facilities_.begin(), facilities_.end(), id,
        [](const auto& facility, std::uint64_t value) { return facility.id < value; });
    if (it == facilities_.end() || it->id != id) return false;
    it->active = active; recompute_hash(); return true;
}

bool UtilitySystem::set_facility_capacity(std::uint64_t id, double capacity, double secondary_capacity) noexcept {
    if (!finite_nonnegative(capacity) || !finite_nonnegative(secondary_capacity)) return false;
    const auto it = std::lower_bound(facilities_.begin(), facilities_.end(), id,
        [](const auto& facility, std::uint64_t value) { return facility.id < value; });
    if (it == facilities_.end() || it->id != id) return false;
    it->capacity = capacity; it->secondary_capacity = secondary_capacity; recompute_hash(); return true;
}

UtilityMetrics UtilitySystem::tick(std::uint64_t tick_value, const world::ChunkWorld& world,
    const economy::AggregateEconomy& economy, double rail_trips, double water_source_availability) {
    metrics_.updated = false;
    if (world.chunks().size() != chunks_.size() || economy.chunks().size() != chunks_.size()) { metrics_.stable = false; return metrics_; }
    if (has_update_tick_ && tick_value - last_update_tick_ < config_.update_period) return metrics_;
    water_source_availability = std::clamp(std::isfinite(water_source_availability) ? water_source_availability : 0.0, 0.0, 1.0);
    rail_trips = std::max(0.0, std::isfinite(rail_trips) ? rail_trips : 0.0);
    metrics_ = {}; metrics_.updated = true; metrics_.stable = true; metrics_.tick = tick_value;
    std::array<std::vector<bool>, UtilityKindCount> covered;
    for (auto& values : covered) values.assign(chunks_.size(), false);
    std::array<double, UtilityKindCount> collection_capacity{};
    for (const auto& facility : facilities_) {
        if (!facility.active) continue;
        const auto kind = index(facility.kind);
        metrics_.services[kind].capacity += facility.capacity;
        collection_capacity[kind] += facility.secondary_capacity > 0.0 ? facility.secondary_capacity : facility.capacity;
        metrics_.services[kind].operating_cost += facility.operating_cost_per_tick + facility.maintenance_cost_per_tick;
        metrics_.total_construction_cost += facility.construction_cost;
        for (std::size_t chunk = 0; chunk < chunks_.size(); ++chunk) if (covers(facility, chunk)) covered[kind][chunk] = true;
    }
    metrics_.services[index(UtilityKind::Water)].capacity *= water_source_availability;
    const double rail_per_chunk = chunks_.empty() ? 0.0 : rail_trips * config_.rail_power_per_trip / static_cast<double>(chunks_.size());
    for (std::size_t chunk_index = 0; chunk_index < chunks_.size(); ++chunk_index) {
        auto& output = chunks_[chunk_index];
        output.chunk = world.chunks()[chunk_index].coord();
        const auto population = static_cast<double>(world.chunks()[chunk_index].aggregate().population);
        const auto& economic = economy.chunks()[chunk_index];
        output.electricity_demand = {population * config_.residential_power_per_person,
            economic.commercial_activity * config_.commercial_power_per_activity + economic.office_activity * config_.office_power_per_activity,
            economic.industrial_activity * config_.industrial_power_per_activity,
            population * config_.civic_power_per_person, rail_per_chunk};
        output.demand[index(UtilityKind::Electricity)] = 0.0;
        for (const auto value : output.electricity_demand) output.demand[index(UtilityKind::Electricity)] += value;
        output.demand[index(UtilityKind::Water)] = population * config_.water_per_person + economic.commercial_activity * config_.commercial_water_per_activity + economic.industrial_activity * config_.industrial_water_per_activity + economic.office_activity * config_.office_water_per_activity;
        output.demand[index(UtilityKind::Sewage)] = output.demand[index(UtilityKind::Water)] * config_.sewage_return_fraction;
        output.demand[index(UtilityKind::SolidWaste)] = population * config_.waste_per_person + (economic.commercial_activity + economic.industrial_activity + economic.office_activity) * config_.waste_per_activity;
        output.demand[index(UtilityKind::Telecommunications)] = population * config_.telecom_per_person + economic.commercial_activity * config_.telecom_per_commercial_activity + economic.office_activity * config_.telecom_per_office_activity;
        for (std::size_t kind = 0; kind < UtilityKindCount; ++kind) metrics_.services[kind].demand += output.demand[kind];
    }
    for (std::size_t kind = 0; kind < UtilityKindCount; ++kind) {
        double covered_demand = 0.0;
        for (std::size_t chunk = 0; chunk < chunks_.size(); ++chunk) if (covered[kind][chunk]) covered_demand += chunks_[chunk].demand[kind];
        const auto effective_capacity = (kind == index(UtilityKind::Sewage) || kind == index(UtilityKind::SolidWaste))
            ? std::min(metrics_.services[kind].capacity, collection_capacity[kind]) : metrics_.services[kind].capacity;
        const auto supply_ratio = ratio(effective_capacity, covered_demand);
        for (std::size_t chunk = 0; chunk < chunks_.size(); ++chunk) {
            auto& output = chunks_[chunk];
            const double target = covered[kind][chunk] ? supply_ratio : (output.demand[kind] == 0.0 ? 1.0 : 0.0);
            output.service_ratio[kind] += (target - output.service_ratio[kind]) * config_.service_smoothing;
            output.service_ratio[kind] = std::clamp(output.service_ratio[kind], 0.0, 1.0);
            metrics_.services[kind].supplied += output.demand[kind] * output.service_ratio[kind];
        }
        auto& diagnostic = metrics_.services[kind];
        diagnostic.shortage = std::max(0.0, diagnostic.demand - diagnostic.supplied);
        diagnostic.coverage = diagnostic.demand > 0.0 ? std::clamp(covered_demand / diagnostic.demand, 0.0, 1.0) : 1.0;
        diagnostic.utilization = effective_capacity > 0.0 ? diagnostic.supplied / effective_capacity : (diagnostic.demand > 0.0 ? 1.0 : 0.0);
        diagnostic.reserve_margin = diagnostic.demand > 0.0 ? (effective_capacity - diagnostic.demand) / diagnostic.demand : 1.0;
        metrics_.total_operating_cost += diagnostic.operating_cost;
    }
    double modifier_sum = 0.0;
    for (auto& output : chunks_) {
        const double waste_generated = output.demand[index(UtilityKind::SolidWaste)];
        const double waste_processed = waste_generated * output.service_ratio[index(UtilityKind::SolidWaste)];
        output.waste_backlog = std::max(0.0, output.waste_backlog + waste_generated - waste_processed);
        const double core = output.service_ratio[index(UtilityKind::Electricity)] * 0.30 + output.service_ratio[index(UtilityKind::Water)] * 0.22 +
            output.service_ratio[index(UtilityKind::Sewage)] * 0.18 + output.service_ratio[index(UtilityKind::SolidWaste)] * 0.12 +
            output.service_ratio[index(UtilityKind::Telecommunications)] * 0.18;
        output.economic_service_modifier = std::clamp(config_.shortage_penalty_floor + (1.0 - config_.shortage_penalty_floor) * core,
            config_.shortage_penalty_floor, 1.0);
        modifier_sum += output.economic_service_modifier;
    }
    metrics_.average_economic_modifier = chunks_.empty() ? 1.0 : modifier_sum / static_cast<double>(chunks_.size());
    metrics_.memory_bytes = facilities_.capacity() * sizeof(UtilityFacility) + chunks_.capacity() * sizeof(ChunkUtilityState);
    last_update_tick_ = tick_value; has_update_tick_ = true; recompute_hash(); metrics_.stable = validate_invariants();
    return metrics_;
}

void UtilitySystem::apply_economy_feedback(economy::AggregateEconomy& economy) const {
    if (economy.chunk_count() != chunks_.size()) return;
    std::vector<economy::InfrastructureServiceInput> inputs(chunks_.size());
    for (std::size_t i = 0; i < chunks_.size(); ++i) {
        inputs[i].chunk = chunks_[i].chunk;
        inputs[i].power_service_ratio = chunks_[i].service_ratio[index(UtilityKind::Electricity)];
        inputs[i].water_service_ratio = chunks_[i].service_ratio[index(UtilityKind::Water)];
        inputs[i].sewage_service_ratio = chunks_[i].service_ratio[index(UtilityKind::Sewage)];
    }
    economy.set_infrastructure_services(inputs, metrics_.state_hash, 0U);
}

void UtilitySystem::apply_finance_cost(finance::MunicipalFinanceSystem& finance) const noexcept {
    finance.set_utility_operating_cost(metrics_.total_operating_cost);
}

bool UtilitySystem::validate_invariants() const noexcept {
    if (config_.update_period == 0U || !finite_nonnegative(config_.shortage_penalty_floor) || config_.shortage_penalty_floor > 1.0 ||
        !finite_nonnegative(config_.service_smoothing) || config_.service_smoothing > 1.0) return false;
    std::unordered_set<std::uint64_t> ids;
    for (const auto& facility : facilities_) if (facility.id == 0U || facility.anchor_chunk >= chunks_.size() || !ids.insert(facility.id).second ||
        static_cast<std::size_t>(facility.kind) >= UtilityKindCount || !finite_nonnegative(facility.capacity) || !finite_nonnegative(facility.secondary_capacity) ||
        !finite_nonnegative(facility.construction_cost) || !finite_nonnegative(facility.operating_cost_per_tick) || !finite_nonnegative(facility.maintenance_cost_per_tick)) return false;
    for (const auto& chunk : chunks_) {
        for (const auto value : chunk.demand) if (!finite_nonnegative(value)) return false;
        for (const auto value : chunk.service_ratio) if (!finite_nonnegative(value) || value > 1.0) return false;
        for (const auto value : chunk.electricity_demand) if (!finite_nonnegative(value)) return false;
        if (!finite_nonnegative(chunk.waste_backlog) || !finite_nonnegative(chunk.economic_service_modifier) || chunk.economic_service_modifier > 1.0) return false;
    }
    for (const auto& diagnostic : metrics_.services) if (!finite_nonnegative(diagnostic.demand) || !finite_nonnegative(diagnostic.supplied) ||
        !finite_nonnegative(diagnostic.capacity) || !finite_nonnegative(diagnostic.utilization) || !finite_nonnegative(diagnostic.shortage) ||
        !finite_nonnegative(diagnostic.coverage) || diagnostic.coverage > 1.0 || !finite_nonnegative(diagnostic.operating_cost) || !std::isfinite(diagnostic.reserve_margin)) return false;
    return std::isfinite(metrics_.average_economic_modifier) && metrics_.average_economic_modifier >= 0.0 && metrics_.average_economic_modifier <= 1.0;
}

UtilityPersistentState UtilitySystem::capture_persistent_state() const { return {config_, facilities_, chunks_, metrics_, last_update_tick_, has_update_tick_}; }

bool UtilitySystem::restore_persistent_state(const UtilityPersistentState& state, std::string* error) {
    const auto fail = [&](const char* message) { if (error != nullptr) *error = message; return false; };
    UtilitySystem candidate(state.chunks.size(), state.config);
    candidate.facilities_ = state.facilities; candidate.chunks_ = state.chunks; candidate.metrics_ = state.metrics;
    candidate.last_update_tick_ = state.last_update_tick; candidate.has_update_tick_ = state.has_update_tick;
    if (!candidate.validate_invariants()) return fail("invalid utility persistent state");
    candidate.recompute_hash();
    if (state.metrics.state_hash != 0U && candidate.metrics_.state_hash != state.metrics.state_hash) return fail("utility state hash mismatch");
    *this = std::move(candidate); return true;
}

void UtilitySystem::recompute_hash() noexcept {
    std::uint64_t hash = HashOffset;
    hash = mix(hash, last_update_tick_); hash = mix(hash, has_update_tick_ ? 1U : 0U);
    for (const auto& facility : facilities_) { hash = mix(hash, facility.id); hash = mix(hash, static_cast<std::uint8_t>(facility.kind)); hash = mix(hash, facility.anchor_chunk); hash = mix(hash, facility.coverage_radius); hash = mix(hash, bits(facility.capacity)); hash = mix(hash, bits(facility.secondary_capacity)); hash = mix(hash, facility.active ? 1U : 0U); }
    for (const auto& chunk : chunks_) { hash = mix(hash, static_cast<std::uint32_t>(chunk.chunk.x)); hash = mix(hash, static_cast<std::uint32_t>(chunk.chunk.y)); for (const auto value : chunk.demand) hash = mix(hash, bits(value)); for (const auto value : chunk.service_ratio) hash = mix(hash, bits(value)); hash = mix(hash, bits(chunk.waste_backlog)); hash = mix(hash, bits(chunk.economic_service_modifier)); }
    metrics_.state_hash = hash;
}

} // namespace metroplex::utilities

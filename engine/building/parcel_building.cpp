#include "engine/building/parcel_building.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <utility>
#include <unordered_set>

namespace metroplex::building {
namespace {
constexpr std::uint64_t Offset = 1469598103934665603ULL;
constexpr std::uint64_t Prime = 1099511628211ULL;
std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept { return (hash ^ value) * Prime; }
std::uint64_t bits(double value) noexcept { return std::bit_cast<std::uint64_t>(value); }
std::uint64_t splitmix64(std::uint64_t value) noexcept { value += 0x9E3779B97F4A7C15ULL; value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL; value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL; return value ^ (value >> 31U); }
bool finite_nonnegative(double value) noexcept { return std::isfinite(value) && value >= 0.0; }
std::size_t use_index(BuildingUse use) noexcept { return static_cast<std::size_t>(use); }
}

ParcelBuildingSystem::ParcelBuildingSystem(std::size_t chunk_count, ParcelBuildingConfig config)
    : config_(config), dirty_chunks_(chunk_count, 1U), parcel_begin_by_chunk_(chunk_count), parcel_count_by_chunk_(chunk_count) {
    config_.maximum_parcels_per_chunk = std::max(1U, config_.maximum_parcels_per_chunk);
    refresh_metrics();
}

bool ParcelBuildingSystem::mark_chunk_dirty(std::uint32_t chunk_index) noexcept {
    if (chunk_index >= dirty_chunks_.size()) return false; dirty_chunks_[chunk_index] = 1U; return true;
}

std::vector<ParcelRecord> ParcelBuildingSystem::form_chunk(std::uint32_t chunk_index, const ParcelFormationInput& input) const {
    std::vector<ParcelRecord> result;
    if (!finite_nonnegative(input.road_access) || input.road_access < config_.road_access_threshold ||
        !finite_nonnegative(input.terrain_suitability) || input.terrain_suitability < config_.terrain_suitability_threshold ||
        !finite_nonnegative(input.water_exclusion) || input.water_exclusion > config_.maximum_water_exclusion ||
        !finite_nonnegative(input.usable_fraction) || input.usable_fraction <= 0.0 || input.municipality == 0U) return result;
    const double usable_width = config_.chunk_world_size * std::clamp(input.usable_fraction, 0.0, 1.0);
    const auto target_count = static_cast<std::uint32_t>(std::clamp(std::floor(usable_width / config_.maximum_frontage), 1.0,
        static_cast<double>(config_.maximum_parcels_per_chunk)));
    const double frontage = std::clamp(usable_width / static_cast<double>(target_count), config_.minimum_frontage, config_.maximum_frontage);
    const double depth = config_.usable_depth * input.terrain_suitability * (1.0 - input.water_exclusion);
    if (frontage * depth < config_.minimum_area) return result;
    const double chunk_x = static_cast<double>(chunk_index % 1024U) * config_.chunk_world_size;
    const double chunk_z = static_cast<double>(chunk_index / 1024U) * config_.chunk_world_size;
    result.reserve(target_count);
    for (std::uint32_t slot = 0; slot < target_count; ++slot) {
        const auto seed = splitmix64(config_.seed ^ (static_cast<std::uint64_t>(chunk_index) << 32U) ^ slot);
        const double jitter = (static_cast<double>(seed & 0xFFFFU) / 65535.0 - 0.5) * std::min(2.0, frontage * 0.1);
        ParcelRecord parcel{}; parcel.chunk_index = chunk_index; parcel.municipality = input.municipality;
        parcel.footprint = {chunk_x + (static_cast<double>(slot) + 0.5) * frontage + jitter, chunk_z + depth * 0.5 + 4.0,
            frontage * 0.92, depth, 0.0};
        parcel.area = parcel.footprint.width * parcel.footprint.depth; parcel.road_access = std::clamp(input.road_access, 0.0, 1.0);
        parcel.road_id = input.road_id; parcel.land_use = input.preferred_land_use; parcel.terrain_suitability = input.terrain_suitability;
        parcel.water_exclusion = input.water_exclusion; result.push_back(parcel);
    }
    return result;
}

std::uint64_t ParcelBuildingSystem::rebuild_dirty(std::span<const ParcelFormationInput> inputs, std::uint32_t maximum_chunks) {
    if (inputs.size() != dirty_chunks_.size() || maximum_chunks == 0U) return 0U;
    std::uint64_t rebuilt = 0U;
    for (std::uint32_t chunk = 0; chunk < dirty_chunks_.size() && rebuilt < maximum_chunks; ++chunk) {
        if (dirty_chunks_[chunk] == 0U) continue;
        const auto begin = parcel_begin_by_chunk_[chunk]; const auto count = parcel_count_by_chunk_[chunk];
        bool occupied = false; for (std::uint32_t i = 0; i < count; ++i) if (parcels_[begin + i].building.id != 0U) occupied = true;
        if (!occupied) {
            parcels_.erase(parcels_.begin() + begin, parcels_.begin() + begin + count);
            auto formed = form_chunk(chunk, inputs[chunk]);
            for (auto& parcel : formed) { parcel.id = next_parcel_id_++; parcel.generation = 1U; }
            parcels_.insert(parcels_.begin() + begin, formed.begin(), formed.end());
        }
        dirty_chunks_[chunk] = 0U; ++rebuilt; rebuild_chunk_index();
    }
    refresh_metrics(); return rebuilt;
}

BuildingReference ParcelBuildingSystem::create_building(ParcelReference parcel_reference, BuildingEntity prototype) {
    auto* parcel = find(parcel_reference);
    if (parcel == nullptr || parcel->building.id != 0U || parcel->development_state == ParcelDevelopmentState::Demolished ||
        prototype.floor_count == 0U || !finite_nonnegative(prototype.floor_area) || prototype.floor_area <= 0.0 || prototype.asset_id == 0U) return {};
    prototype.id = next_building_id_++; prototype.generation = 1U; prototype.parcel = parcel_reference;
    prototype.municipality = parcel->municipality; prototype.land_use = parcel->land_use;
    if (prototype.variation_seed == 0U) prototype.variation_seed = splitmix64(config_.seed ^ prototype.id);
    buildings_.push_back(prototype); std::sort(buildings_.begin(), buildings_.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
    parcel->building = {prototype.id, prototype.generation};
    parcel->development_state = prototype.lifecycle == BuildingLifecycleState::UnderConstruction ? ParcelDevelopmentState::UnderConstruction : ParcelDevelopmentState::Developed;
    refresh_metrics(); return parcel->building;
}

bool ParcelBuildingSystem::demolish(BuildingReference reference) {
    auto* building = find(reference); if (building == nullptr || building->lifecycle == BuildingLifecycleState::Demolished) return false;
    auto* parcel = find(building->parcel); if (parcel == nullptr || parcel->building.id != building->id || parcel->building.generation != building->generation) return false;
    building->lifecycle = BuildingLifecycleState::Demolished; building->residential_occupancy = 0.0; building->commercial_occupancy = 0.0;
    building->industrial_occupancy = 0.0; building->employment_occupancy = 0.0; ++building->generation;
    parcel->building = {}; parcel->development_state = ParcelDevelopmentState::Vacant; ++parcel->generation;
    refresh_metrics(); return true;
}

const ParcelRecord* ParcelBuildingSystem::find(ParcelReference reference) const noexcept { const auto it = std::find_if(parcels_.begin(), parcels_.end(), [&](const auto& value) { return value.id == reference.id; }); return it != parcels_.end() && it->generation == reference.generation ? &*it : nullptr; }
const BuildingEntity* ParcelBuildingSystem::find(BuildingReference reference) const noexcept { const auto it = std::lower_bound(buildings_.begin(), buildings_.end(), reference.id, [](const auto& value, BuildingId id) { return value.id < id; }); return it != buildings_.end() && it->id == reference.id && it->generation == reference.generation ? &*it : nullptr; }
ParcelRecord* ParcelBuildingSystem::find(ParcelReference reference) noexcept { return const_cast<ParcelRecord*>(std::as_const(*this).find(reference)); }
BuildingEntity* ParcelBuildingSystem::find(BuildingReference reference) noexcept { return const_cast<BuildingEntity*>(std::as_const(*this).find(reference)); }

std::span<const ParcelRecord> ParcelBuildingSystem::parcels_for_chunk(std::uint32_t chunk_index) const noexcept {
    if (chunk_index >= parcel_begin_by_chunk_.size()) return {}; return std::span<const ParcelRecord>(parcels_).subspan(parcel_begin_by_chunk_[chunk_index], parcel_count_by_chunk_[chunk_index]);
}

void ParcelBuildingSystem::rebuild_chunk_index() {
    std::sort(parcels_.begin(), parcels_.end(), [](const auto& a, const auto& b) { return a.chunk_index != b.chunk_index ? a.chunk_index < b.chunk_index : a.id < b.id; });
    std::fill(parcel_begin_by_chunk_.begin(), parcel_begin_by_chunk_.end(), 0U); std::fill(parcel_count_by_chunk_.begin(), parcel_count_by_chunk_.end(), 0U);
    std::uint32_t cursor = 0U; for (std::uint32_t chunk = 0; chunk < dirty_chunks_.size(); ++chunk) { parcel_begin_by_chunk_[chunk] = cursor; while (cursor < parcels_.size() && parcels_[cursor].chunk_index == chunk) { ++parcel_count_by_chunk_[chunk]; ++cursor; } }
}

void ParcelBuildingSystem::refresh_metrics() {
    metrics_ = {}; metrics_.stable = true; metrics_.parcel_count = parcels_.size(); metrics_.building_count = 0U;
    for (const auto& parcel : parcels_) { if (parcel.building.id == 0U) ++metrics_.vacant_parcels; else ++metrics_.developed_parcels; }
    for (const auto& building : buildings_) {
        if (building.lifecycle == BuildingLifecycleState::Demolished) continue; ++metrics_.building_count;
        ++metrics_.buildings_by_use[use_index(building.land_use)]; ++metrics_.buildings_by_density[static_cast<std::size_t>(building.development_level)];
        metrics_.total_floor_area += building.floor_area; metrics_.residential_capacity += building.residential_capacity;
        metrics_.employment_capacity += building.employment_capacity; metrics_.residential_occupancy += building.residential_occupancy;
        metrics_.employment_occupancy += building.employment_occupancy;
    }
    metrics_.parcel_state_bytes = parcels_.capacity() * sizeof(ParcelRecord) + parcel_begin_by_chunk_.capacity() * sizeof(std::uint32_t) + parcel_count_by_chunk_.capacity() * sizeof(std::uint32_t) + dirty_chunks_.capacity();
    metrics_.building_state_bytes = buildings_.capacity() * sizeof(BuildingEntity); recompute_hash(); metrics_.stable = validate_invariants();
}

bool ParcelBuildingSystem::validate_invariants() const noexcept {
    if (!finite_nonnegative(config_.chunk_world_size) || config_.chunk_world_size <= 0.0 || config_.maximum_parcels_per_chunk == 0U || parcel_begin_by_chunk_.size() != dirty_chunks_.size() || parcel_count_by_chunk_.size() != dirty_chunks_.size()) return false;
    std::unordered_set<ParcelId> parcel_ids; std::unordered_set<BuildingId> building_ids;
    std::uint32_t previous_chunk = 0U; ParcelId previous_parcel = 0U;
    for (const auto& parcel : parcels_) {
        if (parcel.id == 0U || parcel.generation == 0U || parcel.chunk_index >= dirty_chunks_.size() || parcel.municipality == 0U || !parcel_ids.insert(parcel.id).second ||
            (parcel.chunk_index == previous_chunk && parcel.id <= previous_parcel) || !finite_nonnegative(parcel.area) || parcel.area < config_.minimum_area || !finite_nonnegative(parcel.road_access) || parcel.road_access > 1.0 ||
            !finite_nonnegative(parcel.terrain_suitability) || parcel.terrain_suitability > 1.0 || !finite_nonnegative(parcel.water_exclusion) || parcel.water_exclusion > 1.0 ||
            static_cast<std::uint8_t>(parcel.land_use) >= BuildingUseCount || static_cast<std::uint8_t>(parcel.development_state) > static_cast<std::uint8_t>(ParcelDevelopmentState::Demolished)) return false;
        previous_chunk = parcel.chunk_index; previous_parcel = parcel.id;
    }
    for (const auto& building : buildings_) {
        if (building.id == 0U || building.generation == 0U || !building_ids.insert(building.id).second || building.parcel.id == 0U || building.asset_id == 0U || building.municipality == 0U ||
            building.floor_count == 0U || !finite_nonnegative(building.floor_area) || building.floor_area <= 0.0 || static_cast<std::uint8_t>(building.land_use) >= BuildingUseCount ||
            static_cast<std::uint8_t>(building.development_level) > static_cast<std::uint8_t>(DevelopmentDensity::High) || static_cast<std::uint8_t>(building.lifecycle) > static_cast<std::uint8_t>(BuildingLifecycleState::Demolished) ||
            !finite_nonnegative(building.condition) || building.condition > 1.0 || !finite_nonnegative(building.residential_capacity) || !finite_nonnegative(building.commercial_capacity) ||
            !finite_nonnegative(building.industrial_capacity) || !finite_nonnegative(building.employment_capacity) || !finite_nonnegative(building.residential_occupancy) ||
            !finite_nonnegative(building.commercial_occupancy) || !finite_nonnegative(building.industrial_occupancy) || !finite_nonnegative(building.employment_occupancy) ||
            building.residential_occupancy > building.residential_capacity + 1.0e-6 || building.commercial_occupancy > building.commercial_capacity + 1.0e-6 ||
            building.industrial_occupancy > building.industrial_capacity + 1.0e-6 || building.employment_occupancy > building.employment_capacity + 1.0e-6) return false;
        double share = 0.0; for (const auto value : building.use_shares) { if (!finite_nonnegative(value) || value > 1.0) return false; share += value; } if (std::abs(share - 1.0) > 1.0e-6) return false;
        if (building.lifecycle != BuildingLifecycleState::Demolished) { const auto* parcel = find(building.parcel); if (parcel == nullptr || parcel->building.id != building.id || parcel->building.generation != building.generation || parcel->municipality != building.municipality) return false; }
    }
    for (const auto& parcel : parcels_) if (parcel.building.id != 0U && find(parcel.building) == nullptr) return false;
    for (std::uint32_t chunk = 0; chunk < dirty_chunks_.size(); ++chunk) { const auto begin = parcel_begin_by_chunk_[chunk]; const auto count = parcel_count_by_chunk_[chunk]; if (begin > parcels_.size() || count > parcels_.size() - begin) return false; for (std::uint32_t i = 0; i < count; ++i) if (parcels_[begin + i].chunk_index != chunk) return false; }
    return true;
}

ParcelBuildingPersistentState ParcelBuildingSystem::capture_persistent_state() const { return {config_, parcels_, buildings_, dirty_chunks_, parcel_begin_by_chunk_, parcel_count_by_chunk_, metrics_, next_parcel_id_, next_building_id_}; }
bool ParcelBuildingSystem::restore_persistent_state(const ParcelBuildingPersistentState& state, std::string* error) {
    const auto fail = [&](const char* message) { if (error != nullptr) *error = message; return false; };
    ParcelBuildingSystem candidate(state.dirty_chunks.size(), state.config); candidate.parcels_ = state.parcels; candidate.buildings_ = state.buildings; candidate.dirty_chunks_ = state.dirty_chunks; candidate.parcel_begin_by_chunk_ = state.parcel_begin_by_chunk; candidate.parcel_count_by_chunk_ = state.parcel_count_by_chunk; candidate.metrics_ = state.metrics; candidate.next_parcel_id_ = state.next_parcel_id; candidate.next_building_id_ = state.next_building_id;
    if (!candidate.validate_invariants()) return fail("invalid parcel/building persistent state"); candidate.recompute_hash(); if (state.metrics.state_hash != 0U && candidate.metrics_.state_hash != state.metrics.state_hash) return fail("parcel/building state hash mismatch"); *this = std::move(candidate); return true;
}

void ParcelBuildingSystem::recompute_hash() noexcept {
    auto hash = Offset; hash = mix(hash, next_parcel_id_); hash = mix(hash, next_building_id_);
    for (const auto& parcel : parcels_) { hash = mix(hash, parcel.id); hash = mix(hash, parcel.generation); hash = mix(hash, parcel.chunk_index); hash = mix(hash, parcel.municipality); hash = mix(hash, bits(parcel.footprint.center_x)); hash = mix(hash, bits(parcel.footprint.center_z)); hash = mix(hash, bits(parcel.footprint.width)); hash = mix(hash, bits(parcel.footprint.depth)); hash = mix(hash, bits(parcel.area)); hash = mix(hash, bits(parcel.road_access)); hash = mix(hash, parcel.road_id); hash = mix(hash, static_cast<std::uint8_t>(parcel.land_use)); hash = mix(hash, static_cast<std::uint8_t>(parcel.development_state)); hash = mix(hash, parcel.building.id); hash = mix(hash, parcel.building.generation); }
    for (const auto& building : buildings_) { hash = mix(hash, building.id); hash = mix(hash, building.generation); hash = mix(hash, building.parcel.id); hash = mix(hash, building.parcel.generation); hash = mix(hash, building.asset_id); hash = mix(hash, building.municipality); hash = mix(hash, static_cast<std::uint8_t>(building.land_use)); hash = mix(hash, static_cast<std::uint8_t>(building.development_level)); hash = mix(hash, building.floor_count); hash = mix(hash, bits(building.floor_area)); for (const auto value : building.use_shares) hash = mix(hash, bits(value)); for (const auto value : {building.residential_capacity, building.commercial_capacity, building.industrial_capacity, building.employment_capacity, building.residential_occupancy, building.commercial_occupancy, building.industrial_occupancy, building.employment_occupancy, building.condition}) hash = mix(hash, bits(value)); hash = mix(hash, static_cast<std::uint8_t>(building.lifecycle)); hash = mix(hash, building.age_ticks); hash = mix(hash, building.variation_seed); }
    metrics_.state_hash = hash;
}

} // namespace metroplex::building

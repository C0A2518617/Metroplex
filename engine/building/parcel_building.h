#pragma once

#include "engine/building/building_development.h"
#include "engine/regional/regional_system.h"
#include "engine/transport/road_network_source.h"
#include "engine/world/chunk_world.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace metroplex::building {

using ParcelId = std::uint64_t;
using AssetId = std::uint64_t;

enum class ParcelDevelopmentState : std::uint8_t {
    Vacant, Planned, UnderConstruction, Developed, RedevelopmentCandidate, Demolished,
};

enum class BuildingLifecycleState : std::uint8_t {
    Vacant, Planned, UnderConstruction, Active, Declining, Abandoned, RedevelopmentCandidate, Demolished,
};

struct ParcelFootprint {
    double center_x = 0.0;
    double center_z = 0.0;
    double width = 0.0;
    double depth = 0.0;
    double rotation = 0.0;
};

struct ParcelReference { ParcelId id = 0; std::uint32_t generation = 0; };
struct BuildingReference { BuildingId id = 0; std::uint32_t generation = 0; };

struct ParcelRecord {
    ParcelId id = 0;
    std::uint32_t generation = 1;
    std::uint32_t chunk_index = 0;
    regional::MunicipalityId municipality = 0;
    ParcelFootprint footprint{};
    double area = 0.0;
    double road_access = 0.0;
    transport::RoadSegmentId road_id = 0;
    BuildingUse land_use = BuildingUse::Residential;
    ParcelDevelopmentState development_state = ParcelDevelopmentState::Vacant;
    BuildingReference building{};
    std::array<double, BuildingUseCount> development_pressure{};
    double terrain_suitability = 1.0;
    double water_exclusion = 0.0;
};

struct BuildingEntity {
    BuildingId id = 0;
    std::uint32_t generation = 1;
    ParcelReference parcel{};
    AssetId asset_id = 0;
    regional::MunicipalityId municipality = 0;
    BuildingUse land_use = BuildingUse::Residential;
    DevelopmentDensity development_level = DevelopmentDensity::Low;
    std::uint16_t floor_count = 1;
    double floor_area = 0.0;
    std::array<double, BuildingUseCount> use_shares{1.0, 0.0, 0.0, 0.0};
    double residential_capacity = 0.0;
    double commercial_capacity = 0.0;
    double industrial_capacity = 0.0;
    double employment_capacity = 0.0;
    double residential_occupancy = 0.0;
    double commercial_occupancy = 0.0;
    double industrial_occupancy = 0.0;
    double employment_occupancy = 0.0;
    double condition = 1.0;
    BuildingLifecycleState lifecycle = BuildingLifecycleState::Vacant;
    std::uint64_t age_ticks = 0;
    std::uint64_t variation_seed = 0;
    std::uint64_t construction_started_tick = 0;
    std::uint32_t construction_duration = 0;
    double construction_cost = 0.0;
    double operating_viability = 1.0;
    double tax_base_contribution = 0.0;
};

struct ParcelFormationInput {
    regional::MunicipalityId municipality = 1;
    double road_access = 0.0;
    transport::RoadSegmentId road_id = 0;
    double terrain_suitability = 1.0;
    double water_exclusion = 0.0;
    BuildingUse preferred_land_use = BuildingUse::Residential;
    double usable_fraction = 1.0;
};

struct ParcelBuildingConfig {
    std::uint64_t seed = 0x50415243454C4255ULL;
    double chunk_world_size = 128.0;
    double minimum_area = 120.0;
    double minimum_frontage = 10.0;
    double maximum_frontage = 32.0;
    double usable_depth = 28.0;
    double road_access_threshold = 0.10;
    double terrain_suitability_threshold = 0.35;
    double maximum_water_exclusion = 0.50;
    std::uint32_t maximum_parcels_per_chunk = 16;
};

struct ParcelBuildingMetrics {
    bool stable = true;
    std::uint64_t parcel_count = 0;
    std::uint64_t developed_parcels = 0;
    std::uint64_t vacant_parcels = 0;
    std::uint64_t building_count = 0;
    std::array<std::uint64_t, BuildingUseCount> buildings_by_use{};
    std::array<std::uint64_t, 3> buildings_by_density{};
    double total_floor_area = 0.0;
    double residential_capacity = 0.0;
    double employment_capacity = 0.0;
    double residential_occupancy = 0.0;
    double employment_occupancy = 0.0;
    std::size_t parcel_state_bytes = 0;
    std::size_t building_state_bytes = 0;
    std::uint64_t state_hash = 0;
};

struct ParcelBuildingPersistentState {
    ParcelBuildingConfig config{};
    std::vector<ParcelRecord> parcels;
    std::vector<BuildingEntity> buildings;
    std::vector<std::uint8_t> dirty_chunks;
    std::vector<std::uint32_t> parcel_begin_by_chunk;
    std::vector<std::uint32_t> parcel_count_by_chunk;
    ParcelBuildingMetrics metrics{};
    ParcelId next_parcel_id = 1;
    BuildingId next_building_id = 1;
};

class ParcelBuildingSystem {
public:
    explicit ParcelBuildingSystem(std::size_t chunk_count, ParcelBuildingConfig config = {});

    bool mark_chunk_dirty(std::uint32_t chunk_index) noexcept;
    std::uint64_t rebuild_dirty(std::span<const ParcelFormationInput> inputs,
        std::uint32_t maximum_chunks = 256);
    BuildingReference create_building(ParcelReference parcel, BuildingEntity prototype);
    bool demolish(BuildingReference building);

    [[nodiscard]] const ParcelRecord* find(ParcelReference reference) const noexcept;
    [[nodiscard]] const BuildingEntity* find(BuildingReference reference) const noexcept;
    [[nodiscard]] ParcelRecord* find(ParcelReference reference) noexcept;
    [[nodiscard]] BuildingEntity* find(BuildingReference reference) noexcept;
    [[nodiscard]] std::span<const ParcelRecord> parcels() const noexcept { return parcels_; }
    [[nodiscard]] std::span<const BuildingEntity> buildings() const noexcept { return buildings_; }
    [[nodiscard]] std::span<const ParcelRecord> parcels_for_chunk(std::uint32_t chunk_index) const noexcept;
    [[nodiscard]] const ParcelBuildingMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] std::size_t chunk_count() const noexcept { return dirty_chunks_.size(); }
    [[nodiscard]] bool validate_invariants() const noexcept;
    [[nodiscard]] ParcelBuildingPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const ParcelBuildingPersistentState& state, std::string* error = nullptr);

private:
    [[nodiscard]] std::vector<ParcelRecord> form_chunk(std::uint32_t chunk_index,
        const ParcelFormationInput& input) const;
    void rebuild_chunk_index();
    void refresh_metrics();
    void recompute_hash() noexcept;

    ParcelBuildingConfig config_{};
    std::vector<ParcelRecord> parcels_;
    std::vector<BuildingEntity> buildings_;
    std::vector<std::uint8_t> dirty_chunks_;
    std::vector<std::uint32_t> parcel_begin_by_chunk_;
    std::vector<std::uint32_t> parcel_count_by_chunk_;
    ParcelBuildingMetrics metrics_{};
    ParcelId next_parcel_id_ = 1;
    BuildingId next_building_id_ = 1;
};

} // namespace metroplex::building

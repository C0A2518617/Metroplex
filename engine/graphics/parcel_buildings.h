#pragma once

#include "engine/building/parcel_building.h"
#include "engine/graphics/residential_buildings.h"

#include <cstdint>
#include <vector>

namespace metroplex::graphics {

class GrowableRevisionCache;

struct ParcelBuildingProjectionMetrics {
    std::uint64_t simulation_buildings = 0;
    std::uint64_t visual_buildings = 0;
    std::uint64_t skipped_missing_asset = 0;
    std::uint64_t authored_buildings = 0;
    std::uint64_t skipped_demolished = 0;
    std::uint64_t skipped_steep_terrain = 0;
    std::array<std::uint64_t, 3> lod_counts{};
};

// Exact, padding-independent output of the shared fallback classifier. Keeping
// this prepared form lets callers compare visual inputs without relying on a
// collision-prone hash, then materialize pages without scanning buildings twice.
struct PreparedParcelBuildingRecord {
    BuildingInstance instance{};
    double residential_capacity = 0.0;
    double commercial_capacity = 0.0;
    double industrial_capacity = 0.0;
};

struct PreparedParcelBuildingPage {
    std::vector<PreparedParcelBuildingRecord> records;
};

struct PreparedParcelBuildingProjection {
    std::vector<PreparedParcelBuildingPage> pages;
    ParcelBuildingProjectionMetrics metrics{};
    double chunk_size = 0.0;
};

void prepare_parcel_buildings(
    const building::ParcelBuildingSystem& system,
    const BuildingAssetCatalog& assets,
    std::uint64_t tick,
    const terrain::TerrainHeightfield* terrain,
    const std::vector<building::BuildingId>* rendered_authored,
    GrowableRevisionCache* grounding_cache,
    PreparedParcelBuildingProjection& output);

[[nodiscard]] bool equivalent_parcel_building_projection(
    const PreparedParcelBuildingProjection& left,
    const PreparedParcelBuildingProjection& right) noexcept;

[[nodiscard]] std::vector<BuildingVisualPage> materialize_parcel_buildings(
    const PreparedParcelBuildingProjection& prepared,
    std::uint64_t input_hash);

std::vector<BuildingVisualPage> project_parcel_buildings(
    const building::ParcelBuildingSystem& system,
    const BuildingAssetCatalog& assets,
    std::uint64_t tick,
    ParcelBuildingProjectionMetrics* metrics = nullptr);

std::vector<BuildingVisualPage> project_parcel_buildings(
    const building::ParcelBuildingSystem& system,
    const BuildingAssetCatalog& assets,
    std::uint64_t tick,
    ParcelBuildingProjectionMetrics* metrics,
    const terrain::TerrainHeightfield* terrain,
    const std::vector<building::BuildingId>* rendered_authored = nullptr,
    GrowableRevisionCache* grounding_cache = nullptr);

} // namespace metroplex::graphics

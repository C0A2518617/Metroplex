#pragma once

#include "engine/building/parcel_building.h"
#include "engine/graphics/residential_buildings.h"

#include <cstdint>
#include <vector>

namespace metroplex::graphics {

struct ParcelBuildingProjectionMetrics {
    std::uint64_t simulation_buildings = 0;
    std::uint64_t visual_buildings = 0;
    std::uint64_t skipped_missing_asset = 0;
    std::uint64_t authored_buildings = 0;
    std::uint64_t skipped_demolished = 0;
    std::uint64_t skipped_steep_terrain = 0;
    std::array<std::uint64_t, 3> lod_counts{};
};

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
    const terrain::TerrainHeightfield* terrain);

} // namespace metroplex::graphics

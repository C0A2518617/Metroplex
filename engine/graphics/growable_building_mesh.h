#pragma once

#include "engine/assets/growable_buildings.h"
#include "engine/building/parcel_building.h"
#include "engine/graphics/road_render.h"

#include <cstdint>
#include <filesystem>
#include <string>

namespace metroplex::graphics {

struct GrowableBuildingMeshMetrics {
    std::uint64_t authored_buildings = 0U;
    std::uint64_t construction_proxies = 0U;
    std::uint64_t missing_revisions = 0U;
    std::uint64_t skipped_limits = 0U;
};

// Hash only inputs that can change the authored world geometry. Simulation
// values such as occupancy, condition, and age must not force a full-city mesh
// rebuild. Construction progress is deliberately quantized to bounded visual
// steps so a growing city cannot rebuild every authored building every tick.
[[nodiscard]] std::uint64_t growable_building_mesh_revision(
    const building::ParcelBuildingSystem& system,
    const terrain::TerrainHeightfield* terrain,
    std::uint64_t tick);

[[nodiscard]] bool build_growable_building_mesh(
    const building::ParcelBuildingSystem& system,
    const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& asset_root,
    const terrain::TerrainHeightfield* terrain,
    std::uint64_t tick,
    RoadRenderMesh& output,
    GrowableBuildingMeshMetrics* metrics = nullptr,
    std::string* error = nullptr);

} // namespace metroplex::graphics

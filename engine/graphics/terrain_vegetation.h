#pragma once

#include "engine/graphics/road_render.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/road_network_source.h"

#include <cstddef>
#include <cstdint>

namespace metroplex::graphics {

struct TerrainVegetationMetrics {
    std::size_t clusters = 0;
    std::size_t trees = 0;
    std::size_t rocks = 0;
    std::size_t road_rejected = 0;
    std::size_t slope_rejected = 0;
    std::size_t biome_rejected = 0;
    std::size_t forest_clusters = 0;
    std::size_t open_clusters = 0;
    std::size_t budget_rejected = 0;
};

[[nodiscard]] RoadRenderMesh build_terrain_tree_specimen(std::uint64_t seed);

// Builds sparse deterministic countryside clusters around the playable road
// network. This is presentation-only and can be regenerated from terrain and
// topology; it deliberately carries no simulation or save authority.
[[nodiscard]] RoadRenderMesh build_terrain_vegetation_mesh(
    const terrain::TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& roads,
    std::uint64_t seed,
    TerrainVegetationMetrics* metrics = nullptr);

} // namespace metroplex::graphics

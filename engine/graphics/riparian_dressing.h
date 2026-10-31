#pragma once

#include "engine/graphics/road_render.h"
#include "engine/terrain/terrain_heightfield.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>

namespace metroplex::graphics {

struct RiparianDressingRequest {
    RoadRenderBounds bounds{};
    std::size_t maximum_vertices = std::numeric_limits<std::size_t>::max();
    double maximum_camera_distance = 500.0;
};

// Callers retain authority over dynamic road and parcel geometry. Both
// queries are mandatory: an empty callback makes the build fail closed and
// returns no geometry rather than allowing props through unknown occupancy.
struct RiparianDressingExclusions {
    std::function<bool(double world_x, double world_z, double radius)> road;
    std::function<bool(double world_x, double world_z, double radius)> building;
};

struct RiparianDressingMetrics {
    std::size_t clusters = 0U;
    std::size_t reeds = 0U;
    std::size_t stones = 0U;
    std::size_t driftwood = 0U;
    std::size_t dune_grass = 0U;
    std::size_t coastal_wrack = 0U;
    std::size_t water_rejected = 0U;
    std::size_t shore_rejected = 0U;
    std::size_t slope_rejected = 0U;
    std::size_t road_rejected = 0U;
    std::size_t building_rejected = 0U;
    std::size_t missing_exclusion_queries = 0U;
    std::size_t budget_rejected = 0U;
};

// Generates finite near-camera dressing from authoritative terrain semantics.
// Candidate identity is based only on global cells and seed, so overlapping
// requests agree exactly instead of swimming with the camera. Integration is
// expected to retain meshes in quantized camera tiles; rebuilding every small
// camera movement would still expose membership popping at the finite bound.
[[nodiscard]] RoadRenderMesh build_riparian_dressing_mesh(
    const terrain::TerrainHeightfield& terrain,
    std::uint64_t seed,
    const RiparianDressingRequest& request,
    const RiparianDressingExclusions& exclusions,
    RiparianDressingMetrics* metrics = nullptr);

} // namespace metroplex::graphics

#pragma once

#include "engine/building/parcel_footprint.h"
#include "engine/graphics/road_render.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/road_network_source.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace metroplex::graphics {

inline constexpr std::size_t near_grass_hard_tuft_budget = 16'000U;
inline constexpr std::size_t near_grass_hard_vertex_budget = 192'000U;
inline constexpr std::size_t near_grass_hard_candidate_budget = 60'000U;
inline constexpr std::size_t near_grass_vertices_per_tuft = 12U;
// Bits 0..15 retain native foliage phase/flex; the remaining bits identify
// this grass alone. road_flags stores the float-bitcast local root height so
// the shader can fade blades toward their own terrain without moving roots.
inline constexpr std::uint32_t near_grass_material_marker = 0x08040000U;
inline constexpr std::uint32_t near_grass_material_mask = 0xffff0000U;

// These records describe derived presentation only. They never add vegetation
// or buildings to simulation/save data, or alter the canonical tree population.
struct NearGrassTuft {
    double x = 0.0, y = 0.0, z = 0.0;
    double height = 0.0, width = 0.0, yaw = 0.0;
    double fade = 1.0;
    std::uint64_t stable_id = 0U;
};

struct NearGrassRequest {
    transport::RoadWorldPosition focus{};
    double radius = 65.0;
    double full_density_radius = 42.0;
    double cell_size = 0.82;
    double density = 0.80;
    double maximum_slope = 0.55;
    double water_clearance = 0.15;
    double road_clearance = 0.45;
    double parcel_clearance = 0.35;
    // Sparse weeds may occupy the unpaved outer corridor seam. Full-sized
    // field grass still observes road_clearance; neither enters the corridor.
    bool edge_weeds = true;
    std::size_t maximum_tufts = near_grass_hard_tuft_budget;
    std::size_t maximum_vertices = near_grass_hard_vertex_budget;
    std::size_t maximum_candidates = near_grass_hard_candidate_budget;
    // Optional exact half-width of an authored/custom corridor. A missing or
    // invalid result uses the road profile's compiled corridor width.
    std::function<double(transport::RoadSegmentId)> road_half_width;
    // Return true for additional occupied ground, e.g. station/utility slabs,
    // track beds or plaza paving. Called only inside the bounded local disk.
    std::function<bool(double, double)> additional_exclusion;
};

struct NearGrassMetrics {
    std::size_t candidates = 0U;
    std::size_t tufts = 0U;
    std::size_t terrain_rejected = 0U;
    std::size_t water_rejected = 0U;
    std::size_t slope_rejected = 0U;
    std::size_t road_rejected = 0U;
    std::size_t parcel_rejected = 0U;
    std::size_t additional_rejected = 0U;
    std::size_t edge_tufts = 0U;
    bool budget_limited = false;
};

struct NearGrassResult {
    RoadRenderMesh mesh;
    std::vector<NearGrassTuft> tufts;
};

// Hash-jittered world cells retain the same position, height, colour and yaw
// while the camera moves. The outer ring smoothly shortens into the terrain.
// Four independently oriented, tapered, double-sided blades form each tuft;
// roots sample the real edited/render terrain, rather than a floating carpet.
[[nodiscard]] NearGrassResult build_near_grass(
    const terrain::TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& roads,
    std::span<const building::ParcelFootprint> occupied_parcels,
    std::uint64_t seed, const NearGrassRequest& request,
    NearGrassMetrics* metrics = nullptr);

} // namespace metroplex::graphics

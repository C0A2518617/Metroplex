#pragma once
#include "engine/graphics/road_render.h"

namespace metroplex::graphics {
struct BuildingDebrisLimits {
    std::size_t maximum_clusters = 128;
    std::size_t maximum_source_triangles = 16384;
    std::uint32_t triangles_per_cluster = 4; // accepts 3 or 4; isolated remnants may be smaller
    float spread_metres = 2.0F;
};
struct BuildingDebrisFragment {
    std::vector<RoadRenderVertex> vertices; // triangle list, positions relative to center
    std::array<double,3> center{};
    std::array<double,3> settling_axis{1,0,0};
    double settling_angle = 0;
    float yaw = 0, drift_x = 0, drift_z = 0, delay = 0, pile_offset = 0;
};
struct BuildingDebrisTemplate {
    std::vector<BuildingDebrisFragment> fragments;
    std::size_t source_triangles = 0, clustered_triangles = 0;
};

// Capture the actual world-space body before removing it. The caller retains
// this bounded template after simulation demolition, until the site is cleared.
// Position welding connects authored faces even when materials split vertices.
[[nodiscard]] BuildingDebrisTemplate build_building_debris_template(
    const RoadRenderMesh& body, std::uint64_t seed, BuildingDebrisLimits limits = {});

// progress=0 preserves source geometry, progress=1 settles rigid fragments on
// terrain. Finite bounded deterministic motion, no simulation/collision claims.
[[nodiscard]] RoadRenderMesh build_building_debris_mesh(const BuildingDebrisTemplate& debris,
    float progress, const terrain::TerrainHeightfield* terrain = nullptr,
    float fallback_ground = 0.F, std::size_t maximum_vertices = 16384);
} // namespace metroplex::graphics

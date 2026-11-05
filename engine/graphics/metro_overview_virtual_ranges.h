#pragma once

#include "engine/graphics/metro_view.h"
#include "engine/graphics/virtual_material_ranges.h"

#include <cstdint>
#include <memory>

namespace metroplex::graphics {

struct MetroOverviewVirtualRangeParameters {
    std::uint32_t land_index_count = 0U;
    std::uint32_t proof_index_count = 0U;
};

// The two index counts the renderer passes to virtual_material_cache::build_ranges for an overview mesh.
[[nodiscard]] inline MetroOverviewVirtualRangeParameters metro_overview_virtual_range_parameters(
    const MetroOverviewMesh& overview) noexcept {
    const auto terrain_index_count = static_cast<std::uint32_t>(overview.terrain.indices.size());
    const std::uint32_t land = overview.continuous_water_surface || overview.authored_river_segments ||
        overview.authored_lake_triangles ?
        static_cast<std::uint32_t>(overview.core_index_count + overview.horizon_skirt_index_count) :
        terrain_index_count;
    const auto core_count = overview.core_index_count ? overview.core_index_count :
        (overview.horizon_skirt_index_count == 0 ? std::size_t(land) : 0U);
    const std::uint32_t proof = core_count <= land ? static_cast<std::uint32_t>(core_count) : 0U;
    return {land, proof};
}

// Computes the virtual material ranges on the calling (worker) thread, so the renderer does not repeat
// this O(vertices) work on the main thread when the mesh is uploaded. Same function, same inputs.
inline void prepare_overview_virtual_ranges(MetroOverviewMesh& overview) {
    if (overview.terrain.vertices.empty() || overview.terrain.indices.empty()) return;
    const auto parameters = metro_overview_virtual_range_parameters(overview);
    overview.prepared_virtual_ranges = std::make_shared<const virtual_material_cache::TerrainRanges>(
        virtual_material_cache::build_ranges(overview.terrain.vertices, overview.terrain.indices,
            overview.terrain_visual, parameters.land_index_count, parameters.proof_index_count));
    overview.prepared_virtual_land_count = parameters.land_index_count;
    overview.prepared_virtual_proof_count = parameters.proof_index_count;
    overview.prepared_virtual_vertex_count = overview.terrain.vertices.size();
    overview.prepared_virtual_index_count = overview.terrain.indices.size();
}

} // namespace metroplex::graphics

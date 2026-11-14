#pragma once

#include "engine/graphics/metro_view.h"

namespace metroplex::graphics {

// Every size/range input read by metro_continuous_water_surface, plus snapshot
// identity. Positions, water_depth, indices and packed visual bytes belong to
// that immutable snapshot; no heightfield, renderer or mutable cache is read.
[[nodiscard]] inline MetroOverviewSurfaceWaterParameters metro_overview_surface_water_parameters(
    const MetroOverviewMesh& overview) noexcept {
    return {overview.terrain.vertices.size(), overview.terrain.indices.size(),
        overview.terrain_visual.size(), overview.core_vertex_count, overview.core_index_count,
        overview.horizon_skirt_vertex_count, overview.horizon_skirt_index_count,
        overview.content_hash, overview.continuous_water_surface};
}

inline void prepare_overview_surface_water(MetroOverviewMesh& overview) {
    overview.prepared_surface_water = std::make_shared<const RoadRenderMesh>(
        metro_continuous_water_surface(overview));
    overview.prepared_surface_water_parameters = metro_overview_surface_water_parameters(overview);
}

[[nodiscard]] inline const RoadRenderMesh* prepared_overview_surface_water(
    const MetroOverviewMesh& overview) noexcept {
    return overview.prepared_surface_water && overview.prepared_surface_water_parameters ==
        metro_overview_surface_water_parameters(overview) ? overview.prepared_surface_water.get() : nullptr;
}

inline void prepare_overview_lake_reflection(MetroOverviewMesh& overview,std::size_t water_index_begin) {
    overview.prepared_lake_reflection=lake_reflection_plane(
        overview.terrain,overview.terrain_visual,water_index_begin);
    overview.prepared_lake_reflection_parameters=metro_overview_surface_water_parameters(overview);
}

[[nodiscard]] inline LakeReflectionPlane overview_lake_reflection(
    const MetroOverviewMesh& overview,std::size_t water_index_begin) {
    if (overview.prepared_lake_reflection && overview.prepared_lake_reflection_parameters==
        metro_overview_surface_water_parameters(overview)) return *overview.prepared_lake_reflection;
    return lake_reflection_plane(overview.terrain,overview.terrain_visual,water_index_begin);
}

} // namespace metroplex::graphics

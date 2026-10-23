#pragma once
#include "engine/graphics/road_render.h"
#include <filesystem>
#include <array>

namespace metroplex::graphics {
// Optional immutable, validated build products. Missing/stale files retain the
// source. Initialise before starting geometry workers; never bake in a frame.
bool initialize_baked_residential_lods(const std::filesystem::path& asset_root);
void append_certified_bicycle_lod(RoadRenderMesh&, std::size_t first_vertex,
    std::size_t first_index, std::array<double,3> origin, double yaw);
}

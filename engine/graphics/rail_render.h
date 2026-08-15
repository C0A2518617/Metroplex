#pragma once

#include "engine/graphics/road_render.h"
#include "engine/rail/rail_network.h"

namespace metroplex::graphics {

// Rail meshes share the basic road shader's semantic byte stream. Keep these
// values separate from selection (255) so ordinary rail can never turn into a
// selected-looking cyan ribbon.
inline constexpr std::uint8_t rail_track_visual_code = 21U;
inline constexpr std::uint8_t rail_station_visual_code = 29U;
inline constexpr std::uint8_t rail_depot_visual_code = 30U;
inline constexpr std::uint8_t rail_train_visual_code = 31U;

[[nodiscard]] RoadRenderMesh build_rail_mesh(
    const rail::RailNetwork& network, double visual_time_seconds = 0.0,
    const terrain::TerrainHeightfield* terrain = nullptr,
    const RoadRenderBounds* render_bounds = nullptr);

} // namespace metroplex::graphics

#pragma once

#include "engine/graphics/road_render.h"
#include "engine/rail/rail_network.h"
#include "engine/rail/station_builder.h"
#include "engine/rail/train_builder.h"

#include <cstddef>
#include <array>
#include <span>

namespace metroplex::graphics {

// Rail meshes share the basic road shader's semantic byte stream. Keep these
// values separate from selection (255) so ordinary rail can never turn into a
// selected-looking cyan ribbon.
inline constexpr std::uint8_t rail_track_visual_code = 21U;
inline constexpr std::uint8_t rail_station_visual_code = 29U;
inline constexpr std::uint8_t rail_depot_visual_code = 30U;
inline constexpr std::uint8_t rail_train_visual_code = 31U;
// Station preset materials reuse the road vertex surface byte. They are
// interpreted only alongside rail_station_visual_code, so road/train flags
// retain their existing meaning.
inline constexpr std::uint32_t rail_station_concrete_surface = 1U;
inline constexpr std::uint32_t rail_station_tile_surface = 2U;
inline constexpr std::uint32_t rail_station_tactile_dot_surface = 3U;
inline constexpr std::uint32_t rail_station_tactile_stripe_surface = 4U;
inline constexpr std::size_t maximum_commuter_visual_cars = 1024U;
inline constexpr std::size_t maximum_station_visual_components = 4096U;

[[nodiscard]] RoadRenderMesh build_rail_mesh(
    const rail::RailNetwork& network, double visual_time_seconds = 0.0,
    const terrain::TerrainHeightfield* terrain = nullptr,
    const RoadRenderBounds* render_bounds = nullptr);

// Moving service markers are deliberately separate from build_rail_mesh().
// The rail alignment/station mesh can then remain immutable while a service
// advances at the deterministic simulation cadence. visual_time_seconds is
// retained on build_rail_mesh for source compatibility with older callers.
[[nodiscard]] RoadRenderMesh build_rail_service_train_visuals(
    const rail::RailNetwork& network, double visual_time_seconds = 0.0,
    const terrain::TerrainHeightfield* terrain = nullptr,
    const RoadRenderBounds* render_bounds = nullptr);

// Construction-only preview. It deliberately does not touch RailNetwork;
// the authoritative edge is still created by the click handler. A point
// span with two or more positions draws a connected bend preview.
[[nodiscard]] RoadRenderMesh build_rail_preview_mesh(
    std::span<const double> x_positions, std::span<const double> z_positions,
    bool double_track, rail::RailElevationMode elevation_mode,
    const terrain::TerrainHeightfield* terrain = nullptr);

// Route-planning overlay: follows actual rail edges and marks the selected
// physical boarding point on each station track. It is preview-only and never
// mutates a save or the RailNetwork.
[[nodiscard]] RoadRenderMesh build_rail_service_preview_mesh(
    const rail::RailNetwork&, std::span<const rail::RailEdgeId> route_edges,
    std::span<const rail::RailServiceStop> stops, const std::array<float, 4>& color,
    const terrain::TerrainHeightfield* terrain = nullptr);
// Compatibility overload for station-only callers. Each station is resolved
// deterministically to track zero; new route UI should pass explicit stops.
[[nodiscard]] RoadRenderMesh build_rail_service_preview_mesh(
    const rail::RailNetwork&, std::span<const rail::RailEdgeId> route_edges,
    std::span<const rail::RailStationId> stops, const std::array<float, 4>& color,
    const terrain::TerrainHeightfield* terrain = nullptr);

struct RailPresetPlacement {
    double x = 0.0;
    double z = 0.0;
    double elevation = 0.0;
    double heading_radians = 0.0;
};
[[nodiscard]] RoadRenderMesh build_commuter_train_visual(
    const rail::TrainDocument&, const RailPresetPlacement&);
[[nodiscard]] RoadRenderMesh build_station_preset_visual(
    const rail::StationRuntimeDescriptor&, const RailPresetPlacement&);

} // namespace metroplex::graphics

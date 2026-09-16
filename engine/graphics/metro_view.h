#pragma once

#include "engine/graphics/road_render.h"
#include "engine/graphics/terrain_render.h"
#include "engine/rail/rail_network.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/road_network_source.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace metroplex::graphics {

enum class MetroZoomBand : std::uint8_t { Close, Block, District, City, Metropolitan };

inline constexpr double metro_minimum_visible_width_m = 128000.0;
inline constexpr double metro_design_aspect = 16.0 / 9.0;
inline constexpr double metro_overview_extent_m = 262144.0;
// The overview carries kilometre-scale relief while roads, rails, stations,
// and authored city structures use a separate overlay. 97^2 keeps a 2.7 km sample
// at the 256 km band and reduces synchronous band-transition generation to a
// quarter of the former 257^2 workload.
inline constexpr std::uint32_t metro_overview_resolution = 97;
inline constexpr float metro_overview_depth_separation_m = 0.75F;
inline constexpr float metro_ground_fallback_lowering_m = 32.0F;
// Overview water is a continuous fallback beneath the +0.02 m resident water
// pages. Keeping it slightly submerged prevents the coarse ribbon from taking
// depth ownership in Close views while leaving it visible when detail is culled.
inline constexpr double metro_overview_water_surface_offset_m = -0.02;
// Semantic transport overlay layers are deliberately separated in world Y.
// Overview structures remain grounded; only a tiny offset prevents terrain
// z-fighting at their bottom edge.
inline constexpr double metro_overview_road_layer_m = 8.0;
inline constexpr double metro_overview_rail_layer_m = 10.0;
inline constexpr double metro_overview_station_layer_m = 14.0;
inline constexpr double metro_overview_structure_base_offset_m = 0.08;
inline constexpr std::uint8_t metro_overview_road_visual_code = 47U;
inline constexpr std::uint8_t metro_overview_rail_visual_code = 48U;
inline constexpr std::uint8_t metro_overview_station_visual_code = 49U;
inline constexpr double metro_overview_transport_sample_spacing_m = 64.0;
inline constexpr std::size_t metro_overview_transport_max_segments = 4096U;
inline constexpr double metro_horizon_skirt_depth_ratio = 1.0 / 32.0;
inline constexpr double metro_horizon_skirt_minimum_depth_m = 256.0;
inline constexpr double metro_horizon_skirt_maximum_depth_m = 8192.0;
inline constexpr double metro_overview_extent_margin_ratio = 0.02;
inline constexpr double metro_overview_camera_margin_ratio = 0.15;
// A 1/32 grid is coarse enough to avoid rebuilds during ordinary pan while
// leaving a legal snapped center at the 16:9, 128 km design maximum.
inline constexpr double metro_overview_center_snap_ratio = 1.0 / 32.0;

struct MetroGroundFootprint {
    std::array<transport::RoadWorldPosition, 4> corners{};
    RoadRenderBounds bounds{1.0, 1.0, -1.0, -1.0};
    bool valid = false;
};

// The visual zoom band and the ground-surface coverage band are related but
// intentionally independent. A shallow perspective camera can see a much
// longer ground footprint than its nominal visible-width band suggests.
struct MetroOverviewCoverage {
    MetroZoomBand band = MetroZoomBand::Close;
    transport::RoadWorldPosition center{};
    double margin_m = 0.0;
    bool covers = false;
};

enum class MetroGroundRepresentation : std::uint8_t { None, Detailed, Overview, Fallback };

struct MetroSurfaceCoverageState {
    bool detailed_valid = false;
    bool overview_valid = false;
    bool fallback_valid = false;
};

// Camera-independent snapshot consumed by the asynchronous Overview builder.
// It deliberately contains no simulation pointers so a far-view roof/block
// composite can be rebuilt safely while the live city continues to tick.
struct MetroOverviewStructure {
    double center_x = 0.0;
    double center_z = 0.0;
    double width = 0.0;
    double depth = 0.0;
    double rotation = 0.0;
    double height = 0.0;
    std::uint64_t visual_seed = 0U;
    std::uint8_t use = 0U;
};

[[nodiscard]] double visible_world_width(double world_height, double aspect) noexcept;
[[nodiscard]] double world_height_for_visible_width(double visible_width, double aspect) noexcept;
[[nodiscard]] double metro_maximum_world_height(double aspect = metro_design_aspect) noexcept;
[[nodiscard]] MetroZoomBand metro_zoom_band(double world_height, double aspect = metro_design_aspect) noexcept;
[[nodiscard]] const char* metro_zoom_band_name(MetroZoomBand band) noexcept;
[[nodiscard]] bool metro_draw_detailed_terrain(MetroZoomBand band) noexcept;
[[nodiscard]] bool metro_draw_detailed_water(MetroZoomBand band) noexcept;
[[nodiscard]] bool metro_draw_buildings(MetroZoomBand band, bool overview_covers_view = true) noexcept;
[[nodiscard]] bool metro_draw_local_roads(MetroZoomBand band) noexcept;
[[nodiscard]] bool metro_draw_overview(MetroZoomBand band) noexcept;
[[nodiscard]] bool metro_draw_overview_overlay(MetroZoomBand band) noexcept;
[[nodiscard]] double metro_overview_extent(MetroZoomBand band) noexcept;
[[nodiscard]] transport::RoadWorldPosition metro_overview_center(
    double camera_x, double camera_z, MetroZoomBand band) noexcept;
[[nodiscard]] MetroGroundFootprint metro_camera_ground_footprint(
    const RoadCamera& camera, std::uint32_t viewport_width, std::uint32_t viewport_height,
    double target_plane_y, bool include_landscape_horizon = false) noexcept;
[[nodiscard]] MetroOverviewCoverage metro_landscape_coverage(
    const RoadCamera& camera, std::uint32_t viewport_width, std::uint32_t viewport_height) noexcept;
[[nodiscard]] transport::RoadWorldPosition metro_overview_center_for_footprint(
    const MetroGroundFootprint& footprint, MetroZoomBand band, double margin_m = 0.0) noexcept;
[[nodiscard]] RoadRenderBounds metro_overview_bounds(
    transport::RoadWorldPosition center, MetroZoomBand band) noexcept;
[[nodiscard]] bool metro_bounds_valid(const RoadRenderBounds& bounds) noexcept;
[[nodiscard]] RoadRenderBounds metro_expand_bounds(const RoadRenderBounds& bounds, double margin_m) noexcept;
[[nodiscard]] RoadRenderBounds metro_union_bounds(std::span<const RoadRenderBounds> bounds) noexcept;
[[nodiscard]] bool metro_overview_covers_footprint(
    const RoadRenderBounds& overview_bounds, const MetroGroundFootprint& footprint,
    double margin_m = 0.0) noexcept;
[[nodiscard]] MetroOverviewCoverage metro_overview_coverage(
    MetroZoomBand minimum_band, const MetroGroundFootprint& footprint,
    double camera_world_height) noexcept;
[[nodiscard]] bool metro_surface_coverage_valid(const MetroSurfaceCoverageState& coverage) noexcept;
[[nodiscard]] MetroGroundRepresentation metro_active_ground_representation(
    const MetroSurfaceCoverageState& coverage) noexcept;
[[nodiscard]] double metro_horizon_skirt_depth(double overview_extent) noexcept;
[[nodiscard]] std::uint8_t metro_overview_width_class(MetroZoomBand band) noexcept;
[[nodiscard]] double adaptive_zoom_input_scale(double world_height) noexcept;
[[nodiscard]] double apply_adaptive_zoom(double world_height, double input, double zoom_multiplier) noexcept;

struct MetroOverviewMesh {
    TerrainRenderMesh terrain;
    std::vector<std::uint8_t> terrain_visual;
    RoadRenderMesh overlay;
    RoadRenderBounds bounds{};
    std::uint32_t resolution = 0;
    double extent = 0.0;
    double horizon_skirt_depth = 0.0;
    std::uint64_t content_hash = 0;
    std::size_t core_vertex_count = 0;
    std::size_t core_index_count = 0;
    std::size_t horizon_skirt_vertex_count = 0;
    std::size_t horizon_skirt_index_count = 0;
    std::size_t water_cells = 0;
    std::size_t authored_river_segments = 0;
    std::size_t authored_tributary_segments = 0;
    std::size_t authored_lake_triangles = 0;
    std::size_t urban_cells = 0;
    std::size_t major_road_segments = 0;
    std::size_t rail_edges = 0;
};

[[nodiscard]] MetroOverviewMesh build_metro_overview(
    const terrain::TerrainHeightfield& heightfield,
    const transport::RoadNetworkSource* roads = nullptr,
    const rail::RailNetwork* rails = nullptr,
    MetroZoomBand band = MetroZoomBand::Metropolitan,
    const terrain::WaterGeographySnapshot* water = nullptr,
    transport::RoadWorldPosition center = {},
    bool aggregate_overlay = true,
    std::span<const MetroOverviewStructure> structures = {});
[[nodiscard]] MetroOverviewMesh build_metro_ground_fallback(
    const MetroGroundFootprint& footprint, double plane_y,
    double margin_m = 0.0);

} // namespace metroplex::graphics

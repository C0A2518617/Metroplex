#pragma once

#include "engine/graphics/road_render.h"
#include "engine/graphics/terrain_render.h"
#include "engine/rail/rail_network.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/road_network_source.h"

#include <cstdint>
#include <span>
#include <vector>

namespace metroplex::graphics {

enum class MetroZoomBand : std::uint8_t { Close, Block, District, City, Metropolitan };

inline constexpr double metro_minimum_visible_width_m = 128000.0;
inline constexpr double metro_design_aspect = 16.0 / 9.0;
inline constexpr double metro_overview_extent_m = 262144.0;
inline constexpr std::uint32_t metro_overview_resolution = 257;
inline constexpr float metro_overview_depth_separation_m = 0.75F;

[[nodiscard]] double visible_world_width(double world_height, double aspect) noexcept;
[[nodiscard]] double world_height_for_visible_width(double visible_width, double aspect) noexcept;
[[nodiscard]] double metro_maximum_world_height(double aspect = metro_design_aspect) noexcept;
[[nodiscard]] MetroZoomBand metro_zoom_band(double world_height, double aspect = metro_design_aspect) noexcept;
[[nodiscard]] const char* metro_zoom_band_name(MetroZoomBand band) noexcept;
[[nodiscard]] bool metro_draw_detailed_terrain(MetroZoomBand band) noexcept;
[[nodiscard]] bool metro_draw_buildings(MetroZoomBand band) noexcept;
[[nodiscard]] bool metro_draw_local_roads(MetroZoomBand band) noexcept;
[[nodiscard]] bool metro_draw_overview(MetroZoomBand band) noexcept;
[[nodiscard]] double metro_overview_extent(MetroZoomBand band) noexcept;
[[nodiscard]] transport::RoadWorldPosition metro_overview_center(
    double camera_x, double camera_z, MetroZoomBand band) noexcept;
[[nodiscard]] bool metro_bounds_valid(const RoadRenderBounds& bounds) noexcept;
[[nodiscard]] RoadRenderBounds metro_expand_bounds(const RoadRenderBounds& bounds, double margin_m) noexcept;
[[nodiscard]] RoadRenderBounds metro_union_bounds(std::span<const RoadRenderBounds> bounds) noexcept;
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
    std::uint64_t content_hash = 0;
    std::size_t water_cells = 0;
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
    transport::RoadWorldPosition center = {});

} // namespace metroplex::graphics

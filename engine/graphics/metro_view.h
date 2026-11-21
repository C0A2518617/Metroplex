#pragma once

#include "engine/graphics/road_render.h"
#include "engine/graphics/terrain_render.h"
#include "engine/graphics/virtual_material_range_types.h"
#include "engine/graphics/lake_reflection.h"
#include "engine/rail/rail_network.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/road_network_source.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stop_token>
#include <exception>
#include <limits>
#include <memory>
#include <optional>
#include <vector>

namespace metroplex::graphics {

enum class MetroZoomBand : std::uint8_t { Close, Block, District, City, Metropolitan, National };

inline constexpr double metro_minimum_visible_width_m = 128000.0;
inline constexpr double metro_design_aspect = 16.0 / 9.0;
inline constexpr double metro_overview_extent_m = 262144.0;
inline constexpr double metro_national_overview_extent_m = 6291456.0;
// The overview carries kilometre-scale relief while roads, rails, stations,
// and authored city structures use a separate overlay. 97^2 keeps a 2.7 km sample
// at the 256 km band and reduces synchronous band-transition generation to a
// quarter of the former 257^2 workload.
inline constexpr std::uint32_t metro_overview_resolution = 193;
inline constexpr float metro_overview_depth_separation_m = 0.75F;
inline constexpr float metro_ground_fallback_lowering_m = 32.0F;
// Overview water is a continuous fallback beneath the +0.02 m resident water
// pages. Keeping it slightly submerged prevents the coarse ribbon from taking
// depth ownership in Close views while leaving it visible when detail is culled.
inline constexpr double metro_overview_water_surface_offset_m = -0.02;
// Far infrastructure retains its physical elevation. Only a small surface
// separation prevents z-fighting; symbolic multi-metre lifts alter silhouettes.
inline constexpr double metro_overview_road_layer_m = 0.08;
inline constexpr double metro_overview_rail_layer_m = 0.10;
inline constexpr double metro_overview_station_layer_m = 0.14;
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
    // Physical base of the authored proxy, including its fitted foundation.
    // Legacy callers without a bound retain terrain-sampled grounding.
    std::optional<double> base_elevation;
};

[[nodiscard]] double visible_world_width(double world_height, double aspect) noexcept;
[[nodiscard]] double world_height_for_visible_width(double visible_width, double aspect) noexcept;
[[nodiscard]] double metro_maximum_world_height(double aspect = metro_design_aspect) noexcept;
[[nodiscard]] double metro_national_maximum_world_height(double aspect = metro_design_aspect) noexcept;
[[nodiscard]] MetroZoomBand metro_zoom_band(double world_height, double aspect = metro_design_aspect) noexcept;
[[nodiscard]] MetroZoomBand metro_zoom_band(
    double world_height,double aspect,MetroZoomBand previous) noexcept;
[[nodiscard]] const char* metro_zoom_band_name(MetroZoomBand band) noexcept;
[[nodiscard]] bool metro_draw_detailed_terrain(MetroZoomBand band) noexcept;
[[nodiscard]] bool metro_draw_detailed_water(MetroZoomBand band) noexcept;
[[nodiscard]] bool metro_draw_buildings(MetroZoomBand band, bool overview_covers_view = true) noexcept;
[[nodiscard]] bool metro_draw_vegetation(MetroZoomBand band) noexcept;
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
    const RoadCamera& camera, std::uint32_t viewport_width, std::uint32_t viewport_height,
    bool allow_national = false) noexcept;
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
    double camera_world_height, MetroZoomBand maximum_band = MetroZoomBand::Metropolitan) noexcept;
[[nodiscard]] bool metro_surface_coverage_valid(const MetroSurfaceCoverageState& coverage) noexcept;
[[nodiscard]] MetroGroundRepresentation metro_active_ground_representation(
    const MetroSurfaceCoverageState& coverage) noexcept;
[[nodiscard]] double metro_horizon_skirt_depth(double overview_extent) noexcept;
[[nodiscard]] std::uint8_t metro_overview_width_class(MetroZoomBand band) noexcept;
[[nodiscard]] double adaptive_zoom_input_scale(double world_height) noexcept;
[[nodiscard]] double apply_adaptive_zoom(double world_height, double input, double zoom_multiplier) noexcept;

struct MetroOverviewSurfaceWaterParameters {
    std::size_t vertex_count = 0U, index_count = 0U, visual_count = 0U;
    std::size_t core_vertex_count = 0U, core_index_count = 0U;
    std::size_t skirt_vertex_count = 0U, skirt_index_count = 0U;
    std::uint64_t content_hash = 0U;
    bool continuous = false;
    bool operator==(const MetroOverviewSurfaceWaterParameters&) const = default;
};

struct MetroOverviewMesh {
    TerrainRenderMesh terrain;
    std::vector<std::uint8_t> terrain_visual;
    std::vector<std::uint32_t> material_field;
    // Optional result of virtual_material_cache::build_ranges for exactly this terrain mesh, computed on the
    // worker that built it (metro_overview_virtual_ranges.h). The renderer uses it only when the recorded
    // parameters and sizes still match; otherwise it computes the ranges itself, as before.
    std::shared_ptr<const virtual_material_cache::TerrainRanges> prepared_virtual_ranges;
    std::uint32_t prepared_virtual_land_count = 0U;
    std::uint32_t prepared_virtual_proof_count = 0U;
    std::size_t prepared_virtual_vertex_count = 0U;
    std::size_t prepared_virtual_index_count = 0U;
    std::optional<LakeReflectionPlane> prepared_lake_reflection;
    MetroOverviewSurfaceWaterParameters prepared_lake_reflection_parameters;
    // Immutable worker result for this snapshot. Rebuild/clear attachments when
    // modifying the source arrays, just as for prepared_virtual_ranges.
    std::shared_ptr<const RoadRenderMesh> prepared_surface_water;
    MetroOverviewSurfaceWaterParameters prepared_surface_water_parameters;
    RoadRenderMesh overlay;
    // Local rocks share the overlay buffers, but have their own opaque,
    // depth-writing draw even when symbolic overview layers are hidden.
    // Exact contiguous physical structure-box indices; legacy/custom meshes leave unknown.
    std::uint32_t structure_index_first=0,structure_index_count=0;
    bool structure_range_known=false;
    std::uint32_t rock_index_first = 0;
    std::uint32_t rock_index_count = 0;
    RoadRenderBounds bounds{};
    // Locally refined sampling bounds, also used as a readiness/collision hint.
    // Legacy overviews leave this invalid and keep their existing handoff policy.
    RoadRenderBounds detail_ready_bounds{1.0,1.0,-1.0,-1.0};
    // A complete physical fallback permits every resident detail page to own
    // its real footprint; bounds remain valid for readiness and sampling.
    bool detail_pages_unrestricted = false;
    std::uint32_t resolution = 0;
    double extent = 0.0;
    double horizon_skirt_depth = 0.0;
    // Actual geometric lowering, not a shader-wide assumption. Stencil-owned
    // blueprint terrain shares the resident surface and needs no depth bias.
    float depth_separation = 0.0F;
    std::uint64_t content_hash = 0;
    std::size_t core_vertex_count = 0;
    std::size_t core_index_count = 0;
    std::size_t horizon_skirt_vertex_count = 0;
    std::size_t horizon_skirt_index_count = 0;
    // V6 resident landscapes append one continuous water surface after the
    // terrain core and optional horizon skirt. Older overview meshes do not
    // carry this range contract.
    bool continuous_water_surface = false;
    std::size_t water_cells = 0;
    std::size_t authored_river_segments = 0;
    std::size_t authored_tributary_segments = 0;
    std::size_t authored_lake_triangles = 0;
    std::size_t urban_cells = 0;
    std::size_t road_segments = 0;
    std::size_t major_road_segments = 0;
    std::size_t rail_edges = 0;
};

inline constexpr std::size_t metro_overview_maximum_surface_samples_per_batch=10U;

// Activation-time acceleration over rendered core triangles. Water ribbons
// and horizon skirts follow core_index_count and are intentionally excluded.
class MetroOverviewSurfaceSampler {
public:
    void activate(const MetroOverviewMesh& mesh);
    void clear() noexcept;
    [[nodiscard]] double sample(double x,double z) const noexcept;
    [[nodiscard]] std::size_t sample_many(
        std::span<const transport::RoadWorldPosition> positions,
        std::span<double> heights) const noexcept;
    [[nodiscard]] std::size_t triangle_count() const noexcept { return triangles_.size(); }
private:
    struct Triangle {
        std::array<float,3U> x{},y{},z{};
        // XZ box, widened past the barycentric tolerance: a cheap reject
        // before the divisions in sample().
        float minimum_x=0.0F,maximum_x=0.0F,minimum_z=0.0F,maximum_z=0.0F;
    };
    RoadRenderBounds bounds_{1.0,1.0,-1.0,-1.0};
    std::uint32_t columns_=0U,rows_=0U;
    std::vector<Triangle> triangles_;
    std::vector<std::vector<std::uint32_t>> cells_;
};

class MetroOverviewCancelled final : public std::exception {
public:
    const char* what() const noexcept override { return "metro overview cancelled"; }
};

[[nodiscard]] MetroOverviewMesh build_metro_overview(
    const terrain::TerrainHeightfield& heightfield,
    const transport::RoadNetworkSource* roads = nullptr,
    const rail::RailNetwork* rails = nullptr,
    MetroZoomBand band = MetroZoomBand::Metropolitan,
    const terrain::WaterGeographySnapshot* water = nullptr,
    transport::RoadWorldPosition center = {},
    bool aggregate_overlay = true,
    std::span<const MetroOverviewStructure> structures = {},
    // Omits camera-local refinement, but retains finite authored geography
    // required for continuous ground and correct depth beneath distant roads.
    bool coarse_only = false,
    std::optional<transport::RoadWorldPosition> rock_focus = std::nullopt,
    std::stop_token stop = {}, bool shutdown_diagnostic = false);
// Permanent real-height ground beneath streamed detail and overview layers.
// Uses a bounded, world-aligned adaptive mesh and deliberately contains no
// transport overlay. Optional continuous water uses the reflection pipeline.
[[nodiscard]] MetroOverviewMesh build_metro_resident_landscape(
    const terrain::TerrainHeightfield& heightfield,
    const RoadRenderBounds& bounds,
    transport::RoadWorldPosition focus,
    bool include_water = false);
[[nodiscard]] RoadRenderMesh metro_continuous_water_surface(
    const MetroOverviewMesh& mesh);
[[nodiscard]] MetroOverviewMesh build_metro_ground_fallback(
    const MetroGroundFootprint& footprint, double plane_y,
    double margin_m = 0.0);

[[nodiscard]] inline bool metro_overview_ready_for_view(
    std::uint64_t overview_hash, const RoadRenderBounds& overview_bounds,
    std::uint64_t fallback_hash, const RoadRenderBounds& fallback_bounds,
    const RoadCamera& camera, std::uint32_t width, std::uint32_t height) noexcept {
    if (overview_hash == 0U || !metro_bounds_valid(overview_bounds)) return false;
    const auto footprint = metro_camera_ground_footprint(
        camera, width, height, camera.target_height);
    if (metro_overview_covers_footprint(overview_bounds, footprint)) return true;
    if (camera.projection != CameraProjection::Perspective || fallback_hash == 0U ||
        !metro_bounds_valid(fallback_bounds)) {
        return false;
    }
    const bool center_in_bounds =
        camera.center_x >= overview_bounds.minimum_x &&
        camera.center_x <= overview_bounds.maximum_x &&
        camera.center_y >= overview_bounds.minimum_y &&
        camera.center_y <= overview_bounds.maximum_y &&
        camera.center_x >= fallback_bounds.minimum_x &&
        camera.center_x <= fallback_bounds.maximum_x &&
        camera.center_y >= fallback_bounds.minimum_y &&
        camera.center_y <= fallback_bounds.maximum_y;
    if (!center_in_bounds) return false;
    const double overview_span_x = overview_bounds.maximum_x - overview_bounds.minimum_x;
    const double overview_span_y = overview_bounds.maximum_y - overview_bounds.minimum_y;
    const double footprint_span_x = footprint.valid ?
        (footprint.bounds.maximum_x - footprint.bounds.minimum_x) : 0.0;
    const double footprint_span_y = footprint.valid ?
        (footprint.bounds.maximum_y - footprint.bounds.minimum_y) : 0.0;
    return footprint_span_x > overview_span_x * 0.9 ||
        footprint_span_y > overview_span_y * 0.9 ||
        camera.world_height > 12000.0;
}

} // namespace metroplex::graphics

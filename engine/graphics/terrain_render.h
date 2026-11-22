#pragma once

#include "engine/graphics/road_render.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/hydrology.h"
#include "engine/terrain/water_geography.h"

#include <cstddef>
#include <cstdint>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace metroplex::graphics {

namespace virtual_material_cache { struct TerrainRanges; }

inline constexpr std::uint8_t water_traffic_ocean = 20;
inline constexpr std::uint8_t water_traffic_lake = 22;
inline constexpr std::uint8_t water_traffic_river = 23;

// Generic rolling/ridge hydrology is an aggregate simulation signal rather
// than an authored continuous channel. Rendering those individual D8 cells as
// independent quads produces the broken blue staircase artifact. Coastal and
// river-valley fixtures have a coherent surface representation and remain
// renderable; the logical water snapshot itself is never modified.
[[nodiscard]] bool water_body_renderable(
    terrain::TerrainFixture fixture, terrain::WaterBodyType type) noexcept;

struct TerrainRenderVertex {
    float position[3]{};
    float normal[3]{0.0F, 1.0F, 0.0F};
    // Metres below the shared water surface. Negative means ordinary terrain.
    float water_depth = -1.0F;
    // Unquantized dry-bank distance; -1 for water/unavailable legacy terrain.
    float shore_distance = -1.0F;
};

struct TerrainRenderMesh {
    std::vector<TerrainRenderVertex> vertices;
    std::vector<std::uint32_t> indices;
};

// Presentation-only opening in the terrain surface.  Tunnel portals use this
// to reveal the road and lining without modifying the authoritative
// heightfield or carving a simulation trench through the mountain.
struct TerrainRenderCutout {
    double center_x = 0.0;
    double center_z = 0.0;
    double tangent_x = 1.0;
    double tangent_z = 0.0;
    double half_length = 0.0;
    double half_width = 0.0;
    double maximum_height = 1.0e9;
};

struct TerrainRenderPage {
    terrain::TerrainPageCoord id{};
    RoadRenderBounds bounds{};
    TerrainRenderMesh mesh;
    std::vector<std::uint8_t> visual_values;
    std::uint64_t source_version = 0;
    std::uint64_t geometry_version = 0;
    std::uint64_t visual_version = 0;
    std::uint32_t visual_step = 1;
    std::uint32_t tile_size = 1;
    bool contains_edited_terrain = false;
    // Optional worker-produced proof; its identity travels with the page.
    std::shared_ptr<const virtual_material_cache::TerrainRanges> virtual_ranges;
    terrain::TerrainPageCoord virtual_ranges_owner{};
    std::uint64_t virtual_ranges_source_version = 0;
    std::uint64_t virtual_ranges_geometry_version = 0;
    std::uint64_t virtual_ranges_visual_version = 0;
    [[nodiscard]] bool has_current_virtual_ranges() const noexcept {
        return virtual_ranges && virtual_ranges_owner == id &&
            virtual_ranges_source_version == source_version &&
            virtual_ranges_geometry_version == geometry_version &&
            virtual_ranges_visual_version == visual_version;
    }
};

// Opt-in diagnostics use the same published terrain triangles as rendering.
[[nodiscard]] bool debug_terrain_fullres();
[[nodiscard]] bool debug_road_burial();
[[nodiscard]] bool debug_no_landscape_overview();
[[nodiscard]] bool debug_landscape_overview();
// Diagnostic: along an x line and a z line through (center_x, center_z), log the true
// heightfield height/normal beside the overview mesh and the resident page at the
// same point. Enabled with METROPLEX_DEBUG_LANDSCAPE_OVERVIEW.
void log_terrain_representation_probe(const terrain::TerrainHeightfield& heightfield,
    const TerrainRenderMesh& overview, std::span<const TerrainRenderPage* const> pages,
    double center_x, double center_z);
void log_landscape_overview(const terrain::TerrainHeightfield& heightfield,
    const TerrainRenderMesh& mesh, std::size_t land_indices, const char* layer);
void log_road_burial(const terrain::TerrainHeightfield& heightfield,
    const transport::RoadNetworkSource& roads, std::span<const TerrainRenderPage* const> pages);

struct TerrainRenderMetrics {
    std::size_t pages = 0;
    std::size_t pages_created = 0;
    std::size_t pages_updated = 0;
    std::size_t pages_destroyed = 0;
    std::size_t vertices = 0;
    std::size_t indices = 0;
    std::size_t cpu_bytes = 0;
    std::size_t gpu_bytes = 0;
    std::size_t gpu_upload_bytes = 0;
    double mesh_generation_ms = 0.0;
};

struct TerrainRenderSyncDiagnostics {
    double target_collection_ms = 0.0;
    std::size_t targets = 0;
};

class TerrainRenderPageCache {
public:
    const TerrainRenderMetrics& synchronize(const terrain::TerrainHeightfield& heightfield,
        const terrain::HydrologySnapshot* hydrology = nullptr, std::uint32_t render_step = 0U,
        std::uint32_t tile_size = 1U, std::uint32_t max_rebuilds = 0U,
        const terrain::WaterGeographySnapshot* water = nullptr,
        std::span<const TerrainRenderCutout> cutouts = {});
    const TerrainRenderMetrics& synchronize(const terrain::TerrainHeightfield& heightfield,
        const terrain::HydrologySnapshot* hydrology, std::uint32_t render_step,
        std::uint32_t tile_size, std::uint32_t max_rebuilds,
        const terrain::WaterGeographySnapshot* water,
        std::span<const TerrainRenderCutout> cutouts, TerrainRenderSyncDiagnostics* diagnostics);
    [[nodiscard]] std::span<const TerrainRenderPage* const> pages() const noexcept { return page_views_; }
    [[nodiscard]] const TerrainRenderMetrics& metrics() const noexcept { return metrics_; }
    // A zoom layout transition builds a complete replacement cache off-screen.
    // Call synchronize again while this is true; the old pages stay published
    // until the replacement can be installed as one coherent layout.
    [[nodiscard]] bool has_pending_layout() const noexcept { return layout_staging_active_; }
    [[nodiscard]] std::size_t pending_layout_pages() const noexcept;
    struct AsyncTicket {
        std::uint64_t epoch = 0U;
        std::uint64_t layout_generation = 0U;
        std::uint64_t target_revision = 0U;
        terrain::TerrainPageCoord id{};
        RoadRenderBounds bounds{};
        std::uint64_t source_version = 0U;
        std::uint64_t geometry_version = 0U;
        std::uint64_t visual_version = 0U;
        std::uint32_t render_step = 1U;
        std::uint32_t tile_size = 1U;
    };
    [[nodiscard]] std::vector<AsyncTicket> plan_async(
        const terrain::TerrainHeightfield& heightfield,
        const terrain::HydrologySnapshot* hydrology, std::uint32_t render_step,
        std::uint32_t tile_size, std::uint64_t epoch,
        const terrain::WaterGeographySnapshot* water = nullptr,
        std::span<const TerrainRenderCutout> cutouts = {},
        std::size_t maximum_tickets = 8U);
    [[nodiscard]] bool accept_async(const AsyncTicket& ticket, TerrainRenderPage page);
    void release_async_ticket(const AsyncTicket& ticket) noexcept;
    void cancel_async_before_epoch(std::uint64_t epoch) noexcept;

private:
    struct LayoutTarget {
        terrain::TerrainPageCoord id{};
        RoadRenderBounds bounds{};
        std::uint64_t source_version = 0;
        std::uint64_t geometry_version = 0;
        std::uint64_t visual_version = 0;
    };

    struct AsyncTarget {
        LayoutTarget target{};
        std::uint64_t revision = 0U;
        bool queued = false;
    };

    [[nodiscard]] std::vector<LayoutTarget> collect_targets(
        const terrain::TerrainHeightfield& heightfield,
        const terrain::HydrologySnapshot* hydrology, std::uint32_t render_step,
        std::uint32_t tile_size, const terrain::WaterGeographySnapshot* water,
        std::span<const TerrainRenderCutout> cutouts) const;

    void abandon_synchronous_staging() noexcept;
    void abandon_async_staging() noexcept;
    void publish_pages();
    std::unordered_map<terrain::TerrainPageCoord, TerrainRenderPage, terrain::TerrainPageCoordHash> pages_;
    std::vector<const TerrainRenderPage*> page_views_;
    // Staging is CPU-only.  `pages_` and `page_views_` remain the last fully
    // coherent layout until every target tile below has been generated.
    std::unordered_map<terrain::TerrainPageCoord, TerrainRenderPage, terrain::TerrainPageCoordHash> layout_staging_pages_;
    std::vector<LayoutTarget> layout_staging_targets_;
    std::size_t layout_staging_next_target_ = 0U;
    std::uint32_t layout_staging_render_step_ = 1U;
    std::uint32_t layout_staging_tile_size_ = 1U;
    bool layout_staging_active_ = false;
    std::unordered_map<terrain::TerrainPageCoord, AsyncTarget, terrain::TerrainPageCoordHash>
        async_targets_;
    std::unordered_map<terrain::TerrainPageCoord, TerrainRenderPage, terrain::TerrainPageCoordHash>
        async_layout_pages_;
    std::uint64_t async_epoch_ = 0U;
    std::uint64_t async_layout_generation_ = 1U;
    std::uint64_t async_next_target_revision_ = 1U;
    std::uint64_t async_layout_identity_ = 0U;
    std::uint64_t async_last_heightfield_revision_ = 0U;
    std::uint64_t async_last_hydrology_hash_ = 0U;
    std::uint64_t async_last_water_hash_ = 0U;
    std::uint64_t async_last_cutout_hash_ = 0U;
    bool async_plan_valid_ = false;
    bool async_atomic_layout_ = false;
    TerrainRenderMetrics metrics_{};
};

struct TerrainRenderAsyncRequest {
    std::uint64_t request_id = 0U;
    std::uint64_t epoch = 0U;
    terrain::TerrainPageCoord tile{};
    std::uint32_t render_step = 1U;
    std::uint32_t tile_size = 1U;
    std::shared_ptr<const terrain::TerrainHeightfield> terrain;
    std::shared_ptr<const terrain::HydrologySnapshot> hydrology;
    std::shared_ptr<const terrain::WaterGeographySnapshot> water;
    std::vector<TerrainRenderCutout> cutouts;
    bool prepare_virtual_ranges = false;
};

struct TerrainRenderAsyncResult {
    std::uint64_t request_id = 0U;
    std::uint64_t epoch = 0U;
    terrain::TerrainPageCoord tile{};
    std::optional<TerrainRenderPage> page;
    std::string error;
};

// CPU-only derived mesh worker. Results never mutate a live cache; the owner
// validates epoch/source signatures and installs them on the main thread.
class TerrainRenderAsyncWorker {
public:
    explicit TerrainRenderAsyncWorker(std::size_t maximum_queued = 8U);
    ~TerrainRenderAsyncWorker();
    TerrainRenderAsyncWorker(const TerrainRenderAsyncWorker&) = delete;
    TerrainRenderAsyncWorker& operator=(const TerrainRenderAsyncWorker&) = delete;
    [[nodiscard]] bool submit(TerrainRenderAsyncRequest request);
    [[nodiscard]] std::optional<TerrainRenderAsyncResult> poll();
    [[nodiscard]] std::optional<TerrainRenderAsyncResult> wait_for_result(
        std::chrono::milliseconds timeout);
    void cancel_before_epoch(std::uint64_t epoch);
    [[nodiscard]] std::size_t queued() const;

private:
    void run(std::stop_token stop);
    std::size_t maximum_queued_ = 8U;
    mutable std::mutex mutex_;
    std::condition_variable_any condition_;
    std::deque<TerrainRenderAsyncRequest> queued_;
    std::deque<TerrainRenderAsyncResult> completed_;
    terrain::TerrainPageCoord active_tile_{};
    std::uint32_t active_render_step_ = 0U;
    std::uint32_t active_tile_size_ = 0U;
    bool active_ = false;
    std::uint64_t minimum_epoch_ = 0U;
    std::jthread thread_;
};

struct WaterRenderPage {
    terrain::TerrainPageCoord id{};
    RoadRenderBounds bounds{};
    RoadRenderMesh mesh;
    std::vector<std::uint8_t> traffic_values;
    std::uint32_t source_resolution = 0U;
    std::uint64_t source_version = 0;
};

struct WaterRenderMetrics {
    std::size_t pages = 0;
    std::size_t pages_created = 0;
    std::size_t pages_updated = 0;
    std::size_t pages_destroyed = 0;
    std::size_t vertices = 0;
    std::size_t indices = 0;
    double generation_ms = 0.0;
};

class WaterRenderPageCache {
public:
    // publish=false defers the sorted page view; call publish_streamed() once.
    void accept_streamed(WaterRenderPage page, bool publish = true);
    void publish_streamed();
    std::vector<WaterRenderPage> release_pages();
    // Camera streaming only. Hachiyo's globally authored water classification
    // does not consume drainage accumulation; other generators retain it.
    const WaterRenderMetrics& upsert_streamed(const terrain::TerrainHeightfield& heightfield,
        terrain::TerrainPageCoord coord, std::span<const terrain::TerrainPageCoord> halo);
    const WaterRenderMetrics& upsert(const terrain::TerrainHeightfield& heightfield,
        terrain::TerrainPageCoord coord, const terrain::HydrologySnapshot& hydrology,
        const terrain::WaterGeographySnapshot* water = nullptr);
    const WaterRenderMetrics& retain(const terrain::TerrainHeightfield& heightfield);
    const WaterRenderMetrics& rebuild_resident(const terrain::TerrainHeightfield& heightfield,
        const terrain::HydrologySnapshot& hydrology,
        const terrain::WaterGeographySnapshot* water = nullptr);
    [[nodiscard]] std::span<const WaterRenderPage* const> pages() const noexcept { return page_views_; }
    [[nodiscard]] const WaterRenderMetrics& metrics() const noexcept { return metrics_; }

private:
    void publish_pages();
    std::unordered_map<terrain::TerrainPageCoord, WaterRenderPage, terrain::TerrainPageCoordHash> pages_;
    std::vector<const WaterRenderPage*> page_views_;
    WaterRenderMetrics metrics_{};
};

struct TerrainPickResult {
    terrain::TerrainSampleStatus status = terrain::TerrainSampleStatus::NotResident;
    double world_x = 0.0;
    double world_z = 0.0;
    double height = 0.0;
    std::uint32_t iterations = 0;
};

struct CameraTerrainConstraintResult {
    bool target_sampled = false;
    bool eye_sampled = false;
    bool distance_adjusted = false;
    double target_height = 0.0;
    double eye_ground_height = 0.0;
    double eye_clearance = 0.0;
    std::uint32_t footprint_samples = 0U;
};

// Optional presentation-surface hook. A renderer with coarser active terrain
// triangles can return its conservative displayed height here so collision is
// checked against both authored terrain and the mesh the player actually sees.
// Return NaN when no displayed surface is available at the coordinate.
using CameraDisplayedSurfaceSampler = double (*)(
    const void* context, double world_x, double world_z) noexcept;

struct CameraTerrainConstraintOptions {
    double aspect = 16.0 / 9.0;
    CameraDisplayedSurfaceSampler displayed_surface = nullptr;
    const void* displayed_surface_context = nullptr;
};

// Smoothly follows the authoritative terrain under the orbit target and, when
// terrain or water rises beneath the eye/near-plane footprint, increases orbit
// distance just enough to keep the camera above the visible surface. This
// changes presentation state only.
[[nodiscard]] CameraTerrainConstraintResult constrain_camera_to_terrain(
    RoadCamera& camera,
    const terrain::TerrainHeightfield& heightfield,
    double delta_seconds,
    double smoothing_rate = 10.0,
    double minimum_eye_clearance = 2.0,
    double maximum_world_height = 250000.0,
    const CameraTerrainConstraintOptions* options = nullptr) noexcept;

[[nodiscard]] std::uint32_t terrain_zoom_visual_step(std::uint32_t quality_step, double world_height) noexcept;
[[nodiscard]] std::uint32_t terrain_zoom_tile_size(double world_height) noexcept;
[[nodiscard]] std::uint32_t camera_residency_radius(
    double world_height, double page_extent, double aspect,
    std::uint32_t minimum_radius = 2U, std::uint32_t maximum_radius = 8U,
    double pitch = 0.0,
    double vertical_fov = road_camera_default_vertical_fov) noexcept;

[[nodiscard]] TerrainPickResult pick_projected_terrain(
    const terrain::TerrainHeightfield& heightfield,
    double projected_x,
    double projected_z,
    double camera_world_height,
    std::uint32_t max_iterations = 8U) noexcept;

[[nodiscard]] TerrainPickResult pick_terrain_ray(
    const terrain::TerrainHeightfield& heightfield,
    const double origin[3], const double direction[3],
    std::uint32_t max_iterations = 12U) noexcept;

} // namespace metroplex::graphics

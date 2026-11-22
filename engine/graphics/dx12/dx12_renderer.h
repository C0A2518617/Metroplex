#pragma once

#include "engine/graphics/dx12/dx12_dlaa.h"
#include "engine/graphics/dx12/dx12_pipeline_cache.h"
#include "engine/graphics/dx12/texture_pool_runtime.h"
#include "engine/graphics/building_detail_publication.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/overlay_pass_ranges.h"
#include "engine/graphics/empty_overlay_retention.h"
#include "engine/graphics/tile_mesh_compaction.h"
#include "engine/graphics/wind_hdr_v1.h"

#include "engine/graphics/rhi/rhi.h"
#include "engine/graphics/upload_delta.h"
#include "engine/graphics/mesh_visibility.h"
#include "engine/graphics/spatial_visibility_index.h"
#include "engine/graphics/transparent_ranges.h"
#include "engine/graphics/rail_mesh_presentation.h"
#include "engine/graphics/dynamic_resolution.h"
#include "engine/graphics/visual_tuning.h"
#include "engine/graphics/information_view.h"
#include "engine/graphics/fallback_building_mesh.h"
#include "engine/graphics/road_render.h"
#include "engine/graphics/road_lod_residency.h"
#include "engine/graphics/road_activity.h"
#include "engine/graphics/street_lighting.h"
#include "engine/graphics/metro_view.h"
#include "engine/graphics/building_detail_draw_intent.h"
#include "engine/graphics/residential_buildings.h"
#include "engine/graphics/static_instances.h"
#include "engine/graphics/terrain_render.h"
#include "engine/graphics/lake_reflection.h"
#include "engine/graphics/terrain_material_cache.h"
#include "engine/graphics/virtual_material_range_types.h"
#include "engine/graphics/terrain_visualization.h"
#include "engine/graphics/terrain_vegetation.h"
#include "engine/graphics/landscape_foliage.h"
#include "engine/graphics/vegetation_visibility.h"
#include "engine/graphics/vegetation_render_data.h"
#include "engine/graphics/vegetation_facility_exclusion.h"
#include "engine/graphics/weather_visual.h"
#include "engine/graphics/seasonal_environment.h"
#include "engine/graphics/smart_color_filter.h"
#include "engine/graphics/building_visual_event.h"
#include "engine/terrain/terrain_material.h"
#include "engine/ui/ui_mesh.h"
#include "engine/jobs/job_system.h"

#include <cstdlib>
#include <cwchar>
#include <Windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <future>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <array>
#include <map>

namespace metroplex::graphics {
struct BuildingDetailRenderData;
struct BuildingDetailResult;
}

namespace metroplex::graphics::dx12 {
struct VirtualMaterialAtlasResources;

/// Thrown when DirectX 12 reports device removal, reset, or hang so the host can attempt recovery.
class Dx12DeviceLostError final : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class Dx12Buffer final : public rhi::Buffer {
public:
    Dx12Buffer(ID3D12Device* device, const rhi::BufferDesc& description, std::span<const std::byte> initial_data);
    ~Dx12Buffer() override = default;

    [[nodiscard]] std::uint64_t size_bytes() const noexcept override { return size_bytes_; }
    [[nodiscard]] ID3D12Resource* native_resource() const noexcept { return resource_.Get(); }
    [[nodiscard]] bool cpu_visible() const noexcept { return cpu_visible_; }
    [[nodiscard]] D3D12_VERTEX_BUFFER_VIEW vertex_buffer_view(std::uint32_t stride_bytes) const noexcept;
    [[nodiscard]] D3D12_INDEX_BUFFER_VIEW index_buffer_view() const noexcept;
    void update(std::span<const std::byte> data, std::size_t offset = 0U);
    void mark_updated();
    [[nodiscard]] std::uint64_t revision() const { return revision_; }

private:
    Microsoft::WRL::ComPtr<ID3D12Resource> resource_;
    std::uint64_t size_bytes_ = 0;
    bool cpu_visible_ = false;
    std::uint64_t revision_ = 0;
};

// Opt-in single DOM toolbar metadata in physical backbuffer pixels. Main thread only.
struct NativeGlassToolbar {
    bool enabled = false;
    float x=0, y=0, width=0, height=0, radius=0;
    float clip_left=0, clip_top=0, clip_right=0, clip_bottom=0;
    float hover=0, pressed=0;
    std::uint64_t serial=0;
    std::uint32_t viewport_width=0, viewport_height=0;
};

// Bounded physical-pixel scene backdrop regions. Snapshot replacement is atomic.
struct NativeGlassSurface : NativeGlassToolbar {
    std::uint64_t id=0, parent_id=0;
    std::int32_t z_order=0;
    float opacity=.35F;
    bool reduced_motion=false,high_contrast=false,reduce_transparency=false;
};
struct NativeGlassSnapshot {
    static constexpr std::uint32_t capacity=32;
    std::array<NativeGlassSurface,capacity> surfaces{};
    std::uint32_t count=0;
    std::uint64_t serial=0;
    std::uint32_t viewport_width=0,viewport_height=0;
};

class Dx12Renderer final : public rhi::RenderDevice {
public:
    static constexpr std::uint32_t frame_count = 2;
    static constexpr std::uint32_t shadow_transport_timestamp_first = 53;
    static constexpr std::uint32_t water_copy_timestamp_first = shadow_transport_timestamp_first + 3U * 3U;
    static constexpr std::uint32_t timestamps_per_frame = water_copy_timestamp_first + 2U;

    Dx12Renderer();
    ~Dx12Renderer() override;

    Dx12Renderer(const Dx12Renderer&) = delete;
    Dx12Renderer& operator=(const Dx12Renderer&) = delete;

    enum class VehicleOrderV1Reason : std::uint32_t {
        Disabled=0, NoActors=1, Safe=2, Projection=3, UnknownAggregate=4,
        OtherTransparent=5, Water=6, Geometry=7, AmbiguousOverlap=8, Cycle=9,
        EnumerationLimit=10, PhotoPurpose=11, InsufficientActors=12, AlreadyOrdered=13
    };
    struct VehicleOrderV1Node {
        std::uint64_t stable_id=0;
        std::uint32_t template_key=0, local_index=0;
        float fade=0;
        std::array<double,3> world_min{},world_max{};
        std::array<double,4> pixel_bounds{};
    };
    struct VehicleOrderV1Certificate {
        std::uint64_t far_id=0,near_id=0;
        std::uint32_t axis=0;
        double world_gap=0, minimum_depth_gap=0;
    };
    struct VehicleOrderV1Issue {
        std::uint64_t stable_id=0;
        std::uint32_t template_key=0,local_index=0,rank=0,range_count=1;
    };
    struct VehicleOrderV1Metrics {
        bool enabled=false,attempted=false,applied=false,enumeration_complete=false;
        VehicleOrderV1Reason reason=VehicleOrderV1Reason::Disabled;
        std::uint64_t renderer_serial=0,submitted_fence=0;
        std::uint64_t planned_events=0,ordinary_draws=0;
        std::array<double,3> increasing_depth_ray{};
        // One current template batch (limit64), not global scene order or GPU pixel IDs.
        std::vector<VehicleOrderV1Node> nodes;
        std::vector<VehicleOrderV1Certificate> certificates;
        std::vector<VehicleOrderV1Issue> issued_events;
    };
    void set_vehicle_order_v1(bool enabled);
    [[nodiscard]] const VehicleOrderV1Metrics& vehicle_order_v1_metrics() const noexcept {
        return vehicle_order_v1_metrics_;
    }

    // Diagnostic-only GPU timestamps: saved source metadata, never GPU CB readback.
    struct NativeGlassGpuTiming {
        bool valid=false,requested=false,issued=false,capture_requested=false,deterministic_capture=false;
        std::uint64_t source_serial=0,submitted_fence=0,observed_completed_fence=0,timestamp_frequency=0,toolbar_serial=0;
        std::uint32_t width=0,height=0,quality=0,present_interval=0,present_flags=0;
        RoadCamera camera{};
        std::array<float,20> camera_constants{};
        float post_history=0,budget_target_ms=0;
        VisualGpuBudgetStatus budget{};
        std::uint64_t draw_calls=0,triangles=0;
        std::array<std::uint64_t,18> raw_ticks{};
        double gpu_frame_ms=0,tone_map_ms=0,tone_and_glass_ms=0;
        std::optional<double> glass_ms; // OFF/fallback is N/A, never a measured zero.
    };
    void set_native_glass_timing_enabled(bool enabled) noexcept;
    [[nodiscard]] std::optional<NativeGlassGpuTiming> take_native_glass_gpu_timing() noexcept;
    enum class NativeGlassMode : std::uint32_t { Off=0, Glass=1, OpaqueFallback=2 };
    struct NativeGlassFrameProof {
        NativeGlassMode mode=NativeGlassMode::Off;
        std::uint64_t source_serial=0,submitted_fence=0,observed_completed_fence=0;
        NativeGlassToolbar toolbar{};
        std::uint32_t width=0,height=0; // Actual submitted backbuffer, including Off/resize.
        double age_ms=0;
        bool submitted=false,completed=false;
    };
    [[nodiscard]] NativeGlassFrameProof native_glass_frame_proof() const noexcept;
    struct NativeGlassSurfacesFrameProof {
        std::uint64_t source_serial=0,submitted_fence=0,observed_completed_fence=0,snapshot_serial=0;
        NativeGlassSnapshot snapshot{};
        std::array<NativeGlassMode,NativeGlassSnapshot::capacity> modes{};
        std::array<double,NativeGlassSnapshot::capacity> ages_ms{};
        std::uint32_t width=0,height=0,composite_draw_count=0,shared_blur_count=0;
        std::uint64_t scissor_pixel_area=0; // Sum, intentionally counts overlaps.
        bool submitted=false,completed=false,multi_surface=false;
    };
    void set_native_glass_surfaces(const NativeGlassSnapshot& snapshot) noexcept;
    [[nodiscard]] bool native_glass_surfaces_ready() const noexcept;
    [[nodiscard]] std::uint64_t native_glass_surfaces_drawn_serial() const noexcept { return native_glass_drawn_snapshot_serial_; }
    [[nodiscard]] NativeGlassSurfacesFrameProof native_glass_surfaces_frame_proof() const noexcept;
    void set_native_glass_enabled(bool enabled) noexcept;
    void set_native_glass_toolbar(const NativeGlassToolbar& toolbar) noexcept;
    [[nodiscard]] bool native_glass_toolbar_ready() const noexcept;
    [[nodiscard]] std::uint64_t native_glass_toolbar_drawn_serial() const noexcept { return native_glass_drawn_serial_; }

    void initialize(HWND window, std::uint32_t width, std::uint32_t height);
    void shutdown() noexcept;
    void render_frame();
    // Wait before polling input so GPU backpressure cannot age camera/tool input.
    // render_frame still checks the fence for callers that do not use this path.
    void prepare_input_frame();
    void mark_input_sample() noexcept { input_sample_time_ = std::chrono::steady_clock::now(); }
    [[nodiscard]] bool verify_resource_pool_accounting() const noexcept;

    struct FrameCaptureResult {
        bool success = false;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        std::uint64_t frame_serial = 0;
        std::uint64_t pixel_hash = 0;
        std::uint64_t non_ui_pixel_hash = 0;
        NativeGlassSurfacesFrameProof native_glass_surfaces{};
        NativeGlassFrameProof native_glass{}; // This exact captured native frame, not a later ACK.
        std::string error;
    };

    // Captures the next rendered swapchain backbuffer. The renderer copies one
    // image immediately before UI submission for the non-UI hash and the final
    // image after UI submission for the BMP. Capture is synchronous by design;
    // callers can use FrameMetrics::frame_capture_* to keep it out of normal
    // frame-time accounting while retaining a separate diagnostic record.
    [[nodiscard]] bool request_frame_capture(const std::filesystem::path& path, bool scene_only = false);
    // Regression sequences compare the same static scene at different frame
    // serials. Use a fixed sample and no previous shot's temporal color history
    // on the exported frame; ordinary frames retain their normal TAA behavior.
    void set_deterministic_capture(bool enabled) noexcept { deterministic_capture_ = enabled; }
    [[nodiscard]] std::optional<FrameCaptureResult> take_frame_capture_result();

    // Timed still-capture accumulation. Each sample is a scene-only frame
    // rendered with an explicit sub-pixel jitter; the CPU averages them in
    // linear light and writes one PNG. Used only by --capture-accumulation-seconds.
    struct CaptureAccumulationResult {
        bool success = false;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        std::uint64_t samples = 0;
        std::uint32_t restarts = 0;
        std::size_t buffer_bytes = 0;
        std::string error;
    };
    void begin_capture_accumulation() noexcept {
        accumulation_active_ = true;
        deterministic_capture_ = true;
        accumulation_sum_.clear();
        accumulation_samples_ = 0U;
        accumulation_restarts_ = 0U;
    }
    // Per-sample state: sub-pixel jitter (scene pixels), a tap-rotation angle shared by the sun-shadow
    // and ambient-occlusion filters (radians) and a thin-lens offset (world metres in the camera
    // right/up plane, 0 = pinhole) with the focus distance (metres, 0 = camera distance).
    void set_capture_sample(float jitter_x, float jitter_y, float rotation_radians,
        float lens_x, float lens_y, float focus_distance) noexcept {
        capture_jitter_ = {{jitter_x, jitter_y}};
        capture_rotation_ = {{std::cos(rotation_radians), std::sin(rotation_radians)}};
        capture_lens_ = {{lens_x, lens_y}};
        capture_focus_distance_ = focus_distance;
    }
    [[nodiscard]] bool request_accumulation_sample();
    [[nodiscard]] std::uint64_t capture_accumulation_samples() const noexcept { return accumulation_samples_; }
    [[nodiscard]] std::uint32_t capture_accumulation_restarts() const noexcept { return accumulation_restarts_; }
    [[nodiscard]] CaptureAccumulationResult finish_capture_accumulation(const std::filesystem::path& png);
    void end_capture_accumulation() noexcept {
        accumulation_active_ = false;
        deterministic_capture_ = false;
        capture_jitter_.reset();
        capture_rotation_ = {{1.0F, 0.0F}};
        capture_lens_ = {{0.0F, 0.0F}};
        capture_focus_distance_ = 0.0F;
        accumulation_sum_.clear();
        accumulation_sum_.shrink_to_fit();
    }
    [[nodiscard]] std::uint64_t frame_serial() const noexcept { return frame_serial_; }
    void set_shadow_streaming_smoothing(bool enabled) noexcept { shadow_streaming_smoothing_ = enabled; }
    void set_road_mesh(const RoadRenderMesh& mesh);
    enum class RoadPageUpdate { Full, GeometryDelta };
    void update_road_pages(std::span<const RoadRenderPage* const> pages,
        RoadPageUpdate update = RoadPageUpdate::Full);
    [[nodiscard]] bool stage_road_lod(CorridorRenderLod lod,
        std::span<const RoadRenderPage* const> pages,
        std::size_t upload_budget_bytes = 4U * 1024U * 1024U,
        std::size_t* uploaded_bytes = nullptr,
        bool* capacity_rejected = nullptr, bool retained = false);
    // Activates a completed staged set. Staging the currently active LOD is a
    // valid full replacement used to recover from caller/renderer LOD drift.
    [[nodiscard]] bool activate_staged_road_lod(CorridorRenderLod lod);
    void reset_road_lod(CorridorRenderLod lod, bool preserve_retained = false) noexcept;
    void set_retained_road_lod(CorridorRenderLod lod, double center_x, double center_z,
        double radius) noexcept;
    [[nodiscard]] CorridorRenderLod retained_road_lod() const noexcept { return retained_road_lod_; }
    [[nodiscard]] CorridorRenderLod rendered_road_page_lod(RoadRenderPageId id) const noexcept;
    void invalidate_staged_road_lod_traffic(CorridorRenderLod lod) noexcept;
    void invalidate_retained_road_pages(CorridorRenderLod lod,
        std::span<const RoadRenderPage* const> rebuilt) noexcept;
    void cancel_staged_road_lods() noexcept;
    void release_other_staged_road_lods(CorridorRenderLod keep) noexcept;
    // Budgeted replacement keeps the old complete layout drawable until every
    // desired page is ready. Zero preserves synchronous callers. False retries
    // next frame; no pointers into the caller's CPU pages are retained.
    bool update_terrain_pages(std::span<const TerrainRenderPage* const> pages,
        std::size_t maximum_updates = 0);
    [[nodiscard]] std::size_t active_terrain_page_count() const noexcept { return terrain_pages_.size(); }
    [[nodiscard]] std::size_t staged_terrain_page_count() const noexcept { return staged_terrain_pages_.size(); }
    [[nodiscard]] bool virtual_material_enabled() const noexcept { return virtual_material_enabled_; }
    void update_water_pages(std::span<const WaterRenderPage* const> pages);
    void update_building_pages(
        std::span<const BuildingVisualPage> pages,
        const BuildingAssetCatalog& assets);
    [[nodiscard]] const FallbackBuildingMeshAtlas& fallback_building_atlas() const noexcept {
        return fallback_building_atlas_;
    }
    void set_water_mesh(const RoadRenderMesh& mesh);
    // Small event-owned crest geometry. It updates independently of terrain
    // residency and can be cleared with an empty mesh when the wave ends.
    void set_disaster_water_mesh(RoadRenderMesh mesh) {
        pending_disaster_water_ = std::move(mesh); ++disaster_water_revision_;
    }
    // Static rail topology/station geometry and moving train geometry have
    // separate revisions. Detailed moving actors use device-local buffers,
    // with fence-owned staging only when their visual revision changes.
    void set_rail_mesh(const RoadRenderMesh& mesh);
    void set_rail_mesh(RoadRenderMesh&& mesh);
    void set_rail_mesh(RailMeshPresentation&& mesh);
    [[nodiscard]] const RoadRenderMesh& rail_mesh_for_selection() const noexcept { return pending_rail_; }
    void set_rail_train_mesh(const RoadRenderMesh& mesh);
    void set_rail_train_mesh(RoadRenderMesh&& mesh);
    [[nodiscard]] const RoadRenderMesh& rail_train_mesh_for_selection() const noexcept { return pending_rail_train_; }
    // Regional facilities/border signs and moving vehicles have independent
    // lifetimes. Neither publication rewrites the rail/train overlay.
    void set_regional_transport_static_mesh(RoadRenderMesh mesh);
    void set_regional_transport_vehicle_mesh(const RoadRenderMesh& mesh);
    void set_placed_props_mesh(RoadRenderMesh mesh) {
        props_bounds_ = mesh_vertex_bounds(mesh.vertices);
        pending_props_ = std::move(mesh); ++props_revision_;
    }
    [[nodiscard]] const RoadRenderMesh& placed_props_mesh_for_selection() const noexcept { return pending_props_; }
    // Animated collapse fragments are an independent small batch; updating
    // them never copies or reuploads the authored city or placed props.
    void set_building_debris_mesh(RoadRenderMesh mesh) {
        debris_bounds_ = mesh_vertex_bounds(mesh.vertices);
        pending_debris_ = std::move(mesh); ++debris_revision_;
    }
    // Event strength is transient (zero outside an active quake); the two
    // Inspector gains in VisualTuningValues remain persistent preferences.
    void set_disaster_shake(float center_x, float center_z, float radius_m,
        float strength, float phase_radians) noexcept {
        disaster_shake_ = {center_x, center_z, radius_m, strength, phase_radians};
    }
    // The event system supplies its current radial front and transient strength.
    // Zero strength removes the effect without changing persistent Inspector gains.
    void set_disaster_wave(float center_x, float center_z, float front_radius_m,
        float width_m, float strength, float phase_radians) noexcept {
        disaster_wave_ = {center_x, center_z, front_radius_m, width_m,
            strength, phase_radians};
    }
    void set_disaster_explosion(float center_x, float center_z, float radius_m,
        float strength, float phase_radians) noexcept {
        disaster_explosion_ = {center_x, center_z, radius_m,
            strength, phase_radians};
    }
    // Authored growable buildings are static world geometry. Keeping them out
    // of the cursor/overlay preview prevents a full-city CPU copy and upload
    // whenever the pointer moves.
    void set_authored_building_mesh(const RoadRenderMesh& mesh);
    void set_pv_overview_overlay(bool enabled) noexcept { pv_overview_overlay_ = enabled; }
    // Base tiles are independent of optional selected facade details. Staging
    // never changes visible geometry; a complete batch commits atomically.
    struct PreparedAuthoredBuildingTile {
        CompactedTileMesh compact;
        std::vector<std::uint32_t> texture_ids;
        std::vector<MeshVisibilityRange> colour_ranges, glass_ranges;
        std::vector<GlassRangeBlock> glass_blocks;
        std::vector<std::byte> glass_indices;
        double packing_ms = 0.0, classification_ms = 0.0;
        bool dictionary = false;
    };
    [[nodiscard]] static PreparedAuthoredBuildingTile prepare_authored_building_tile(
        const RoadRenderMesh& mesh, std::span<const std::uint8_t> surface_tags);
    bool stage_authored_building_tile(std::uint64_t key, std::uint64_t revision,
        const RoadRenderMesh& mesh, const MeshVisibilityRange& bounds,
        std::span<const std::uint8_t> surface_tags,
        std::span<const MeshVisibilityRange> smoke_ranges = {},
        std::size_t budget = 8U * 1024U * 1024U, bool loading = false,
        PreparedAuthoredBuildingTile* prepared = nullptr);
    [[nodiscard]] bool authored_building_tile_ready(std::uint64_t key, std::uint64_t revision) const;
    [[nodiscard]] bool has_authored_building_tile(std::uint64_t key, std::uint64_t revision) const;
    bool commit_authored_building_tiles(std::span<const std::pair<std::uint64_t, std::uint64_t>> tiles);
    void cancel_authored_building_tile_updates();
    void clear_authored_building_tiles();
    void set_authored_building_tiles_visible(bool visible) noexcept;
    [[nodiscard]] BuildingBodyProof request_authored_body_source(std::uint64_t source,int layer) noexcept;
    void suspend_authored_body_handoff() noexcept { body_wanted_.valid=false; }
    void publish_authored_body_scene(BuildingBodyProof proof,bool complete) noexcept {
        body_published_=proof;body_scene_complete_=complete && proof.valid;
    }
    struct AuthoredTileMetrics {
        std::uint64_t dictionary_tiles = 0, dictionary_source_bytes = 0, dictionary_stored_bytes = 0;
        double dictionary_build_ms = 0;
        std::uint64_t compact_source_vertices=0,compact_stored_vertices=0;
        std::uint64_t compact_source_indices_bytes=0,compact_stored_indices_bytes=0;
        double stage_cpu_ms=0, allocation_ms=0, queue_ms=0, classification_ms=0;
        std::uint64_t requested = 0, transferred = 0, updates = 0, cancelled = 0;
        std::size_t resident_tiles = 0, resident_bytes = 0, staging_bytes = 0;
    };
    [[nodiscard]] const AuthoredTileMetrics& authored_tile_metrics() const noexcept { return authored_tile_metrics_; }
    [[nodiscard]] bool verify_authored_building_tile(std::uint64_t key, std::uint64_t revision,
        const RoadRenderMesh& mesh, std::span<const std::uint8_t> surface_tags);
    void set_terrain_vegetation_tiles(std::span<const TerrainVegetationTile> tiles);
    void set_terrain_vegetation_scene(std::shared_ptr<const PreparedVegetationScene> scene);
    void set_landscape_foliage(const LandscapeFoliage& foliage);
    void set_terrain_vegetation_exclusions(std::span<const building::ParcelFootprint> footprints,
        std::shared_ptr<const PreparedVegetationScene> safe_scene,
        std::span<const land_use::PlacedArea> areas = {});
    [[nodiscard]] float road_actor_interpolation() const noexcept { return road_actor_instance_interpolation_; }
    [[nodiscard]] bool vegetation_tile_pickable(const PreparedVegetationTile* tile) const noexcept {
        return metro_draw_vegetation(stable_metro_band_) && vegetation_pickable_tiles_.contains(tile);
    }
    void update_terrain_vegetation_visibility();
    void set_riparian_dressing_mesh(const RoadRenderMesh& mesh);
    void set_near_grass_mesh(const RoadRenderMesh& mesh);
    void clear_building_details();
    void begin_building_detail_city(std::uint64_t epoch) {
        clear_building_details();
        building_detail_publication_.begin_city(epoch);
    }
    void publish_building_detail_body(std::uint64_t epoch) noexcept {
        const bool was_ready = building_detail_publication_.accepts(epoch);
        building_detail_publication_.publish_body(epoch);
        if (!was_ready && building_detail_publication_.accepts(epoch)) ++building_detail_revision_;
    }
    [[nodiscard]] bool building_detail_body_ready(std::uint64_t epoch) const noexcept {
        return building_detail_publication_.accepts(epoch);
    }
    // A changed/deleted base must not retain the previous facade while its
    // new optional details are prepared. Unaffected resident tiles survive.
    void discard_building_details(std::span<const std::uint64_t> keys);
    // Begin a transactional detail refresh. Complete old tiles stay drawable
    // until their replacement has uploaded all three buffers.
    void refresh_building_details() noexcept;
    void select_building_detail_layer(GrowableMeshLayer layer);
    void select_building_details(std::span<const std::uint64_t> keys,
        std::span<const std::uint64_t> retained_near = {}, std::span<const std::uint64_t> retained_mid = {});
    // Keep the last complete display selection while a new view is staged.
    bool select_complete_building_detail_view(GrowableMeshLayer layer, std::span<const std::uint64_t> keys,
        std::span<const std::uint64_t> retained_near, std::span<const std::uint64_t> retained_mid);
    [[nodiscard]] BuildingDetailDrawIntent preview_building_detail_draw_intent(
        const RoadCamera& camera, std::uint32_t width, std::uint32_t height) const noexcept;
    [[nodiscard]] bool has_building_detail(std::uint64_t key) const;
    [[nodiscard]] bool has_building_detail(std::uint64_t key, GrowableMeshLayer layer) const;
    [[nodiscard]] bool building_detail_capacity_rejected(std::uint64_t key) const noexcept {
        return building_detail_capacity_rejections_.contains(key);
    }
    [[nodiscard]] std::array<std::size_t, 4> building_detail_residency() const;
    [[nodiscard]] std::array<std::uint64_t, 2> building_detail_transfers() const noexcept {
        return {building_detail_uploaded_bytes_, building_detail_publications_};
    }
    // Upload at most budget bytes; the tile is drawable only after ALL buffers
    // have been queued. The renderer's normal fence retirement owns eviction.
    bool stage_building_detail(std::uint64_t key, const RoadRenderMesh& mesh, std::uint64_t city_epoch,
        std::size_t budget = 2U * 1024U * 1024U);
    bool stage_building_detail(BuildingDetailResult& result, bool loading = false);
    void set_building_visual_events(std::span<const BuildingVisualEvent> events);
    void set_preview_mesh(const RoadRenderMesh& mesh);
    void set_wind_hdr_v1_enabled(bool enabled);
    void set_wind_hdr_v1_diagnostics(bool enabled);
    void set_wind_hdr_v1_mesh(WindHdrV1Mesh mesh);
    struct WindHdrV1Metrics {
        bool enabled=false,color_issued=false;
        std::uint64_t revision=0,frame_serial=0,emission_stream_hash=0;
        std::size_t vertices=0,indices=0,selected_vertices=0,hdr_vertices=0;
        std::size_t shadow_draws=0;
        float selected_source_min=0,selected_source_max=0;
    };
    [[nodiscard]] WindHdrV1Metrics wind_hdr_v1_metrics() const noexcept { return wind_hdr_v1_metrics_; }
    [[nodiscard]] std::uint64_t preview_revision() const noexcept { return preview_revision_; }
    void set_information_regions(std::span<const InformationColorRegion> regions, std::uint64_t revision);
    void clear_information_regions();
    struct InformationRegionMetrics {
        std::size_t regions=0,cells=0,references=0,bytes=0;
        std::uint64_t updates=0,transferred=0;
    };
    [[nodiscard]] const InformationRegionMetrics& information_region_metrics() const noexcept { return information_region_metrics_; }
    void set_player_ui_mesh(const ui::PlayerUiMesh& mesh);
    // Native retained UI supplies geometry and glass bounds in the same frame;
    // these surfaces never participate in WebView acknowledgement leases.
    void set_retained_ui_glass(const NativeGlassSnapshot& surfaces) noexcept { retained_ui_glass_ = surfaces; }
    void update_metro_ground_fallback(const MetroOverviewMesh& overview);
    // In-place field refresh after terrain edits, between landscape rebuilds.
    void update_terrain_material_field(const std::vector<std::uint32_t>& material_field);
    void update_metro_overview(const MetroOverviewMesh& overview);
    [[nodiscard]] bool stage_metro_overview(const MetroOverviewMesh& overview,
        std::size_t upload_budget_bytes = 4U * 1024U * 1024U,
        bool* capacity_rejected = nullptr,
        std::size_t* uploaded_bytes = nullptr);
    [[nodiscard]] bool activate_staged_metro_overview(std::uint64_t content_hash);
    void cancel_staged_metro_overview() noexcept;
    [[nodiscard]] std::size_t prewarm_memory_limit() const noexcept { return prewarm_memory_limit_; }
    void set_camera(const RoadCamera& camera, std::optional<MetroZoomBand> band = {}) noexcept {
        camera_ = camera;
        if (band) stable_metro_band_ = *band;
    }
    void set_underground_view(bool enabled) noexcept { underground_view_ = enabled; }
    // Presentation state survives material/world refreshes and never rebuilds
    // terrain, water, road or preview meshes.
    void set_terrain_visualization(TerrainVisualizationMode mode) noexcept {
        terrain_visualization_mode_ = mode == TerrainVisualizationMode::Contours ||
            mode == TerrainVisualizationMode::Heatmap ? mode : TerrainVisualizationMode::None;
    }
    void set_terrain_material(terrain::TerrainFixture fixture, std::uint64_t seed, float water_level,
        terrain::TerrainMaterialDebugMode debug = terrain::TerrainMaterialDebugMode::None,
        std::uint32_t generator_version = terrain::terrain_generator_current_version) noexcept {
        terrain_fixture_ = fixture;
        terrain_seed_ = seed;
        terrain_water_level_ = water_level;
        terrain_debug_mode_ = debug;
        terrain_owns_water_surface_ = terrain::terrain_generator_is_hachiyo(generator_version) ||
            terrain::terrain_fixture_is_japan(fixture);
        terrain_generator_version_ = generator_version;
    }
    void set_vsync(bool enabled) noexcept { vsync_ = enabled; }
    [[nodiscard]] rhi::Extent2D scene_extent() const noexcept { return scene_extent_; }
    [[nodiscard]] std::uint64_t live_shadow_copies() const noexcept { return live_shadow_copies_; }
    [[nodiscard]] std::uint64_t live_shadow_reuses() const noexcept { return live_shadow_reuses_; }
    void set_shadow_cache(bool enabled) noexcept { shadow_cache_enabled_ = enabled; }
    // Diagnostic A/B switch. It cannot enable filtering in a default build;
    // bypass replays original ranges without changing resident GPU geometry.
    void set_overlay_pass_range_bypass(bool bypass) noexcept { overlay_pass_range_bypass_ = bypass; }
    [[nodiscard]] bool overlay_pass_ranges_active() const noexcept;
    // Reference switch for framebuffer equivalence tests of opaque ordering.
    void set_opaque_buildings_first(bool enabled) noexcept { opaque_buildings_first_ = enabled; }
    void set_terrain_content_hash(std::uint64_t hash) noexcept { terrain_content_hash_ = hash; }
    // Unfiltered reference for exact local-light framebuffer comparisons.
    void set_local_lamp_tiling(bool enabled) noexcept { local_lamp_tiling_ = enabled; }
    void set_capture_lamp(bool enabled, std::array<double, 3> position) noexcept {
        capture_lamp_enabled_ = enabled;
        capture_lamp_position_ = position;
    }
    [[nodiscard]] std::size_t vehicle_headlight_count() const noexcept { return vehicle_headlight_count_; }
    [[nodiscard]] std::uint32_t near_grass_index_count() const noexcept { return near_grass_index_count_; }
    [[nodiscard]] std::size_t static_shadow_depth_bytes() const noexcept {
        return static_cast<std::size_t>(shadow_map_size_)*shadow_map_size_*shadow_cascade_count_*sizeof(float);
    }
    void set_stable_authored_indices(bool enabled) noexcept { stable_authored_indices_ = enabled; }
    void set_full_spatial_rebuilds(bool enabled) noexcept { full_spatial_rebuilds_ = enabled; }
    void set_authored_culling(bool enabled) noexcept { authored_culling_ = enabled; glass_frame_batch_cache_.valid = false; }
    void set_glass_range_cull(bool enabled) noexcept { glass_range_cull_ = enabled; glass_frame_batch_cache_.valid = false; }
    void set_glass_blocks(bool enabled) noexcept { experimental_glass_blocks_ = enabled; glass_frame_batch_cache_.valid = false; }
    void set_glass_bulk_validation(bool enabled) noexcept { experimental_glass_bulk_validation_ = enabled; glass_frame_batch_cache_.valid = false; }
    void set_glass_sort_cache(bool enabled) noexcept { experimental_glass_sort_cache_ = enabled; clear_glass_sort_cache(); }
    void set_glass_collection(bool enabled) noexcept { experimental_glass_collection_ = enabled; glass_frame_batch_cache_.valid = false; }
    void set_glass_indirect(bool enabled) noexcept { experimental_glass_indirect_ = enabled; glass_frame_batch_cache_.valid = false; }
    void set_glass_indirect_max_bytes(std::size_t bytes) noexcept { glass_indirect_max_bytes_ = bytes; glass_frame_batch_cache_.valid = false; }
    // Diagnostic A/B policy. Set before publishing the first actor templates.
    void set_actor_storage_policy(bool compact_indices, bool device_local);
    [[nodiscard]] std::array<std::uint64_t,5> actor_template_residency() const noexcept;
    void set_full_authored_uploads(bool enabled) noexcept { full_authored_uploads_ = enabled; }
    struct AuthoredUploadMetrics { std::uint64_t requested = 0, transferred = 0, updates = 0, spatial_reused = 0, spatial_rebuilt = 0; double spatial_ms = 0; std::uint64_t shadow_reused = 0, shadow_rendered = 0, shadow_partial = 0; };
    [[nodiscard]] const AuthoredUploadMetrics& authored_upload_metrics() const { return authored_upload_metrics_; }
    // Explicit test-only readback, after rendering; never part of normal frames.
    [[nodiscard]] bool verify_authored_uploads();
    [[nodiscard]] bool verify_staged_metro_uploads(const MetroOverviewMesh& overview);
    [[nodiscard]] bool verify_dynamic_transport_uploads();
    void set_road_actor_mesh(RoadRenderMesh&& mesh, std::uint64_t topology_hash = 0U,
        std::uint64_t actor_identity_signature = 0U, double interpolation_seconds = 0.05);
    void set_road_actor_instances(const RoadActorInstanceScene& scene,
        double interpolation_seconds = 0.05);
    [[nodiscard]] ActorGeometryMonitorStats actor_geometry_monitor_stats() const noexcept {
        return actor_geometry_monitor_.stats();
    }
    void advance_road_actor_interpolation(double visual_seconds) noexcept;
    void set_junction_signal_time_seconds(double visual_seconds) noexcept;
    [[nodiscard]] std::uint64_t road_actor_publications() const noexcept {
        return road_actor_publications_;
    }
    [[nodiscard]] std::uint64_t road_actor_interpolation_eligible() const noexcept {
        return road_actor_interpolation_eligible_;
    }
    void set_draw_distance_scale(double scale) noexcept {
        draw_distance_scale_ = scale < 0.5 ? 0.5 : (scale > 2.0 ? 2.0 : scale);
    }
    void set_visual_tuning(const VisualTuningValues& tuning) noexcept {
        if (visual_tuning_.get(VisualTuningId::GpuTimeBudgetMs) !=
            tuning.get(VisualTuningId::GpuTimeBudgetMs)) {
            gpu_budget_controller_.reset();
            vegetation_visibility_dirty_ = true;
        }
        if (visual_tuning_.get(VisualTuningId::ShadowDistance) !=
            tuning.get(VisualTuningId::ShadowDistance) ||
            visual_tuning_.get(VisualTuningId::ShadowLength) != tuning.get(VisualTuningId::ShadowLength) ||
            visual_tuning_.get(VisualTuningId::DetailPixelThreshold) !=
                tuning.get(VisualTuningId::DetailPixelThreshold) ||
            visual_tuning_.get(VisualTuningId::DetailRadius) !=
                tuning.get(VisualTuningId::DetailRadius) ||
            visual_tuning_.get(VisualTuningId::VegetationDetail) !=
                tuning.get(VisualTuningId::VegetationDetail) ||
            visual_tuning_.get(VisualTuningId::VegetationLodBias) !=
                tuning.get(VisualTuningId::VegetationLodBias) ||
            visual_tuning_.get(VisualTuningId::VegetationBillboardPixels) !=
                tuning.get(VisualTuningId::VegetationBillboardPixels) ||
            visual_tuning_.get(VisualTuningId::VegetationBillboardShade) !=
                tuning.get(VisualTuningId::VegetationBillboardShade) ||
            visual_tuning_.get(VisualTuningId::GpuNearRadiusLimit) !=
                tuning.get(VisualTuningId::GpuNearRadiusLimit) ||
            visual_tuning_.get(VisualTuningId::GpuShadowCascadeLimit) !=
                tuning.get(VisualTuningId::GpuShadowCascadeLimit) ||
            visual_tuning_.get(VisualTuningId::ShadowCascadeSpread) !=
                tuning.get(VisualTuningId::ShadowCascadeSpread) ||
            visual_tuning_.get(VisualTuningId::ShadowFarResolution) !=
                tuning.get(VisualTuningId::ShadowFarResolution))
            vegetation_visibility_dirty_ = true;
        for (const auto& descriptor : visual_tuning_descriptors()) {
            if (visual_tuning_.get(descriptor.id) != tuning.get(descriptor.id)) {
                temporal_history_valid_ = false;
                cloud_volume_history_valid_ = false;
                break;
            }
        }
        visual_tuning_ = tuning;
    }
    [[nodiscard]] const VisualTuningValues& visual_tuning() const noexcept {
        return visual_tuning_;
    }
    [[nodiscard]] VisualGpuBudgetStatus gpu_budget_status() const noexcept {
        if (presentation_photo_ || deterministic_capture_ || unlimited_gpu_budget_) {
            auto photo=visual_tuning_;
            (void)photo.set(VisualTuningId::GpuTimeBudgetMs,0.F);
            return gpu_budget_controller_.status(photo);
        }
        return gpu_budget_controller_.status(visual_tuning_);
    }
    [[nodiscard]] unsigned active_shadow_cascades() const noexcept {
        return std::max(1U, std::min<unsigned>(visual_quality_ == 0U ? 2U : shadow_cascade_count_,
            gpu_budget_status().shadow_cascades));
    }
    void observe_presentation_pressure(float cpu_ms, bool moving, bool photo) noexcept {
        presentation_moving_=moving;
        presentation_photo_=photo;
        if (!photo && !deterministic_capture_ && (gameplay_dof_ || photo_effects_[1]<=0.F))
            gpu_budget_controller_.observe_cpu(cpu_ms,gpu_time_budget_ms());
    }
    void set_adaptive_resolution_context(unsigned fps, bool loading) noexcept {
        adaptive_frame_rate_limit_ = std::clamp(fps, 30U, 240U);
        adaptive_loading_ = loading;
    }
    [[nodiscard]] float adaptive_resolution_target_ms() const noexcept {
        const auto manual = visual_tuning_.get(VisualTuningId::DynamicResolutionTargetMs);
        if (!(manual > 0.F)) return 0.F;
        return visual_tuning_.get(VisualTuningId::DynamicResolutionAutoTarget) > .5F ?
            DynamicResolutionController::automatic_target_ms(adaptive_frame_rate_limit_) : manual;
    }
    [[nodiscard]] float gpu_time_budget_ms() const noexcept {
        const auto configured = visual_tuning_.get(VisualTuningId::GpuTimeBudgetMs);
        return configured == 16.F && !presentation_photo_ && !deterministic_capture_ ?
            std::min(configured, DynamicResolutionController::automatic_target_ms(adaptive_frame_rate_limit_)) :
            configured;
    }
    // CPU road/actor/building LOD callers use the same effective limits as
    // this renderer. Requested Inspector values remain separately persisted.
    [[nodiscard]] VisualTuningValues effective_visual_tuning() const noexcept {
        auto effective = visual_tuning_;
        const auto budget = gpu_budget_status();
        const float near_scale = std::max(.1F, budget.detail_scale);
        (void)effective.set(VisualTuningId::DetailPixelThreshold,
            visual_tuning_.get(VisualTuningId::DetailPixelThreshold) / near_scale);
        (void)effective.set(VisualTuningId::DetailRadius,
            visual_tuning_.get(VisualTuningId::DetailRadius) * near_scale);
        (void)effective.set(VisualTuningId::VegetationDetail,
            visual_tuning_.get(VisualTuningId::VegetationDetail) * std::max(.65F,near_scale));
        (void)effective.set(VisualTuningId::MaterialBump,
            budget.material_scale < .75F ? 0.0F :
                visual_tuning_.get(VisualTuningId::MaterialBump) * budget.material_scale);
        (void)effective.set(VisualTuningId::DecalStrength,
            budget.material_scale < .5F ? 0.0F :
                visual_tuning_.get(VisualTuningId::DecalStrength) * budget.material_scale);
        (void)effective.set(VisualTuningId::DecalFadeDistance,
            visual_tuning_.get(VisualTuningId::DecalFadeDistance) * budget.material_scale);
        return effective;
    }
    void set_visual_quality(std::uint32_t quality) noexcept {
        const auto clamped = quality > 2U ? 2U : quality;
        if (clamped != visual_quality_ || cinematic_ != (quality == 3U)) {
            temporal_history_valid_ = false;
            cloud_volume_history_valid_ = false;
            vegetation_visibility_dirty_ = true;
        }
        cinematic_ = quality == 3U;
        visual_quality_ = clamped;
    }
    void set_cinematic_lens(bool enabled) noexcept { cinematic_lens_ = enabled; }
    void set_time_of_day(float hour) noexcept {
        time_of_day_hours_ = std::isfinite(hour) ? hour : 8.0F;
    }
    // Clear-weather climate for the presentation calendar (weekly steps keep
    // the sun matrix stable). METROPLEX_SEASONAL_LIGHT=0 restores the fixed sun.
    [[nodiscard]] SeasonalEnvironment visual_season() const noexcept {
        return seasonal_light_ ? seasonal_environment(quantized_year_phase(environment_year_phase_)) :
            SeasonalEnvironment{};
    }
    void set_environment_year_phase(float phase) noexcept {
        environment_year_phase_ = std::isfinite(phase) ? phase - std::floor(phase) : .25F;
    }
    void set_animation_time(double seconds) noexcept {
        static const auto fixed_time = []() -> double {
            wchar_t value[64]{};
            const DWORD length = GetEnvironmentVariableW(L"METROPLEX_ANIM_TIME", value, 64);
            if (length == 0 || length >= 64) return std::numeric_limits<double>::quiet_NaN();
            wchar_t* end = nullptr;
            const double parsed = std::wcstod(value, &end);
            return end != value && *end == L'\0' && std::isfinite(parsed) ? parsed :
                std::numeric_limits<double>::quiet_NaN();
        }();
        const double chosen = std::isfinite(fixed_time) ? fixed_time : seconds;
        water_animation_time_ = std::isfinite(chosen) ? static_cast<float>(chosen) : 0.0F;
    }
    void set_smoke_animation_time(double seconds) noexcept {
        smoke_animation_time_=std::isfinite(seconds)?static_cast<float>(seconds):0.0F;
    }
    void set_presentation_exposure(float exposure) noexcept {
        presentation_exposure_ = std::clamp(exposure, 0.75F, 1.25F);
    }
    // Player multiplier on overlay colour and backdrop fade (settings).
    void set_information_view_opacity(float opacity) noexcept {
        information_view_opacity_ = std::clamp(opacity, 0.25F, 1.5F);
    }
    void set_information_view_strength(float strength) noexcept {
        information_view_strength_ = std::clamp(strength, 0.0F, 1.0F);
    }
    // MV-only: restrict which draw passes are submitted (bit = DrawPass index) and override the clear colour.
    // Defaults reproduce normal rendering exactly.
    void set_mv_draw_mask(std::uint32_t pass_mask, bool override_clear, std::array<float,3> clear) noexcept {
        mv_pass_mask_ = pass_mask; mv_override_clear_ = override_clear; mv_clear_color_ = clear;
        mv_quiet_logs_ = true; // per-frame vehicle-order debug dumps cost ~7 s/frame on dense cities
    }
    void set_photo_effects(std::array<float,3> parameters) noexcept { photo_effects_ = parameters; }
    [[nodiscard]] std::uint64_t photo_target_bytes() const noexcept {
        if (!photo_prepared_target_) return 0;
        return (static_cast<std::uint64_t>(extent_.width)*extent_.height +
            2ULL*((extent_.width+1U)/2U)*((extent_.height+1U)/2U))*8ULL;
    }
    void set_photo_lens(std::array<float,2> cursor, bool autofocus, float sharp_range,
        bool gameplay = false) noexcept {
        photo_cursor_ = cursor; photo_autofocus_ = autofocus; photo_sharp_range_ = sharp_range;
        gameplay_dof_ = gameplay;
    }
    void set_horizon_haze(bool enabled, float width = 0, float depth = 0) noexcept {
        horizon_haze_ = enabled; horizon_city_size_ = {width,depth};
    }
    void set_exact_flat_terrain(bool enabled) noexcept { exact_flat_terrain_ = enabled; }
    void set_weather(WeatherState weather) noexcept {
        if (weather_ != weather) {
            temporal_history_valid_ = false;
            cloud_volume_history_valid_ = false;
        }
        weather_ = weather;
    }
    [[nodiscard]] WeatherState weather() const noexcept { return weather_; }
    void set_snow_cover(float cover) noexcept {
        snow_cover_ = std::isfinite(cover) ? std::clamp(cover, 0.0F, 1.0F) : 0.0F;
    }
    void begin_resource_uploads() noexcept {
        frame_metrics_.last_upload_bytes = 0U;
        frame_metrics_.road_prewarm_metadata_pages = 0U;
        frame_metrics_.retained_road_upload_bytes = 0U;
        frame_metrics_.retained_road_reused_pages = 0U;
        frame_metrics_.retained_road_evicted_chunks = 0U;
        frame_metrics_.terrain_upload_pages = 0U;
        frame_metrics_.terrain_upload_bytes = 0U;
        frame_metrics_.resource_creations = 0U;
        frame_metrics_.resource_creations_terrain = 0U;
        frame_metrics_.resource_creations_water = 0U;
        frame_metrics_.resource_creations_staging = 0U;
        frame_metrics_.resource_creations_ui = 0U;
        frame_metrics_.resource_creations_screenshot = 0U;
        frame_metrics_.resource_creations_other = 0U;
        frame_metrics_.resource_creation_ms = 0.0;
        frame_metrics_.resource_pool_reclaim_ms = 0.0;
        frame_metrics_.actor_template_upload_ms = 0.0;
        frame_metrics_.compact_actor_update_ms = 0.0;
        frame_metrics_.terrain_install_ms = 0.0;
        frame_metrics_.water_install_ms = 0.0;
        frame_metrics_.wait_idle_calls = 0U;
        frame_metrics_.rebuild_count = 0U;
        frame_metrics_.frame_capture_requested = false;
        frame_metrics_.frame_capture_completed = false;
        frame_metrics_.frame_capture_succeeded = false;
        frame_metrics_.frame_capture_readback_resources = 0U;
        frame_metrics_.frame_capture_readback_bytes = 0U;
        frame_metrics_.frame_capture_readback_creation_ms = 0.0;
        frame_metrics_.frame_capture_fence_wait_ms = 0.0;
        frame_metrics_.frame_capture_cpu_readback_ms = 0.0;
        frame_metrics_.frame_capture_bmp_write_ms = 0.0;
        frame_metrics_.frame_capture_total_ms = 0.0;
        // Static rail topology/station upload.  The benchmark keeps this
        // separate from the fixed-tick train overlay below.
        frame_metrics_.rail_upload_performed = false;
        frame_metrics_.rail_upload_revision = 0U;
        frame_metrics_.rail_upload_vertices = 0U;
        frame_metrics_.rail_upload_indices = 0U;
        frame_metrics_.rail_upload_bytes = 0U;
        frame_metrics_.rail_upload_ms = 0.0;
        frame_metrics_.rail_train_upload_performed = false;
        frame_metrics_.rail_train_upload_revision = 0U;
        frame_metrics_.rail_train_upload_vertices = 0U;
        frame_metrics_.rail_train_upload_indices = 0U;
        frame_metrics_.rail_train_upload_bytes = 0U;
        frame_metrics_.rail_train_upload_capacity_bytes = 0U;
        frame_metrics_.rail_train_upload_resource_creations = 0U;
        frame_metrics_.rail_train_upload_ms = 0.0;
        frame_metrics_.command_list_close_ms = 0.0;
        frame_metrics_.execute_command_lists_ms = 0.0;
        frame_metrics_.present_ms = 0.0;
        frame_metrics_.queue_signal_ms = 0.0;
    }
    void resize(std::uint32_t width, std::uint32_t height);
    [[nodiscard]] std::unique_ptr<rhi::Buffer> create_buffer(const rhi::BufferDesc& description, std::span<const std::byte> initial_data = {}) override;
    void wait_idle() override;
    // Deterministic shipping-test hook for the same error-reporting path used
    // by Present, queue signaling, resize and fence timeouts.
    void simulate_device_failure_for_test() const;
    /// Reconstructs the DirectX 12 device, swapchain, pipelines, and resident resources after device loss.
    bool recover_from_device_loss() noexcept;
    [[nodiscard]] std::size_t device_recovery_count() const noexcept { return device_recovery_count_; }
    [[nodiscard]] std::string_view backend_name() const noexcept override { return "DirectX 12"; }

    enum class DrawPass : std::size_t { ShadowStatic, ShadowLive, ShadowCopy, BuildingMesh, BuildingTiles, BuildingWind, Terrain, TransportBase, TransportOpaque, TransportTransparent, Roads, Vegetation, Details, Instances, Glass, Water, Post, Ui, Other, Count };
    static constexpr std::size_t draw_pass_count = static_cast<std::size_t>(DrawPass::Count);

    struct FrameMetrics {
        bool glass_sort_cache_used = false, glass_sort_cache_fallback = false;
        bool glass_range_cull_active = false;
        bool glass_scene_copy_active = false;
        bool dynamic_resolution_active = false;
        float render_scale = 1.0F;
        std::uint32_t render_scale_changes = 0;
        std::size_t glass_range_candidates = 0, glass_range_culled = 0, glass_range_conservative = 0;
        std::size_t glass_blocks_tested = 0, glass_bulk_culled_ranges = 0, glass_bulk_accepted_ranges = 0;
        std::size_t glass_bulk_depth_proven_ranges = 0;
        double material_requests_cpu_ms = 0, material_stage_cpu_ms = 0, material_descriptors_cpu_ms = 0;
        // Enumeration includes validation/early culling; cull is reference/fallback removal.
        double glass_enumeration_ms = 0, glass_cull_ms = 0, glass_sort_ms = 0, glass_submit_ms = 0;
        std::size_t glass_binding_runs = 0, glass_binding_run_ranges = 0, glass_binding_run_max = 0;
        std::size_t glass_binding_run_draw_max = 0, glass_binding_single_draw_runs = 0;
        std::size_t glass_logical_draws = 0;
        std::size_t glass_far_blocks = 0, glass_far_ranges = 0, glass_far_draws = 0;
        std::size_t glass_indirect_calls = 0, glass_indirect_commands = 0, glass_indirect_bytes = 0;
        bool glass_indirect_fallback = false;
        std::size_t api_draw_calls = 0;
        std::size_t shadow_depth_copy_commands = 0;
        std::size_t shadow_raster_copy_slices = 0;
        std::array<std::size_t, draw_pass_count> api_draw_passes{};
        double cpu_submission_ms = 0.0;
        double gpu_frame_ms = 0.0;
        // Same direct-queue timestamps. The inter-frame gap also includes any
        // uploads outside the timed render bracket; it is not pure GPU idle.
        double gpu_between_frames_ms = 0.0;
        double submit_to_gpu_start_ms = 0.0;
        double overlay_gpu_ms = 0.0;
        std::size_t draw_calls = 0;
        std::size_t triangles = 0;
        // Stable pre-UI workload used by the HUD and capture metadata. UI text
        // geometry must not recursively change the number it is displaying.
        std::size_t scene_draw_calls = 0;
        std::size_t scene_triangles = 0;
        std::size_t vegetation_color_instances = 0;
        std::size_t vegetation_billboard_instances = 0;
        std::size_t vegetation_billboard_draws = 0;
        std::size_t instances = 0;
        std::size_t rebuild_count = 0;
        std::size_t visible_pages = 0;
        std::array<std::size_t, 3U> retained_road_draw_pages{};
        std::size_t retained_road_fallback_pages = 0U;
        // Cold page metadata actually visited by incremental LOD staging.
        std::size_t road_prewarm_metadata_pages = 0;
        std::size_t retained_road_upload_bytes = 0;
        std::size_t retained_road_reused_pages = 0;
        std::size_t retained_road_evicted_chunks = 0;
        std::size_t visible_terrain_pages = 0;
        std::size_t overview_terrain_draws = 0;
        std::size_t detailed_terrain_draws = 0;
        std::size_t visible_water_pages = 0;
        std::size_t visible_building_pages = 0;
        std::size_t visible_buildings = 0;
        std::size_t culled_buildings = 0;
        std::size_t resident_instances = 0;
        std::size_t instance_draws = 0;
        std::size_t instance_batches = 0;
        std::size_t compact_actor_draws = 0;
        std::size_t compact_actor_visible = 0;
        std::size_t compact_actor_culled = 0;
        std::array<std::size_t,3U> compact_actor_shadow_visible{};
        // Resident geometry, counted per shared allocation (not template).
        std::size_t compact_actor_geometry_resources = 0U;
        std::size_t compact_actor_geometry_bytes = 0U;
        std::size_t compact_actor_geometry_device_bytes = 0U;
        std::size_t compact_actor_index_source_bytes = 0U;
        std::size_t compact_actor_index_stored_bytes = 0U;
        std::size_t compact_actor_instance_resources = 0U;
        std::size_t compact_actor_instance_capacity_bytes = 0U;
        std::array<std::size_t, 3> building_lod_counts{};
        std::size_t visible_attachments = 0;
        std::size_t resident_building_textures = 0;
        std::size_t building_texture_bytes = 0;
        std::uint64_t material_pool_bytes = 0, material_pool_retired_bytes = 0;
        std::uint64_t material_pool_staging_bytes = 0, material_pool_upload_bytes = 0;
        std::uint64_t material_pool_budget_bytes = 0, material_pool_evictions = 0, material_pool_fallbacks = 0;
        std::uint32_t material_pool_resident = 0, material_pool_requested = 0, material_pool_pending = 0, material_pool_failed = 0;
        std::size_t building_instance_bytes = 0;
        std::size_t allocated_buffer_bytes = 0;
        std::size_t used_buffer_bytes = 0;
        std::size_t last_upload_bytes = 0;
        std::size_t terrain_upload_pages = 0;
        std::size_t terrain_upload_bytes = 0;
        std::size_t wait_idle_calls = 0;
        std::size_t ui_draw_calls = 0;
        std::size_t ui_vertices = 0;
        std::size_t ui_icon_atlas_bytes = 0;
        std::size_t ui_icon_atlas_pages = 0;
        std::size_t ui_texture_descriptors = 0;
        std::size_t ui_texture_switches = 0;
        std::size_t resource_creations = 0;
        std::size_t resource_creations_terrain = 0;
        std::size_t resource_creations_water = 0;
        std::size_t resource_creations_staging = 0;
        std::size_t resource_creations_ui = 0;
        std::size_t resource_creations_screenshot = 0;
        std::size_t resource_creations_other = 0;
        std::size_t live_default_resources = 0;
        std::size_t retired_default_resources = 0;
        std::size_t pooled_default_resources = 0;
        std::size_t pooled_upload_resources = 0;
        std::size_t pending_upload_resources = 0;
        std::size_t in_flight_upload_resources = 0;
        std::size_t live_default_bytes = 0;
        std::size_t retired_default_bytes = 0;
        std::size_t pooled_default_bytes = 0;
        std::size_t pooled_upload_bytes = 0;
        std::size_t pending_upload_bytes = 0;
        std::size_t in_flight_upload_bytes = 0;
        double wait_for_frame_ms = 0.0;
        double input_frame_wait_ms = 0.0;
        double input_to_submit_ms = 0.0;
        double terrain_install_ms = 0.0;
        double water_install_ms = 0.0;
        double resource_creation_ms = 0.0;
        // CPU setup sub-timings; resource_creation_ms may overlap uploads.
        double resource_pool_reclaim_ms = 0.0;
        double actor_template_upload_ms = 0.0;
        double compact_actor_update_ms = 0.0;
        double ui_gpu_ms = 0.0;
        // Shadow, terrain/roads, buildings, water, post-process, native UI.
        std::array<double, 6> gpu_phase_ms{};
        double gpu_water_copy_ms = 0.0;
        double gpu_water_draw_ms = 0.0;
        // Static shadow redraw, static-to-live copy, and dynamic caster pass.
        std::array<double, 3> gpu_shadow_detail_ms{};
        double gpu_train_shadow_ms = 0.0;
        double gpu_road_actor_shadow_ms = 0.0;
        std::size_t solid_actor_shadow_draws = 0;
        std::size_t stock_actor_shadow_draws = 0;
        std::uint64_t solid_actor_shadow_triangles = 0;
        std::uint64_t rail_shadow_triangles = 0;
        std::uint64_t regional_actor_shadow_triangles = 0;
        std::uint64_t baked_actor_shadow_triangles = 0;
        std::uint64_t vehicle_shadow_triangles = 0;
        std::uint64_t pedestrian_shadow_triangles = 0;
        std::uint64_t vehicle_shadow_lod_triangles_saved = 0;
        std::size_t authored_tile_indirect_calls = 0, authored_tile_indirect_draws = 0;
        std::size_t authored_shadow_indirect_calls = 0, authored_shadow_indirect_draws = 0;
        // First cascade: ground, roads/rail, foliage, authored, fallback/detail.
        std::array<double, 5> gpu_shadow_near_detail_ms{};
        std::uint32_t shadow_static_redraw_cascades = 0;
        std::array<std::uint32_t,3> shadow_invalidation_reasons{};
        std::uint32_t shadow_live_refresh_cascades = 0;
        bool static_shadow_bind_enabled = false;
        bool visible_water_gate_enabled = false;
        bool specialized_terrain_enabled = false;
        bool terrain_material_cache_enabled = false;
        bool terrain_material_cache_hit = false;
        bool terrain_material_cache_fill = false;
        bool terrain_material_cache_invalidated = false;
        std::uint64_t terrain_material_cache_bytes = 0;
        bool specialized_terrain_selected = false;
        bool perspective_temporal_enabled = false;
        bool perspective_temporal_selected = false;
        bool normal_composite_selected = false;
        bool ground_air_lut_selected = false;
        bool cloud_volume_lut_selected = false;
        bool virtual_material_selected = false;
        std::uint32_t virtual_material_fill_count = 0, virtual_material_invalidations = 0;
        std::uint64_t virtual_material_cached_triangles = 0, virtual_material_fallback_triangles = 0;
        std::uint64_t virtual_material_bytes = 0;
        bool water_predication_enabled = false;
        bool water_predication_issued = false;
        // Delayed result from the fence-completed slot, like GPU timestamps.
        bool water_predication_result_valid = false;
        bool water_predication_result_visible = false;
        std::uint32_t water_occlusion_query_draws = 0;
        bool continuous_water_cull_enabled = false;
        std::uint64_t continuous_water_source_indices = 0, continuous_water_visible_indices = 0;
        std::uint32_t shadow_dynamic_caster_cascades = 0;
        std::uint32_t shadow_static_bind_cascades = 0;
        std::uint32_t water_visible_page_candidates = 0;
        std::uint32_t water_scene_copy_passes = 0;
        std::uint32_t water_empty_passes_skipped = 0;
        // Opaque authored, vegetation, detail/instances, and clear glazing.
        std::array<double, 4> gpu_scene_detail_ms{};
        // Transparent transport actors, parked panes, authored building panes.
        std::array<double, 3> gpu_glass_detail_ms{};
        // Ground/terrain work after early buildings, then road/transport work.
        std::array<double, 2> gpu_ground_detail_ms{};
        // Split of gpu_ground_detail_ms[1]: opaque transport, then road pages.
        std::array<double, 2> gpu_transport_split_ms{};
        // Riparian dressing, near grass, then trees/foliage instances.
        std::array<double, 3> gpu_vegetation_split_ms{};
        std::array<std::size_t, 3> vegetation_split_triangles{};
        bool terrain_material_cache_early_occluders = false;
        double gpu_foliage_prepass_ms = 0.0;
        double gpu_early_building_prepass_ms = 0.0;
        // Authored building colour, then fallback instance depth preparation.
        std::array<double, 2> gpu_early_building_detail_ms{};
        // Authored mesh, authored tiles, then wind geometry within the colour pass.
        std::array<double, 3> gpu_early_building_color_detail_ms{};
        // AO/setup, temporal resolve, bloom, final composite/photo work.
        std::array<double, 4> gpu_post_detail_ms{};
        // Children of final composite: cloud LUT, ground-air LUT, tone-map draw.
        std::array<double, 3> gpu_post_composite_detail_ms{};
        std::array<std::size_t, 4> scene_detail_triangles{};
        // Synchronous screenshot capture is deliberately kept separate from
        // normal render-frame work.  A benchmark can exclude a frame whenever
        // either of the first two flags is set, yet still publish the full
        // readback/fence/BMP cost in a capture-only record.
        bool frame_capture_requested = false;
        bool frame_capture_completed = false;
        bool frame_capture_succeeded = false;
        std::size_t frame_capture_readback_resources = 0U;
        std::size_t frame_capture_readback_bytes = 0U;
        double frame_capture_readback_creation_ms = 0.0;
        double frame_capture_fence_wait_ms = 0.0;
        double frame_capture_cpu_readback_ms = 0.0;
        double frame_capture_bmp_write_ms = 0.0;
        double frame_capture_total_ms = 0.0;
        // Per-frame DirectX 12 submission detail.  All values are CPU wall
        // time; gpu_frame_ms remains the timestamp-query result for the
        // completed backbuffer frame.
        bool rail_upload_performed = false;
        std::uint64_t rail_upload_revision = 0U;
        std::size_t rail_upload_vertices = 0U;
        std::size_t rail_upload_indices = 0U;
        std::size_t rail_upload_bytes = 0U;
        double rail_upload_ms = 0.0;
        bool rail_train_upload_performed = false;
        std::uint64_t rail_train_upload_revision = 0U;
        std::size_t rail_train_upload_vertices = 0U;
        std::size_t rail_train_upload_indices = 0U;
        std::size_t rail_train_upload_bytes = 0U;
        // Capacity is intentionally exposed so the active fixture can prove
        // that pose updates reuse a small persistent overlay allocation.
        std::size_t rail_train_upload_capacity_bytes = 0U;
        std::size_t rail_train_upload_resource_creations = 0U;
        double rail_train_upload_ms = 0.0;
        double command_list_close_ms = 0.0;
        double execute_command_lists_ms = 0.0;
        double present_ms = 0.0;
        double queue_signal_ms = 0.0;
    };
    [[nodiscard]] const FrameMetrics& frame_metrics() const noexcept { return frame_metrics_; }
    struct VegetationVisibilityMetrics {
        std::uint64_t updates = 0U;
        double total_ms = 0.0;
        double maximum_ms = 0.0;
        std::uint64_t examined_instances = 0U;
        std::uint64_t visible_instances = 0U;
        std::uint64_t upload_bytes = 0U;
        std::uint64_t exact_tests = 0U;
        std::uint64_t bulk_chunks = 0U;
        std::uint64_t rejected_chunks = 0U;
        std::uint64_t boundary_chunks = 0U;
        double selection_ms = 0.0;
        double upload_ms = 0.0;
        std::uint64_t shadow_cache_hits = 0U;
        std::uint64_t scene_submissions = 0U, scene_installs = 0U;
        std::uint64_t tile_reuses = 0U, tile_uploads = 0U;
        std::uint64_t resident_instances = 0U, resident_tiles = 0U;
        std::uint64_t pending_tiles = 0U, staging_frames = 0U;
        std::array<std::uint64_t, 3U> selected_shadow_triangles{};
        std::uint64_t staging_max_bytes = 0U;
        double staging_ms = 0.0, staging_max_ms = 0.0;
    };
    [[nodiscard]] const VegetationVisibilityMetrics& vegetation_visibility_metrics() const noexcept {
        return vegetation_visibility_metrics_;
    }
    // CPU subregions of render_frame, not GPU timings or additive frame work.
    [[nodiscard]] const std::array<double, 6>& cpu_phase_ms() const noexcept { return cpu_phase_ms_; }
    [[nodiscard]] std::uint64_t prewarm_capacity_rejections() const noexcept {
        return prewarm_capacity_rejections_;
    }
    [[nodiscard]] std::uint64_t local_video_memory_usage() const noexcept;
    [[nodiscard]] std::string_view adapter_name() const noexcept { return adapter_name_; }
    [[nodiscard]] std::string_view adapter_driver_version() const noexcept { return adapter_driver_version_; }
    [[nodiscard]] std::uint32_t adapter_vendor_id() const noexcept { return adapter_vendor_id_; }
    [[nodiscard]] std::uint32_t adapter_device_id() const noexcept { return adapter_device_id_; }
    [[nodiscard]] std::uint64_t adapter_dedicated_video_memory() const noexcept { return adapter_dedicated_video_memory_; }

private:
    bool mv_quiet_logs_ = false;
    std::uint32_t mv_pass_mask_ = ~0U;
    bool mv_override_clear_ = false;
    std::array<float,3> mv_clear_color_{0.0F, 1.0F, 0.0F};
    void counted_draw_indexed(DrawPass pass, UINT indices, UINT instances, UINT first, INT base, UINT first_instance) {
        if ((mv_pass_mask_ & (1U << static_cast<unsigned>(pass))) == 0U) return;
        ++frame_metrics_.api_draw_calls;
        ++frame_metrics_.api_draw_passes[static_cast<std::size_t>(pass)];
        command_list_->DrawIndexedInstanced(indices, instances, first, base, first_instance);
    }
    void counted_draw(DrawPass pass, UINT vertices, UINT instances, UINT first, UINT first_instance) {
        if ((mv_pass_mask_ & (1U << static_cast<unsigned>(pass))) == 0U) return;
        ++frame_metrics_.api_draw_calls;
        ++frame_metrics_.api_draw_passes[static_cast<std::size_t>(pass)];
        command_list_->DrawInstanced(vertices, instances, first, first_instance);
    }
    enum class ResourceCategory : std::uint8_t { Terrain, Water, Staging, Ui, Screenshot, Other };
    friend class Dx12Buffer;
    void create_device();
    void create_swapchain(HWND window, std::uint32_t width, std::uint32_t height);
    void create_render_targets();
    void create_graphics_pipeline();
    void create_terrain_pipeline();
    void create_building_pipeline();
    void create_ui_pipeline();
    void create_building_mesh(const BuildingAssetCatalog& assets);
    void create_building_textures();
    void create_road_textures();
    void create_forest_impostors(std::span<const std::byte> broadleaf,
        std::span<const std::byte> pine, unsigned leaf_size);
    void create_material_normal_maps();
    void write_scene_sampling_descriptors();
    void snapshot_opaque_depth();
    void create_depth_buffer();
    void create_shadow_resources();
    [[nodiscard]] bool ensure_native_glass_resources() noexcept;
    [[nodiscard]] bool native_glass_geometry_valid() const noexcept;
    [[nodiscard]] bool native_glass_surface_valid(const NativeGlassSurface& surface) const noexcept;
    void release_native_glass_resources() noexcept;
    void create_post_process_resources();
    void update_photo_resources();
    void create_post_process_pipeline();
    void upload_ui_font_atlas(const ui::UiFontAtlas& atlas);
    void upload_ui_icon_atlas(const ui::UiIconAtlas& atlas);
    void release_render_targets() noexcept;
    void release_post_process_resources() noexcept;
    bool prepare_dlaa_inputs();
    void wait_for_frame(std::uint32_t frame);
    void read_gpu_timestamp(std::uint32_t frame);
    void retire_default_buffer(std::unique_ptr<Dx12Buffer>& buffer);
    void collect_retired_default_buffers();
    void replace_default_buffer(std::unique_ptr<Dx12Buffer>& slot, std::size_t capacity,
        std::size_t maximum_reuse_capacity = std::numeric_limits<std::size_t>::max());
    void cancel_pending_default_uploads(ID3D12Resource* destination);
    void queue_default_upload(Dx12Buffer& dest, std::span<const std::byte> data,
        std::size_t destination_offset = 0U, bool preserve_pending = false);
    void flush_default_uploads();
    void update_geometry_buffer(std::unique_ptr<Dx12Buffer>& buffer, std::span<const std::byte> bytes);
    D3D12_GPU_DESCRIPTOR_HANDLE descriptor_table_start(ID3D12DescriptorHeap* source);
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> frame_descriptor_heaps_[frame_count];
    std::unordered_map<ID3D12DescriptorHeap*, UINT> frame_descriptor_offsets_;
    std::unordered_map<ID3D12DescriptorHeap*, UINT> frame_static_shadow_descriptor_offsets_;
    bool frame_static_shadow_source_ = false;
    UINT frame_descriptor_cursor_ = 0;

    void update_resource_pool_metrics() noexcept;
    void upload_default_streaming(Dx12Buffer& dest,
        std::span<const std::span<const std::byte>> streams);
    void record_default_resident(ID3D12Resource* resource, UINT64 bytes);
    [[nodiscard]] FrameCaptureResult finish_frame_capture(
        const std::filesystem::path& path,
        ID3D12Resource* final_readback,
        ID3D12Resource* non_ui_readback,
        const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint,
        std::uint32_t width,
        std::uint32_t height,
        std::uint64_t frame_serial,
        FrameMetrics& metrics);
    static void throw_if_failed(HRESULT result, const char* operation);
    void throw_if_device_failed(HRESULT result, const char* operation) const;
    void wait_for_gpu_fence(const char* operation) const;
    [[nodiscard]] unsigned shadow_cascade_resolution(std::size_t cascade) const noexcept;
    [[nodiscard]] std::array<RoadCamera, 3> shadow_cascade_cameras(
        const std::array<float, 3>& sun) const noexcept;

    struct PendingDefaultCopy {
        ID3D12Resource* destination = nullptr;
        ID3D12Resource* source = nullptr;
        UINT64 bytes = 0;
        UINT64 destination_offset = 0;
        UINT64 destination_capacity = 0;
    };
    void record_default_copy(const PendingDefaultCopy& copy, bool first, bool last);

    Microsoft::WRL::ComPtr<IDXGIFactory7> factory_;
    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Dx12PipelineCache pipeline_cache_;
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> command_queue_;
    Microsoft::WRL::ComPtr<IDXGISwapChain3> swapchain_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtv_heap_;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> command_list_;
    Microsoft::WRL::ComPtr<ID3D12Fence> fence_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_signature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> authored_opaque_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> authored_opaque_culled_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> aerial_authored_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> aerial_authored_culled_pipeline_state_;
    // Full/full culled/aerial/aerial culled; only the pixel shader differs.
    std::array<Microsoft::WRL::ComPtr<ID3D12PipelineState>,4> authored_light_pipeline_states_;
    int building_light_shader_override_ = -1; // -1 budget, 0 full, 1 light
    // Full, full culled, aerial, aerial culled; colour PSOs retain their state.
    std::array<Microsoft::WRL::ComPtr<ID3D12PipelineState>,4> authored_prepass_pipeline_states_;
    std::array<Microsoft::WRL::ComPtr<ID3D12PipelineState>,4> authored_after_prepass_pipeline_states_;
    std::array<Microsoft::WRL::ComPtr<ID3D12PipelineState>,4> authored_after_prepass_light_pipeline_states_;
    bool building_depth_prepass_enabled_ = false;
    bool building_depth_prepass_forced_ = false;
    bool building_depth_prepass_skipped_ = false;
    bool occluders_before_building_color_ = true;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> aerial_glass_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> aerial_actor_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> stock_actor_pipeline_state_,stock_actor_transparent_pipeline_state_;
    bool actor_vertex_fast_path_ = true;
    bool compact_actor_indices_ = true;
    bool device_local_actor_geometry_ = true;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> aerial_actor_transparent_pipeline_state_;
    std::unordered_map<ID3D12PipelineState*,Microsoft::WRL::ComPtr<ID3D12PipelineState>> tile_dictionary_pipelines_;
    std::unordered_map<ID3D12PipelineState*,Microsoft::WRL::ComPtr<ID3D12PipelineState>> tile_shared_shape_pipelines_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> authored_glass_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> tinted_glass_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> photo_glass_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> foliage_instance_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> foliage_instance_shadow_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> foliage_billboard_pipeline_state_;
    // [0] instanced prototypes, [1] silhouette planes.
    std::array<Microsoft::WRL::ComPtr<ID3D12PipelineState>,2> foliage_prepass_pipeline_states_;
    std::array<Microsoft::WRL::ComPtr<ID3D12PipelineState>,2> foliage_after_prepass_pipeline_states_;
    bool foliage_prepass_enabled_ = true;
    bool virtual_material_screen_density_ = false;
    std::uint64_t terrain_content_hash_ = 0;
    struct VirtualDensityPageEntry {
        std::array<std::uint64_t, 3> versions{};
        RoadRenderBounds bounds{};
    };
    std::map<std::pair<double,double>,VirtualDensityPageEntry> virtual_density_page_versions_;
    std::uint64_t virtual_density_fallback_hash_ = 0;
    bool foliage_prepass_drawn_ = false;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> foliage_billboard_shadow_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> road_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> overview_road_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> opaque_overlay_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> aerial_building_detail_pipeline_state_;
    std::array<Microsoft::WRL::ComPtr<ID3D12PipelineState>,2> building_detail_prepass_pipelines_;
    bool building_detail_prepass_forced_ = false;
    std::array<Microsoft::WRL::ComPtr<ID3D12PipelineState>,2> building_detail_after_prepass_pipelines_;
    std::array<Microsoft::WRL::ComPtr<ID3D12PipelineState>,2> building_detail_light_after_prepass_pipelines_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> opaque_overlay_shadow_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> road_actor_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> road_actor_transparent_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> road_actor_shadow_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> road_actor_instance_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> road_actor_instance_transparent_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> aerial_vehicle_coverage_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> stock_vehicle_coverage_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> road_actor_instance_shadow_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> solid_vehicle_shadow_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> stock_actor_shadow_pipeline_state_;
    bool shadow_transport_optimization_ = true;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> preview_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> water_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> water_coverage_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> water_query_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12QueryHeap> water_query_heap_;
    Microsoft::WRL::ComPtr<ID3D12Resource> water_predicate_buffers_[frame_count];
    Microsoft::WRL::ComPtr<ID3D12Resource> water_query_readback_;
    std::array<bool,frame_count> water_query_pending_{};
    bool water_query_last_visible_=false;
    bool water_query_every_frame_=false;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> overview_overlay_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> terrain_pipeline_state_;
    std::unordered_map<ID3D12PipelineState*,Microsoft::WRL::ComPtr<ID3D12PipelineState>> terrain_normal_pipelines_;
    struct TerrainMaterialPipelines {
        Microsoft::WRL::ComPtr<ID3D12PipelineState> read, write;
    };
    std::unordered_map<ID3D12PipelineState*,TerrainMaterialPipelines> terrain_material_pipelines_;
    std::array<Microsoft::WRL::ComPtr<ID3D12Resource>,3> terrain_material_targets_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> terrain_material_srv_heap_,terrain_material_rtv_heap_;
    rhi::Extent2D terrain_material_extent_{};
    TerrainMaterialCachePolicy terrain_material_cache_policy_;
    bool terrain_material_cache_enabled_=false;
    bool virtual_material_enabled_=false;
    bool native_edited_terrain_on_uma_=false;
    std::unique_ptr<VirtualMaterialAtlasResources> virtual_atlas_;
    struct VirtualMaterialPipelines {Microsoft::WRL::ComPtr<ID3D12PipelineState> bake,read;};
    std::unordered_map<ID3D12PipelineState*,VirtualMaterialPipelines> virtual_material_pipelines_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> virtual_material_mip_pipeline_;
    bool ensure_terrain_material_cache();
    void release_terrain_material_cache();
    Microsoft::WRL::ComPtr<ID3D12PipelineState> terrain_overview_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> terrain_fallback_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> terrain_water_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> terrain_detail_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> building_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> building_depth_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> road_shadow_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> shadow_depth_copy_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> road_shadow_culled_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> terrain_shadow_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> terrain_fallback_shadow_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> building_shadow_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> ui_root_signature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> ui_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> dsv_heap_;
    Microsoft::WRL::ComPtr<ID3D12Resource> depth_buffer_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> shadow_dsv_heap_;
    Microsoft::WRL::ComPtr<ID3D12Resource> shadow_map_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> static_shadow_dsv_heap_;
    Microsoft::WRL::ComPtr<ID3D12Resource> static_shadow_map_;
    std::uint32_t shadow_map_size_ = 2048U;
    static constexpr std::uint32_t shadow_cascade_count_ = 3U;
    std::unique_ptr<Dx12Buffer> light_constant_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> terrain_shadow_coverage_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> terrain_material_field_;
    std::unique_ptr<Dx12Buffer> terrain_material_field_empty_;
    std::uint64_t terrain_material_field_hash_ = 0;
    bool native_glass_enabled_=false, native_glass_attempted_=false, native_glass_ready_=false;
    NativeGlassSnapshot native_glass_snapshot_{};
    NativeGlassSnapshot native_glass_safe_snapshot_{};
    bool native_glass_multi_=false,native_glass_snapshot_ready_=false,native_glass_safe_snapshot_valid_=false;
    std::uint64_t native_glass_drawn_snapshot_serial_=0;
    NativeGlassSurfacesFrameProof native_glass_surfaces_proof_{};
    NativeGlassToolbar native_glass_toolbar_{};
    NativeGlassToolbar native_glass_last_safe_{};
    std::chrono::steady_clock::time_point native_glass_last_safe_updated_{};
    bool native_glass_last_safe_valid_=false,native_glass_mode_logged_=false;
    NativeGlassMode native_glass_logged_mode_=NativeGlassMode::Off;
    std::uint64_t native_glass_logged_serial_=0;
    NativeGlassFrameProof native_glass_frame_proof_{};
    std::chrono::steady_clock::time_point native_glass_updated_{};
    std::uint64_t native_glass_drawn_serial_=0;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> native_glass_root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> native_glass_blur_pso_,native_glass_composite_pso_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> native_glass_rtv_heap_,native_glass_srv_heap_;
    Microsoft::WRL::ComPtr<ID3D12Resource> native_glass_tone_target_,native_glass_blur_target_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> post_process_root_signature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> lake_reflection_pipeline_;
    Microsoft::WRL::ComPtr<ID3D12Resource> lake_reflection_target_,lake_reflection_depth_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> lake_reflection_dsv_heap_;
    std::unique_ptr<Dx12Buffer> lake_reflection_grid_;
    std::uint32_t lake_reflection_index_count_=0U,lake_reflection_grid_step_=2U;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> ssao_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> temporal_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> temporal_perspective_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> bloom_extract_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> bloom_downsample_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> tone_map_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> tone_map_normal_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> ground_air_lut_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> tone_map_ground_air_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12Resource> ground_air_lut_target_;
    bool experimental_ground_air_lut_ = true;
    bool experimental_cloud_volume_lut_ = true;
    unsigned cloud_volume_scale_ = 2U, cloud_volume_width_ = 0U, cloud_volume_height_ = 0U;
    bool cloud_volume_history_valid_ = false;
    std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, 2> cloud_volume_lut_targets_;
    Microsoft::WRL::ComPtr<ID3D12Resource> cloud_base_noise_3d_;
    Microsoft::WRL::ComPtr<ID3D12Resource> cloud_detail_noise_3d_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> cloud_noise_uav_heap_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> cloud_noise_root_signature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> cloud_noise_pipeline_;
    bool cloud_noise_needs_bake_ = false;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> cloud_volume_lut_pipeline_, tone_map_cloud_pipeline_,
        tone_map_normal_cloud_pipeline_, tone_map_ground_air_cloud_pipeline_, photo_prepare_cloud_pipeline_;
    bool experimental_normal_composite_ = true;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> photo_prepare_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> photo_bokeh_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> post_process_rtv_heap_;
    Dx12Dlaa dlaa_;
    bool dlaa_checked_ = false;
    bool dlaa_history_ = false;
    std::chrono::steady_clock::time_point previous_render_started_{};
    Microsoft::WRL::ComPtr<ID3D12PipelineState> dlaa_input_pipeline_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> dlaa_rtv_heap_;
    std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, 4> dlaa_inputs_;
    // Two temporal history slots and one direct scene input for overview post.
    std::array<Microsoft::WRL::ComPtr<ID3D12DescriptorHeap>, 3> post_process_srv_heaps_;
    Microsoft::WRL::ComPtr<ID3D12Resource> hdr_scene_target_;
    Microsoft::WRL::ComPtr<ID3D12Resource> water_scene_copy_;
    Microsoft::WRL::ComPtr<ID3D12Resource> water_depth_copy_;
    Microsoft::WRL::ComPtr<ID3D12Resource> ssao_target_;
    Microsoft::WRL::ComPtr<ID3D12Resource> temporal_targets_[2];
    Microsoft::WRL::ComPtr<ID3D12Resource> bloom_half_target_;
    Microsoft::WRL::ComPtr<ID3D12Resource> bloom_quarter_target_;
    Microsoft::WRL::ComPtr<ID3D12Resource> photo_prepared_target_;
    Microsoft::WRL::ComPtr<ID3D12Resource> photo_far_target_;
    Microsoft::WRL::ComPtr<ID3D12Resource> photo_near_target_;
    std::array<float, 16U> previous_temporal_clip_rows_{};
    std::array<float, 2U> previous_temporal_origin_xz_{};
    RoadCamera previous_temporal_camera_{};
    bool temporal_history_valid_ = false;
    bool deterministic_capture_ = false;
    bool unlimited_gpu_budget_ = false; // METROPLEX_UNLIMITED_GPU_BUDGET=1: reproducible stills at full quality
    std::uint32_t post_process_rtv_descriptor_size_ = 0U;
    std::uint32_t post_process_srv_descriptor_size_ = 0U;
    std::uint32_t dsv_descriptor_size_ = 0;
    std::unique_ptr<Dx12Buffer> vertex_buffer_;
    std::unique_ptr<Dx12Buffer> index_buffer_;
    std::unique_ptr<Dx12Buffer> traffic_buffer_;
    std::array<double, 6> cpu_phase_ms_{};
    double pending_input_frame_wait_ms_ = 0.0;
    std::chrono::steady_clock::time_point input_sample_time_{};
    struct GpuRoadPage {
        std::vector<StreetLampEmitter> lamp_positions;
        std::unique_ptr<Dx12Buffer> vertices;
        std::unique_ptr<Dx12Buffer> indices;
        std::unique_ptr<Dx12Buffer> traffic;
        RoadRenderBounds bounds{};
        MeshVisibilityRange visibility_bounds{};
        std::uint32_t index_count = 0;
        std::size_t used_bytes = 0;
        std::uint64_t geometry_revision = 0;
        std::uint64_t traffic_revision = 0;
        std::uint64_t staging_geometry_revision = 0;
        std::uint64_t staging_traffic_revision = 0;
        std::size_t staged_vertex_bytes = 0U;
        std::size_t staged_index_bytes = 0U;
        std::size_t staged_traffic_bytes = 0U;
        std::size_t packed_vertex_offset = 0U;
        std::size_t packed_index_offset = 0U;
        std::size_t packed_traffic_offset = 0U;
        std::uint32_t packed_vertex_bytes = 0U;
        std::uint32_t packed_traffic_bytes = 0U;
        bool packed = false;
        bool retained_chunk = false;
        RoadRenderPageId chunk_id{};
    };
    struct RoadPageGeometry {
        const GpuRoadPage* page;
        const Dx12Buffer* vertices;
        const Dx12Buffer* indices;
        const Dx12Buffer* traffic;
        CorridorRenderLod lod;
        bool fallback;

        [[nodiscard]] explicit operator bool() const noexcept {
            return vertices && indices && traffic && page->index_count;
        }
        [[nodiscard]] std::array<D3D12_VERTEX_BUFFER_VIEW, 2U> vertex_views() const noexcept;
        [[nodiscard]] D3D12_INDEX_BUFFER_VIEW index_view() const noexcept;
    };
    [[nodiscard]] RoadPageGeometry road_page_geometry(RoadRenderPageId id,
        const GpuRoadPage& base) const noexcept;
    struct RoadVisiblePage {
        RoadRenderPageId id;
        const GpuRoadPage* base;
    };
    SpatialVisibilityIndex road_page_visibility_index_;
    std::uint64_t road_visibility_bounds_revision_ = 0, road_visibility_index_revision_ = UINT64_MAX;
    std::vector<RoadVisiblePage> road_visibility_entries_, road_visibility_candidates_;
    std::vector<std::size_t> road_visibility_query_scratch_;
    // Base pages own the hierarchy; it is rebuilt only when road_pages_ changes.
    // Retained/staged LOD pages that exceed a base page's bounds are kept as a
    // short list of (entry, union bounds) tested linearly, so streaming detail
    // while the camera moves no longer rebuilds the whole tree every frame.
    std::uint64_t road_visibility_base_revision_ = 0, road_visibility_base_index_revision_ = UINT64_MAX;
    std::vector<MeshVisibilityRange> road_visibility_base_bounds_;
    std::unordered_map<RoadRenderPageId, std::size_t, RoadRenderPageIdHash> road_visibility_entry_lookup_;
    std::vector<std::pair<std::size_t, MeshVisibilityRange>> road_visibility_extra_bounds_;
    void prepare_road_visibility_index();
    std::span<const RoadVisiblePage> visible_road_pages(const std::array<float,20>& camera);
    std::span<const RoadVisiblePage> visible_road_pages(const RoadRenderBounds& footprint);
    template<class Visibility> void append_road_visibility_extras(const Visibility& visibility) {
        if (road_visibility_extra_bounds_.empty()) return;
        // Stamp-based de-duplication: sorting every query result cost more
        // than the handful of grown LOD bounds it merged.
        if (road_visibility_marks_.size() < road_visibility_entries_.size())
            road_visibility_marks_.resize(road_visibility_entries_.size(), 0U);
        if (++road_visibility_mark_stamp_ >= 0xFFFFFFF0U) {
            std::fill(road_visibility_marks_.begin(), road_visibility_marks_.end(), 0U);
            road_visibility_mark_stamp_ = 1U;
        }
        bool any = false;
        for (const auto& [index, bounds] : road_visibility_extra_bounds_)
            if (visibility.visible(bounds)) { road_visibility_marks_[index] = road_visibility_mark_stamp_ + 1U; any = true; }
        if (!any) return;
        // Entries already returned by the hierarchy keep their place.
        for (const auto index : road_visibility_query_scratch_)
            if (road_visibility_marks_[index] == road_visibility_mark_stamp_ + 1U) road_visibility_marks_[index] = road_visibility_mark_stamp_;
        for (const auto& [index, bounds] : road_visibility_extra_bounds_)
            if (road_visibility_marks_[index] == road_visibility_mark_stamp_ + 1U) {
                road_visibility_marks_[index] = road_visibility_mark_stamp_;
                road_visibility_query_scratch_.push_back(index);
            }
        ++road_visibility_mark_stamp_;
    }
    std::vector<std::uint32_t> road_visibility_marks_;
    std::uint32_t road_visibility_mark_stamp_ = 0U;
    template<class Visible>
    void draw_road_pages(DrawPass pass, std::size_t slot,
        std::span<const RoadVisiblePage> candidates, Visible&& visible);
    bool draw_road_pages_gpu(const std::array<float, 20>& camera, ID3D12PipelineState* road_pipeline,
        D3D12_CPU_DESCRIPTOR_HANDLE scene_rtv, D3D12_CPU_DESCRIPTOR_HANDLE dsv,
        bool terrain = false, const RoadRenderBounds* terrain_ready_bounds = nullptr);
    struct RoadPageDraw {
        std::array<D3D12_VERTEX_BUFFER_VIEW, 2> vertices;
        D3D12_INDEX_BUFFER_VIEW indices;
        D3D12_DRAW_INDEXED_ARGUMENTS draw;
    };
    std::vector<RoadPageDraw> road_page_draw_scratch_;
    Microsoft::WRL::ComPtr<ID3D12CommandSignature> road_page_draw_signature_;
    std::array<std::array<std::unique_ptr<Dx12Buffer>, 4>, frame_count> road_page_draw_uploads_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> road_visibility_root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> road_visibility_pipeline_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> road_compact_pipeline_;
    std::array<std::unique_ptr<Dx12Buffer>, frame_count> road_visibility_bounds_uploads_;
    std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, frame_count> road_visibility_outputs_;
    std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, frame_count> road_visibility_scratch_;
    std::array<std::size_t, frame_count> road_visibility_output_sizes_{};
    std::array<std::unique_ptr<Dx12Buffer>, frame_count> terrain_visibility_draw_uploads_;
    std::array<std::unique_ptr<Dx12Buffer>, frame_count> terrain_visibility_bounds_uploads_;
    std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, frame_count> terrain_visibility_outputs_;
    std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, frame_count> terrain_visibility_scratch_;
    std::array<std::size_t, frame_count> terrain_visibility_output_sizes_{};
    bool road_visibility_gpu_enabled_ = true;
    bool road_page_indirect_enabled_ = true;
    std::unordered_map<RoadRenderPageId, GpuRoadPage, RoadRenderPageIdHash> road_pages_;
    // Decoded compressed road pages, reused while a large page uploads over
    // several frames (or waits for the creation budget). Decoding the same
    // page again on every pass cost ~1 ms per frame while panning.
    struct DecodedRoadPage {
        RoadRenderPageId id{}; std::uint64_t revision=0; const void* source=nullptr; std::size_t source_bytes=0;
        RoadRenderMesh mesh;
    };
    std::vector<DecodedRoadPage> decoded_road_pages_;
    std::array<std::uint64_t,3> road_buffer_metric_key_{~0ULL,~0ULL,~0ULL};
    std::size_t road_buffer_metric_allocated_ = 0U, road_buffer_metric_used_ = 0U;
    const RoadRenderMesh& decoded_road_page(const RoadRenderPage& page);
    std::unique_ptr<Dx12Buffer> packed_road_vertices_;
    std::unique_ptr<Dx12Buffer> packed_road_indices_;
    std::unique_ptr<Dx12Buffer> packed_road_traffic_;
    bool initial_road_pages_timing_logged_ = false;
    std::array<std::unordered_map<RoadRenderPageId, GpuRoadPage, RoadRenderPageIdHash>, 3U>
        staged_road_pages_{};
    struct PackedRoadArena {
        std::unique_ptr<Dx12Buffer> vertices, indices, traffic;
        std::vector<RoadRenderPageId> pages;
        RoadRenderBounds bounds{};
    };
    std::array<PackedRoadArena, 3U> staged_road_arenas_{};
    std::array<std::unordered_map<RoadRenderPageId, PackedRoadArena, RoadRenderPageIdHash>, 3U>
        retained_road_arenas_{};
    bool stage_retained_road_lod(CorridorRenderLod lod,
        std::span<const RoadRenderPage* const> pages, std::size_t upload_budget_bytes,
        std::size_t* uploaded_bytes, bool* capacity_rejected);
    void release_retained_road_chunk(std::size_t index, RoadRenderPageId chunk) noexcept;
    bool stage_packed_road_lod(CorridorRenderLod lod,
        std::span<const RoadRenderPage* const> pages, std::size_t upload_budget_bytes,
        std::size_t* uploaded_bytes, bool* capacity_rejected, bool retained,
        const RoadRenderPageId* retained_chunk = nullptr);
    std::uint64_t retained_road_budget_headroom_ = 0U;
    void release_staged_road_lod(std::size_t index) noexcept;
    std::array<bool, 3U> staged_road_lod_has_allocated_{};
    std::array<bool, 3U> staged_road_lod_ready_{};
    CorridorRenderLod active_road_lod_ = CorridorRenderLod::Near;
    CorridorRenderLod retained_road_lod_ = CorridorRenderLod::Far;
    std::array<double, 3U> retained_road_focus_{};
    struct GpuTerrainPage {
        virtual_material_cache::TerrainRanges virtual_ranges;
        bool contains_edited_terrain = false;
        std::unique_ptr<Dx12Buffer> vertices;
        std::unique_ptr<Dx12Buffer> indices;
        std::unique_ptr<Dx12Buffer> visual_values;
        RoadRenderBounds bounds{};
        MeshVisibilityRange visibility_bounds{};
        std::uint32_t index_count = 0;
        std::size_t used_bytes = 0;
        // Staging borrows unchanged geometry until the complete layout commits.
        // The active page remains its sole owner and stays drawable meanwhile.
        std::size_t retained_geometry_bytes = 0;
        std::uint64_t source_version = 0;
        std::uint64_t geometry_version = 0;
        std::uint64_t visual_version = 0;
    };
    std::unordered_map<terrain::TerrainPageCoord, GpuTerrainPage, terrain::TerrainPageCoordHash> terrain_pages_;
    bool initial_terrain_pages_timing_logged_ = false;
    decltype(terrain_pages_) staged_terrain_pages_;
    struct GpuWaterPage {
        std::unique_ptr<Dx12Buffer> vertices;
        std::unique_ptr<Dx12Buffer> indices;
        std::unique_ptr<Dx12Buffer> traffic;
        RoadRenderBounds bounds{};
        std::uint32_t index_count = 0;
        std::size_t used_bytes = 0;
        std::uint64_t source_version = 0;
    };
    std::unordered_map<terrain::TerrainPageCoord, GpuWaterPage, terrain::TerrainPageCoordHash> water_pages_;
    struct GpuMetroOverview {
        virtual_material_cache::TerrainRanges virtual_ranges;
        std::unique_ptr<Dx12Buffer> terrain_vertices;
        std::unique_ptr<Dx12Buffer> terrain_indices;
        std::unique_ptr<Dx12Buffer> terrain_visual;
        std::unique_ptr<Dx12Buffer> overlay_vertices;
        std::unique_ptr<Dx12Buffer> overlay_indices;
        std::unique_ptr<Dx12Buffer> overlay_traffic;
        std::unique_ptr<Dx12Buffer> surface_water_vertices;
        std::unique_ptr<Dx12Buffer> surface_water_indices;
        std::unique_ptr<Dx12Buffer> surface_water_traffic;
        std::uint32_t surface_water_index_count = 0;
        std::vector<MeshVisibilityRange> surface_water_ranges;
        RoadRenderBounds bounds{};
        RoadRenderBounds detail_ready_bounds{1.0,1.0,-1.0,-1.0};
        bool detail_pages_unrestricted = false;
        std::uint32_t core_index_count = 0;
        std::uint32_t terrain_index_count = 0;
        std::uint32_t water_index_begin = 0;
        LakeReflectionPlane reflection_lake{};
        float depth_separation = 0.0F;
        std::uint32_t overlay_index_count = 0;
        BuildingProxyRange structure_proxy;
        std::uint32_t rock_index_first = 0;
        std::uint32_t rock_index_count = 0;
        std::uint64_t content_hash = 0;
        std::uint64_t staging_content_hash = 0;
        std::array<std::size_t, 6U> staged_bytes{};
        std::vector<std::uint8_t> staging_traffic;
        std::size_t used_bytes = 0;
    };
    void upload_metro_overview(GpuMetroOverview& slot, const MetroOverviewMesh& overview);
    [[nodiscard]] bool verify_buffer_uploads(std::span<Dx12Buffer* const> buffers,
        std::span<const std::span<const std::byte>> expected,
        std::span<const std::size_t> source_offsets = {});
    [[nodiscard]] bool staged_untracked_default_bytes(std::size_t& bytes) const noexcept;
    GpuMetroOverview metro_ground_fallback_;
    GpuMetroOverview metro_overview_;
    GpuMetroOverview staged_metro_overview_;
    struct GpuInstanceBatch {
        std::unique_ptr<Dx12Buffer> instances;
        // Initial publication shares one immutable allocation. Dirty updates
        // migrate only their batch to its own independently retired buffer.
        Dx12Buffer* initial_arena = nullptr;
        std::size_t initial_offset = 0U;
        [[nodiscard]] Dx12Buffer* instance_buffer() const noexcept {
            return instances ? instances.get() : initial_arena;
        }
        [[nodiscard]] D3D12_VERTEX_BUFFER_VIEW instance_view() const {
            auto view=instance_buffer()->vertex_buffer_view(sizeof(BuildingGpuInstance));
            view.BufferLocation+=instances ? 0U : initial_offset;
            view.SizeInBytes=static_cast<UINT>(used_bytes);
            return view;
        }
        std::vector<MeshVisibilityRange> visibility_ranges;
        RoadRenderBounds bounds{};
        std::size_t used_bytes = 0;
        std::uint32_t instance_count = 0;
        std::uint64_t content_hash = 0;
    };
    std::unordered_map<StaticInstanceBatchKey, GpuInstanceBatch, StaticInstanceBatchKeyHash> instance_batches_;
    std::unique_ptr<Dx12Buffer> initial_building_instance_arena_;
    struct BuildingPageStamp {
        std::array<std::uint64_t, 4> hashes{};
        std::vector<StaticInstanceBatchKey> keys;
    };
    std::unordered_map<std::uint32_t, BuildingPageStamp> building_page_stamps_;
    bool initial_building_pages_timing_logged_ = false;
    std::unique_ptr<Dx12Buffer> building_vertex_buffer_;
    std::unique_ptr<Dx12Buffer> building_index_buffer_;
    std::vector<FallbackBuildingMeshPrototype> building_mesh_prototypes_;
    FallbackBuildingMeshAtlas fallback_building_atlas_;
    std::unordered_map<std::uint32_t, std::array<MeshVisibilityRange, 3>> building_mesh_bounds_;
    std::uint64_t building_mesh_catalog_hash_ = 0U;
    Microsoft::WRL::ComPtr<ID3D12Resource> building_texture_array_;
    Microsoft::WRL::ComPtr<ID3D12Resource> building_normal_map_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> building_texture_heap_;
    std::uint32_t building_texture_slices_ = 0;
    std::size_t building_texture_bytes_ = 0;
    std::unique_ptr<TexturePoolRuntime> texture_pool_runtime_;
    std::uint64_t texture_pool_generation_ = 0;
    // Debounced view of texture_pool_generation_ for the static shadow cache key:
    // streaming uploads arrive over dozens of frames and each one used to
    // invalidate every cascade (~19 ms GPU per frame in Hachiyo).
    // Opt-in (interactive app only): spreads static shadow redraws and debounces
    // texture-pool invalidation. Tests and exact captures keep same-frame invalidation.
    bool shadow_streaming_smoothing_ = false;
    UINT shadow_static_stagger_cursor_ = 0U;
    std::uint64_t shadow_texture_generation_seen_ = 0;
    std::uint64_t shadow_texture_generation_applied_ = 0;
    std::uint64_t shadow_texture_generation_seen_frame_ = 0;
    std::uint64_t shadow_texture_generation_applied_frame_ = 0;
    std::uint64_t texture_pool_descriptor_generation_ = UINT64_MAX;
    std::uint64_t prop_atlas_reference_key_ = UINT64_MAX;
    bool material_requests_dirty_ = true;
    std::vector<std::uint32_t> material_requests_;
    void write_prop_atlas_fallback(ID3D12DescriptorHeap* heap);
    std::vector<std::uint32_t> authored_texture_requests_, preview_texture_requests_, props_texture_requests_;
    std::vector<std::uint32_t> train_texture_requests_;
    std::uint64_t preview_texture_request_revision_ = UINT64_MAX, props_texture_request_revision_ = UINT64_MAX;
    [[nodiscard]] std::uint32_t building_texture_binding_count() const noexcept {
        return building_texture_slices_ | 0x80000000U |
            (texture_pool_runtime_ && texture_pool_runtime_->redirects_legacy() ? 0x40000000U : 0U);
    }
    std::unique_ptr<Dx12Buffer> authored_building_vertex_buffer_;
    std::unique_ptr<Dx12Buffer> authored_building_index_buffer_;
    std::unique_ptr<Dx12Buffer> authored_glass_index_buffer_;
    std::unique_ptr<Dx12Buffer> authored_building_traffic_buffer_;
    std::uint32_t authored_building_index_count_ = 0U;
    std::uint32_t authored_glass_index_count_ = 0U;
    std::vector<MeshVisibilityRange> authored_glass_ranges_;
    std::vector<GlassRangeBlock> authored_glass_blocks_;
    std::vector<std::optional<GlassIndexRange>> authored_glass_block_ranges_;
    std::size_t authored_building_used_bytes_ = 0U;
    std::array<std::unique_ptr<Dx12Buffer>, vegetation_prototype_count> foliage_prototype_vertex_buffers_{};
    std::array<std::unique_ptr<Dx12Buffer>, vegetation_prototype_count> foliage_prototype_index_buffers_{};
    std::array<std::unique_ptr<Dx12Buffer>, vegetation_prototype_count> foliage_prototype_traffic_buffers_{};
    std::array<std::unique_ptr<Dx12Buffer>, vegetation_prototype_count> foliage_instance_buffers_{};
    std::array<std::unique_ptr<Dx12Buffer>, vegetation_prototype_count> foliage_shadow_instance_buffers_{};
    std::array<std::uint32_t, vegetation_prototype_count> foliage_prototype_index_counts_{};
    std::array<std::uint32_t, vegetation_prototype_count> foliage_instance_counts_{};
    std::array<std::uint32_t, vegetation_prototype_count> foliage_shadow_instance_counts_{};
    std::array<std::array<std::unique_ptr<Dx12Buffer>, vegetation_prototype_count>, 3U> forest_lod_vertex_buffers_{};
    std::array<std::array<std::unique_ptr<Dx12Buffer>, vegetation_prototype_count>, 3U> forest_lod_index_buffers_{};
    std::array<std::array<std::unique_ptr<Dx12Buffer>, vegetation_prototype_count>, 3U> forest_lod_traffic_buffers_{};
    std::array<std::array<std::unique_ptr<Dx12Buffer>, vegetation_prototype_count>, 2U> forest_lod_instance_buffers_{};
    std::array<std::array<std::uint32_t, vegetation_prototype_count>, 3U> forest_lod_index_counts_{};
    std::array<std::array<std::uint32_t, vegetation_prototype_count>, 2U> forest_lod_instance_counts_{};
    std::array<std::unique_ptr<Dx12Buffer>, vegetation_prototype_count> forest_mid_shadow_instance_buffers_{};
    std::array<std::uint32_t, vegetation_prototype_count> forest_mid_shadow_instance_counts_{};
    std::array<std::vector<TerrainVegetationInstance>, vegetation_prototype_count> foliage_world_instances_{};
    std::array<std::array<std::vector<TerrainVegetationInstance>, vegetation_prototype_count>, 2U>
        forest_lod_world_instances_{};
    std::array<std::unordered_map<std::uint64_t,std::uint8_t>,vegetation_prototype_count>
        vegetation_ready_lods_{};
    std::array<std::vector<VegetationVisibilityChunk>,vegetation_prototype_count> foliage_visibility_chunks_{};
    std::array<std::array<std::vector<VegetationVisibilityChunk>,vegetation_prototype_count>,2U>
        forest_lod_visibility_chunks_{};
    std::array<std::vector<TerrainVegetationInstance>,vegetation_prototype_count> foliage_visible_instances_{};
    std::array<std::array<std::vector<TerrainVegetationInstance>,vegetation_prototype_count>,2U>
        forest_lod_visible_instances_{};
    std::array<std::vector<TerrainVegetationInstance>,vegetation_prototype_count> forest_mid_shadow_visible_instances_{};
    std::array<std::uint32_t,26U> vegetation_visibility_key_{};
    std::array<std::uint32_t,21U> vegetation_shadow_visibility_key_{};
    bool vegetation_visibility_dirty_ = true;
    bool vegetation_shadow_visibility_dirty_ = true;
    // Immutable worker-prepared tiles stay on the GPU across camera motion.
    // Replacement tiles are staged separately. Ready tiles can draw immediately
    // while old matching tiles remain until their replacements are uploaded.
    struct ResidentVegetationTile {
        std::shared_ptr<const PreparedVegetationTile> data;
        std::unique_ptr<Dx12Buffer> buffer;
        std::unique_ptr<Dx12Buffer> billboard_profiles;
        std::array<std::uint32_t,vegetation_prototype_count> offsets{};
        std::uint8_t uploaded_mask = 0U;
        std::uint64_t exclusion_revision = UINT64_MAX;
        std::unique_ptr<VegetationTileExclusionMask> exclusion_mask;
    };
    struct VegetationDraw {
        const ResidentVegetationTile* tile = nullptr;
        std::uint32_t variant = 0U, first = 0U, count = 0U;
        std::uint32_t geometry_lod = 0U, tiny_weight = 0U;
    };
    std::unordered_map<const PreparedVegetationTile*,ResidentVegetationTile>
        resident_vegetation_tiles_;
    std::unordered_set<const PreparedVegetationTile*> vegetation_retained_tiles_;
    std::unordered_set<const PreparedVegetationTile*> vegetation_pickable_tiles_;
    std::shared_ptr<const PreparedVegetationScene> active_vegetation_scene_;
    std::shared_ptr<const PreparedVegetationScene> staging_vegetation_scene_;
    std::shared_ptr<const PreparedVegetationScene> queued_vegetation_scene_;
    std::vector<std::shared_ptr<const PreparedVegetationTile>> vegetation_staging_order_;
    std::unordered_map<std::pair<int,int>,std::size_t,SpatialTileKeyHash>
        vegetation_staging_tiles_remaining_;
    std::vector<VegetationFacilityExclusion> vegetation_exclusions_;
    std::shared_ptr<const PreparedVegetationScene> vegetation_exclusion_safe_scene_;
    std::unordered_set<const PreparedVegetationTile*> vegetation_exclusion_safe_tiles_;
    std::uint64_t vegetation_exclusion_revision_ = 0U;
    std::size_t vegetation_staging_cursor_ = 0U;
    std::uint64_t vegetation_scene_revision_ = 0U;
    bool resident_vegetation_mode_ = false;
    jobs::JobSystem vegetation_release_jobs_{1U};
    bool presentation_moving_ = false;
    bool presentation_photo_ = false;
    bool pv_overview_overlay_ = false;
    std::vector<VegetationDraw> vegetation_color_draws_;
    std::array<std::vector<VegetationDraw>,3U> vegetation_shadow_draws_;
    std::unique_ptr<Dx12Buffer> foliage_billboard_vertices_,foliage_billboard_indices_,foliage_billboard_traffic_;
    std::uint32_t foliage_billboard_index_count_=0U;
    void clear_resident_vegetation();
    void set_vegetation_exclusion_safe_scene(std::shared_ptr<const PreparedVegetationScene> scene);
    void stage_resident_vegetation();
    void update_resident_vegetation_visibility();
    void draw_resident_vegetation(std::span<const VegetationDraw> draws, bool shadow, bool depth_prepass = false);
    void draw_landscape_foliage(const std::array<float, 20>& constants, bool shadow);
    struct LandscapeFoliageGpu {
        std::unique_ptr<Dx12Buffer> vertices, indices, traffic, instances;
        std::array<std::uint32_t, 3> index_counts{};
        std::vector<MeshVisibilityRange> cells;
    };
    std::array<LandscapeFoliageGpu, landscape_foliage_segments.size()> landscape_foliage_;
    std::uint64_t landscape_foliage_revision_ = 0;
    std::unique_ptr<Dx12Buffer> riparian_vertex_buffer_;
    std::unique_ptr<Dx12Buffer> riparian_index_buffer_;
    std::unique_ptr<Dx12Buffer> riparian_traffic_buffer_;
    std::uint32_t riparian_index_count_ = 0U;
    std::unique_ptr<Dx12Buffer> near_grass_vertex_buffer_, near_grass_index_buffer_, near_grass_traffic_buffer_;
    std::uint32_t near_grass_index_count_ = 0U;
    // D3D12 indirect arguments are packed consecutively, including the raw
    // dictionary SRV ahead of the vertex and index views.
    struct AuthoredTileDraw {
        D3D12_GPU_VIRTUAL_ADDRESS dictionary;
        std::array<D3D12_VERTEX_BUFFER_VIEW, 2> vertices;
        D3D12_INDEX_BUFFER_VIEW indices;
        D3D12_DRAW_INDEXED_ARGUMENTS draw;
    };
    static_assert(offsetof(AuthoredTileDraw, draw) == 56U);
    struct AuthoredBuildingTileGpu {
        std::vector<std::uint32_t> texture_ids, next_texture_ids;
        std::array<std::unique_ptr<Dx12Buffer>, 4> buffers, next_buffers;
        std::array<std::size_t, 5> progress{}, sizes{};
        std::array<std::size_t, 5> offsets{}, next_offsets{}, used_sizes{};
        CompactedTileMesh next_compact;
        std::vector<std::byte> next_glass_indices;
        bool dictionary = false, next_dictionary_enabled = false;
        bool shared_shapes = false, next_shared_shapes = false;
        bool narrow_indices = false, next_narrow_indices = false;
        MeshVisibilityRange bounds{}, next_bounds{};
        std::vector<MeshVisibilityRange> colour_ranges, next_colour_ranges;
        std::vector<MeshVisibilityRange> smoke_ranges, next_smoke_ranges;
        std::vector<MeshVisibilityRange> glass_ranges, next_glass_ranges;
        std::vector<GlassRangeBlock> glass_blocks, next_glass_blocks;
        std::size_t glass_sort_base = 0;
        std::uint64_t revision = 0, next_revision = 0;
        std::size_t bytes = 0, next_bytes = 0;
        std::uint32_t count = 0, next_count = 0;
        bool published = false, staging = false, ready = false;
        AuthoredTileDraw draw_bindings{};
        AuthoredTileDraw glass_draw_bindings{};
    };
    struct GlassDraw {
        const AuthoredBuildingTileGpu* tile;
        const MeshVisibilityRange* range;
        std::uint64_t key;
        double depth;
        std::size_t ordinal = 0;
    };
    struct GlassFarDraw {
        const AuthoredBuildingTileGpu* tile;
        std::uint32_t first, count;
    };
    std::vector<GlassDraw> glass_draw_scratch_;
    std::vector<GlassFarDraw> glass_far_draw_scratch_;
    std::uint64_t glass_sort_tile_revision_ = UINT64_MAX;
    std::size_t glass_sort_legacy_count_ = 0, glass_sort_range_count_ = 0;
    // Only ordinals survive a frame; the temporary draw copies are cleared before submission.
    std::vector<std::uint32_t> glass_sort_ordinals_, glass_sort_slots_, glass_sort_existing_, glass_sort_new_;
    bool glass_sort_slots_dirty_ = true;
    std::vector<GlassDraw> glass_sort_output_;
    bool glass_sort_cache_valid_ = false;
    struct GlassIndirectRun {
        std::size_t format = 0U;
        std::size_t first = 0U, count = 0U, ranges = 0U;
    };
    struct GlassFrameBatchCache {
        bool valid = false;
        std::uint64_t tile_revision = UINT64_MAX;
        std::size_t legacy_count = 0U;
        std::size_t legacy_indices = 0U;
        std::uint64_t legacy_vb_gpu_va = 0U;
        std::uintptr_t glass_pipeline = 0U;
        std::uint32_t mv_pass_mask = 0U;
        UINT viewport_height = 0U;
        bool tiles_visible = false;
        bool range_cull_active = false;
        bool early_cull = false;
        bool far_unsorted = false;
        double far_depth = 0.0;
        double center_x = 0.0, center_y = 0.0;
        std::array<float, 20> frustum_camera{};
        std::array<float, 20> depth_camera{};
        std::vector<AuthoredTileDraw> far_args;
        std::vector<GlassIndirectRun> far_runs;
        std::vector<AuthoredTileDraw> near_args;
        std::vector<GlassIndirectRun> near_runs;
        std::size_t range_count = 0U;
        std::size_t range_candidates = 0U;
        std::size_t range_culled = 0U;
        std::size_t range_conservative = 0U;
        std::size_t far_blocks = 0U;
        std::size_t far_ranges = 0U;
        std::size_t blocks_tested = 0U;
        std::size_t bulk_culled_ranges = 0U;
        std::size_t bulk_accepted_ranges = 0U;
        std::size_t bulk_depth_proven_ranges = 0U;
    };
    GlassFrameBatchCache glass_frame_batch_cache_;
    void clear_glass_sort_cache() noexcept {
        glass_sort_cache_valid_ = false;
        glass_frame_batch_cache_.valid = false;
        glass_sort_ordinals_.clear(); glass_sort_slots_.clear();
        glass_sort_existing_.clear(); glass_sort_new_.clear(); glass_sort_output_.clear();
    }
    void release_glass_sort_cache() noexcept {
        clear_glass_sort_cache();
        glass_frame_batch_cache_ = {};
        std::vector<std::uint32_t>().swap(glass_sort_ordinals_);
        std::vector<std::uint32_t>().swap(glass_sort_slots_);
        std::vector<std::uint32_t>().swap(glass_sort_existing_);
        std::vector<std::uint32_t>().swap(glass_sort_new_);
        std::vector<GlassDraw>().swap(glass_sort_output_);
    }
    std::vector<AuthoredTileDraw> glass_indirect_args_scratch_;
    std::vector<GlassIndirectRun> glass_indirect_runs_scratch_;
    std::unordered_map<std::uint64_t, AuthoredBuildingTileGpu> authored_building_tiles_;
    struct AuthoredVisibleTile {
        std::uint64_t key;
        const AuthoredBuildingTileGpu* tile;
    };
    struct AuthoredTileVisibility {
        std::array<float,20> camera{};
        bool clip_depth = true, cull = true, valid = false;
        std::vector<AuthoredVisibleTile> tiles;
    };
    SpatialVisibilityIndex authored_tile_visibility_index_;
    std::uint64_t authored_tile_index_revision_ = UINT64_MAX;
    std::vector<AuthoredVisibleTile> authored_tile_index_entries_;
    std::vector<std::size_t> authored_tile_query_scratch_;
    std::array<AuthoredTileVisibility,8> authored_tile_visibility_cache_;
    std::size_t authored_tile_visibility_cursor_ = 0;
    std::span<const AuthoredVisibleTile> visible_authored_tiles(
        const std::array<float,20>& camera, bool clip_depth);
    AuthoredTileMetrics authored_tile_metrics_;
    std::uint64_t authored_tile_revision_ = 0;
    std::vector<const AuthoredBuildingTileGpu*> authored_smoke_tiles_;
    std::uint64_t authored_smoke_tiles_revision_ = UINT64_MAX;
    bool authored_tile_indirect_enabled_ = true;
    Microsoft::WRL::ComPtr<ID3D12CommandSignature> authored_tile_draw_signature_;
    Microsoft::WRL::ComPtr<ID3D12CommandSignature> actor_draw_signature_;
    Microsoft::WRL::ComPtr<ID3D12CommandSignature> simple_draw_indexed_signature_;
    Microsoft::WRL::ComPtr<ID3D12CommandSignature> vegetation_instance_indirect_signature_;
    Microsoft::WRL::ComPtr<ID3D12CommandSignature> vegetation_billboard_indirect_signature_;
    std::vector<D3D12_DRAW_INDEXED_ARGUMENTS> simple_indirect_draw_scratch_;
    bool ensure_simple_draw_indexed_signature() noexcept;
    bool ensure_road_page_draw_signature() noexcept;
    void submit_simple_indirect_draws(DrawPass pass, std::span<const D3D12_DRAW_INDEXED_ARGUMENTS> draws);
    void submit_road_page_indirect_draws(DrawPass pass, std::span<const RoadPageDraw> draws);
    std::array<std::vector<std::unique_ptr<Dx12Buffer>>, frame_count> authored_tile_draw_uploads_;
    std::size_t authored_tile_draw_upload_cursor_ = 0;
    Dx12Buffer* allocate_indirect_upload(std::size_t bytes);
    struct ActorIndirectDraw {
        D3D12_VERTEX_BUFFER_VIEW vb0{};
        D3D12_VERTEX_BUFFER_VIEW vb1{};
        D3D12_VERTEX_BUFFER_VIEW vb2{};
        D3D12_INDEX_BUFFER_VIEW ib{};
        D3D12_DRAW_INDEXED_ARGUMENTS draw{};
    };
    static_assert(sizeof(ActorIndirectDraw) == 88U);
    struct ActorIndirectBatchItem {
        ID3D12PipelineState* pipeline = nullptr;
        ActorIndirectDraw command{};
    };
    std::vector<ActorIndirectBatchItem> actor_indirect_batch_scratch_;
    std::vector<ActorIndirectDraw> actor_indirect_cmd_scratch_;
    void submit_actor_indirect_batches(DrawPass pass, bool sort_by_pipeline);
    struct VegetationInstanceIndirectDraw {
        D3D12_VERTEX_BUFFER_VIEW instances{};
        UINT transition = 0U;
        D3D12_DRAW_INDEXED_ARGUMENTS draw{};
    };
    static_assert(sizeof(VegetationInstanceIndirectDraw) == 40U);
    struct VegetationBillboardIndirectDraw {
        D3D12_VERTEX_BUFFER_VIEW instances{};
        D3D12_VERTEX_BUFFER_VIEW profiles{};
        UINT transition = 0U;
        D3D12_DRAW_INDEXED_ARGUMENTS draw{};
    };
    static_assert(sizeof(VegetationBillboardIndirectDraw) == 56U);
    struct VegetationIndirectItem {
        ID3D12PipelineState* pipeline = nullptr;
        std::uint32_t mesh_key = 0U;
        std::uint32_t draw_index = 0U;
        std::uint32_t transition = 0U;
    };
    std::vector<VegetationIndirectItem> vegetation_indirect_order_scratch_;
    std::vector<VegetationInstanceIndirectDraw> vegetation_instance_args_scratch_;
    std::vector<VegetationBillboardIndirectDraw> vegetation_billboard_args_scratch_;
    std::array<std::vector<AuthoredTileDraw>, 3> authored_tile_draw_scratch_;
    std::vector<AuthoredTileDraw> building_detail_indirect_args_scratch_;
    std::vector<std::pair<bool, std::size_t>> building_detail_indirect_runs_scratch_;
    bool authored_building_tiles_visible_ = false;
    BuildingBodyProof body_wanted_{},body_published_{};
    std::uint64_t body_request_serial_=0;
    bool body_scene_complete_=false;
    std::uint64_t authored_tile_budget_frame_ = UINT64_MAX;
    std::size_t authored_tile_frame_bytes_ = 0;
    double authored_tile_frame_ms_ = 0;
    struct BuildingDetailGpu {
        MeshVisibilityRange bounds{}, next_bounds{};
        std::vector<std::uint32_t> texture_ids, next_texture_ids;
        std::unique_ptr<Dx12Buffer> vertices, indices, traffic;
        std::unique_ptr<Dx12Buffer> next_vertices, next_indices, next_traffic;
        std::array<std::size_t,3> progress{};
        std::vector<std::uint8_t> traffic_values;
        std::vector<MeshVisibilityRange> smoke_ranges;
        std::vector<MeshVisibilityRange> next_smoke_ranges;
        std::vector<MeshVisibilityRange> colour_ranges, next_colour_ranges;
        // Pass bins travel with their matching current/pending GPU generation.
        // The temporary index copy is released once staging completes.
        OverlayPassBins overlay_pass_bins, next_overlay_pass_bins;
        std::vector<std::uint32_t> staging_indices;
        CompactedTileMesh staging_compact;
        bool staging_dictionary = false, staging_data_ready = false;
        bool dictionary = false, next_dictionary = false;
        bool narrow_indices = false, next_narrow_indices = false;
        std::size_t bytes = 0, next_bytes = 0;
        std::uint64_t last_used = 0;
        std::uint64_t generation = 0, city_epoch = 0;
        std::uint32_t count = 0;
        bool active = false, ready = false, retained = false;
        AuthoredTileDraw draw_bindings{};
    };
    bool stage_building_detail(std::uint64_t key, const RoadRenderMesh& mesh, std::uint64_t city_epoch,
        std::size_t budget, BuildingDetailRenderData* prepared, GrowableMeshLayer layer,
        std::uint32_t baked_index_count = 0, bool loading = false);
    BuildingDetailPublication building_detail_publication_;
    // Only the active map is visited by colour/shadow passes. Camera LOD
    // swaps maps without rebuilding, allocating, or copying GPU geometry.
    std::unordered_map<std::uint64_t, BuildingDetailGpu> building_details_, alternate_building_details_;
    GrowableMeshLayer building_detail_layer_ = GrowableMeshLayer::NearDetails;
    bool building_detail_selection_dirty_ = true;
    std::uint64_t building_detail_uploaded_bytes_ = 0, building_detail_publications_ = 0;
    std::unordered_set<std::uint64_t> building_detail_capacity_rejections_;
    std::vector<std::uint64_t> selected_building_details_, retained_building_details_;
    std::vector<std::uint64_t> retained_mid_building_details_;
    std::uint64_t building_detail_revision_ = 0, building_detail_clock_ = 0,
        building_detail_generation_ = 1;
    UploadDeltaTracker authored_vertex_delta_, authored_index_delta_, authored_traffic_delta_,
        authored_glass_index_delta_;
    AuthoredUploadMetrics authored_upload_metrics_;
    bool full_authored_uploads_ = false;
    bool authored_culling_ = true;
    bool glass_range_cull_ = false;
    bool experimental_glass_blocks_ = true;
    bool experimental_glass_bulk_validation_ = true;
    bool experimental_glass_sort_cache_ = true;
    bool experimental_glass_collection_ = true;
    bool experimental_glass_indirect_ = false;
    GlassFarUnsortedMode glass_far_unsorted_mode_ = GlassFarUnsortedMode::automatic;
    double experimental_glass_far_pixels_ = 12.0;
    std::size_t glass_indirect_max_bytes_ = 32U * 1024U * 1024U;
    Microsoft::WRL::ComPtr<ID3D12CommandSignature> glass_indirect_signature_;
    std::unique_ptr<Dx12Buffer> glass_indirect_uploads_[frame_count];
    bool dynamic_resolution_enabled_ = true;
    bool dynamic_shadow_cascade_limit_ = true;
    bool partial_shadow_copy_ = true;
    bool actor_glass_slice_ = true;
    std::vector<MeshVisibilityRange> authored_visibility_ranges_;
    std::vector<MeshVisibilityRange> authored_smoke_ranges_;
    SpatialMeshCache authored_spatial_cache_;
    StableSpatialIndices authored_stable_indices_;
    bool stable_authored_indices_ = true;
    bool full_spatial_rebuilds_ = false;
    bool shadow_cache_enabled_ = true;
    bool experimental_raster_shadow_copy_ = false;
    bool experimental_static_shadow_bind_ = true;
    bool experimental_visible_water_ = true;
    bool experimental_water_range_cull_ = false;
    bool experimental_specialized_terrain_ = true;
    bool experimental_water_predication_ = true;
    bool experimental_perspective_temporal_ = true;
    bool overlay_pass_range_bypass_ = false;
    bool opaque_buildings_first_ = true;
    bool local_lamp_tiling_ = true;
    bool capture_lamp_enabled_ = false;
    std::array<double, 3> capture_lamp_position_{};
    struct RoadLamp {
        StreetLampEmitter emitter;
        RoadRenderPageId page;
        CorridorRenderLod lod;
    };
    std::unordered_map<std::pair<int,int>, std::vector<RoadLamp>, SpatialTileKeyHash> street_lamp_grid_;
    bool street_lamp_grid_dirty_ = true;
    bool vehicle_headlights_enabled_ = true, street_light_colours_enabled_ = true;
    std::size_t vehicle_headlight_count_ = 0U;
    std::array<std::vector<std::uint64_t>, shadow_cascade_count_> shadow_cache_keys_;
    std::array<RoadCamera, shadow_cascade_count_> rendered_shadow_cascade_cameras_{};
    std::array<bool, shadow_cascade_count_> rendered_shadow_cascade_valid_{};
    std::array<float, 3> rendered_shadow_sun_{};
    unsigned shadow_stagger_cursor_ = 0U;
    std::array<std::vector<std::uint64_t>, shadow_cascade_count_> shadow_key_scratch_;
    std::array<std::array<std::size_t,5>,shadow_cascade_count_> shadow_key_segment_ends_{};
    struct ShadowTileSnapshot {
        std::uint64_t key = 0;
        std::array<float,3> minimum{}, maximum{};
        std::vector<std::uint64_t> signature;
    };
    struct AuthoredShadowDependencies {
        std::uint64_t publication = UINT64_MAX, revision = 0;
        std::array<float,20> camera{};
        float fade_scale = 0;
        bool enabled = false, cull = false;
        std::vector<std::uint64_t> key, scratch;
        std::vector<ShadowTileSnapshot> tiles;
    };
    std::array<AuthoredShadowDependencies,shadow_cascade_count_> authored_shadow_dependencies_;
    struct DetailShadowDependencies {
        std::uint64_t publication = UINT64_MAX, revision = 0;
        std::array<float, 20> camera{};
        float fade_scale = 0.F;
        bool draw = false, cull = false;
        std::vector<std::uint64_t> key, scratch;
    };
    std::array<DetailShadowDependencies, shadow_cascade_count_> detail_shadow_dependencies_;
    bool detail_shadow_dependency_cache_enabled_ = true;
    struct DetailFrameBatchCache {
        bool valid = false;
        std::uint64_t building_detail_revision = UINT64_MAX;
        std::uint64_t publication_epoch = UINT64_MAX;
        bool publication_ready = false;
        VisualDetailBand band = VisualDetailBand::Near;
        bool authored_culling = false;
        bool disaster_shaking = false;
        float optional_fade_scale = 0.F;
        std::uint32_t mv_pass_mask = 0U;
        UINT viewport_height = 0U;
        bool cinematic = false;
        double center_x = 0.0;
        double center_y = 0.0;
        std::size_t tile_count = 0U;
        std::array<float, 20> constants{};
        std::array<std::vector<AuthoredTileDraw>, 2> groups;
        std::vector<AuthoredTileDraw> ordered_args;
        std::vector<std::pair<bool, std::size_t>> ordered_runs;
        std::uint64_t triangles = 0;
        std::uint64_t draw_calls = 0;
    };
    DetailFrameBatchCache detail_opaque_batch_cache_;
    DetailFrameBatchCache detail_transparent_batch_cache_;
    std::array<std::vector<ShadowTileSnapshot>,shadow_cascade_count_> shadow_tile_snapshots_;
    std::array<std::array<std::size_t,2>,shadow_cascade_count_> shadow_tile_key_offsets_{};
    std::uint64_t active_road_pages_revision_ = 1U, active_terrain_pages_revision_ = 1U;
    std::uint64_t road_shadow_publication_ = 0U;
    std::chrono::steady_clock::time_point road_shadow_refresh_after_{};
    struct RoadShadowDependencies {
        std::uint64_t publication = 0, revision = 0;
        std::array<double, 3> footprint{};
        bool enabled = false;
        // pages were not enumerated for the last footprint (its cascade redrew for a
        // light change anyway); the next rebuild must treat them as changed.
        bool pages_stale = false;
        std::vector<std::array<std::uint64_t, 7>> pages;
    };
    std::array<RoadShadowDependencies, shadow_cascade_count_> road_shadow_dependencies_;
    std::vector<std::array<std::uint64_t, 7>> road_shadow_dependencies_scratch_;
    struct TerrainShadowDependencies {
        std::uint64_t publication = 0, revision = 0;
        std::array<double, 3> footprint{};
        bool enabled = false;
        std::vector<std::array<std::uint64_t, 8>> pages;
    };
    std::array<TerrainShadowDependencies, shadow_cascade_count_> terrain_shadow_dependencies_;
    std::vector<std::array<std::uint64_t, 8>> terrain_shadow_dependencies_scratch_;
    std::uint64_t terrain_shadow_coverage_publication_ = 0;
    std::array<double, 4> terrain_shadow_coverage_ready_bounds_{};
    bool terrain_shadow_coverage_enabled_ = false;
    bool terrain_shadow_coverage_unrestricted_ = false;
    bool terrain_shadow_coverage_no_overview_ = false;
    bool terrain_shadow_coverage_has_pages_ = false;
    std::vector<std::uint32_t> terrain_shadow_coverage_;
    std::uint64_t authored_visibility_revision_ = 0;
    Microsoft::WRL::ComPtr<ID3D12Resource> road_texture_array_;
    Microsoft::WRL::ComPtr<ID3D12Resource> forest_impostor_array_;
    Microsoft::WRL::ComPtr<ID3D12Resource> road_normal_map_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> road_texture_heap_;
    std::uint32_t road_texture_slices_ = 0;
    std::size_t road_texture_bytes_ = 0;
    std::unique_ptr<Dx12Buffer> preview_vertex_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> preview_index_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> preview_traffic_buffers_[frame_count];
    std::uint64_t preview_buffer_revisions_[frame_count]{};
    std::unique_ptr<Dx12Buffer> fire_vertex_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> fire_index_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> fire_traffic_buffers_[frame_count];
    std::uint64_t fire_buffer_revisions_[frame_count]{};
    std::vector<SelectedBuildingVisualEvent> selected_fire_events_;
    RoadRenderMesh pending_fire_;
    std::uint64_t fire_revision_ = 1;
    RoadRenderMesh pending_preview_;
    bool wind_hdr_v1_enabled_=false;
    bool wind_hdr_v1_diagnostics_=false;
    WindHdrV1Mesh pending_wind_hdr_v1_;
    WindHdrV1Metrics wind_hdr_v1_metrics_{};
    std::uint64_t wind_hdr_v1_revision_=1;
    std::uint64_t wind_hdr_v1_buffer_revisions_[frame_count]{};
    std::unique_ptr<Dx12Buffer> wind_hdr_v1_vertices_[frame_count];
    std::unique_ptr<Dx12Buffer> wind_hdr_v1_indices_[frame_count];
    std::unique_ptr<Dx12Buffer> wind_hdr_v1_traffic_[frame_count];
    std::unique_ptr<Dx12Buffer> wind_hdr_v1_emission_[frame_count];
    Microsoft::WRL::ComPtr<ID3D12PipelineState> wind_hdr_v1_pipeline_state_;
    void upload_wind_hdr_v1();
    void draw_wind_hdr_v1(bool shadow);
    std::uint64_t preview_revision_ = 1;
    float information_view_strength_ = 0.0F;
    float information_view_opacity_ = 1.0F;
    std::unique_ptr<Dx12Buffer> information_region_buffer_;
    InformationRegionMetrics information_region_metrics_;
    std::uint64_t information_region_revision_ = 0;
    bool information_region_valid_ = false;
    std::uint8_t preview_pass_mask_ = 0;
    WeatherState weather_ = WeatherState::Clear;
    float snow_cover_ = 0.0F;
    float environment_year_phase_ = .25F;
    bool seasonal_light_ = true;
    SmartColorFilterMode smart_color_filter_mode_ = SmartColorFilterMode::Standard;
    float water_animation_time_ = 0.0F;
    float smoke_animation_time_ = 0.0F;
    std::unique_ptr<Dx12Buffer> water_vertex_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> water_index_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> water_traffic_buffers_[frame_count];
    std::uint64_t water_buffer_revisions_[frame_count]{};
    RoadRenderMesh pending_water_;
    std::uint64_t water_revision_ = 1;
    std::unique_ptr<Dx12Buffer> disaster_water_vertex_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> disaster_water_index_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> disaster_water_traffic_buffers_[frame_count];
    std::uint64_t disaster_water_buffer_revisions_[frame_count]{};
    RoadRenderMesh pending_disaster_water_;
    std::uint64_t disaster_water_revision_ = 1;
    std::unique_ptr<Dx12Buffer> rail_vertex_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> rail_index_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> rail_glass_index_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> rail_traffic_buffers_[frame_count];
    std::uint64_t rail_buffer_revisions_[frame_count]{};
    RoadRenderMesh pending_rail_;
    std::vector<std::uint32_t> rail_texture_requests_;
    std::vector<std::uint32_t> rail_glass_indices_;
    std::uint64_t rail_revision_ = 1;
    std::vector<MeshVisibilityRange> rail_ranges_;
    std::uint64_t live_shadow_copies_=0,live_shadow_reuses_=0;
    std::array<bool,shadow_cascade_count_> live_shadow_valid_{};
    std::array<std::vector<std::uint64_t>,shadow_cascade_count_> live_shadow_keys_{};
    bool initial_rail_upload_timing_logged_ = false;
    std::unique_ptr<Dx12Buffer> rail_train_vertex_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> rail_train_index_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> rail_train_traffic_buffers_[frame_count];
    // Frame-slot fences protect these persistent staging buffers as well as
    // the device-local destinations. Large actors must not churn the 16 MiB
    // shared staging pool on every animation update.
    std::unique_ptr<Dx12Buffer> rail_train_vertex_staging_[frame_count];
    std::unique_ptr<Dx12Buffer> rail_train_index_staging_[frame_count];
    std::unique_ptr<Dx12Buffer> rail_train_traffic_staging_[frame_count];
    std::uint64_t rail_train_buffer_revisions_[frame_count]{};
    EmptyOverlayRetention rail_train_empty_retention_[frame_count];
    RoadRenderMesh pending_rail_train_;
    struct RoadActorBuffers {
        RoadRenderMesh pending;
        std::uint64_t revision = 1;
        float interpolation = 1.0F;
        bool interpolate = false;
        std::uint64_t topology_hash = 0U;
        std::uint64_t actor_identity_signature = 0U;
        std::uint64_t interpolation_from_revision = 0U;
        double interpolation_seconds = 0.05;
        std::uint64_t uploaded[frame_count]{};
        EmptyOverlayRetention empty_retention[frame_count];
        std::unique_ptr<Dx12Buffer> vertices[frame_count], indices[frame_count], traffic[frame_count];
        std::unique_ptr<Dx12Buffer> previous_vertices[frame_count];
        std::unique_ptr<Dx12Buffer> vertex_staging[frame_count], index_staging[frame_count], traffic_staging[frame_count];
    } road_actors_;
    ActorGeometryMonitor actor_geometry_monitor_;
    ActorGeometryContext actor_geometry_context_;
    std::size_t actor_geometry_patrol_key_=0;
    struct GpuRoadActorInstance {
        float position[3]; std::uint32_t yaw_basis;
        float previous_position[3]; std::uint32_t previous_yaw_basis;
        float tint[4];
        std::uint32_t stable_id[2]; std::uint32_t template_key; std::uint32_t gait_sines;
    };
    static_assert(sizeof(GpuRoadActorInstance) == 64U);
    struct RoadActorInstanceTemplate {
        std::shared_ptr<const RoadRenderMesh> geometry;
        ActorGeometryContext geometry_context;
        std::vector<GpuRoadActorInstance> pending_instances;
        // Immutable batches share one allocation across all newly seen templates.
        // Local indices address the sliced vertex/traffic views, not the batch.
        std::shared_ptr<Dx12Buffer> packed_geometry;
        std::uint64_t vertex_offset = 0U, index_offset = 0U, traffic_offset = 0U;
        std::uint32_t vertex_count = 0U;
        // Byte slices in the frame-slot arena: color stream then shadow cascades.
        std::size_t instance_offsets[frame_count][1U+shadow_cascade_count_]{};
        std::uint32_t visible_counts[frame_count][1U+shadow_cascade_count_]{};
        bool visible_has_transparent_tint[frame_count]{};
        std::uint32_t solid_shadow_counts[frame_count][shadow_cascade_count_]{};
        std::uint32_t index_count = 0U;
        std::uint32_t index_stride = sizeof(std::uint32_t);
        float bounds_radius = 0.25F;
        bool has_transparent_geometry = true;
        // Second index list in the same batch: only triangles that can pass
        // trueOverlayTransparency for an opaque-tint instance, original order.
        bool glass_slice = false;
        std::uint64_t glass_index_offset = 0U;
        std::uint32_t glass_index_count = 0U;
        // Omit triangles known to be vehicle glazing from the opaque pass.
        std::uint64_t opaque_index_offset = 0U;
        std::uint32_t opaque_index_count = 0U;
        bool stock_vertex_compatible = false;
        bool stock_shadow_compatible = false;
        bool solid_vehicle_shadow = false;
        float minimum_shadow_alpha = 1.0F;
        float maximum_source_alpha = 0.0F;
        bool upload_queued = false;
    };
    struct PreparedActorTemplateBatch {
        std::vector<std::size_t> keys;
        std::vector<RoadActorInstanceTemplate> templates;
        std::vector<std::byte> bytes;
        std::shared_ptr<Dx12Buffer> buffer;
        std::size_t progress = 0;
    };
    std::future<std::vector<PreparedActorTemplateBatch>> actor_template_preparation_;
    std::vector<PreparedActorTemplateBatch> actor_template_uploads_;
    std::size_t actor_template_upload_cursor_ = 0;
    std::uint64_t actor_template_transferred_bytes_ = 0, actor_template_publications_ = 0;
    jobs::JobSystem actor_template_jobs_{1U};
    void stage_actor_templates();
    // Catalogue size grows with steering/LOD variants. Keep the fixed-size
    // storage on the heap: nested renderer lifetimes otherwise exhaust the
    // default Windows thread stack before the second renderer initializes.
    std::vector<RoadActorInstanceTemplate> road_actor_instance_templates_ =
        std::vector<RoadActorInstanceTemplate>(road_actor_template_count);
    // Only the fence-complete slot is rewritten or grown. Power-of-two capacity
    // is bounded by twice its peak population; no per-template/pass allocations.
    std::unique_ptr<Dx12Buffer> road_actor_instance_arenas_[frame_count];
    std::vector<GpuRoadActorInstance> road_actor_instance_scratch_;
    bool vehicle_order_v1_enabled_ = false;
    bool vehicle_order_v1_trace_ = false;
    // Last visited batch only; capture diagnostics enumerate all visited batches.
    VehicleOrderV1Metrics vehicle_order_v1_metrics_{};
    struct VehicleOrderV1BatchReport {
        std::uint32_t template_key=0,participants=0;
        VehicleOrderV1Metrics metrics;
    };
    std::vector<VehicleOrderV1BatchReport> vehicle_order_v1_batch_reports_;
    std::uint64_t vehicle_order_v1_batches_seen_=0,vehicle_order_v1_batches_changed_=0;
    std::vector<std::size_t> vehicle_order_v1_schedule_;
    struct VehicleOrderV1LocalBounds {
        std::shared_ptr<const RoadRenderMesh> source;
        bool valid=false;
        std::array<double,3> minimum{},maximum{};
    };
    std::vector<VehicleOrderV1LocalBounds> vehicle_order_v1_local_bounds_ =
        std::vector<VehicleOrderV1LocalBounds>(road_actor_template_count);
    void prepare_vehicle_order_v1(const std::array<float,20>& camera, VehicleOrderV1Reason externalReason, std::uint32_t template_key);
    std::uint64_t road_actor_instance_revision_ = 1U;
    float road_actor_instance_interpolation_ = 1.0F;
    double road_actor_instance_interpolation_seconds_ = 0.05;
    float junction_signal_time_seconds_ = 0.0F;
    std::uint64_t road_actor_publications_ = 0U;
    std::uint64_t road_actor_interpolation_eligible_ = 0U;
    RoadRenderMesh pending_props_;
    struct RegionalTransportBatch {
        RoadRenderMesh pending;
        std::vector<std::uint32_t> texture_ids;
        MeshVisibilityRange bounds{};
        std::uint64_t revision = 1, uploaded_revision = 0;
        std::unique_ptr<Dx12Buffer> vertices, indices, traffic;
    };
    RegionalTransportBatch regional_transport_static_, regional_transport_vehicles_;
    OverlayPassBins props_pass_bins_, debris_pass_bins_;
    std::vector<MeshVisibilityRange> props_colour_ranges_, debris_colour_ranges_;
    MeshVisibilityRange props_bounds_{}, debris_bounds_{};
    std::uint64_t props_revision_ = 1;
    std::uint64_t props_buffer_revisions_[frame_count]{};
    std::unique_ptr<Dx12Buffer> props_vertex_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> props_index_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> props_traffic_buffers_[frame_count];
    RoadRenderMesh pending_debris_;
    std::array<float, 5> disaster_shake_{};
    std::array<float, 6> disaster_wave_{};
    std::array<float, 5> disaster_explosion_{};
    std::uint64_t debris_revision_ = 1;
    std::uint64_t debris_buffer_revisions_[frame_count]{};
    std::unique_ptr<Dx12Buffer> debris_vertex_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> debris_index_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> debris_traffic_buffers_[frame_count];
    std::uint64_t rail_train_revision_ = 1;
    std::unique_ptr<Dx12Buffer> ui_vertex_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> ui_index_buffers_[frame_count];
    std::uint64_t ui_buffer_revisions_[frame_count]{};
    Microsoft::WRL::ComPtr<ID3D12Resource> ui_font_texture_;
    Microsoft::WRL::ComPtr<ID3D12Resource> ui_icon_texture_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> ui_texture_heap_;
    Microsoft::WRL::ComPtr<ID3D12Resource> ui_rgba_texture_;
    std::uint64_t ui_rgba_generation_ = 0;
    NativeGlassSnapshot retained_ui_glass_{};
    void upload_ui_rgba_atlas(const ui::UiRgbaAtlas& atlas);
    std::uint32_t ui_srv_descriptor_size_ = 0U;
    std::uint64_t ui_font_generation_ = 0U;
    std::uint64_t ui_icon_content_hash_ = 0U;
    std::size_t ui_icon_atlas_bytes_ = 0U;
    std::uint32_t ui_icon_atlas_pages_ = 0U;
    ui::PlayerUiMesh pending_ui_;
    std::uint64_t ui_revision_ = 1;
    Microsoft::WRL::ComPtr<ID3D12QueryHeap> timestamp_query_heap_;
    Microsoft::WRL::ComPtr<ID3D12Resource> timestamp_readback_;
    Microsoft::WRL::ComPtr<ID3D12Resource> render_targets_[frame_count];
    Microsoft::WRL::ComPtr<ID3D12CommandAllocator> command_allocators_[frame_count];
    std::uint64_t fence_values_[frame_count]{};
    HANDLE fence_event_ = nullptr;
    HWND window_ = nullptr;
    rhi::Extent2D extent_{};
    rhi::Extent2D scene_extent_{};
    void update_scene_resolution();
    std::uint32_t frame_index_ = 0;
    std::uint64_t next_fence_value_ = 1;
    std::uint32_t rtv_descriptor_size_ = 0;
    std::uint64_t timestamp_frequency_ = 0;
    std::uint64_t last_resolved_gpu_end_ = 0;
    std::array<std::uint64_t, frame_count> submit_gpu_clock_{};
    bool timestamp_pending_[frame_count]{};
    bool native_glass_timing_enabled_=false;
    std::array<NativeGlassGpuTiming,frame_count> native_glass_timestamp_tags_{};
    std::optional<NativeGlassGpuTiming> native_glass_resolved_timing_;
    bool initialized_ = false;
    bool vsync_ = true;
    bool underground_view_ = false;
    bool tearing_supported_ = false;
    double draw_distance_scale_ = 1.0;
    VisualTuningValues visual_tuning_{};
    VisualGpuBudgetController gpu_budget_controller_{};
    DynamicResolutionController dynamic_resolution_{};
    unsigned adaptive_frame_rate_limit_ = 60U;
    bool adaptive_loading_ = false;
    std::uint32_t visual_quality_ = 1U;
    bool cinematic_ = false;
    bool cinematic_lens_ = false;
    float time_of_day_hours_ = 8.0F;
    float presentation_exposure_ = 1.0F;
    // Eye adaptation: smoothed exposure multiplier (see the post constants).
    float exposure_adaptation_ = 1.0F;
    std::chrono::steady_clock::time_point exposure_adaptation_time_{};
    bool exposure_adaptation_started_ = false;
    std::array<float,3> photo_effects_{};
    std::array<float,2> photo_cursor_{0.5F,0.5F};
    bool photo_autofocus_ = false;
    float photo_sharp_range_ = 0.0F;
    bool gameplay_dof_ = false;
    bool horizon_haze_ = false;
    bool exact_flat_terrain_ = false;
    std::array<float,2> horizon_city_size_{};
    std::unique_ptr<Dx12Buffer> post_constant_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> post_dlaa_constant_buffers_[frame_count];
    std::vector<StreetLampEmitter> legacy_lamp_positions_;
    bool shadow_sun_active_ = true;
    std::uint32_t index_count_ = 0;
    RoadCamera camera_{};
    MetroZoomBand stable_metro_band_ = MetroZoomBand::Close;
    VisualDetailBand stable_visual_detail_band_ = VisualDetailBand::UltraNear;
    terrain::TerrainFixture terrain_fixture_ = terrain::TerrainFixture::Rolling;
    std::uint64_t terrain_seed_ = 0;
    float terrain_water_level_ = 0.0F;
    bool terrain_owns_water_surface_ = false;
    std::uint32_t terrain_generator_version_ = terrain::terrain_generator_current_version;
    // Standing-water fixtures define every height <= water_level as water.
    // Resident water pages exist only near the camera and the landscape
    // fallback samples 2.7 km cells, so a sea-level surface beneath the pages
    // keeps the sea continuous at every distance (METROPLEX_SEA_PLANE=0 off).
    bool sea_plane_enabled_ = true;
    std::unique_ptr<Dx12Buffer> sea_plane_vertices_, sea_plane_indices_, sea_plane_traffic_;
    std::uint32_t sea_plane_index_count_ = 0U;
    float sea_plane_level_ = std::numeric_limits<float>::quiet_NaN();
    terrain::TerrainFixture sea_plane_fixture_ = terrain::TerrainFixture::Flat;
    void ensure_sea_plane();
    terrain::TerrainMaterialDebugMode terrain_debug_mode_ = terrain::TerrainMaterialDebugMode::None;
    TerrainVisualizationMode terrain_visualization_mode_ = TerrainVisualizationMode::None;
    FrameMetrics frame_metrics_{};
    VegetationVisibilityMetrics vegetation_visibility_metrics_{};
    bool pending_frame_capture_scene_only_ = false;
    std::optional<std::filesystem::path> pending_frame_capture_;
    std::optional<FrameCaptureResult> completed_frame_capture_;
    std::optional<std::array<float, 2U>> capture_jitter_;
    std::array<float, 2U> capture_rotation_{{1.0F, 0.0F}};
    std::array<float, 2U> capture_lens_{{0.0F, 0.0F}};
    float capture_focus_distance_ = 0.0F;
    bool accumulation_active_ = false;
    bool accumulation_sample_pending_ = false;
    std::vector<float> accumulation_sum_;
    std::uint32_t accumulation_width_ = 0U;
    std::uint32_t accumulation_height_ = 0U;
    std::uint64_t accumulation_samples_ = 0U;
    std::uint32_t accumulation_restarts_ = 0U;
    std::uint64_t frame_serial_ = 0;
    std::uint64_t prewarm_reservation_frame_serial_ = std::numeric_limits<std::uint64_t>::max();
    [[nodiscard]] BuildingDetailDrawIntent compute_building_detail_draw_intent(
        const RoadCamera&, std::uint32_t, std::uint32_t) const noexcept;
    void begin_prewarm_frame();
    std::size_t prewarm_memory_limit_ = 512U * 1024U * 1024U;
    std::uint64_t prewarm_budget_query_frame_ = std::numeric_limits<std::uint64_t>::max();
    std::size_t prewarm_reserved_bytes_this_frame_ = 0U;
    std::size_t prewarm_default_allocations_this_frame_ = 0U;
    std::size_t prewarm_upload_creations_this_frame_ = 0U;
    std::size_t prewarm_external_resource_creations_this_frame_ = 0U;
    std::size_t resource_creations_after_last_frame_ = 0U;
    std::uint64_t prewarm_capacity_rejections_ = 0U;
    std::string adapter_name_;
    std::string adapter_driver_version_;
    std::uint32_t adapter_vendor_id_ = 0;
    std::uint32_t adapter_device_id_ = 0;
    std::uint64_t adapter_dedicated_video_memory_ = 0;
    ResourceCategory resource_category_ = ResourceCategory::Other;
    std::vector<PendingDefaultCopy> pending_default_copies_;
    std::vector<std::unique_ptr<Dx12Buffer>> pending_default_staging_;
    // Pending copy count per destination, so every ordinary upload does not
    // scan the whole queue for work it would supersede.
    std::unordered_map<ID3D12Resource*, std::size_t> pending_default_destinations_;
    std::array<std::vector<std::unique_ptr<Dx12Buffer>>, frame_count> in_flight_default_staging_{};
    struct RetiredDefaultBuffer {
        std::uint64_t fence_value = 0;
        std::unique_ptr<Dx12Buffer> buffer;
    };
    std::vector<RetiredDefaultBuffer> retired_default_buffers_;
    std::vector<std::unique_ptr<Dx12Buffer>> reusable_default_buffers_;
    std::vector<std::unique_ptr<Dx12Buffer>> reusable_upload_buffers_;
    std::unordered_map<ID3D12Resource*, UINT64> default_resident_;
    UINT64 default_resident_bytes_ = 0;
    std::size_t device_recovery_count_ = 0U;
};

} // namespace metroplex::graphics::dx12

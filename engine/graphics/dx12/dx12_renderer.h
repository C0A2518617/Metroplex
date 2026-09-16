#pragma once

#include "engine/graphics/rhi/rhi.h"
#include "engine/graphics/upload_delta.h"
#include "engine/graphics/mesh_visibility.h"
#include "engine/graphics/fallback_building_mesh.h"
#include "engine/graphics/road_render.h"
#include "engine/graphics/metro_view.h"
#include "engine/graphics/residential_buildings.h"
#include "engine/graphics/static_instances.h"
#include "engine/graphics/terrain_render.h"
#include "engine/graphics/weather_visual.h"
#include "engine/terrain/terrain_material.h"
#include "engine/ui/player_ui_render.h"

#include <Windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <cstdint>
#include <cmath>
#include <filesystem>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <array>

namespace metroplex::graphics::dx12 {

class Dx12Buffer final : public rhi::Buffer {
public:
    Dx12Buffer(ID3D12Device* device, const rhi::BufferDesc& description, std::span<const std::byte> initial_data);
    ~Dx12Buffer() override = default;

    [[nodiscard]] std::uint64_t size_bytes() const noexcept override { return size_bytes_; }
    [[nodiscard]] ID3D12Resource* native_resource() const noexcept { return resource_.Get(); }
    [[nodiscard]] bool cpu_visible() const noexcept { return cpu_visible_; }
    [[nodiscard]] D3D12_VERTEX_BUFFER_VIEW vertex_buffer_view(std::uint32_t stride_bytes) const noexcept;
    [[nodiscard]] D3D12_INDEX_BUFFER_VIEW index_buffer_view() const noexcept;
    void update(std::span<const std::byte> data);
    void mark_updated();
    [[nodiscard]] std::uint64_t revision() const { return revision_; }

private:
    Microsoft::WRL::ComPtr<ID3D12Resource> resource_;
    std::uint64_t size_bytes_ = 0;
    bool cpu_visible_ = false;
    std::uint64_t revision_ = 0;
};

class Dx12Renderer final : public rhi::RenderDevice {
public:
    static constexpr std::uint32_t frame_count = 2;
    static constexpr std::uint32_t timestamps_per_frame = 14;

    Dx12Renderer() = default;
    ~Dx12Renderer() override;

    Dx12Renderer(const Dx12Renderer&) = delete;
    Dx12Renderer& operator=(const Dx12Renderer&) = delete;

    void initialize(HWND window, std::uint32_t width, std::uint32_t height);
    void shutdown() noexcept;
    void render_frame();
    [[nodiscard]] bool verify_resource_pool_accounting() const noexcept;

    struct FrameCaptureResult {
        bool success = false;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        std::uint64_t frame_serial = 0;
        std::uint64_t pixel_hash = 0;
        std::uint64_t non_ui_pixel_hash = 0;
        std::string error;
    };

    // Captures the next rendered swapchain backbuffer. The renderer copies one
    // image immediately before UI submission for the non-UI hash and the final
    // image after UI submission for the BMP. Capture is synchronous by design;
    // callers can use FrameMetrics::frame_capture_* to keep it out of normal
    // frame-time accounting while retaining a separate diagnostic record.
    [[nodiscard]] bool request_frame_capture(const std::filesystem::path& path);
    [[nodiscard]] std::optional<FrameCaptureResult> take_frame_capture_result();
    [[nodiscard]] std::uint64_t frame_serial() const noexcept { return frame_serial_; }
    void set_road_mesh(const RoadRenderMesh& mesh);
    void update_road_pages(std::span<const RoadRenderPage* const> pages);
    [[nodiscard]] bool stage_road_lod(CorridorRenderLod lod,
        std::span<const RoadRenderPage* const> pages,
        std::size_t upload_budget_bytes = 4U * 1024U * 1024U,
        std::size_t* uploaded_bytes = nullptr,
        bool* capacity_rejected = nullptr);
    // Activates a completed staged set. Staging the currently active LOD is a
    // valid full replacement used to recover from caller/renderer LOD drift.
    [[nodiscard]] bool activate_staged_road_lod(CorridorRenderLod lod);
    void reset_road_lod(CorridorRenderLod lod) noexcept;
    void invalidate_staged_road_lod_traffic(CorridorRenderLod lod) noexcept;
    void cancel_staged_road_lods() noexcept;
    // Budgeted replacement keeps the old complete layout drawable until every
    // desired page is ready. Zero preserves synchronous callers. False retries
    // next frame; no pointers into the caller's CPU pages are retained.
    bool update_terrain_pages(std::span<const TerrainRenderPage* const> pages,
        std::size_t maximum_updates = 0);
    [[nodiscard]] std::size_t active_terrain_page_count() const noexcept { return terrain_pages_.size(); }
    [[nodiscard]] std::size_t staged_terrain_page_count() const noexcept { return staged_terrain_pages_.size(); }
    void update_water_pages(std::span<const WaterRenderPage* const> pages);
    void update_building_pages(
        std::span<const BuildingVisualPage> pages,
        const BuildingAssetCatalog& assets);
    void set_water_mesh(const RoadRenderMesh& mesh);
    // Static rail topology/station geometry and moving train geometry have
    // separate revisions.  The latter is a small persistent upload-buffer
    // overlay updated at the fixed vehicle cadence.
    void set_rail_mesh(const RoadRenderMesh& mesh);
    void set_rail_mesh(RoadRenderMesh&& mesh);
    void set_rail_train_mesh(const RoadRenderMesh& mesh);
    void set_rail_train_mesh(RoadRenderMesh&& mesh);
    void set_placed_props_mesh(RoadRenderMesh mesh) {
        pending_props_ = std::move(mesh); ++props_revision_;
    }
    // Authored growable buildings are static world geometry. Keeping them out
    // of the cursor/overlay preview prevents a full-city CPU copy and upload
    // whenever the pointer moves.
    void set_authored_building_mesh(const RoadRenderMesh& mesh);
    void clear_building_details();
    // Begin a transactional detail refresh. Complete old tiles stay drawable
    // until their replacement has uploaded all three buffers.
    void refresh_building_details() noexcept;
    void select_building_details(std::span<const std::uint64_t> keys);
    [[nodiscard]] bool has_building_detail(std::uint64_t key) const;
    // Upload at most budget bytes; the tile is drawable only after ALL buffers
    // have been queued. The renderer's normal fence retirement owns eviction.
    bool stage_building_detail(std::uint64_t key, const RoadRenderMesh& mesh,
        std::size_t budget = 2U * 1024U * 1024U);
    void set_preview_mesh(const RoadRenderMesh& mesh);
    void set_player_ui_mesh(const ui::PlayerUiMesh& mesh);
    void update_metro_ground_fallback(const MetroOverviewMesh& overview);
    void update_metro_overview(const MetroOverviewMesh& overview);
    [[nodiscard]] bool stage_metro_overview(const MetroOverviewMesh& overview,
        std::size_t upload_budget_bytes = 4U * 1024U * 1024U,
        bool* capacity_rejected = nullptr,
        std::size_t* uploaded_bytes = nullptr);
    [[nodiscard]] bool activate_staged_metro_overview(std::uint64_t content_hash);
    void cancel_staged_metro_overview() noexcept;
    [[nodiscard]] std::size_t prewarm_memory_limit() const noexcept { return prewarm_memory_limit_; }
    void set_camera(const RoadCamera& camera) noexcept { camera_ = camera; }
    void set_underground_view(bool enabled) noexcept { underground_view_ = enabled; }
    void set_terrain_material(terrain::TerrainFixture fixture, std::uint64_t seed, float water_level,
        terrain::TerrainMaterialDebugMode debug = terrain::TerrainMaterialDebugMode::None) noexcept {
        terrain_fixture_ = fixture;
        terrain_seed_ = seed;
        terrain_water_level_ = water_level;
        terrain_debug_mode_ = debug;
    }
    void set_vsync(bool enabled) noexcept { vsync_ = enabled; }
    void set_shadow_cache(bool enabled) noexcept { shadow_cache_enabled_ = enabled; }
    void set_stable_authored_indices(bool enabled) noexcept { stable_authored_indices_ = enabled; }
    void set_full_spatial_rebuilds(bool enabled) noexcept { full_spatial_rebuilds_ = enabled; }
    void set_authored_culling(bool enabled) noexcept { authored_culling_ = enabled; }
    void set_full_authored_uploads(bool enabled) noexcept { full_authored_uploads_ = enabled; }
    struct AuthoredUploadMetrics { std::uint64_t requested = 0, transferred = 0, updates = 0, spatial_reused = 0, spatial_rebuilt = 0; double spatial_ms = 0; std::uint64_t shadow_reused = 0, shadow_rendered = 0; };
    [[nodiscard]] const AuthoredUploadMetrics& authored_upload_metrics() const { return authored_upload_metrics_; }
    // Explicit test-only readback, after rendering; never part of normal frames.
    [[nodiscard]] bool verify_authored_uploads();
    [[nodiscard]] bool verify_staged_metro_uploads(const MetroOverviewMesh& overview);
    void set_draw_distance_scale(double scale) noexcept {
        draw_distance_scale_ = scale < 0.5 ? 0.5 : (scale > 2.0 ? 2.0 : scale);
    }
    void set_visual_quality(std::uint32_t quality) noexcept {
        const auto clamped = quality > 2U ? 2U : quality;
        if (clamped != visual_quality_ || cinematic_ != (quality == 3U)) temporal_history_valid_ = false;
        cinematic_ = quality == 3U;
        visual_quality_ = clamped;
    }
    void set_cinematic_lens(bool enabled) noexcept { cinematic_lens_ = enabled; }
    void set_time_of_day(float hour) noexcept {
        time_of_day_hours_ = std::isfinite(hour) ? hour : 8.0F;
    }
    void set_animation_time(double seconds) noexcept {
        water_animation_time_ = std::isfinite(seconds) ? static_cast<float>(seconds) : 0.0F;
    }
    void set_smoke_animation_time(double seconds) noexcept {
        smoke_animation_time_=std::isfinite(seconds)?static_cast<float>(seconds):0.0F;
    }
    void set_presentation_exposure(float exposure) noexcept {
        presentation_exposure_ = std::clamp(exposure, 0.75F, 1.25F);
    }
    void set_information_view_strength(float strength) noexcept {
        information_view_strength_ = std::clamp(strength, 0.0F, 1.0F);
    }
    void set_photo_effects(std::array<float,3> parameters) noexcept { photo_effects_ = parameters; }
    void set_photo_lens(std::array<float,2> cursor, bool autofocus, float sharp_range) noexcept {
        photo_cursor_ = cursor; photo_autofocus_ = autofocus; photo_sharp_range_ = sharp_range;
    }
    void set_horizon_haze(bool enabled, float width = 0, float depth = 0) noexcept {
        horizon_haze_ = enabled; horizon_city_size_ = {width,depth};
    }
    void set_exact_flat_terrain(bool enabled) noexcept { exact_flat_terrain_ = enabled; }
    void set_weather(WeatherState weather) noexcept {
        if (weather_ != weather) temporal_history_valid_ = false;
        weather_ = weather;
    }
    [[nodiscard]] WeatherState weather() const noexcept { return weather_; }
    void begin_resource_uploads() noexcept {
        frame_metrics_.last_upload_bytes = 0U;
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
    [[nodiscard]] std::string_view backend_name() const noexcept override { return "DirectX 12"; }

    struct FrameMetrics {
        double cpu_submission_ms = 0.0;
        double gpu_frame_ms = 0.0;
        std::size_t draw_calls = 0;
        std::size_t triangles = 0;
        // Stable pre-UI workload used by the HUD and capture metadata. UI text
        // geometry must not recursively change the number it is displaying.
        std::size_t scene_draw_calls = 0;
        std::size_t scene_triangles = 0;
        std::size_t instances = 0;
        std::size_t rebuild_count = 0;
        std::size_t visible_pages = 0;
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
        std::array<std::size_t, 3> building_lod_counts{};
        std::size_t visible_attachments = 0;
        std::size_t resident_building_textures = 0;
        std::size_t building_texture_bytes = 0;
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
        double terrain_install_ms = 0.0;
        double water_install_ms = 0.0;
        double resource_creation_ms = 0.0;
        double ui_gpu_ms = 0.0;
        // Shadow, terrain/roads, buildings, water, post-process, native UI.
        std::array<double, 6> gpu_phase_ms{};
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
    void write_scene_sampling_descriptors();
    void create_depth_buffer();
    void create_shadow_resources();
    void create_post_process_resources();
    void create_post_process_pipeline();
    void upload_ui_font_atlas(const ui::UiFontAtlas& atlas);
    void upload_ui_icon_atlas(const ui::UiIconAtlas& atlas);
    void release_render_targets() noexcept;
    void release_post_process_resources() noexcept;
    void wait_for_frame(std::uint32_t frame);
    void read_gpu_timestamp(std::uint32_t frame);
    void retire_default_buffer(std::unique_ptr<Dx12Buffer>& buffer);
    void collect_retired_default_buffers();
    void replace_default_buffer(std::unique_ptr<Dx12Buffer>& slot, std::size_t capacity);
    void cancel_pending_default_uploads(ID3D12Resource* destination);
    void queue_default_upload(Dx12Buffer& dest, std::span<const std::byte> data,
        std::size_t destination_offset = 0U, bool preserve_pending = false);
    void flush_default_uploads();
    void update_resource_pool_metrics() noexcept;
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

    struct PendingDefaultCopy {
        ID3D12Resource* destination = nullptr;
        ID3D12Resource* source = nullptr;
        UINT64 bytes = 0;
        UINT64 destination_offset = 0;
        UINT64 destination_capacity = 0;
    };

    Microsoft::WRL::ComPtr<IDXGIFactory7> factory_;
    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> command_queue_;
    Microsoft::WRL::ComPtr<IDXGISwapChain3> swapchain_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtv_heap_;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> command_list_;
    Microsoft::WRL::ComPtr<ID3D12Fence> fence_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_signature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> road_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> preview_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> water_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> overview_overlay_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> terrain_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> terrain_overview_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> terrain_detail_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> building_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> road_shadow_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> terrain_shadow_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> building_shadow_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> ui_root_signature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> ui_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> dsv_heap_;
    Microsoft::WRL::ComPtr<ID3D12Resource> depth_buffer_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> shadow_dsv_heap_;
    Microsoft::WRL::ComPtr<ID3D12Resource> shadow_map_;
    static constexpr std::uint32_t shadow_map_size_ = 2048U;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> post_process_root_signature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> ssao_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> temporal_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> bloom_extract_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> bloom_downsample_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> tone_map_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> photo_prepare_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> photo_bokeh_pipeline_state_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> post_process_rtv_heap_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> post_process_srv_heaps_[2];
    Microsoft::WRL::ComPtr<ID3D12Resource> hdr_scene_target_;
    Microsoft::WRL::ComPtr<ID3D12Resource> water_scene_copy_;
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
    std::uint32_t post_process_rtv_descriptor_size_ = 0U;
    std::uint32_t post_process_srv_descriptor_size_ = 0U;
    std::uint32_t dsv_descriptor_size_ = 0;
    std::unique_ptr<Dx12Buffer> vertex_buffer_;
    std::unique_ptr<Dx12Buffer> index_buffer_;
    std::unique_ptr<Dx12Buffer> traffic_buffer_;
    std::array<double, 6> cpu_phase_ms_{};
    struct GpuRoadPage {
        std::vector<std::array<float, 3>> lamp_positions;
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
    };
    std::unordered_map<RoadRenderPageId, GpuRoadPage, RoadRenderPageIdHash> road_pages_;
    std::array<std::unordered_map<RoadRenderPageId, GpuRoadPage, RoadRenderPageIdHash>, 3U>
        staged_road_pages_{};
    std::array<bool, 3U> staged_road_lod_has_allocated_{};
    CorridorRenderLod active_road_lod_ = CorridorRenderLod::Near;
    struct GpuTerrainPage {
        std::unique_ptr<Dx12Buffer> vertices;
        std::unique_ptr<Dx12Buffer> indices;
        std::unique_ptr<Dx12Buffer> visual_values;
        RoadRenderBounds bounds{};
        std::uint32_t index_count = 0;
        std::size_t used_bytes = 0;
        std::uint64_t source_version = 0;
        std::uint64_t geometry_version = 0;
        std::uint64_t visual_version = 0;
    };
    std::unordered_map<terrain::TerrainPageCoord, GpuTerrainPage, terrain::TerrainPageCoordHash> terrain_pages_;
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
        std::unique_ptr<Dx12Buffer> terrain_vertices;
        std::unique_ptr<Dx12Buffer> terrain_indices;
        std::unique_ptr<Dx12Buffer> terrain_visual;
        std::unique_ptr<Dx12Buffer> overlay_vertices;
        std::unique_ptr<Dx12Buffer> overlay_indices;
        std::unique_ptr<Dx12Buffer> overlay_traffic;
        RoadRenderBounds bounds{};
        std::uint32_t terrain_index_count = 0;
        std::uint32_t water_index_begin = 0;
        std::uint32_t overlay_index_count = 0;
        std::uint64_t content_hash = 0;
        std::uint64_t staging_content_hash = 0;
        std::array<std::size_t, 6U> staged_bytes{};
        std::vector<std::uint8_t> staging_traffic;
        std::size_t used_bytes = 0;
    };
    void upload_metro_overview(GpuMetroOverview& slot, const MetroOverviewMesh& overview);
    [[nodiscard]] bool verify_buffer_uploads(std::span<Dx12Buffer* const> buffers,
        std::span<const std::span<const std::byte>> expected);
    [[nodiscard]] bool staged_untracked_default_bytes(std::size_t& bytes) const noexcept;
    GpuMetroOverview metro_ground_fallback_;
    GpuMetroOverview metro_overview_;
    GpuMetroOverview staged_metro_overview_;
    struct GpuInstanceBatch {
        std::unique_ptr<Dx12Buffer> instances;
        RoadRenderBounds bounds{};
        std::size_t used_bytes = 0;
        std::uint32_t instance_count = 0;
        std::uint64_t content_hash = 0;
    };
    std::unordered_map<StaticInstanceBatchKey, GpuInstanceBatch, StaticInstanceBatchKeyHash> instance_batches_;
    std::unique_ptr<Dx12Buffer> building_vertex_buffer_;
    std::unique_ptr<Dx12Buffer> building_index_buffer_;
    std::vector<FallbackBuildingMeshPrototype> building_mesh_prototypes_;
    std::uint64_t building_mesh_catalog_hash_ = 0U;
    Microsoft::WRL::ComPtr<ID3D12Resource> building_texture_array_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> building_texture_heap_;
    std::uint32_t building_texture_slices_ = 0;
    std::size_t building_texture_bytes_ = 0;
    std::unique_ptr<Dx12Buffer> authored_building_vertex_buffer_;
    std::unique_ptr<Dx12Buffer> authored_building_index_buffer_;
    std::unique_ptr<Dx12Buffer> authored_building_traffic_buffer_;
    std::uint32_t authored_building_index_count_ = 0U;
    std::size_t authored_building_used_bytes_ = 0U;
    struct BuildingDetailGpu {
        std::unique_ptr<Dx12Buffer> vertices, indices, traffic;
        std::unique_ptr<Dx12Buffer> next_vertices, next_indices, next_traffic;
        std::array<std::size_t,3> progress{};
        std::vector<std::uint8_t> traffic_values;
        std::vector<MeshVisibilityRange> smoke_ranges;
        std::vector<MeshVisibilityRange> next_smoke_ranges;
        std::size_t bytes = 0, next_bytes = 0;
        std::uint64_t last_used = 0;
        std::uint64_t generation = 0;
        std::uint32_t count = 0;
        bool active = false, ready = false;
    };
    std::unordered_map<std::uint64_t, BuildingDetailGpu> building_details_;
    std::vector<std::uint64_t> selected_building_details_;
    std::uint64_t building_detail_revision_ = 0, building_detail_clock_ = 0,
        building_detail_generation_ = 1;
    UploadDeltaTracker authored_vertex_delta_, authored_index_delta_, authored_traffic_delta_;
    AuthoredUploadMetrics authored_upload_metrics_;
    bool full_authored_uploads_ = false;
    bool authored_culling_ = true;
    std::vector<MeshVisibilityRange> authored_visibility_ranges_;
    std::vector<MeshVisibilityRange> authored_smoke_ranges_;
    SpatialMeshCache authored_spatial_cache_;
    StableSpatialIndices authored_stable_indices_;
    bool stable_authored_indices_ = true;
    bool full_spatial_rebuilds_ = false;
    bool shadow_cache_enabled_ = true;
    std::vector<std::uint64_t> shadow_cache_key_;
    std::vector<std::uint64_t> shadow_key_scratch_;
    std::uint64_t authored_visibility_revision_ = 0;
    Microsoft::WRL::ComPtr<ID3D12Resource> road_texture_array_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> road_texture_heap_;
    std::uint32_t road_texture_slices_ = 0;
    std::size_t road_texture_bytes_ = 0;
    std::unique_ptr<Dx12Buffer> preview_vertex_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> preview_index_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> preview_traffic_buffers_[frame_count];
    std::uint64_t preview_buffer_revisions_[frame_count]{};
    RoadRenderMesh pending_preview_;
    std::uint64_t preview_revision_ = 1;
    float information_view_strength_ = 0.0F;
    WeatherState weather_ = WeatherState::Clear;
    float water_animation_time_ = 0.0F;
    float smoke_animation_time_ = 0.0F;
    std::unique_ptr<Dx12Buffer> water_vertex_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> water_index_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> water_traffic_buffers_[frame_count];
    std::uint64_t water_buffer_revisions_[frame_count]{};
    RoadRenderMesh pending_water_;
    std::uint64_t water_revision_ = 1;
    std::unique_ptr<Dx12Buffer> rail_vertex_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> rail_index_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> rail_traffic_buffers_[frame_count];
    std::uint64_t rail_buffer_revisions_[frame_count]{};
    RoadRenderMesh pending_rail_;
    std::uint64_t rail_revision_ = 1;
    std::unique_ptr<Dx12Buffer> rail_train_vertex_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> rail_train_index_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> rail_train_traffic_buffers_[frame_count];
    std::uint64_t rail_train_buffer_revisions_[frame_count]{};
    RoadRenderMesh pending_rail_train_;
    RoadRenderMesh pending_props_;
    std::uint64_t props_revision_ = 1;
    std::uint64_t props_buffer_revisions_[frame_count]{};
    std::unique_ptr<Dx12Buffer> props_vertex_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> props_index_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> props_traffic_buffers_[frame_count];
    std::uint64_t rail_train_revision_ = 1;
    std::unique_ptr<Dx12Buffer> ui_vertex_buffers_[frame_count];
    std::unique_ptr<Dx12Buffer> ui_index_buffers_[frame_count];
    std::uint64_t ui_buffer_revisions_[frame_count]{};
    Microsoft::WRL::ComPtr<ID3D12Resource> ui_font_texture_;
    Microsoft::WRL::ComPtr<ID3D12Resource> ui_icon_texture_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> ui_texture_heap_;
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
    std::uint32_t frame_index_ = 0;
    std::uint64_t next_fence_value_ = 1;
    std::uint32_t rtv_descriptor_size_ = 0;
    std::uint64_t timestamp_frequency_ = 0;
    bool timestamp_pending_[frame_count]{};
    bool initialized_ = false;
    bool vsync_ = true;
    bool underground_view_ = false;
    bool tearing_supported_ = false;
    double draw_distance_scale_ = 1.0;
    std::uint32_t visual_quality_ = 1U;
    bool cinematic_ = false;
    bool cinematic_lens_ = false;
    float time_of_day_hours_ = 8.0F;
    float presentation_exposure_ = 1.0F;
    std::array<float,3> photo_effects_{};
    std::array<float,2> photo_cursor_{0.5F,0.5F};
    bool photo_autofocus_ = false;
    float photo_sharp_range_ = 0.0F;
    bool horizon_haze_ = false;
    bool exact_flat_terrain_ = false;
    std::array<float,2> horizon_city_size_{};
    std::unique_ptr<Dx12Buffer> post_constant_buffers_[frame_count];
    std::vector<std::array<float, 3>> legacy_lamp_positions_;
    bool shadow_sun_active_ = true;
    std::uint32_t index_count_ = 0;
    RoadCamera camera_{};
    terrain::TerrainFixture terrain_fixture_ = terrain::TerrainFixture::Rolling;
    std::uint64_t terrain_seed_ = 0;
    float terrain_water_level_ = 0.0F;
    terrain::TerrainMaterialDebugMode terrain_debug_mode_ = terrain::TerrainMaterialDebugMode::None;
    FrameMetrics frame_metrics_{};
    std::optional<std::filesystem::path> pending_frame_capture_;
    std::optional<FrameCaptureResult> completed_frame_capture_;
    std::uint64_t frame_serial_ = 0;
    std::uint64_t prewarm_reservation_frame_serial_ = std::numeric_limits<std::uint64_t>::max();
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
};

} // namespace metroplex::graphics::dx12

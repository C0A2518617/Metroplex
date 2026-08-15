#pragma once

#include "engine/transport/road_geometry.h"
#include "engine/transport/road_network.h"

namespace metroplex::terrain { class TerrainHeightfield; }

#include <chrono>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace metroplex::graphics {

struct RoadRenderVertex {
    float position[3]{};
    float color[4]{};
    // Road-only procedural material coordinates. Other users of the shared
    // basic pipeline leave these zeroed and retain their semantic-byte color.
    float road_coordinates[2]{}; // lateral [-1, 1], longitudinal world metres
    std::uint32_t road_profile = 0; // 0 = not a road, otherwise profile + 1
    std::uint32_t road_flags = 0;
};

enum RoadRenderFlags : std::uint32_t {
    RoadRenderJunction = 1U << 0U,
};

// Road/Terrain height contract:
// - simulation/elevation profiles own the logical centreline height;
// - at-grade visible edges sample the authoritative render terrain beneath
//   each edge so cross-slopes do not bury or float the ribbon;
// - this small render-only separation plus the road-only raster bias owns
//   depth ordering without changing routing, construction, or save state.
inline constexpr double road_surface_render_offset = 0.035;
inline constexpr double road_junction_render_offset = 0.045;

struct RoadRenderMesh {
    std::vector<RoadRenderVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<std::uint8_t> structural_values;
    std::size_t bridge_deck_vertices = 0;
    std::size_t pier_count = 0;
    std::size_t tunnel_portal_count = 0;
};

struct RoadRenderMetrics {
    std::size_t segments = 0;
    std::size_t vertices = 0;
    std::size_t indices = 0;
    std::size_t draw_calls = 0;
    std::size_t upload_bytes = 0;
    std::size_t dirty_segments = 0;
    double cpu_mesh_build_ms = 0.0;
};

struct RoadRenderPageId {
    std::int32_t x = 0;
    std::int32_t y = 0;
    friend bool operator==(const RoadRenderPageId&, const RoadRenderPageId&) = default;
};

struct RoadRenderPageIdHash {
    [[nodiscard]] std::size_t operator()(RoadRenderPageId page) const noexcept;
};

struct RoadRenderBounds {
    double minimum_x = 0.0;
    double minimum_y = 0.0;
    double maximum_x = 0.0;
    double maximum_y = 0.0;
};

struct RoadRenderPage {
    RoadRenderPageId id{};
    RoadRenderBounds bounds{};
    RoadRenderMesh mesh;
    std::vector<std::uint8_t> traffic_values;
    std::vector<std::uint8_t> structural_values;
    std::size_t segment_count = 0;
    std::size_t allocated_bytes = 0;
    std::uint64_t geometry_revision = 0;
    std::uint64_t traffic_revision = 0;
};

struct RoadPagedRenderMetrics {
    std::size_t segments = 0;
    std::size_t pages = 0;
    std::size_t vertices = 0;
    std::size_t indices = 0;
    std::size_t draw_calls = 0;
    std::size_t dirty_segments = 0;
    std::size_t rebuilt_pages = 0;
    std::size_t geometry_upload_bytes = 0;
    std::size_t traffic_upload_bytes = 0;
    std::size_t changed_traffic_segments = 0;
    std::size_t dirty_traffic_pages = 0;
    std::size_t used_bytes = 0;
    std::size_t allocated_bytes = 0;
    std::size_t wasted_bytes = 0;
    double fragmentation_percent = 0.0;
    double segment_mesh_ms = 0.0;
    double page_rebuild_ms = 0.0;
    double total_update_ms = 0.0;
    double traffic_update_ms = 0.0;
    double traffic_conversion_ms = 0.0;
    double traffic_mapping_ms = 0.0;
    double traffic_dirty_detection_ms = 0.0;
    double traffic_packing_ms = 0.0;
    std::size_t bridge_deck_vertices = 0;
    std::size_t pier_count = 0;
    std::size_t tunnel_portal_count = 0;
};

struct RoadDebugColor {
    float r = 0.35f;
    float g = 0.65f;
    float b = 0.95f;
    float a = 1.0f;
};

[[nodiscard]] double road_visual_width(transport::RoadProfile profile) noexcept;
[[nodiscard]] std::uint32_t road_visual_profile_code(transport::RoadProfile profile) noexcept;
[[nodiscard]] RoadDebugColor road_traffic_color(double volume_capacity) noexcept;
[[nodiscard]] std::uint8_t road_traffic_class(double volume_capacity) noexcept;
[[nodiscard]] RoadRenderMesh build_road_segment_mesh(
    const transport::RoadNetworkSource& source,
    const transport::RoadSourceSegment& segment,
    const transport::RoadSegmentTrafficStats* traffic = nullptr,
    const terrain::TerrainHeightfield* terrain = nullptr);

class RoadRenderCache {
public:
    void set_terrain(const terrain::TerrainHeightfield* terrain) noexcept { terrain_ = terrain; }
    void mark_created(transport::RoadSegmentId segment);
    void mark_modified(transport::RoadSegmentId segment);
    void mark_removed(transport::RoadSegmentId segment);
    void mark_all_dirty(const transport::RoadNetworkSource& source);
    const RoadRenderMetrics& rebuild(
        const transport::RoadNetworkSource& source,
        const transport::RoadNetwork* traffic_network = nullptr);

    [[nodiscard]] const RoadRenderMesh& mesh() const noexcept { return combined_; }
    [[nodiscard]] const RoadRenderMetrics& metrics() const noexcept { return metrics_; }

private:
    std::unordered_map<transport::RoadSegmentId, RoadRenderMesh> segment_meshes_;
    std::unordered_set<transport::RoadSegmentId> dirty_;
    std::unordered_set<transport::RoadSegmentId> removed_;
    RoadRenderMesh combined_;
    RoadRenderMetrics metrics_{};
    const terrain::TerrainHeightfield* terrain_ = nullptr;
};

class RoadRenderPageCache {
public:
    explicit RoadRenderPageCache(double page_size = 64.0);
    void set_terrain(const terrain::TerrainHeightfield* terrain) noexcept { terrain_ = terrain; }

    void mark_created(transport::RoadSegmentId segment);
    void mark_modified(transport::RoadSegmentId segment);
    void mark_removed(transport::RoadSegmentId segment);
    void mark_all_dirty(const transport::RoadNetworkSource& source);
    const RoadPagedRenderMetrics& rebuild_geometry(const transport::RoadNetworkSource& source);
    const RoadPagedRenderMetrics& update_traffic(std::span<const transport::RoadSegmentTrafficStats> statistics);
    const RoadPagedRenderMetrics& invalidate_traffic(std::span<const transport::RoadSegmentId> segments);
    void set_selected(std::optional<transport::RoadSegmentId> segment);

    [[nodiscard]] std::span<const RoadRenderPage* const> pages() const noexcept { return page_views_; }
    [[nodiscard]] const RoadPagedRenderMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] double page_size() const noexcept { return page_size_; }

private:
    struct SegmentEntry {
        RoadRenderMesh mesh;
        RoadRenderPageId page{};
    };
    struct PageEntry {
        std::unordered_set<transport::RoadSegmentId> segments;
        std::unordered_map<transport::RoadSegmentId, std::pair<std::size_t, std::size_t>> vertex_ranges;
        RoadRenderPage page;
        bool dirty = false;
    };

    [[nodiscard]] RoadRenderPageId page_for_segment(
        const transport::RoadNetworkSource& source, const transport::RoadSourceSegment& segment) const noexcept;
    PageEntry& ensure_page(RoadRenderPageId id);
    void rebuild_page(PageEntry& page);
    void publish_pages();

    double page_size_ = 64.0;
    std::unordered_map<transport::RoadSegmentId, SegmentEntry> segment_entries_;
    std::unordered_map<transport::RoadSegmentId, std::uint8_t> traffic_classes_;
    std::unordered_map<RoadRenderPageId, PageEntry, RoadRenderPageIdHash> page_entries_;
    std::unordered_set<transport::RoadSegmentId> dirty_;
    std::unordered_set<transport::RoadSegmentId> removed_;
    std::vector<const RoadRenderPage*> page_views_;
    RoadPagedRenderMetrics metrics_{};
    std::optional<transport::RoadSegmentId> selected_;
    std::uint64_t next_revision_ = 1;
    const terrain::TerrainHeightfield* terrain_ = nullptr;
};

enum class CameraProjection : std::uint8_t { Perspective, Orthographic };

inline constexpr double road_camera_default_vertical_fov = 0.7330382858376184; // 42 degrees
inline constexpr double road_camera_minimum_pitch = 0.12;
// Keep the upper screen rays safely below the horizon. At the normal maximum
// metropolitan zoom this also keeps the complete rotated ground footprint,
// including its recenter margin, inside the 256 km overview surface.
inline constexpr double road_camera_maximum_pitch = 0.85;

struct RoadCamera {
    double center_x = 0.0;
    double center_y = 0.0;
    double world_height = 80.0;
    double yaw = 0.0;
    double pitch = 0.0;
    double distance = 80.0;
    double target_height = 0.0;
    CameraProjection projection = CameraProjection::Perspective;
    double vertical_fov = road_camera_default_vertical_fov;

    [[nodiscard]] std::array<double, 3> eye_position() const noexcept;
    [[nodiscard]] transport::RoadWorldPosition screen_to_world(
        double pixel_x, double pixel_y, std::uint32_t width, std::uint32_t height) const noexcept;
    [[nodiscard]] std::array<float, 16> clip_rows(double aspect) const noexcept;
    void screen_ray(double pixel_x, double pixel_y, std::uint32_t width, std::uint32_t height,
        double origin[3], double direction[3]) const noexcept;
};

[[nodiscard]] std::array<float, 20> camera_root_constants(const RoadCamera& camera, double aspect) noexcept;
void sanitize_camera(RoadCamera& camera, double minimum_world_height = 2.0, double maximum_world_height = 250000.0) noexcept;

[[nodiscard]] RoadRenderMesh road_mesh_to_clip(
    const RoadRenderMesh& world_mesh,
    const RoadCamera& camera,
    std::uint32_t width,
    std::uint32_t height);

[[nodiscard]] std::optional<transport::RoadSegmentId> pick_road_segment(
    const transport::RoadNetworkSource& source,
    transport::RoadWorldPosition position,
    double tolerance);

} // namespace metroplex::graphics

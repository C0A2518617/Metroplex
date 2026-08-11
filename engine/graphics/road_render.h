#pragma once

#include "engine/transport/road_geometry.h"
#include "engine/transport/road_network.h"

#include <chrono>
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
};

struct RoadRenderMesh {
    std::vector<RoadRenderVertex> vertices;
    std::vector<std::uint32_t> indices;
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

struct RoadDebugColor {
    float r = 0.35f;
    float g = 0.65f;
    float b = 0.95f;
    float a = 1.0f;
};

[[nodiscard]] double road_visual_width(transport::RoadProfile profile) noexcept;
[[nodiscard]] RoadDebugColor road_traffic_color(double volume_capacity) noexcept;
[[nodiscard]] RoadRenderMesh build_road_segment_mesh(
    const transport::RoadNetworkSource& source,
    const transport::RoadSourceSegment& segment,
    const transport::RoadSegmentTrafficStats* traffic = nullptr);

class RoadRenderCache {
public:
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
};

struct RoadCamera {
    double center_x = 0.0;
    double center_y = 0.0;
    double world_height = 80.0;

    [[nodiscard]] transport::RoadWorldPosition screen_to_world(
        double pixel_x, double pixel_y, std::uint32_t width, std::uint32_t height) const noexcept;
};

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

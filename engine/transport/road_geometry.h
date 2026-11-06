#pragma once

#include "engine/transport/road_network_source.h"

#include <cstdint>
#include <span>
#include <vector>

namespace metroplex::transport {

struct RoadGeometryConfig {
    double minimum_segment_length = 0.25;
    double node_snap_tolerance = 0.35;
    double segment_snap_tolerance = 0.35;
    double intersection_tolerance = 1.0e-7;
    double curve_tolerance = 0.05;
    std::uint32_t curve_max_depth = 10;
    bool operator==(const RoadGeometryConfig&) const = default;
};

[[nodiscard]] std::vector<RoadGeometryPoint> tessellate_curve(
    const RoadCubicBezier& curve,
    const RoadGeometryConfig& config = {});

[[nodiscard]] std::vector<RoadGeometryPoint> segment_centerline(
    const RoadSourceSegment& segment,
    RoadWorldPosition from,
    RoadWorldPosition to,
    const RoadGeometryConfig& config = {});

[[nodiscard]] double polyline_length(std::span<const RoadGeometryPoint> points) noexcept;

// Cubic vertical easing used by ramps. It preserves the requested endpoint
// elevations while making both ends tangent to a level road deck.
[[nodiscard]] double road_vertical_profile_blend(double t) noexcept;

} // namespace metroplex::transport

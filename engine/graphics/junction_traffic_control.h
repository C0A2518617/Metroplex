#pragma once

#include "engine/graphics/road_render.h"
#include "shaders/junction_signal_phase.h"

#include <cmath>
#include <cstdint>

namespace metroplex::graphics {

enum class JunctionVehicleAspect : std::uint8_t { Red, Amber, Green };

// The last 22 seconds are an exclusive pedestrian stage: eight seconds of
// new entries, six seconds flashing green and eight seconds red to clear.
// Flashing green never admits new entries. Already admitted
// actors retain their reservation until their complete body clears it.

[[nodiscard]] inline double junction_signal_offset(
    transport::RoadSourceNodeId node) noexcept {
    // Integer seconds remain exact in the GPU's single precision metadata.
    // This is a spatial offset, independent of worker scheduling and camera.
    return static_cast<double>((node * 17U) % 80U);
}

[[nodiscard]] inline double junction_signal_cycle_position(
    transport::RoadSourceNodeId node, double visual_time_seconds) noexcept {
    if (!std::isfinite(visual_time_seconds)) visual_time_seconds = 0.0;
    auto phase = std::fmod(visual_time_seconds, junction_signal_cycle_seconds);
    if (phase < 0.0) phase += junction_signal_cycle_seconds;
    // Match set_junction_signal_time_seconds and HLSL's float addition. Reduce
    // before conversion so long sessions retain subsecond blink precision.
    const float gpu_time = static_cast<float>(phase);
    return std::fmod(gpu_time + static_cast<float>(junction_signal_offset(node)),
        static_cast<float>(junction_signal_cycle_seconds));
}

[[nodiscard]] inline JunctionVehicleAspect junction_vehicle_aspect(
    transport::RoadSourceNodeId node, bool priority,
    double visual_time_seconds) noexcept {
    return static_cast<JunctionVehicleAspect>(junction_signal_vehicle_stage(
        junction_signal_cycle_position(node, visual_time_seconds), priority));
}

[[nodiscard]] inline bool junction_pedestrian_can_enter(
    transport::RoadSourceNodeId node, double visual_time_seconds) noexcept {
    return junction_signal_pedestrian_entry(
        junction_signal_cycle_position(node, visual_time_seconds));
}

using RoadJunctionTrafficApproach = RoadJunctionApproach;

struct RoadJunctionTrafficControl {
    transport::RoadSourceNodeId node_id = 0U;
    transport::RoadGeometryPoint center{};
    RoadJunctionControl control = RoadJunctionControl::Uncontrolled;
    std::vector<RoadJunctionTrafficApproach> approaches;
    std::vector<RoadJunctionLaneEndpoint> lane_endpoints;
    std::vector<RoadJunctionMovementDescriptor> movements;
};

// Compiles only approaches, stop/crossing anchors and lane connectors; avoids
// constructing render triangles, signs, poles, fences or sidewalk patches.
[[nodiscard]] RoadJunctionTrafficControl build_road_junction_traffic_control(
    const transport::RoadNetworkSource& source,
    const transport::RoadSourceNode& node,
    const RoadCorridorRuntimeMap* corridor_bindings = nullptr);

[[nodiscard]] inline const RoadJunctionTrafficApproach* find_junction_traffic_approach(
    const RoadJunctionTrafficControl& junction,
    transport::RoadSegmentId segment, bool at_from_node) noexcept {
    for (const auto& approach : junction.approaches)
        if (approach.segment_id == segment && approach.at_from_node == at_from_node)
            return &approach;
    return nullptr;
}

[[nodiscard]] inline bool junction_vehicle_can_enter(
    const RoadJunctionTrafficControl& junction,
    const RoadJunctionTrafficApproach& approach, double visual_time_seconds) noexcept {
    return junction.control != RoadJunctionControl::SignalizedPresentation ||
        junction_vehicle_aspect(junction.node_id, approach.priority,
            visual_time_seconds) == JunctionVehicleAspect::Green;
}

[[nodiscard]] inline bool junction_pedestrian_can_enter(
    const RoadJunctionTrafficControl& junction, double visual_time_seconds) noexcept {
    return junction.control != RoadJunctionControl::SignalizedPresentation ||
        junction_pedestrian_can_enter(junction.node_id, visual_time_seconds);
}

} // namespace metroplex::graphics

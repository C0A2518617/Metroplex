#pragma once

#include "engine/graphics/road_render.h"
#include "engine/transport/road_network_source.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <memory>

namespace metroplex::terrain { class TerrainHeightfield; }

namespace metroplex::graphics {

inline constexpr std::uint8_t road_activity_actor_visual_code = 50U;
inline constexpr std::uint8_t road_activity_flow_visual_code = 51U;
inline constexpr std::uint8_t road_activity_lamp_visual_code = 52U;
inline constexpr double road_activity_individual_fade_start_height = 320.0;
inline constexpr double road_activity_individual_fade_end_height = 900.0;
inline constexpr double road_activity_flow_fade_start_height = 420.0;
inline constexpr double road_activity_flow_fade_end_height = 900.0;

struct RoadActivityVisibility {
    double individual = 1.0;
    double flow = 0.0;
};

// Cross-fades individual representatives into a much cheaper aggregate flow
// ribbon. Both values are camera presentation only and never affect transport.
[[nodiscard]] RoadActivityVisibility road_activity_visibility_for_camera(
    double world_height) noexcept;

struct RoadActivityConfig {
    friend bool operator==(const RoadActivityConfig&, const RoadActivityConfig&) = default;
    // Bounded geometry/route reuse; false retains the reference path for A/B tests.
    bool cache_centerlines = true;
    std::size_t maximum_vehicles = 320U;
    std::size_t maximum_pedestrians = 192U;
    std::size_t maximum_flow_ribbons = 1024U;
    // Slightly above the combined default actor budget: enough origins to
    // fill it without paying to construct routes that cannot be drawn.
    std::size_t maximum_origin_segments = 640U;
    std::size_t maximum_route_legs = 8U;
    // Zero-flow playable fixtures may still request a bounded inhabited-city
    // presentation baseline before the first aggregate assignment cadence.
    // Ordinary simulation keeps the existing one-car/no-pedestrian minimum;
    // deterministic store captures can raise it without inventing transport
    // state or creating persistent agents.
    std::size_t minimum_vehicles_per_origin = 1U;
    std::size_t minimum_pedestrians_per_origin = 0U;
    double minimum_visible_flow = 0.25;
    // Candidate origin roads are queried beyond the guard bounds so a trip
    // that started offscreen can enter without being created by the camera.
    double origin_query_margin = 768.0;
    // Actors are alpha-faded only at the outer guard boundary. The application
    // keeps that boundary outside the visible ground footprint.
    double boundary_fade_distance = 96.0;
    double individual_visibility = 1.0;
    double flow_visibility = 0.0;
};

struct RoadActivityMetrics {
    std::size_t centerline_builds = 0U;
    std::size_t centerline_cache_hits = 0U;
    std::size_t route_builds = 0U, route_cache_hits = 0U, resident_routes = 0U;
    std::size_t resident_centerlines = 0U, centerline_bytes = 0U;
    std::size_t considered_segments = 0U;
    std::size_t represented_segments = 0U;
    std::size_t vehicle_count = 0U;
    std::size_t pedestrian_count = 0U;
    std::size_t candidate_vehicle_count = 0U;
    std::size_t candidate_pedestrian_count = 0U;
    // Presentation-only representatives rejected because their padded vehicle
    // footprints would occupy the same road space. The aggregate transport
    // simulation remains unchanged.
    std::size_t collision_rejected_vehicle_count = 0U;
    std::size_t multi_segment_trip_count = 0U;
    // Representatives currently following a rounded connector through a road
    // node. This is presentation-only, but guards against the old behaviour
    // where a complete car snapped sideways at the exact junction centre.
    std::size_t turning_vehicle_count = 0U;
    std::size_t flow_ribbon_count = 0U;
};

class RoadActivityCache {
public:
    RoadActivityCache();
    ~RoadActivityCache();
    RoadActivityCache(const RoadActivityCache&) = delete;
    RoadActivityCache& operator=(const RoadActivityCache&) = delete;
private:
    struct State;
    std::unique_ptr<State> state_;
    friend RoadRenderMesh build_representative_road_activity(
        const transport::RoadNetworkSource&, std::span<const transport::RoadSegmentTrafficStats>,
        double, const terrain::TerrainHeightfield*, const RoadRenderBounds*,
        RoadActivityConfig, RoadActivityMetrics*, RoadActivityCache*);
};

// The transport simulation remains aggregate. This creates a bounded,
// deterministic, camera-independent analytical sample of that aggregate state.
// Stable {origin segment, slot, kind} identities follow deterministic routes
// across intersections. A supplied cache retains only bounded presentation
// motion for sampled actors so changing traffic speeds cannot reposition them;
// this is not authoritative citizen or vehicle simulation. Without a cache,
// positions remain deterministically recoverable from world time.
[[nodiscard]] RoadRenderMesh build_representative_road_activity(
    const transport::RoadNetworkSource& source,
    std::span<const transport::RoadSegmentTrafficStats> statistics,
    double visual_time_seconds,
    const terrain::TerrainHeightfield* terrain = nullptr,
    const RoadRenderBounds* render_bounds = nullptr,
    RoadActivityConfig config = {},
    RoadActivityMetrics* output_metrics = nullptr,
    RoadActivityCache* cache = nullptr);

} // namespace metroplex::graphics

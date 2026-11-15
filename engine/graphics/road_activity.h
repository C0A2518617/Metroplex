#pragma once

#include "engine/graphics/road_render.h"
#include "engine/graphics/actor_geometry_monitor.h"
#include "engine/transport/road_network_source.h"
#include "shaders/road_actor_layout.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <memory>

namespace metroplex::terrain { class TerrainHeightfield; }

namespace metroplex::graphics {

struct AuthoredPedestrianSet;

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

// Vertex-to-vertex GPU interpolation is valid only when both snapshots retain
// the exact topology and semantic stream. Otherwise the renderer snaps to the
// new snapshot rather than morphing unrelated actors through the city.
[[nodiscard]] inline bool road_activity_meshes_interpolate(
    const RoadRenderMesh& previous, const RoadRenderMesh& current) noexcept {
    return !previous.vertices.empty() && previous.vertices.size() == current.vertices.size() &&
        previous.indices == current.indices &&
        previous.structural_values == current.structural_values;
}

[[nodiscard]] std::uint64_t road_activity_topology_hash(const RoadRenderMesh& mesh) noexcept;
// Hashes the final, ordered semantic actor keys. Geometry topology alone cannot
// distinguish two different actors that happen to use the same model/style.
[[nodiscard]] std::uint64_t road_activity_actor_identity_signature(
    std::span<const std::uint64_t> ordered_actor_keys) noexcept;

struct RoadActivityCrossingControl {
    friend bool operator==(const RoadActivityCrossingControl&, const RoadActivityCrossingControl&) = default;
    transport::RoadSegmentId segment = 0U;
    double station_metres = 0.0;
    // Clear region measured from the crossing centre to the stop line.
    // Vehicle half-length and a further .6 m safety gap are added by the worker.
    double protected_half_length = 6.2;
    bool blocked = false;
};

struct RoadActivityRoadLayout {
    friend bool operator==(const RoadActivityRoadLayout&, const RoadActivityRoadLayout&) = default;
    transport::RoadSegmentId segment = 0U;
    double total_width = 0.0;
    // Relative to the left normal of the respective direction of travel.
    double forward_lane_offset = 0.0;
    double reverse_lane_offset = 0.0;
    // Signed offsets in the source segment's forward coordinate frame.
    double minimum_walk_offset = 0.0;
    double maximum_walk_offset = 0.0;
    double sidewalk_height = 0.0;
    double maximum_speed_kmh = 0.0;
    // Immutable ownership keeps the worker's junction anchors identical to
    // the renderer even when a custom corridor is edited on the UI thread.
    std::shared_ptr<const corridor::RuntimeCorridorType> corridor_runtime;
};

struct RoadActivityConfig {
    friend bool operator==(const RoadActivityConfig&, const RoadActivityConfig&) = default;
    // Bounded geometry/route reuse; false retains the reference path for A/B tests.
    bool cache_centerlines = true;
    bool compact_instances = false;
    // Live worker prepares every supported LOD/pose of encountered families.
    // Reference callers may leave this off to request only visible templates.
    bool prewarm_instance_lods = false;
    // Disable history only for deterministic reference/capture comparisons.
    // Live actors normally ease their front axle toward the route curvature.
    bool smooth_vehicle_steering = true;
    // Retain individual trips across camera and demand refreshes. The far
    // transport assignment remains aggregate; local trips obey lane queues,
    // intersection signals and marked pedestrian crossings.
    bool persistent_local_traffic = false;
    // Optional New200K visual experiment. Simulation and ordinary cities keep
    // their existing pedestrian templates when this is empty.
    std::shared_ptr<const AuthoredPedestrianSet> authored_pedestrians;
    // The guard-bounds centre can move kilometres toward the horizon in a
    // shallow view. Keep nearby actors detailed using the camera's ground
    // position as a second LOD reference, without changing their simulation.
    bool camera_lod_reference_valid = false;
    double camera_lod_x = 0.0;
    double camera_lod_z = 0.0;
    // Optional projected-size LOD for perspective play. Leave viewport_height
    // zero for deterministic legacy captures and callers without a camera.
    double camera_lod_eye_height = 0.0;
    double camera_lod_vertical_fov = 0.0;
    unsigned camera_lod_viewport_height = 0U;
    double detail_pixel_threshold = .25;
    double detail_radius = 1.0;
    // Default play has no arbitrary object-count truncation after the spatial
    // visibility query. Tests and deterministic captures may still opt into a
    // finite count explicitly; GPU/index/memory limits remain authoritative.
    std::size_t maximum_vehicles = std::numeric_limits<std::size_t>::max();
    std::size_t maximum_pedestrians = std::numeric_limits<std::size_t>::max();
    // High-detail authored pedestrians are a presentation budget. Overflow
    // uses the next cheaper LOD, so the simulated crowd remains intact.
    std::size_t maximum_authored_near_pedestrians = std::numeric_limits<std::size_t>::max();
    std::size_t maximum_authored_mid_pedestrians = std::numeric_limits<std::size_t>::max();
    std::size_t maximum_flow_ribbons = std::numeric_limits<std::size_t>::max();
    std::size_t maximum_origin_segments = std::numeric_limits<std::size_t>::max();
    std::size_t maximum_route_legs = 8U;
    // The synchronous/capture fallback expands bodies instead of instancing
    // them. Bound its actual vertex/index/semantic payload, prioritizing actors
    // nearest the camera before distant representatives. Simulation is unchanged.
    std::size_t maximum_baked_geometry_bytes = 128U * 1024U * 1024U;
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
    // Snapshots and all objects reachable through them must remain deeply
    // immutable throughout use, including all nested corridor data. Replace the
    // snapshot on every relevant change; const shared_ptr does not prevent mutation
    // through another alias. Async jobs retain ownership; caches use weak identities.
    // Driveway projection retains at most 65,536 map entries and opening slots
    // (sum of vector capacities), and 131,072 hash buckets. Input size and
    // capacity must each be <= 65,536; otherwise projection is local. On a
    // typical 64-bit implementation the slot payload is <= 1.5 MiB, buckets
    // <= 1 MiB, and 65,536 nodes roughly 3-4 MiB (about 6-7 MiB total).
    // Node/allocator overhead is implementation-dependent, not a byte guarantee.
    std::shared_ptr<const std::vector<RoadDrivewayAccess>> driveway_accesses;
    std::shared_ptr<const std::vector<RoadActivityCrossingControl>> crossing_controls;
    std::shared_ptr<const std::vector<RoadActivityRoadLayout>> road_layouts;
};

struct RoadActivityMetrics {
    double candidate_ms = 0.0, separation_ms = 0.0, geometry_ms = 0.0;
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
    std::size_t resident_local_actor_count = 0U;
    std::size_t physical_local_actor_count = 0U;
    std::size_t coarse_local_actor_count = 0U;
    std::size_t waiting_vehicle_count = 0U;
    std::size_t waiting_pedestrian_count = 0U;
    std::size_t crossing_pedestrian_count = 0U;
    std::size_t suppressed_visible_spawn_count = 0U;
    std::size_t multi_segment_trip_count = 0U;
    // Representatives currently following a rounded connector through a road
    // node. This is presentation-only, but guards against the old behaviour
    // where a complete car snapped sideways at the exact junction centre.
    std::size_t turning_vehicle_count = 0U;
    std::size_t flow_ribbon_count = 0U;
    std::uint64_t actor_identity_signature = 0U;
    std::array<std::size_t, 3U> instance_lod_counts{};
    std::array<std::size_t, 3U> authored_pedestrian_lod_counts{};
    std::size_t actor_template_builds = 0U, actor_template_prewarm_builds = 0U;
    std::size_t resident_actor_templates = 0U;
    std::size_t baked_budget_rejected_actor_count = 0U;
    std::size_t baked_distance_culled_actor_count = 0U;
};

struct RoadActorInstance {
    std::uint64_t stable_id = 0U;
    // Routes and current speed belong to an aggregate-flow representative,
    // not an authoritative simulated citizen or individually owned vehicle.
    transport::RoadSegmentId origin_segment = 0U;
    transport::RoadSegmentId current_segment = 0U;
    transport::RoadSegmentId destination_segment = 0U;
    float speed_kmh = 0.0F;
    std::array<float, 3> position{};
    float yaw = 0.0F;
    std::array<float, 3> previous_position{};
    float previous_yaw = 0.0F;
    std::array<float, 4> tint{1, 1, 1, 1};
    // Low 16 bits: previous gait phase; high 16 bits: current gait phase.
    std::uint32_t gait_phases = 0U;
};

struct PackedRoadActorInstance {
    float position[3];
    std::uint32_t yaw_basis;
    float previous_position[3];
    std::uint32_t previous_yaw_basis;
    float tint[4];
    std::uint32_t stable_id[2];
    std::uint32_t template_key;
    std::uint32_t gait_sines;
};
static_assert(sizeof(PackedRoadActorInstance) == 64U);

[[nodiscard]] inline std::uint32_t quantize_road_actor_unit(double value) noexcept {
    return static_cast<std::uint32_t>(std::lround(
        (std::clamp(value, -1.0, 1.0) + 1.0) * 32767.5));
}

[[nodiscard]] inline std::uint32_t pack_road_actor_yaw(float yaw) noexcept {
    return quantize_road_actor_unit(std::cos(static_cast<double>(yaw))) |
        (quantize_road_actor_unit(std::sin(static_cast<double>(yaw))) << 16U);
}

[[nodiscard]] inline std::uint32_t pack_road_actor_gait_sine(std::uint16_t phase) noexcept {
    if (phase == 0U) return 0U;
    constexpr double turns_to_radians = 6.2831853071795864769 / 65535.0;
    return quantize_road_actor_unit(
        std::sin(static_cast<double>(phase) * turns_to_radians));
}

struct RoadActorInstanceGroup {
    std::uint32_t template_key = 0U;
    std::shared_ptr<const RoadRenderMesh> geometry; // localized, immutable and shared across snapshots
    std::vector<RoadActorInstance> instances;
    std::vector<PackedRoadActorInstance> packed_instances;
};

struct RoadActorInstanceScene {
    std::vector<RoadActorInstanceGroup> groups;
    std::size_t actor_count = 0U;
    ActorGeometryContext diagnostic_context;
};

[[nodiscard]] inline constexpr std::uint32_t road_actor_instance_lod(
    double distance, bool pedestrian) noexcept {
    return pedestrian ? (distance > 140.0 ? 2U : distance > 50.0 ? 1U : 0U) :
        (distance > 300.0 ? 2U : distance > 100.0 ? 1U : 0U);
}

[[nodiscard]] inline constexpr std::uint32_t road_actor_instance_lod_near_camera(
    double bounds_center_distance, double camera_ground_distance,
    bool pedestrian) noexcept {
    return road_actor_instance_lod(
        std::min(bounds_center_distance,camera_ground_distance),pedestrian);
}

[[nodiscard]] inline std::uint32_t road_actor_projected_lod(
    double ground_distance, bool pedestrian, const RoadActivityConfig& config) noexcept {
    if (config.camera_lod_viewport_height == 0U ||
        !std::isfinite(config.camera_lod_vertical_fov) ||
        config.camera_lod_vertical_fov <= 0.0 ||
        !std::isfinite(config.camera_lod_eye_height))
        return road_actor_instance_lod(ground_distance, pedestrian);
    const double slant_distance = std::hypot(ground_distance,
        std::max(0.0, config.camera_lod_eye_height));
    const double focal_pixels = static_cast<double>(config.camera_lod_viewport_height) /
        (2.0 * std::tan(std::clamp(config.camera_lod_vertical_fov, .05, 3.0) * .5));
    const double projected_pixels = (pedestrian ? 1.7 : 4.3) * focal_pixels /
        std::max(1.0, slant_distance);
    const double tuning_scale = std::clamp(config.detail_pixel_threshold / .25, .4, 8.0) /
        std::clamp(config.detail_radius, .5, 2.0);
    const bool authored_pedestrian = pedestrian && static_cast<bool>(config.authored_pedestrians);
    const double near_pixels = (authored_pedestrian ? 96.0 : pedestrian ? 34.0 : 48.0) * tuning_scale;
    const double mid_pixels = (authored_pedestrian ? 24.0 : pedestrian ? 12.0 : 16.0) * tuning_scale;
    return projected_pixels >= near_pixels ? 0U :
        projected_pixels >= mid_pixels ? 1U : 2U;
}

class RoadActivityCache {
public:
    RoadActivityCache();
    ~RoadActivityCache();
    void reset(); // called only by its owning serial worker on a world load
    RoadActivityCache(const RoadActivityCache&) = delete;
    RoadActivityCache& operator=(const RoadActivityCache&) = delete;
private:
    struct State;
    std::unique_ptr<State> state_;
    friend RoadRenderMesh build_representative_road_activity(
        const transport::RoadNetworkSource&, std::span<const transport::RoadSegmentTrafficStats>,
        double, const terrain::TerrainHeightfield*, const RoadRenderBounds*,
        RoadActivityConfig, RoadActivityMetrics*, RoadActivityCache*, RoadActorInstanceScene*, ActorGeometryContext*);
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
    RoadActivityCache* cache = nullptr,
    RoadActorInstanceScene* output_instances = nullptr,
    ActorGeometryContext* output_context = nullptr);

[[nodiscard]] RoadRenderMesh build_road_vehicle_style_specimen(std::uint8_t style);

// The same ten procedural appearances used by normal moving road citizens.
[[nodiscard]] RoadRenderMesh build_road_citizen_style_specimen(std::uint32_t appearance,
    std::uint32_t lod = 0U, double metres = 0.0);

// Full-size {width, length} including mirrors/bumpers, measured from the near
// production mesh. Styles 0..6 are traffic; 7 is the police-facility patrol car.
[[nodiscard]] std::array<double,2> road_vehicle_visual_footprint(std::uint8_t style);

// Parked dressing uses the exact moving actor, centered at the supplied pose.
// Elevation is tyre contact height; heading zero points the cab along +X.
[[nodiscard]] RoadRenderMesh build_parked_road_vehicle_visual(std::uint8_t style,
    double x, double z, double elevation, double heading,
    const std::array<float,4>& color = {.42F,.46F,.49F,1.0F}, std::uint32_t lod = 0U);

} // namespace metroplex::graphics

#pragma once

#include "engine/rail/rail_network.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace metroplex::rail {

struct TrainRuntimeSpec;

// Deterministic train kinematics and fixed-block movement authority. Opposing
// directions occupy the two physical tracks of the surface corridor; trains
// sharing one direction may enter only clear blocks and retain formation
// length plus the configured safety overlap behind the preceding train.
[[nodiscard]] RailVehicleMotionSpec make_rail_vehicle_motion_spec(
    const TrainRuntimeSpec&) noexcept;

// Fixed-tick limits keep a malformed imported service from turning a frame
// into an unbounded simulation loop.  Route and vehicle storage is allocated
// while binding a service, never while advancing a tick.
struct RailVehicleRuntimeConfig {
    // The application advances authoritative simulation at 20 Hz. Keeping
    // vehicle integration on that same 50 ms quantum makes 1x exactly one
    // physical second per wall-clock second instead of the former accidental
    // 5x railway speed (0.25 s advanced on every 20 Hz application tick).
    double fixed_tick_seconds = 0.05;
    double station_dwell_seconds = 20.0;
    double block_length_metres = 180.0;
    double minimum_train_separation_metres = 25.0;
    double station_stop_tolerance_metres = 0.05;
    std::size_t maximum_route_edges = 4096U;
    std::uint32_t maximum_trainsets_per_service = 64U;
    std::uint32_t maximum_segment_transitions_per_tick = 128U;
};

enum class RailVehicleBindStatus : std::uint8_t {
    Valid,
    InvalidRuntimeConfig,
    ServiceMissing,
    ServiceHasNoRoute,
    TooManyRouteEdges,
    InvalidStoppingPattern,
    InvalidMotionSpec,
    NoTrainsets,
    TooManyTrainsets,
    InsufficientBlockCapacity,
    MissingRouteEdge,
    DisabledRouteEdge,
    MissingRouteNode,
    InvalidRouteGeometry,
    RouteDisconnected,
    PlatformTooShortForFormation,
};

[[nodiscard]] std::string_view rail_vehicle_bind_status_message(
    RailVehicleBindStatus) noexcept;

struct RailVehicleBindResult {
    RailVehicleBindStatus status = RailVehicleBindStatus::ServiceMissing;
    RailServiceId service_id = 0U;
    std::uint32_t trainsets = 0U;
    std::size_t route_index = static_cast<std::size_t>(-1);
    RailEdgeId edge_id = 0U;
    RailStationId station_id = 0U;
    double required_metres = 0.0;
    double available_metres = 0.0;

    [[nodiscard]] constexpr bool success() const noexcept {
        return status == RailVehicleBindStatus::Valid;
    }
};

enum class RailVehicleStatus : std::uint8_t {
    Running,
    Dwelling,
    SignalHeld,
    ServiceInactive,
    RouteInvalid,
    TransitionLimitReached,
};

// Metres are measured from the route segment's selected start point, not
// necessarily RailEdge::from.  The matching pose supplies the edge-relative
// value a renderer normally needs.
struct RailVehicleState {
    RailServiceId service_id = 0U;
    // Stable identity within a binding, possibly sparse after deletion. This
    // is not an array offset or an index below the current trainset count.
    std::uint32_t trainset_index = 0U;
    std::size_t route_index = 0U;
    double metres_along_route_edge = 0.0;
    double speed_metres_per_second = 0.0;
    double movement_authority_metres = 0.0;
    double dwell_remaining_seconds = 0.0;
    RailStationId dwelling_station_id = 0U;
    double dwelling_x = 0.0;
    double dwelling_z = 0.0;
    double dwelling_elevation = 0.0;
    std::uint64_t fixed_ticks_elapsed = 0U;
    bool travelling_forward = true;
    bool terminal_stop_serviced = false;
    RailVehicleStatus status = RailVehicleStatus::ServiceInactive;
};

// The route plan is rebuilt from the authoritative RailNetwork on load.  Only
// the binding inputs and fixed-tick vehicle state are persisted, so a save
// cannot smuggle stale geometry into the running graph.
struct RailVehicleRuntimeBindingState {
    RailServiceId service_id = 0U;
    RailVehicleMotionSpec motion{};
    std::uint32_t trainsets = 0U;
};

struct RailVehicleRuntimePersistentState {
    std::vector<RailVehicleRuntimeBindingState> bindings;
    std::vector<RailVehicleState> vehicles;
};

struct RailVehiclePose {
    RailServiceId service_id = 0U;
    std::uint32_t trainset_index = 0U;
    RailEdgeId edge_id = 0U;
    RailStationId station_id = 0U;
    // Metres from RailEdge::from, including the orientation selected for the
    // ordered service route.
    double metres_from_edge_origin = 0.0;
    double x = 0.0;
    double z = 0.0;
    double elevation = 0.0;
    double heading_radians = 0.0;
    double speed_metres_per_second = 0.0;
    double speed_limit_kmh = 0.0;
    double movement_authority_metres = 0.0;
    RailStationId next_station_id = 0U;
    double distance_to_next_station_metres = 0.0;
    double station_stop_error_metres = 0.0;
    bool valid = false;
    bool dwelling = false;
    bool signal_held = false;
};

// Transient route coordinates used only for presentation; never persisted.
struct RailVisualPosition {
    std::size_t route_index = 0U;
    RailEdgeId edge_id = 0U;
    double route_metres = 0.0;
    bool travelling_forward = true;
    bool valid = false;
};

// Signed offset behind the current position, in the current travel direction.
[[nodiscard]] double rail_visual_interpolation_offset(const RailVisualPosition& previous,
    const RailVisualPosition& current, RailEdgeId route_edge_at_previous,
    double alpha, double maximum_tick_distance) noexcept;

enum class RailVehicleStopStatus : std::uint8_t { Past, Current, Next, Future };

// Relative, free-running estimates from this vehicle's physical route and
// motion. No absolute timetable is invented; signals can make ETA unknown.
struct RailVehicleStopEstimate {
    RailStationId station_id = 0U;
    RailVehicleStopStatus status = RailVehicleStopStatus::Future;
    std::optional<double> eta_seconds;
    // Physical platform track for this consist. Legacy centreline services
    // use the runtime's parity track, not the compatibility stop's track0.
    std::optional<std::uint32_t> track_index;
};

// A physical station encounter, including stations omitted from a stopping
// pattern. Positive distance is ahead along the current route direction. A
// passing warning may persist with negative distance until the train tail has
// cleared the platform. This is geometric occupancy, never an ETA.
struct RailVehicleStationApproach {
    RailStationId station_id = 0U;
    std::uint32_t track_index = 0U;
    double distance_metres = 0.0;
    bool stopping = false;
};

struct RailVehicleTickResult {
    std::size_t running_vehicles = 0U;
    std::size_t dwelling_vehicles = 0U;
    std::size_t signal_held_vehicles = 0U;
    std::size_t inactive_vehicles = 0U;
    std::size_t invalid_vehicles = 0U;
    std::size_t transition_limited_vehicles = 0U;
    std::size_t comparable_train_pairs = 0U;
    // Smallest front-to-rear clearance between trains on one directional
    // track after this tick. Read this only when comparable_train_pairs > 0.
    double minimum_train_clearance_metres = 0.0;
};

class RailVehicleRuntime {
public:
    explicit RailVehicleRuntime(RailVehicleRuntimeConfig config = {});
    ~RailVehicleRuntime();

    RailVehicleRuntime(const RailVehicleRuntime&) = delete;
    RailVehicleRuntime& operator=(const RailVehicleRuntime&) = delete;
    RailVehicleRuntime(RailVehicleRuntime&&) = delete;
    RailVehicleRuntime& operator=(RailVehicleRuntime&&) = delete;

    [[nodiscard]] const RailVehicleRuntimeConfig& config() const noexcept { return config_; }

    // Binds one kinematic vehicle per trainset.  Passing zero trainsets uses
    // RailService::assigned_trainsets.  Rebinding the same service replaces
    // its previous vehicles only after the new route has validated.
    [[nodiscard]] RailVehicleBindResult bind_service(const RailNetwork&,
        RailServiceId, RailVehicleMotionSpec, std::uint32_t trainsets = 0U);
    [[nodiscard]] RailVehicleBindResult bind_train(const RailNetwork&,
        const TrainRuntimeSpec&);

    // Keeps the ordinary in-game fleet aligned with the authoritative service
    // table. Suspended services remain bound (and therefore keep their exact
    // position) but are not advanced until resumed. Disconnected, deleted, or
    // zero-trainset services are removed. An excluded service is also removed
    // and never rebound; this lets a separately authored runtime own one
    // service without producing a duplicate generic consist. The first
    // rejected binding is returned so callers can surface a useful diagnostic
    // without inventing a second vehicle state model.
    [[nodiscard]] std::optional<RailVehicleBindResult> synchronize_services(
        const RailNetwork&, RailVehicleMotionSpec,
        RailServiceId excluded_service_id = 0U);

    bool unbind_service(RailServiceId);
    // Removes exactly the requested consist and preserves surviving identities
    // and route positions. The existing service allocation/save format remains authority.
    bool remove_trainset(RailNetwork&, RailServiceId, std::uint32_t trainset_index);
    [[nodiscard]] std::uint64_t binding_revision() const noexcept { return binding_revision_; }
    [[nodiscard]] std::vector<RailVehicleStopEstimate> station_timeline(
        const RailNetwork&, std::size_t vehicle_index) const;
    // Read-only, bounded to the supplied station targets and current direction.
    // Dwell/departure, inactive/invalid/stale plans never produce an approach.
    [[nodiscard]] std::vector<RailVehicleStationApproach> station_approaches(
        const RailNetwork&, std::size_t vehicle_index,
        std::span<const RailStationId> station_targets, double maximum_distance_metres) const;
    void clear() noexcept;

    // Free-running round trip using exactly the same integration and stop geometry.
    // Bounded to four physical hours; no signal delay is included.
    struct ServiceTiming {
        bool valid = false;
        double cycle_minutes = 0, running_minutes = 0, dwell_minutes = 0, turnaround_minutes = 0;
        double journey_minutes = 0;
        std::vector<double> forward_arrivals, backward_arrivals;
    };
    [[nodiscard]] ServiceTiming estimate_service_timing(const RailNetwork&, RailServiceId,
        RailVehicleMotionSpec) const;

    // Advances exactly one configured fixed tick.  Steady-state advancement
    // performs no dynamic allocation.  A service route or platform-stop
    // revision is rebuilt deterministically at the tick boundary; an invalid
    // replacement never leaves a pose following stale topology.
    [[nodiscard]] RailVehicleTickResult tick(const RailNetwork&);

    [[nodiscard]] std::span<const RailVehicleState> states() const noexcept {
        return states_;
    }
    [[nodiscard]] std::span<const RailVehiclePose> poses() const noexcept {
        return poses_;
    }
    [[nodiscard]] double visual_interpolation_offset(std::size_t vehicle_index,
        double alpha) const noexcept;
    // Continuous route coordinate for wheel phase: unlike edge-local metres,
    // this does not reset at each track joint. No extra persisted state.
    [[nodiscard]] double visual_route_metres(std::size_t vehicle_index) const noexcept;
    [[nodiscard]] double visual_dwell_seconds(const RailNetwork&, std::size_t vehicle_index) const noexcept;
    // Returns the pose of a signed offset from the vehicle's route reference,
    // walking across route-segment boundaries. Positive values follow the
    // current direction and negative values walk behind it. At terminal route
    // ends the pose continues along the end tangent, preserving car spacing.
    // Renderers use this to centre every car on the authoritative route.
    [[nodiscard]] std::optional<RailVehiclePose> pose_at_formation_offset(
        const RailNetwork&, std::size_t vehicle_index, double metres_ahead) const noexcept;
    [[nodiscard]] std::optional<RailVehiclePose> leading_cab_pose(
        const RailNetwork&, std::size_t vehicle_index,
        double train_length_metres = -1.0) const noexcept;
    [[nodiscard]] std::size_t bound_service_count() const noexcept;
    [[nodiscard]] RailVehicleRuntimePersistentState capture_persistent_state() const;
    // Rebuilds every route from `network`, then restores vehicle positions and
    // derives movement authority from the restored block occupancy.
    [[nodiscard]] bool restore_persistent_state(const RailNetwork&,
        const RailVehicleRuntimePersistentState&, std::string* error = nullptr);
    // Publish a staged fleet while preserving the live runtime's revision.
    void replace_fleet(RailVehicleRuntime&& staged) noexcept;
    [[nodiscard]] std::shared_ptr<const RailVehicleRuntime> clone_for_render() const;

private:
    struct StationAnchor;
    struct StationTopology;
    struct RouteSegment;
    struct RoutePlan;

    [[nodiscard]] static StationAnchor station_anchor_at(const RailNetwork&,
        std::span<const StationTopology>, RailNodeId, RailEdgeId);
    [[nodiscard]] bool valid_config() const noexcept;
    [[nodiscard]] RailVehicleBindResult make_plan(const RailNetwork&, RailServiceId,
        RailVehicleMotionSpec, std::uint32_t requested_trainsets, RoutePlan&) const;
    [[nodiscard]] bool preserve_plan_vehicles(const RailNetwork&, std::size_t, RoutePlan&);
    void erase_plan(std::size_t index);
    void reset_plan_vehicles(const RailNetwork&, std::size_t index) noexcept;
    [[nodiscard]] bool plan_matches_service(const RailNetwork&, const RoutePlan&,
        const RailService&) const noexcept;
    [[nodiscard]] bool station_is_scheduled_stop(const RoutePlan&,
        const StationAnchor&) const noexcept;
    [[nodiscard]] static double route_position(const RoutePlan&,
        const RailVehicleState&) noexcept;
    void compute_movement_authorities() noexcept;
    void advance_vehicle(const RailNetwork&, const RoutePlan&, RailVehicleState&,
        double movement_authority_metres, bool reversal_allowed, bool apply_timetable = true) const noexcept;
    void update_pose(const RailNetwork&, const RoutePlan&, RailVehicleState&,
        RailVehiclePose&) const noexcept;

    std::uint64_t binding_revision_ = 0U;
    RailVehicleRuntimeConfig config_{};
    std::vector<RoutePlan> plans_;
    std::vector<std::size_t> vehicle_plan_indices_;
    std::vector<RailVehicleState> states_;
    std::vector<RailVehiclePose> poses_;
    std::vector<RailVisualPosition> previous_visual_positions_;
    std::vector<double> movement_authorities_;
    std::vector<std::uint8_t> reversal_permissions_;
};

} // namespace metroplex::rail

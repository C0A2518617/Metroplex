#pragma once

#include "engine/rail/rail_network.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace metroplex::rail {

struct TrainRuntimeSpec;

// This module intentionally models only deterministic train kinematics.  It
// does not allocate blocks, reserve paths, resolve conflicts, or claim to be
// a signalling system.  Those responsibilities stay separate from the first
// playable service-and-train slice.
struct RailVehicleMotionSpec {
    double train_length_metres = 0.0;
    double maximum_speed_kmh = 0.0;
    double acceleration_metres_per_second_squared = 0.0;
    double deceleration_metres_per_second_squared = 0.0;
};

[[nodiscard]] RailVehicleMotionSpec make_rail_vehicle_motion_spec(
    const TrainRuntimeSpec&) noexcept;

// Fixed-tick limits keep a malformed imported service from turning a frame
// into an unbounded simulation loop.  Route and vehicle storage is allocated
// while binding a service, never while advancing a tick.
struct RailVehicleRuntimeConfig {
    double fixed_tick_seconds = 0.25;
    double station_dwell_seconds = 20.0;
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
    MissingRouteEdge,
    DisabledRouteEdge,
    MissingRouteNode,
    InvalidRouteGeometry,
    RouteDisconnected,
};

[[nodiscard]] std::string_view rail_vehicle_bind_status_message(
    RailVehicleBindStatus) noexcept;

struct RailVehicleBindResult {
    RailVehicleBindStatus status = RailVehicleBindStatus::ServiceMissing;
    RailServiceId service_id = 0U;
    std::uint32_t trainsets = 0U;
    std::size_t route_index = static_cast<std::size_t>(-1);
    RailEdgeId edge_id = 0U;

    [[nodiscard]] constexpr bool success() const noexcept {
        return status == RailVehicleBindStatus::Valid;
    }
};

enum class RailVehicleStatus : std::uint8_t {
    Running,
    Dwelling,
    ServiceInactive,
    RouteInvalid,
    TransitionLimitReached,
};

// Metres are measured from the route segment's selected start point, not
// necessarily RailEdge::from.  The matching pose supplies the edge-relative
// value a renderer normally needs.
struct RailVehicleState {
    RailServiceId service_id = 0U;
    std::uint32_t trainset_index = 0U;
    std::size_t route_index = 0U;
    double metres_along_route_edge = 0.0;
    double speed_metres_per_second = 0.0;
    double dwell_remaining_seconds = 0.0;
    RailStationId dwelling_station_id = 0U;
    double dwelling_x = 0.0;
    double dwelling_z = 0.0;
    double dwelling_elevation = 0.0;
    std::uint64_t fixed_ticks_elapsed = 0U;
    bool travelling_forward = true;
    RailVehicleStatus status = RailVehicleStatus::ServiceInactive;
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
    bool valid = false;
    bool dwelling = false;
};

struct RailVehicleTickResult {
    std::size_t running_vehicles = 0U;
    std::size_t dwelling_vehicles = 0U;
    std::size_t inactive_vehicles = 0U;
    std::size_t invalid_vehicles = 0U;
    std::size_t transition_limited_vehicles = 0U;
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

    bool unbind_service(RailServiceId);
    void clear() noexcept;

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
    [[nodiscard]] std::size_t bound_service_count() const noexcept;

private:
    struct StationAnchor;
    struct RouteSegment;
    struct RoutePlan;

    [[nodiscard]] static StationAnchor station_anchor_at(const RailNetwork&,
        RailNodeId, RailEdgeId);
    [[nodiscard]] bool valid_config() const noexcept;
    [[nodiscard]] RailVehicleBindResult make_plan(const RailNetwork&, RailServiceId,
        RailVehicleMotionSpec, std::uint32_t requested_trainsets, RoutePlan&) const;
    void erase_plan(std::size_t index);
    void reset_plan_vehicles(const RailNetwork&, std::size_t index) noexcept;
    [[nodiscard]] bool plan_matches_service(const RailNetwork&, const RoutePlan&,
        const RailService&) const noexcept;
    [[nodiscard]] bool station_is_scheduled_stop(const RoutePlan&,
        const StationAnchor&) const noexcept;
    void advance_vehicle(const RailNetwork&, const RoutePlan&, RailVehicleState&) const noexcept;
    void update_pose(const RailNetwork&, const RoutePlan&, RailVehicleState&,
        RailVehiclePose&) const noexcept;

    RailVehicleRuntimeConfig config_{};
    std::vector<RoutePlan> plans_;
    std::vector<std::size_t> vehicle_plan_indices_;
    std::vector<RailVehicleState> states_;
    std::vector<RailVehiclePose> poses_;
};

} // namespace metroplex::rail

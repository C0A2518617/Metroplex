#pragma once
#include "engine/transport/road_pedestrian_access.h"

#include "engine/rail/rail_vehicle_runtime.h"
#include "engine/transport/road_network_source.h"
#include "engine/transport/road_network.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>



namespace metroplex::rail {

// These are bounded, ephemeral representatives of aggregate station demand.
// They never own fares, journeys, waiting counts, or RailNetwork mutations.
enum class StationPedestrianPhase : std::uint8_t {
    Sidewalk, Entrance, TicketGate, PaidConcourse, ToPlatform,
    PlatformWaiting, DoorQueue, Boarding, Alighting, Exiting,
};

struct StationPedestrianPosition {
    double x = 0.0, y = 0.0, z = 0.0;
    friend bool operator==(const StationPedestrianPosition&,
        const StationPedestrianPosition&) = default;
};

struct StationPedestrianAgent {
    std::uint64_t id = 0U;
    RailStationId station_id = 0U;
    unsigned track_index = 0U, door_index = 0U;
    StationPedestrianPhase phase = StationPedestrianPhase::PlatformWaiting;
    StationPedestrianPosition previous_position{}, position{};
    double previous_heading_radians = 0.0, heading_radians = 0.0;
    double previous_travelled_metres = 0.0, travelled_metres = 0.0;
    // Actual translation remains travelled_metres. In close quarters the
    // renderer blends walking deformation toward idle by stride_scale, while
    // gait distance advances faster to keep the shorter steps foot-planted.
    double previous_stride_scale = 1.0, stride_scale = 1.0;
    double previous_gait_metres = 0.0, gait_metres = 0.0;
    // Bounded boot/shin placement on nearby authored treads, in metres.
    // Left/right are the shared citizen template's negative/positive width.
    double previous_left_foot_raise = 0.0, left_foot_raise = 0.0;
    double previous_right_foot_raise = 0.0, right_foot_raise = 0.0;
    bool step_pose = false;
    double walking_speed = 0.0;
    std::uint32_t appearance_seed = 0U;
    bool fallback_waiting = false;
    // Presentation-only previous tick state for a continuous walk/idle blend.
    double previous_walking_speed = 0.0;
    friend bool operator==(const StationPedestrianAgent&, const StationPedestrianAgent&) = default;
};

struct StationPedestrianRuntimeConfig {
    std::size_t maximum_agents_per_station = 96U;
    std::size_t maximum_agents = 768U;
    std::size_t maximum_stations = 64U;
    // Default is honest suppression when there is no connected sidewalk.
    // An explicit opt-in may show stationary aggregate waiting representatives;
    // it never invents external arrivals or train exchange without access.
    bool allow_unconnected_waiting_fallback = false;
    double walking_speed_metres_per_second = 1.20;
    double minimum_separation_metres = 0.58;
};

enum class StationPedestrianSupport : std::uint8_t {
    Connected, WaitingFallback, NoSidewalk, UnsupportedLayout,
    InvalidRoutes, NoKnownFormation, Blocked,
};

struct StationPedestrianStationStatus {
    RailStationId station_id = 0U;
    StationPedestrianSupport support = StationPedestrianSupport::UnsupportedLayout;
    std::size_t agents = 0U, queued = 0U, alighting = 0U;
    std::uint64_t route_signature = 0U;
    bool ground_approach = false, unpaved_approach = false;
    double ground_approach_metres = 0.0;
};

struct StationPedestrianRuntimeStatistics {
    std::size_t agents = 0U, supported_stations = 0U, queued = 0U;
    std::size_t local_neighbour_tests = 0U, occupied_bins = 0U;
    std::size_t maximum_bin_occupancy = 0U;
    std::uint64_t ticks = 0U, spawned = 0U, boarded = 0U, alighted = 0U;
    std::uint64_t invalidations = 0U;
    // Cumulative expensive queue-path batches; unchanged local routes reuse
    // their slots even when a distant road/content edit triggers synchronize.
    std::uint64_t slot_rebuilds = 0U;
    bool capped = false;
};

class StationPedestrianRuntime {
public:
    explicit StationPedestrianRuntime(transport::RoadPedestrianAccessQuery, StationPedestrianRuntimeConfig = {});
    ~StationPedestrianRuntime();
    StationPedestrianRuntime(const StationPedestrianRuntime&) = delete;
    StationPedestrianRuntime& operator=(const StationPedestrianRuntime&) = delete;

    // Call at a topology/content boundary (also while paused). Road topology,
    // station/layout/module geometry, service/formation and content revisions
    // invalidate affected routes. Terrain is resolved to the same formation
    // height as the station renderer. Does not advance motion or aggregate data.
    // Admission is the first maximum_stations in authoritative network order,
    // independent of camera/LOD. This prototype is not citywide agent residency.
    void synchronize(const RailNetwork&, const transport::RoadNetworkSource&,
        const terrain::TerrainHeightfield&, std::uint64_t content_revision = 0U,
        std::span<const transport::RoadSegmentCorridorBinding> bindings = {},
        std::span<const building::ParcelFootprint> forbidden_obstacles = {},
        std::span<const transport::RoadDrivewayAccess> driveway_accesses = {});

    // Exactly one authoritative 20 Hz simulation tick, after vehicle ticks.
    // Never call from wall-clock/solar time. Render LOD and camera visibility
    // do not feed back into this runtime. All train inputs are read-only.
    void tick(const RailNetwork&, std::span<const RailVehicleRuntime* const>);

    // Presentation is intentionally not saved. Reset on every world/load
    // replacement, then synchronize; aggregate waiting reconstructs a bounded
    // new presentation, without replaying boardings or changing demand.
    void reset() noexcept;

    [[nodiscard]] const StationPedestrianRuntimeConfig& config() const noexcept;
    [[nodiscard]] std::span<const StationPedestrianAgent> agents() const noexcept;
    [[nodiscard]] std::span<const StationPedestrianStationStatus> station_status() const noexcept;
    [[nodiscard]] const StationPedestrianRuntimeStatistics& statistics() const noexcept;
    [[nodiscard]] bool supports_station(RailStationId) const noexcept;
    [[nodiscard]] std::uint64_t visual_revision() const noexcept;
    [[nodiscard]] std::uint64_t identity_epoch() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace metroplex::rail

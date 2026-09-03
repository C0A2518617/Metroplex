#pragma once

#include "engine/assets/asset_builder.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/water_geography.h"
#include "engine/transport/network_grade.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace metroplex::rail {

using RailNodeId = std::uint64_t;
using RailEdgeId = std::uint64_t;
using RailStationId = std::uint64_t;
using RailDepotId = std::uint64_t;
using RailServiceId = std::uint64_t;

enum class RailElevationMode : std::uint8_t { Surface, Elevated, Underground, Bridge };
inline constexpr double rail_track_construction_cost_per_metre(
    RailElevationMode mode) noexcept {
    return mode == RailElevationMode::Underground ? 180.0 :
        mode == RailElevationMode::Elevated ? 140.0 :
        mode == RailElevationMode::Bridge ? 125.0 : 85.0;
}
// A placed station keeps the immutable authored recipe it was built from.
// `None` is the intentional compatibility spelling for pre-Asset-Builder
// stations, which continue to use the generic rail-station presentation.
enum class StationDocumentKind : std::uint8_t { None, SurfaceSidePlatform };
enum class RailServiceType : std::uint8_t { Local, Rapid, Express, Freight };
enum class RailOperatingState : std::uint8_t { Suspended, Active, Disconnected, DepotUnavailable };
enum class RailConstructionStatus : std::uint8_t { Valid, InvalidCoordinate, InvalidGrade, RequiresBridge, RequiresTunnel, InvalidWaterCrossing };
enum class RailSnapKind : std::uint8_t { None, Node, StationPort, StationStop };

// The first playable station slice is deliberately fixed at two tracks.  The
// values mirror the station renderer and are public so construction and UI
// code can present the same ports without duplicating magic coordinates.
inline constexpr std::uint32_t rail_standard_station_track_count = 2U;
inline constexpr double rail_standard_station_track_offset = 1.55;
inline constexpr double rail_standard_station_half_length = 10.5;
inline constexpr std::uint32_t rail_surface_side_platform_recipe_revision = 1U;

// This is deliberately a compact immutable reference rather than an embedded
// editable StationDocument.  The fixed vertical slice can deterministically
// regenerate its known recipe from this record, while future builders can add
// new kinds without making every placed station share mutable editor state.
struct StationDocumentRevision {
    StationDocumentKind kind = StationDocumentKind::None;
    std::uint32_t recipe_revision = 0U;
    assets::AssetRevision source_asset{};
    std::uint64_t layout_hash = 0U;

    [[nodiscard]] constexpr bool bound() const noexcept {
        return kind != StationDocumentKind::None;
    }

    friend constexpr bool operator==(const StationDocumentRevision&,
        const StationDocumentRevision&) = default;
};

struct RailNode {
    RailNodeId id = 0;
    double x = 0.0;
    double z = 0.0;
    double elevation = 0.0;
};

struct RailEdge {
    RailEdgeId id = 0;
    RailNodeId from = 0;
    RailNodeId to = 0;
    double length = 0.0;
    double maximum_grade = 0.0;
    double maximum_speed_kmh = 120.0;
    double capacity_paths_per_hour = 24.0;
    RailElevationMode elevation_mode = RailElevationMode::Surface;
    bool crosses_water = false;
    bool enabled = true;
    double service_usage = 0.0;
    double volume_capacity_ratio = 0.0;
    // Derived deterministically for old saves by RailNetwork.  Kept trailing
    // so the existing binary save schema and aggregate initializers remain
    // compatible.
    bool station_internal = false;
    RailStationId station_id = 0;
    std::uint8_t station_track_index = 0;
};

struct RailStation {
    RailStationId id = 0;
    std::string name;
    double x = 0.0;
    double z = 0.0;
    double elevation = 0.0;
    std::uint32_t platforms = 2;
    double platform_capacity = 600.0;
    double passenger_capacity = 2400.0;
    double access = 0.5;
    RailElevationMode elevation_mode = RailElevationMode::Surface;
    std::vector<RailEdgeId> connected_edges;
    double waiting_passengers = 0.0;
    double usage = 0.0;
    // Trailing to preserve existing aggregate initializers and binary v1/v2
    // migration defaults.  A zero record denotes the generic station asset.
    StationDocumentRevision document_revision{};
};

// A physical endpoint of a station track.  There are always two endpoints
// for each standard station track; they are backed by ordinary RailNode IDs
// so approach tracks can snap and route through them.
struct RailStationPort {
    RailStationId station_id = 0;
    RailNodeId node_id = 0;
    std::uint32_t track_index = 0;
    std::uint32_t end_index = 0;
    double x = 0.0;
    double z = 0.0;
    double elevation = 0.0;
    RailElevationMode elevation_mode = RailElevationMode::Surface;
};

// The actual stop location for one station track.  It is also a real node,
// allowing route selection to refer to a platform rather than a vague station
// centre point.
struct RailStationStop {
    RailStationId station_id = 0;
    RailNodeId node_id = 0;
    std::uint32_t track_index = 0;
    double x = 0.0;
    double z = 0.0;
    double elevation = 0.0;
    RailElevationMode elevation_mode = RailElevationMode::Surface;
};

struct RailSnapQuery {
    double x = 0.0;
    double z = 0.0;
    double radius = 0.0;
    RailElevationMode elevation_mode = RailElevationMode::Surface;
    bool include_nodes = true;
    bool include_station_ports = true;
    bool include_station_stops = false;
};

struct RailSnapTarget {
    RailSnapKind kind = RailSnapKind::None;
    RailNodeId node_id = 0;
    RailStationId station_id = 0;
    std::uint32_t track_index = 0;
    std::uint32_t end_index = 0;
    double x = 0.0;
    double z = 0.0;
    double elevation = 0.0;
    double distance = 0.0;
    RailElevationMode elevation_mode = RailElevationMode::Surface;
};

struct RailDepot {
    RailDepotId id = 0;
    double x = 0.0;
    double z = 0.0;
    double elevation = 0.0;
    std::uint32_t trainset_capacity = 8;
    std::uint32_t assigned_trainsets = 0;
    std::vector<RailEdgeId> connected_edges;
    bool enabled = true;
};

struct RailTrackPlacementRequest {
    double start_x = 0.0;
    double start_z = 0.0;
    double end_x = 0.0;
    double end_z = 0.0;
    RailElevationMode elevation_mode = RailElevationMode::Surface;
    bool allow_automatic_bridge = true;
    double max_grade = transport::network_maximum_average_grade;
    // Anarchy remains bounded by finite coordinates and non-zero length, but
    // deliberately permits surface track through steep terrain or water.
    bool ignore_environment_constraints = false;
};

struct RailConstructionResult {
    RailConstructionStatus status = RailConstructionStatus::InvalidCoordinate;
    RailNodeId from = 0;
    RailNodeId to = 0;
    RailEdgeId edge = 0;
    double length = 0.0;
    double maximum_grade = 0.0;
    double estimated_cost = 0.0;
    bool crosses_water = false;
    RailElevationMode applied_mode = RailElevationMode::Surface;
    [[nodiscard]] bool success() const noexcept { return status == RailConstructionStatus::Valid; }
};

// A construction transaction.  On failure the network is returned to its
// exact pre-call topology and edge_ids is empty; callers can therefore build a
// curve or a double-track pair without leaving orphaned fragments behind.
struct RailBatchConstructionResult {
    RailConstructionStatus status = RailConstructionStatus::InvalidCoordinate;
    std::vector<RailConstructionResult> segments;
    std::vector<RailEdgeId> edge_ids;
    std::size_t failed_segment = static_cast<std::size_t>(-1);
    std::string error;
    [[nodiscard]] bool success() const noexcept {
        return status == RailConstructionStatus::Valid && failed_segment == static_cast<std::size_t>(-1);
    }
};

// A scheduled passenger boarding point.  `stops` on RailService remains the
// station-level compatibility projection used by existing UI and operations
// code; this record keeps the physical platform/track selected by a line.
//
// A zero `stop_node_id` is accepted only as a legacy station-level input and
// is deterministically resolved to track zero by RailNetwork.  Persisted
// services always contain the resolved real node.  `port_node_id` and
// `platform_index` are source-compatibility fields from the first line-draft
// prototype; platform_index must be zero for the fixed two-track slice.
struct RailServiceStop {
    RailStationId station_id = 0;
    union {
        RailNodeId stop_node_id = 0;
        RailNodeId port_node_id;
    };
    std::uint32_t platform_index = 0;
    std::uint32_t track_index = 0;

    [[nodiscard]] constexpr bool has_explicit_stop() const noexcept {
        return stop_node_id != 0U || platform_index != 0U || track_index != 0U;
    }
    [[nodiscard]] constexpr bool has_explicit_port() const noexcept {
        return has_explicit_stop();
    }

    friend constexpr bool operator==(const RailServiceStop& first,
        const RailServiceStop& second) noexcept {
        return first.station_id == second.station_id &&
            first.stop_node_id == second.stop_node_id &&
            first.platform_index == second.platform_index &&
            first.track_index == second.track_index;
    }
};

struct RailService {
    RailServiceId id = 0;
    std::string name;
    RailServiceType type = RailServiceType::Local;
    RailOperatingState state = RailOperatingState::Suspended;
    RailDepotId depot_id = 0;
    std::vector<RailEdgeId> route_edges;
    // Compatibility projection for systems that currently operate at
    // station granularity.  It is kept in lockstep with stop_points.
    std::vector<RailStationId> stops;
    // Exact boarding points, one for every entry in stops.
    std::vector<RailServiceStop> stop_points;
    std::vector<bool> stopping_pattern;
    std::uint32_t assigned_trainsets = 0;
    double color_r = 0.25;
    double color_g = 0.75;
    double color_b = 1.0;
    double cycle_time_minutes = 0.0;
    double headway_minutes = 0.0;
    double frequency_per_hour = 0.0;
    double capacity_per_hour = 0.0;
    double ridership_per_hour = 0.0;
    double waiting_time_minutes = 0.0;
    double load_factor = 0.0;
    double operating_cost_per_hour = 0.0;
    // Immutable Asset Builder revision used to reconstruct the generated
    // train after loading a city.  Empty is the compatibility value for
    // Rail v1-v3 services and preserves their historic state hash.
    assets::AssetRevision vehicle_asset{};
};

struct RailOperationsMetrics {
    std::uint64_t tick = 0;
    std::uint64_t passenger_trips = 0;
    std::uint64_t unserved_passengers = 0;
    double mean_headway_minutes = 0.0;
    double mean_waiting_time_minutes = 0.0;
    double mean_travel_time_minutes = 0.0;
    double mean_load_factor = 0.0;
    double rail_mode_share = 0.0;
    double road_relief = 0.0;
    double accessibility = 0.0;
    std::size_t overloaded_services = 0;
    std::size_t overloaded_stations = 0;
    std::size_t congested_edges = 0;
    std::uint64_t evaluated_station_candidates = 0;
    std::uint64_t transfer_candidates = 0;
    double operations_ms = 0.0;
    std::uint64_t state_hash = 0;
};

struct RailPersistentState {
    std::vector<RailNode> nodes;
    std::vector<RailEdge> edges;
    std::vector<RailStation> stations;
    std::vector<RailDepot> depots;
    std::vector<RailService> services;
    RailOperationsMetrics metrics{};
    RailNodeId next_node_id = 1;
    RailEdgeId next_edge_id = 1;
    RailStationId next_station_id = 1;
    RailDepotId next_depot_id = 1;
    RailServiceId next_service_id = 1;
};

class RailNetwork {
public:
    RailNetwork() = default;

    RailConstructionResult build_track(const RailTrackPlacementRequest& request,
        const terrain::TerrainHeightfield& terrain, const terrain::WaterGeographySnapshot* water = nullptr);
    [[nodiscard]] RailBatchConstructionResult build_tracks_atomic(
        std::span<const RailTrackPlacementRequest> requests,
        const terrain::TerrainHeightfield& terrain,
        const terrain::WaterGeographySnapshot* water = nullptr);
    RailStationId add_station(double x, double z, std::string name,
        const terrain::TerrainHeightfield& terrain, std::uint32_t platforms = 2,
        RailElevationMode elevation_mode = RailElevationMode::Surface,
        StationDocumentRevision document_revision = {});
    // Retargeting is intentionally explicit and revision-valued: callers
    // cannot mutate the document behind already-placed stations.
    bool set_station_document(RailStationId station, StationDocumentRevision document_revision);
    RailDepotId add_depot(double x, double z, const terrain::TerrainHeightfield& terrain,
        std::uint32_t trainset_capacity = 8);
    bool remove_edge(RailEdgeId id);
    RailServiceId create_service(std::string name, RailServiceType type,
        std::span<const RailStationId> stops, std::span<const RailEdgeId> route_edges);
    // Creates a service pinned to real station stop nodes.  The legacy
    // station-only overload above remains valid and deterministically maps
    // each station to its track-zero stop before delegating here.
    RailServiceId create_service(std::string name, RailServiceType type,
        std::span<const RailServiceStop> stops, std::span<const RailEdgeId> route_edges);
    // Returns the shortest enabled physical rail path between station
    // connection points.  An empty result means the stations are not joined
    // by snapped rail nodes, so callers must not present a fictional route.
    [[nodiscard]] std::vector<RailEdgeId> route_between_stations(
        RailStationId from, RailStationId to) const;
    // Resolves the shortest enabled physical path from one exact station
    // stop node to another.  Structural station-internal edges participate
    // in the graph but are omitted from the returned player-built route,
    // matching route_between_stations' long-standing contract.
    [[nodiscard]] std::vector<RailEdgeId> route_between_stops(
        const RailServiceStop& from, const RailServiceStop& to) const;
    // Station topology is derived from the legacy station centre on restore,
    // so these accessors are safe for both new games and v1 saves.
    [[nodiscard]] std::vector<RailStationPort> station_ports(RailStationId station) const;
    [[nodiscard]] std::vector<RailStationStop> station_stops(RailStationId station) const;
    // Generic stations normally face east-west.  A restored legacy station
    // whose centre is an endpoint of an authored approach instead inherits
    // that approach tangent, keeping its physical ports and render asset on
    // the same axis as the railway.
    [[nodiscard]] double station_heading_radians(RailStationId station) const noexcept;
    [[nodiscard]] std::optional<RailStationStop> station_stop(RailStationId station,
        std::uint32_t track_index) const;
    // Validates an explicit platform stop, or resolves a legacy station-only
    // request to its deterministic track-zero stop.
    [[nodiscard]] std::optional<RailServiceStop> resolve_service_stop(
        const RailServiceStop& stop) const;
    // Resolve a canonical endpoint of the fixed two-track station.  The
    // parallel helper returns the other track at the same throat; the
    // opposite helper stays on the same track and returns its other throat.
    // Together they let construction submit a true two-track approach as one
    // atomic batch, rather than offsetting a snapped endpoint away from its
    // real rail node.
    [[nodiscard]] std::optional<RailStationPort> station_port(RailStationId station,
        std::uint32_t track_index, std::uint32_t end_index) const;
    [[nodiscard]] std::optional<RailStationPort> parallel_station_port(
        RailStationId station, std::uint32_t track_index, std::uint32_t end_index) const;
    [[nodiscard]] std::optional<RailStationPort> opposite_station_port(
        RailStationId station, std::uint32_t track_index, std::uint32_t end_index) const;
    // Convenience overload for a fresh StationPort snap target.  A stale or
    // non-port target is rejected instead of guessing a different endpoint.
    [[nodiscard]] std::optional<RailStationPort> parallel_station_port(
        const RailSnapTarget& target) const;
    [[nodiscard]] std::optional<RailSnapTarget> find_snap_target(const RailSnapQuery& query) const;
    bool set_service_pattern(RailServiceId id, std::span<const bool> stopping_pattern);
    bool set_service_pattern(RailServiceId id, std::span<const std::uint8_t> stopping_pattern);
    bool set_service_name(RailServiceId id, std::string name);
    bool assign_depot(RailServiceId id, RailDepotId depot);
    bool assign_trainsets(RailServiceId id, std::uint32_t trainsets);
    bool set_service_vehicle_asset(RailServiceId id,
        assets::AssetRevision vehicle_asset);
    bool set_service_state(RailServiceId id, RailOperatingState state);
    void tick(std::uint64_t tick);

    [[nodiscard]] std::span<const RailNode> nodes() const noexcept { return nodes_; }
    [[nodiscard]] std::span<const RailEdge> edges() const noexcept { return edges_; }
    [[nodiscard]] std::span<const RailStation> stations() const noexcept { return stations_; }
    [[nodiscard]] std::span<const RailDepot> depots() const noexcept { return depots_; }
    [[nodiscard]] std::span<const RailService> services() const noexcept { return services_; }
    [[nodiscard]] bool depot_has_physical_connection(RailDepotId depot) const noexcept;
    [[nodiscard]] const RailOperationsMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept { return metrics_.state_hash; }
    [[nodiscard]] bool validate_invariants() const noexcept;
    [[nodiscard]] RailPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const RailPersistentState& state, std::string* error = nullptr);

private:
    [[nodiscard]] RailNode* find_node(RailNodeId id) noexcept;
    [[nodiscard]] RailEdge* find_edge(RailEdgeId id) noexcept;
    [[nodiscard]] RailStation* find_station(RailStationId id) noexcept;
    [[nodiscard]] RailDepot* find_depot(RailDepotId id) noexcept;
    [[nodiscard]] RailService* find_service(RailServiceId id) noexcept;
    [[nodiscard]] const RailNode* find_node(RailNodeId id) const noexcept;
    [[nodiscard]] const RailEdge* find_edge(RailEdgeId id) const noexcept;
    [[nodiscard]] const RailStation* find_station(RailStationId id) const noexcept;
    [[nodiscard]] const RailDepot* find_depot(RailDepotId id) const noexcept;
    void ensure_station_topology();
    void recompute_hash() noexcept;
    void recompute_connectivity();

    std::vector<RailNode> nodes_;
    std::vector<RailEdge> edges_;
    std::vector<RailStation> stations_;
    std::vector<RailDepot> depots_;
    std::vector<RailService> services_;
    RailOperationsMetrics metrics_{};
    RailNodeId next_node_id_ = 1;
    RailEdgeId next_edge_id_ = 1;
    RailStationId next_station_id_ = 1;
    RailDepotId next_depot_id_ = 1;
    RailServiceId next_service_id_ = 1;
};

} // namespace metroplex::rail

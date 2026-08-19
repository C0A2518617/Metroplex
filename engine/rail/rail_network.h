#pragma once

#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/water_geography.h"
#include "engine/transport/network_grade.h"

#include <cstddef>
#include <cstdint>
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
enum class RailServiceType : std::uint8_t { Local, Rapid, Express, Freight };
enum class RailOperatingState : std::uint8_t { Suspended, Active, Disconnected, DepotUnavailable };
enum class RailConstructionStatus : std::uint8_t { Valid, InvalidCoordinate, InvalidGrade, RequiresBridge, RequiresTunnel, InvalidWaterCrossing };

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

struct RailService {
    RailServiceId id = 0;
    std::string name;
    RailServiceType type = RailServiceType::Local;
    RailOperatingState state = RailOperatingState::Suspended;
    RailDepotId depot_id = 0;
    std::vector<RailEdgeId> route_edges;
    std::vector<RailStationId> stops;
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
    RailStationId add_station(double x, double z, std::string name,
        const terrain::TerrainHeightfield& terrain, std::uint32_t platforms = 2,
        RailElevationMode elevation_mode = RailElevationMode::Surface);
    RailDepotId add_depot(double x, double z, const terrain::TerrainHeightfield& terrain,
        std::uint32_t trainset_capacity = 8);
    bool remove_edge(RailEdgeId id);
    RailServiceId create_service(std::string name, RailServiceType type,
        std::span<const RailStationId> stops, std::span<const RailEdgeId> route_edges);
    // Returns the shortest enabled physical rail path between station
    // connection points.  An empty result means the stations are not joined
    // by snapped rail nodes, so callers must not present a fictional route.
    [[nodiscard]] std::vector<RailEdgeId> route_between_stations(
        RailStationId from, RailStationId to) const;
    bool set_service_pattern(RailServiceId id, std::span<const bool> stopping_pattern);
    bool set_service_pattern(RailServiceId id, std::span<const std::uint8_t> stopping_pattern);
    bool assign_depot(RailServiceId id, RailDepotId depot);
    bool assign_trainsets(RailServiceId id, std::uint32_t trainsets);
    bool set_service_state(RailServiceId id, RailOperatingState state);
    void tick(std::uint64_t tick);

    [[nodiscard]] std::span<const RailNode> nodes() const noexcept { return nodes_; }
    [[nodiscard]] std::span<const RailEdge> edges() const noexcept { return edges_; }
    [[nodiscard]] std::span<const RailStation> stations() const noexcept { return stations_; }
    [[nodiscard]] std::span<const RailDepot> depots() const noexcept { return depots_; }
    [[nodiscard]] std::span<const RailService> services() const noexcept { return services_; }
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

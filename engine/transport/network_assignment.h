#pragma once

#include "engine/transport/mobility_demand.h"
#include "engine/transport/road_network.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

namespace metroplex::jobs {
class JobSystem;
}

namespace metroplex::transport {

enum class RoutingStrategy : std::uint8_t {
    PerOD,
    OriginGrouped,
};

struct NetworkAssignmentConfig {
    RoutingStrategy strategy = RoutingStrategy::OriginGrouped;
    bool enable_path_cache = true;
    // Congestion's internal MSA passes consume routes and flows, but not the
    // standalone assignment's path-length, memory, and V/C report.
    bool collect_diagnostics = true;
    std::size_t threads = 1;
};

struct NetworkAssignmentMetrics {
    std::uint64_t network_version = 0;
    std::size_t passenger_od_pairs = 0;
    std::size_t freight_od_pairs = 0;
    std::size_t unique_origins = 0;
    std::uint64_t routing_searches = 0;
    std::uint64_t nodes_settled = 0;
    std::uint64_t edges_relaxed = 0;
    std::uint64_t routed_passenger_pairs = 0;
    std::uint64_t routed_freight_pairs = 0;
    std::uint64_t unrouted_passenger_pairs = 0;
    std::uint64_t unrouted_freight_pairs = 0;
    std::uint64_t path_reconstruction_failures = 0;
    std::uint64_t unreachable_destinations = 0;
    double passenger_volume = 0.0;
    double freight_volume = 0.0;
    double routed_passenger_volume = 0.0;
    double routed_freight_volume = 0.0;
    double unrouted_passenger_volume = 0.0;
    double unrouted_freight_volume = 0.0;
    double passenger_conservation_residual = 0.0;
    double freight_conservation_residual = 0.0;
    double mean_path_edges = 0.0;
    double p90_path_edges = 0.0;
    std::uint32_t maximum_path_edges = 0;
    double network_generation_ms = 0.0;
    double access_mapping_ms = 0.0;
    double shortest_path_ms = 0.0;
    double path_reconstruction_ms = 0.0;
    double routing_wall_ms = 0.0;
    double flow_accumulation_ms = 0.0;
    double assignment_ms = 0.0;
    std::uint64_t cache_hits = 0;
    std::uint64_t cache_misses = 0;
    std::uint64_t edges_over_50_percent = 0;
    std::uint64_t edges_over_80_percent = 0;
    std::uint64_t edges_over_100_percent = 0;
    double max_volume_capacity = 0.0;
    double mean_weighted_volume_capacity = 0.0;
    std::size_t graph_memory_bytes = 0;
    std::size_t access_mapping_memory_bytes = 0;
    std::size_t temporary_routing_memory_bytes = 0;
    std::size_t path_cache_memory_bytes = 0;
    std::size_t link_flow_memory_bytes = 0;
    std::uint64_t state_hash = 0;
    bool stable = true;
};

// Check a complete request before mutating link flows. Malformed requests are
// rejected as a whole, so a failed solve cannot partly replace a valid city.
[[nodiscard]] bool valid_assignment_inputs(const RoadNetwork& network,
    const ChunkAccessMapping& mapping, std::span<const PassengerODFlow> passenger,
    std::span<const FreightODFlow> freight) noexcept;

class AggregateNetworkAssignment {
public:
    explicit AggregateNetworkAssignment(NetworkAssignmentConfig config = {},
        std::shared_ptr<jobs::JobSystem> job_system = {});

    [[nodiscard]] const NetworkAssignmentConfig& config() const noexcept { return config_; }
    [[nodiscard]] const NetworkAssignmentMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept { return metrics_.state_hash; }
    [[nodiscard]] std::span<const std::uint64_t> route_hashes() const noexcept { return route_hashes_; }
    [[nodiscard]] bool validate_invariants(const RoadNetwork& network) const noexcept;

    void assign(
        RoadNetwork& network,
        const ChunkAccessMapping& mapping,
        std::span<const PassengerODFlow> passenger,
        std::span<const FreightODFlow> freight,
        std::span<const double> edge_costs = {});

    // Diagnostic route indices address expanded access-portal requests, not
    // the original regional OD arrays.
    [[nodiscard]] double route_quantity(std::size_t index) const { return requests_.at(index).quantity; }
    [[nodiscard]] bool route_is_freight(std::size_t index) const { return requests_.at(index).is_freight; }
private:
    struct Request {
        RoadNodeId origin = 0;
        RoadNodeId destination = 0;
        double quantity = 0.0;
        bool is_freight = false;
    };
    struct ResolvedPath {
        bool resolved = false;
        bool routable = false;
        std::vector<RoadEdgeId> edges;
    };

    NetworkAssignmentConfig config_{};
    std::shared_ptr<jobs::JobSystem> job_system_;
    NetworkAssignmentMetrics metrics_{};
    std::uint64_t cache_revision_ = 0;
    std::uint64_t cache_cost_hash_ = 0;
    struct CachedPath {
        bool routable = false;
        std::vector<RoadEdgeId> edges;
    };
    std::unordered_map<std::uint64_t, CachedPath> path_cache_;
    std::vector<Request> requests_;
    std::vector<ResolvedPath> resolved_paths_;
    std::vector<std::uint64_t> route_hashes_;
};

} // namespace metroplex::transport

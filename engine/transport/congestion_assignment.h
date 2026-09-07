#pragma once

#include "engine/transport/network_assignment.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace metroplex::transport {

struct CongestionConfig {
    double alpha = 0.15;
    double beta = 4.0;
    double cost_ceiling = 1.0e6;
    double road_mode_share = 0.65;
    double vehicle_occupancy = 1.25;
    double freight_equivalent_factor = 0.25;
    std::uint32_t transport_interval_ticks = 1;
    std::uint32_t max_iterations = 8;
    double convergence_threshold = 0.0;
    std::size_t threads = 1;
    bool enable_path_cache = true;
};

struct CongestionCostResult {
    double cost = 0.0;
    double volume_capacity = 0.0;
    bool clamped = false;
    bool invalid_capacity = false;
};

struct CongestedEdgeMetric {
    RoadEdgeId edge = 0;
    RoadSegmentId source_segment_id = 0;
    double road_equivalent_flow = 0.0;
    double volume_capacity = 0.0;
    double congested_cost = 0.0;
};

[[nodiscard]] CongestionCostResult calculate_congested_cost(
    const RoadEdge& edge,
    double equivalent_flow,
    const CongestionConfig& config = {});

struct CongestionIterationMetrics {
    std::uint32_t iteration = 0;
    double assignment_ms = 0.0;
    double routing_ms = 0.0;
    double cost_update_ms = 0.0;
    double flow_blend_ms = 0.0;
    double max_edge_flow_change = 0.0;
    double mean_weighted_edge_flow_change = 0.0;
    double max_edge_cost_change = 0.0;
    double mean_weighted_edge_cost_change = 0.0;
    double normalized_convergence_error = 0.0;
    double relative_flow_movement = 0.0;
    double max_volume_capacity = 0.0;
    double mean_weighted_volume_capacity = 0.0;
    double free_flow_total_cost = 0.0;
    double congested_total_cost = 0.0;
    double travel_cost_index = 1.0;
    std::uint64_t rerouted_od_pairs = 0;
    double rerouted_volume = 0.0;
    std::uint64_t routing_searches = 0;
    std::uint64_t nodes_settled = 0;
    std::uint64_t edges_relaxed = 0;
    std::uint64_t path_reconstruction_failures = 0;
    std::uint64_t unreachable_destinations = 0;
    std::uint64_t cost_clamped_edges = 0;
    bool stable = true;
};

struct CongestionMetrics {
    std::uint32_t iterations_requested = 0;
    std::uint32_t iterations_performed = 0;
    bool converged = false;
    double total_ms = 0.0;
    double routing_ms = 0.0;
    double cost_update_ms = 0.0;
    double flow_blend_ms = 0.0;
    double max_edge_flow_change = 0.0;
    double mean_weighted_edge_flow_change = 0.0;
    double max_edge_cost_change = 0.0;
    double mean_weighted_edge_cost_change = 0.0;
    double normalized_convergence_error = 0.0;
    double relative_flow_movement = 0.0;
    double free_flow_total_cost = 0.0;
    double congested_total_cost = 0.0;
    double travel_cost_index = 1.0;
    double free_flow_max_flow = 0.0;
    double congested_max_flow = 0.0;
    double free_flow_max_volume_capacity = 0.0;
    double max_volume_capacity = 0.0;
    double mean_weighted_volume_capacity = 0.0;
    std::uint64_t edges_over_50_percent = 0;
    std::uint64_t edges_over_80_percent = 0;
    std::uint64_t edges_over_100_percent = 0;
    std::uint64_t edges_over_150_percent = 0;
    std::uint64_t edges_over_200_percent = 0;
    std::uint64_t cost_clamped_edges = 0;
    std::uint64_t invalid_capacity_edges = 0;
    std::size_t passenger_od_pairs = 0;
    std::size_t freight_od_pairs = 0;
    double passenger_volume = 0.0;
    double freight_volume = 0.0;
    double passenger_road_equivalent_volume = 0.0;
    double freight_road_equivalent_volume = 0.0;
    double total_road_equivalent_volume = 0.0;
    double routed_passenger_volume = 0.0;
    double routed_freight_volume = 0.0;
    double unrouted_passenger_volume = 0.0;
    double unrouted_freight_volume = 0.0;
    double passenger_conservation_residual = 0.0;
    double freight_conservation_residual = 0.0;
    std::uint64_t rerouted_passenger_pairs = 0;
    std::uint64_t rerouted_freight_pairs = 0;
    double rerouted_passenger_volume = 0.0;
    double rerouted_freight_volume = 0.0;
    std::uint64_t routing_searches = 0;
    std::uint64_t nodes_settled = 0;
    std::uint64_t edges_relaxed = 0;
    std::uint64_t path_reconstruction_failures = 0;
    std::uint64_t unreachable_destinations = 0;
    double cost_clamped_flow = 0.0;
    double vc_p50 = 0.0;
    double vc_p75 = 0.0;
    double vc_p90 = 0.0;
    double vc_p95 = 0.0;
    double vc_p99 = 0.0;
    double flow_share_vc_lt_0_5 = 0.0;
    double flow_share_vc_0_5_to_0_8 = 0.0;
    double flow_share_vc_0_8_to_1 = 0.0;
    double flow_share_vc_1_to_1_5 = 0.0;
    double flow_share_vc_1_5_to_2 = 0.0;
    double flow_share_vc_gt_2 = 0.0;
    double iteration4_vs_final_flow_relative_error = 0.0;
    double iteration4_vs_final_vc_category_agreement = 0.0;
    double iteration4_vs_final_top20_overlap = 0.0;
    bool iteration4_quality_reference_available = false;
    std::size_t graph_memory_bytes = 0;
    std::size_t routing_workspace_memory_bytes = 0;
    std::size_t link_flow_memory_bytes = 0;
    std::size_t worker_flow_buffer_memory_bytes = 0;
    std::size_t congestion_state_memory_bytes = 0;
    std::vector<CongestedEdgeMetric> top_congested_edges;
    std::uint64_t state_hash = 0;
    bool stable = true;
    std::vector<CongestionIterationMetrics> iterations;
};

class AggregateCongestionAssignment {
public:
    explicit AggregateCongestionAssignment(CongestionConfig config = {},
        std::shared_ptr<jobs::JobSystem> job_system = {});

    [[nodiscard]] const CongestionConfig& config() const noexcept { return config_; }
    [[nodiscard]] const CongestionMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept { return metrics_.state_hash; }
    [[nodiscard]] bool validate_invariants(const RoadNetwork& network) const noexcept;

    void assign(
        RoadNetwork& network,
        const ChunkAccessMapping& mapping,
        std::span<const PassengerODFlow> passenger,
        std::span<const FreightODFlow> freight);

private:
    CongestionConfig config_{};
    CongestionMetrics metrics_{};
    // One cache per MSA iteration.  The edge-cost vector for an iteration is
    // stable across ordinary cadence updates, while adjacent iterations use
    // different costs. Sharing one cache caused each iteration to evict the
    // preceding one and forced every shortest path to be solved again.
    std::vector<AggregateNetworkAssignment> iteration_assignments_;
    // Cadence updates use the same graph size. Retaining these buffers avoids
    // repeatedly allocating and releasing the MSA workspace on the frame that
    // performs transport assignment.
    std::vector<double> costs_;
    std::vector<double> previous_costs_;
    std::vector<double> previous_passenger_;
    std::vector<double> previous_freight_;
    std::vector<double> candidate_passenger_;
    std::vector<double> candidate_freight_;
    std::vector<double> previous_road_flows_;
    std::vector<std::uint8_t> active_edge_flags_;
    std::vector<RoadEdgeId> active_edges_;
    std::vector<double> iteration4_flows_;
    std::vector<double> iteration4_vc_;
};

} // namespace metroplex::transport

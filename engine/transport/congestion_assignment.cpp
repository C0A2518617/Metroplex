#include "engine/transport/congestion_assignment.h"
#include "engine/jobs/job_system.h"
#include "engine/transport/traffic_limits.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <numeric>

namespace metroplex::transport {
namespace {

double passenger_road_factor(const CongestionConfig& config) noexcept {
    if (!std::isfinite(config.road_mode_share) || !std::isfinite(config.vehicle_occupancy) || config.vehicle_occupancy <= 0.0) return 0.0;
    return std::clamp(config.road_mode_share, 0.0, 1.0) / config.vehicle_occupancy;
}

double equivalent_flow(const RoadEdge& edge, const CongestionConfig& config) noexcept {
    return edge.passenger_flow * passenger_road_factor(config) + config.freight_equivalent_factor * edge.freight_flow;
}

std::array<double, 5U> weighted_percentiles(
    std::vector<std::pair<double, double>> samples) {
    std::array<double, 5U> result{};
    if (samples.empty()) return result;
    std::sort(samples.begin(), samples.end(), [](const auto& left, const auto& right) { return left.first < right.first; });
    const auto total = std::accumulate(samples.begin(), samples.end(), 0.0, [](double sum, const auto& item) { return sum + item.second; });
    if (total <= 0.0) return result;
    constexpr std::array percentiles{0.50, 0.75, 0.90, 0.95, 0.99};
    std::size_t percentile_index = 0U;
    double accumulated = 0.0;
    for (const auto& item : samples) {
        accumulated += item.second;
        while (percentile_index < percentiles.size() &&
            accumulated >= total * percentiles[percentile_index]) {
            result[percentile_index] = item.first;
            ++percentile_index;
        }
        if (percentile_index == percentiles.size()) break;
    }
    for (; percentile_index < result.size(); ++percentile_index)
        result[percentile_index] = samples.back().first;
    return result;
}

struct FlowDiagnostics {
    double total_cost = 0.0;
    double max_flow = 0.0;
    double max_volume_capacity = 0.0;
    double weighted_ratio_sum = 0.0;
    double weighted_ratio_volume = 0.0;
    std::uint64_t over_50 = 0;
    std::uint64_t over_80 = 0;
    std::uint64_t over_100 = 0;
    std::uint64_t over_150 = 0;
    std::uint64_t over_200 = 0;
    std::uint64_t clamped = 0;
    std::uint64_t invalid_capacity = 0;
    double clamped_flow = 0.0;
    std::vector<std::pair<double, double>> vc_samples;
    std::array<double, 6> flow_buckets{};
};

FlowDiagnostics diagnose_flows(const RoadNetwork& network,
    const CongestionConfig& config, bool congested, bool collect_distribution) {
    FlowDiagnostics diagnostics{};
    for (const auto& edge : network.edges()) {
        if (!edge.enabled) continue;
        const auto flow = equivalent_flow(edge, config);
        const auto cost = congested ? edge.congested_cost : edge.free_flow_cost;
        diagnostics.max_flow = std::max(diagnostics.max_flow, flow);
        diagnostics.total_cost += flow * cost;
        if (collect_distribution) {
            const auto cost_result = calculate_congested_cost(edge, flow, config);
            if (cost_result.invalid_capacity) ++diagnostics.invalid_capacity;
            if (congested && cost_result.clamped) {
                ++diagnostics.clamped;
                diagnostics.clamped_flow += flow;
            }
        }
        if (edge.capacity <= 0.0 || !std::isfinite(edge.capacity)) continue;
        const auto ratio = bounded_volume_capacity(flow, edge.capacity);
        if (!std::isfinite(ratio) || ratio < 0.0) continue;
        diagnostics.max_volume_capacity = std::max(diagnostics.max_volume_capacity, ratio);
        if (collect_distribution) {
            if (ratio > 0.5) ++diagnostics.over_50;
            if (ratio > 0.8) ++diagnostics.over_80;
            if (ratio > 1.0) ++diagnostics.over_100;
            if (ratio > 1.5) ++diagnostics.over_150;
            if (ratio > 2.0) ++diagnostics.over_200;
        }
        if (flow > 0.0) {
            diagnostics.weighted_ratio_sum += ratio * flow;
            diagnostics.weighted_ratio_volume += flow;
            if (collect_distribution) {
                diagnostics.vc_samples.emplace_back(ratio, flow);
                if (ratio < 0.5) diagnostics.flow_buckets[0] += flow;
                else if (ratio < 0.8) diagnostics.flow_buckets[1] += flow;
                else if (ratio < 1.0) diagnostics.flow_buckets[2] += flow;
                else if (ratio < 1.5) diagnostics.flow_buckets[3] += flow;
                else if (ratio < 2.0) diagnostics.flow_buckets[4] += flow;
                else diagnostics.flow_buckets[5] += flow;
            }
        }
    }
    return diagnostics;
}

} // namespace

CongestionCostResult calculate_congested_cost(
    const RoadEdge& edge,
    double flow,
    const CongestionConfig& config) {
    const auto free_flow = std::isfinite(edge.free_flow_cost) && edge.free_flow_cost > 0.0 ? edge.free_flow_cost : 1.0;
    const auto ceiling = std::isfinite(config.cost_ceiling) && config.cost_ceiling >= free_flow ? config.cost_ceiling : std::max(1.0e6, free_flow);
    if (!edge.enabled) return {free_flow, 0.0, false, false};
    if (!std::isfinite(edge.capacity) || edge.capacity <= 0.0) return {ceiling, 0.0, true, true};

    const auto safe_flow = std::isfinite(flow) && flow >= 0.0 ? flow : 0.0;
    const auto ratio = bounded_volume_capacity(safe_flow, edge.capacity);
    const auto alpha = std::isfinite(config.alpha) && config.alpha >= 0.0 ? config.alpha : 0.15;
    const auto beta = std::isfinite(config.beta) && config.beta > 0.0 ? config.beta : 4.0;
    if (alpha == 0.0 || ratio == 0.0) return {free_flow, ratio, !std::isfinite(flow) || flow < 0.0, false};

    const auto maximum_factor = std::max(ceiling / free_flow, 1.0);
    double congestion_factor = 0.0;
    if (beta == 4.0) {
        // The shipping configuration uses the canonical BPR fourth power.
        // Multiplication avoids three transcendental calls for every road in
        // every MSA pass while evaluating the same formula.
        const auto squared_ratio = ratio * ratio;
        congestion_factor = alpha * squared_ratio * squared_ratio;
    } else {
        const auto log_multiplier = std::log(alpha) +
            beta * std::log(std::max(ratio, 1.0e-300));
        if (!std::isfinite(log_multiplier) ||
            log_multiplier >= std::log(maximum_factor))
            return {ceiling, ratio, true, false};
        congestion_factor = std::exp(log_multiplier);
    }
    if (!std::isfinite(congestion_factor) || congestion_factor >= maximum_factor)
        return {ceiling, ratio, true, false};
    const auto multiplier = 1.0 + congestion_factor;
    const auto cost = free_flow * multiplier;
    if (!std::isfinite(cost) || cost >= ceiling) return {ceiling, ratio, true, false};
    return {std::max(free_flow, cost), ratio, !std::isfinite(flow) || flow < 0.0, false};
}

AggregateCongestionAssignment::AggregateCongestionAssignment(CongestionConfig config,
    std::shared_ptr<jobs::JobSystem> job_system) : config_(config) {
    config_.alpha = std::isfinite(config_.alpha) ? std::clamp(config_.alpha, 0.0, 100.0) : 0.15;
    config_.beta = std::isfinite(config_.beta) ? std::clamp(config_.beta, 0.1, 16.0) : 4.0;
    config_.cost_ceiling = std::isfinite(config_.cost_ceiling) ? std::clamp(config_.cost_ceiling, 1.0, 1.0e12) : 1.0e6;
    config_.road_mode_share = std::isfinite(config_.road_mode_share) ? std::clamp(config_.road_mode_share, 0.0, 1.0) : 0.65;
    config_.vehicle_occupancy = std::isfinite(config_.vehicle_occupancy) ? std::clamp(config_.vehicle_occupancy, 0.1, 8.0) : 1.25;
    config_.freight_equivalent_factor = std::isfinite(config_.freight_equivalent_factor) ? std::clamp(config_.freight_equivalent_factor, 0.0, 16.0) : 0.25;
    config_.transport_interval_ticks = std::max<std::uint32_t>(1, config_.transport_interval_ticks);
    config_.max_iterations = std::clamp(config_.max_iterations, 1U, maximum_congestion_iterations);
    config_.convergence_threshold = std::isfinite(config_.convergence_threshold) ? std::max(0.0, config_.convergence_threshold) : 0.0;
    config_.threads = bounded_transport_workers(config_.threads);
    if (config_.threads > 1U && !job_system)
        job_system = std::make_shared<jobs::JobSystem>(config_.threads);
    iteration_assignments_.reserve(config_.max_iterations);
    for (std::uint32_t iteration = 0U; iteration < config_.max_iterations;
            ++iteration) {
        NetworkAssignmentConfig assignment_config{};
        assignment_config.strategy = RoutingStrategy::OriginGrouped;
        // The free-flow pass is invariant across ordinary cadence updates.
        // Later MSA passes receive fresh congested costs, so hashing and
        // retaining their paths adds work without cache reuse.
        assignment_config.enable_path_cache =
            config_.enable_path_cache && iteration == 0U;
        assignment_config.collect_diagnostics = false;
        assignment_config.threads = config_.threads;
        iteration_assignments_.emplace_back(assignment_config, job_system);
    }
}

void AggregateCongestionAssignment::assign(
    RoadNetwork& network,
    const ChunkAccessMapping& mapping,
    std::span<const PassengerODFlow> passenger,
    std::span<const FreightODFlow> freight) {
    const auto start = std::chrono::steady_clock::now();
    auto retained_iterations = std::move(metrics_.iterations);
    auto retained_top_edges = std::move(metrics_.top_congested_edges);
    metrics_ = {};
    metrics_.iterations = std::move(retained_iterations);
    metrics_.iterations.clear();
    metrics_.iterations.reserve(config_.max_iterations);
    metrics_.top_congested_edges = std::move(retained_top_edges);
    metrics_.top_congested_edges.clear();
    metrics_.iterations_requested = config_.max_iterations;
    if (!valid_assignment_inputs(network, mapping, passenger, freight)) {
        metrics_.stable = false;
        return;
    }
    metrics_.passenger_od_pairs = passenger.size();
    metrics_.freight_od_pairs = freight.size();
    metrics_.graph_memory_bytes = network.graph_memory_bytes();
    metrics_.link_flow_memory_bytes = network.edges().size() * sizeof(double) * 2U;
    metrics_.routing_workspace_memory_bytes = network.nodes().size() * (sizeof(double) + sizeof(RoadEdgeId)) * config_.threads;
    metrics_.worker_flow_buffer_memory_bytes = 0;
    metrics_.congestion_state_memory_bytes = network.edges().size() * (sizeof(double) * 3U);

    const auto edge_count = network.edges().size();
    costs_.resize(edge_count);
    previous_costs_.resize(edge_count);
    previous_passenger_.resize(edge_count);
    previous_freight_.resize(edge_count);
    candidate_passenger_.resize(edge_count);
    candidate_freight_.resize(edge_count);
    previous_road_flows_.resize(edge_count);
    active_edge_flags_.resize(edge_count);
    std::fill(previous_passenger_.begin(), previous_passenger_.end(), 0.0);
    std::fill(previous_freight_.begin(), previous_freight_.end(), 0.0);
    std::fill(previous_road_flows_.begin(), previous_road_flows_.end(), 0.0);
    std::fill(active_edge_flags_.begin(), active_edge_flags_.end(),
        std::uint8_t{0});
    auto& costs = costs_;
    auto& previous_costs = previous_costs_;
    auto& previous_passenger = previous_passenger_;
    auto& previous_freight = previous_freight_;
    auto& candidate_passenger = candidate_passenger_;
    auto& candidate_freight = candidate_freight_;
    auto& previous_road_flows = previous_road_flows_;
    auto& active_edge_flags = active_edge_flags_;
    auto& active_edges = active_edges_;
    active_edges.clear();
    active_edges.reserve(network.edges().size());
    double inactive_cost_weight = 0.0;
    auto& iteration4_flows = iteration4_flows_;
    auto& iteration4_vc = iteration4_vc_;
    iteration4_flows.clear();
    iteration4_vc.clear();
    for (std::size_t edge_index = 0; edge_index < network.edges().size(); ++edge_index) {
        auto& edge = network.edges()[edge_index];
        const bool valid_cost = std::isfinite(edge.free_flow_cost) &&
            edge.free_flow_cost > 0.0 && edge.free_flow_cost <= maximum_traffic_cost;
        const auto baseline = valid_cost ? edge.free_flow_cost : config_.cost_ceiling;
        if (!valid_cost) metrics_.stable = false;
        costs[edge_index] = valid_cost ? baseline : std::numeric_limits<double>::infinity();
        previous_costs[edge_index] = costs[edge_index];
        edge.congested_cost = baseline;
        const auto baseline_weight = std::max(baseline, 1.0);
        inactive_cost_weight += baseline_weight;
        if (!valid_cost || !edge.enabled || !std::isfinite(edge.capacity) || edge.capacity <= 0.0) {
            active_edge_flags[edge_index] = 1U;
            active_edges.push_back(static_cast<RoadEdgeId>(edge_index));
            inactive_cost_weight -= baseline_weight;
        }
    }
    network.reset_flows();

    std::vector<std::uint64_t> free_flow_routes;
    double free_flow_total_cost = 0.0;
    const auto passenger_factor = passenger_road_factor(config_);
    for (std::uint32_t iteration = 0; iteration < config_.max_iterations; ++iteration) {
        auto& assignment = iteration_assignments_[iteration];
        const auto routing_costs = iteration == 0 ? std::span<const double>{} : std::span<const double>(costs);
        assignment.assign(network, mapping, passenger, freight, routing_costs);
        const auto assignment_metrics = assignment.metrics();
        metrics_.passenger_volume = assignment_metrics.passenger_volume;
        metrics_.freight_volume = assignment_metrics.freight_volume;
        metrics_.routed_passenger_volume = assignment_metrics.routed_passenger_volume;
        metrics_.routed_freight_volume = assignment_metrics.routed_freight_volume;
        metrics_.unrouted_passenger_volume = assignment_metrics.unrouted_passenger_volume;
        metrics_.unrouted_freight_volume = assignment_metrics.unrouted_freight_volume;
        metrics_.passenger_conservation_residual = assignment_metrics.passenger_conservation_residual;
        metrics_.freight_conservation_residual = assignment_metrics.freight_conservation_residual;
        bool added_active_edge = false;
        for (RoadEdgeId edge_index = 0; edge_index < network.edges().size(); ++edge_index) {
            candidate_passenger[edge_index] = network.edges()[edge_index].passenger_flow;
            candidate_freight[edge_index] = network.edges()[edge_index].freight_flow;
            if (active_edge_flags[edge_index] == 0U &&
                (candidate_passenger[edge_index] > 0.0 ||
                    candidate_freight[edge_index] > 0.0)) {
                active_edge_flags[edge_index] = 1U;
                active_edges.push_back(edge_index);
                inactive_cost_weight -= std::max(costs[edge_index], 1.0);
                added_active_edge = true;
            }
        }
        if (added_active_edge) std::sort(active_edges.begin(), active_edges.end());
        if (iteration == 0U) {
            free_flow_routes.assign(assignment.route_hashes().begin(), assignment.route_hashes().end());
        }

        CongestionIterationMetrics iteration_metrics{};
        iteration_metrics.iteration = iteration + 1;
        iteration_metrics.assignment_ms = assignment_metrics.assignment_ms;
        iteration_metrics.routing_ms = assignment_metrics.routing_wall_ms;
        iteration_metrics.routing_searches = assignment_metrics.routing_searches;
        iteration_metrics.nodes_settled = assignment_metrics.nodes_settled;
        iteration_metrics.edges_relaxed = assignment_metrics.edges_relaxed;
        iteration_metrics.path_reconstruction_failures = assignment_metrics.path_reconstruction_failures;
        iteration_metrics.unreachable_destinations = assignment_metrics.unreachable_destinations;
        metrics_.rerouted_passenger_pairs = 0;
        metrics_.rerouted_freight_pairs = 0;
        metrics_.rerouted_passenger_volume = 0.0;
        metrics_.rerouted_freight_volume = 0.0;
        for (std::size_t route_index = 0; route_index < assignment.route_hashes().size() && route_index < free_flow_routes.size(); ++route_index) {
            if (assignment.route_hashes()[route_index] == free_flow_routes[route_index]) continue;
            ++iteration_metrics.rerouted_od_pairs;
            const auto quantity = assignment.route_quantity(route_index);
            iteration_metrics.rerouted_volume += quantity;
            if (!assignment.route_is_freight(route_index)) {
                ++metrics_.rerouted_passenger_pairs;
                metrics_.rerouted_passenger_volume += quantity;
            } else {
                ++metrics_.rerouted_freight_pairs;
                metrics_.rerouted_freight_volume += quantity;
            }
        }

        const auto blend_start = std::chrono::steady_clock::now();
        const auto step = 1.0 / static_cast<double>(iteration + 1U);
        for (const auto edge_index : active_edges) {
            previous_passenger[edge_index] += step * (candidate_passenger[edge_index] - previous_passenger[edge_index]);
            previous_freight[edge_index] += step * (candidate_freight[edge_index] - previous_freight[edge_index]);
            auto& edge = network.edges()[edge_index];
            edge.passenger_flow = previous_passenger[edge_index];
            edge.freight_flow = previous_freight[edge_index];
            edge.passenger_road_equivalent_flow = edge.passenger_flow * passenger_factor;
            edge.freight_road_equivalent_flow =
                edge.freight_flow * config_.freight_equivalent_factor;
        }
        iteration_metrics.flow_blend_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - blend_start).count();

        const auto cost_start = std::chrono::steady_clock::now();
        double flow_change_sum = 0.0;
        double flow_change_weight = static_cast<double>(
            network.edges().size() - active_edges.size());
        double flow_change_l1 = 0.0;
        double flow_total = 0.0;
        double cost_change_sum = 0.0;
        double cost_change_weight = inactive_cost_weight;
        double iteration_total_cost = 0.0;
        double iteration_max_volume_capacity = 0.0;
        double iteration_weighted_ratio_sum = 0.0;
        double iteration_weighted_ratio_volume = 0.0;
        for (const auto edge_index : active_edges) {
            const auto& edge = network.edges()[edge_index];
            const auto flow = edge.passenger_road_equivalent_flow +
                edge.freight_road_equivalent_flow;
            const auto previous_flow = previous_road_flows[edge_index];
            const auto flow_change = std::abs(flow - previous_flow);
            iteration_metrics.max_edge_flow_change = std::max(iteration_metrics.max_edge_flow_change, flow_change);
            const auto flow_weight = std::max({flow, previous_flow, 1.0});
            flow_change_sum += flow_change * flow_weight;
            flow_change_weight += flow_weight;
            flow_change_l1 += flow_change;
            flow_total += flow;

            const bool valid_cost = std::isfinite(edge.free_flow_cost) &&
                edge.free_flow_cost > 0.0 && edge.free_flow_cost <= maximum_traffic_cost;
            const auto cost_result = calculate_congested_cost(edge, flow, config_);
            costs[edge_index] = edge.enabled && valid_cost && !cost_result.invalid_capacity ? cost_result.cost : std::numeric_limits<double>::infinity();
            network.edges()[edge_index].congested_cost = cost_result.cost;
            previous_road_flows[edge_index] = flow;
            if (cost_result.clamped) ++iteration_metrics.cost_clamped_edges;
            if (edge.enabled) {
                iteration_total_cost += flow * cost_result.cost;
                if (iteration == 0U)
                    metrics_.free_flow_max_flow =
                        std::max(metrics_.free_flow_max_flow, flow);
                if (edge.capacity > 0.0 && std::isfinite(edge.capacity)) {
                    const auto ratio = bounded_volume_capacity(flow, edge.capacity);
                    if (std::isfinite(ratio) && ratio >= 0.0) {
                        iteration_max_volume_capacity =
                            std::max(iteration_max_volume_capacity, ratio);
                        if (flow > 0.0) {
                            iteration_weighted_ratio_sum += ratio * flow;
                            iteration_weighted_ratio_volume += flow;
                        }
                    }
                }
                if (iteration == 0U && flow > 0.0 && valid_cost)
                    free_flow_total_cost += flow * edge.free_flow_cost;
            }
            const auto current_cost = costs[edge_index];
            const auto previous_cost = previous_costs[edge_index];
            if (std::isfinite(current_cost) && std::isfinite(previous_cost)) {
                const auto cost_change = std::abs(current_cost - previous_cost);
                iteration_metrics.max_edge_cost_change = std::max(iteration_metrics.max_edge_cost_change, cost_change);
                const auto cost_weight = std::max({current_cost, previous_cost, 1.0});
                cost_change_sum += cost_change * cost_weight;
                cost_change_weight += cost_weight;
            } else if (std::isfinite(current_cost) != std::isfinite(previous_cost)) {
                iteration_metrics.max_edge_cost_change = std::max(iteration_metrics.max_edge_cost_change, config_.cost_ceiling);
                cost_change_sum += config_.cost_ceiling;
                cost_change_weight += config_.cost_ceiling;
            }
        }
        iteration_metrics.cost_update_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - cost_start).count();
        iteration_metrics.mean_weighted_edge_flow_change = flow_change_weight > 0.0 ? flow_change_sum / flow_change_weight : 0.0;
        iteration_metrics.relative_flow_movement = flow_total > 0.0 ? flow_change_l1 / flow_total : 0.0;
        iteration_metrics.mean_weighted_edge_cost_change = cost_change_weight > 0.0 ? cost_change_sum / cost_change_weight : 0.0;
        iteration_metrics.normalized_convergence_error = std::max(
            iteration_metrics.max_edge_flow_change / std::max(1.0, metrics_.free_flow_max_flow),
            iteration_metrics.max_edge_cost_change / std::max(1.0, config_.cost_ceiling));
        if (iteration == 0U)
            metrics_.free_flow_max_volume_capacity = iteration_max_volume_capacity;
        iteration_metrics.max_volume_capacity = iteration_max_volume_capacity;
        iteration_metrics.mean_weighted_volume_capacity =
            iteration_weighted_ratio_volume > 0.0 ?
                iteration_weighted_ratio_sum / iteration_weighted_ratio_volume : 0.0;
        iteration_metrics.free_flow_total_cost = free_flow_total_cost;
        iteration_metrics.congested_total_cost = iteration_total_cost;
        iteration_metrics.travel_cost_index = free_flow_total_cost > 0.0 ?
            iteration_total_cost / free_flow_total_cost : 1.0;
        if (iteration + 1U == 4U) {
            iteration4_flows.resize(network.edges().size());
            iteration4_vc.resize(network.edges().size());
            for (std::size_t edge_index = 0; edge_index < network.edges().size(); ++edge_index) {
                iteration4_flows[edge_index] =
                    network.edges()[edge_index].passenger_road_equivalent_flow +
                    network.edges()[edge_index].freight_road_equivalent_flow;
                iteration4_vc[edge_index] = bounded_volume_capacity(iteration4_flows[edge_index], network.edges()[edge_index].capacity);
            }
        }
        iteration_metrics.stable = assignment_metrics.stable && std::isfinite(iteration_metrics.travel_cost_index);
        metrics_.iterations.push_back(iteration_metrics);

        metrics_.routing_ms += iteration_metrics.routing_ms;
        metrics_.cost_update_ms += iteration_metrics.cost_update_ms;
        metrics_.flow_blend_ms += iteration_metrics.flow_blend_ms;
        metrics_.routing_searches += iteration_metrics.routing_searches;
        metrics_.nodes_settled += iteration_metrics.nodes_settled;
        metrics_.edges_relaxed += iteration_metrics.edges_relaxed;
        metrics_.path_reconstruction_failures += iteration_metrics.path_reconstruction_failures;
        metrics_.unreachable_destinations += iteration_metrics.unreachable_destinations;
        metrics_.max_edge_flow_change = iteration_metrics.max_edge_flow_change;
        metrics_.mean_weighted_edge_flow_change = iteration_metrics.mean_weighted_edge_flow_change;
        metrics_.max_edge_cost_change = iteration_metrics.max_edge_cost_change;
        metrics_.mean_weighted_edge_cost_change = iteration_metrics.mean_weighted_edge_cost_change;
        metrics_.normalized_convergence_error = iteration_metrics.normalized_convergence_error;
        metrics_.relative_flow_movement = iteration_metrics.relative_flow_movement;
        metrics_.stable = metrics_.stable && iteration_metrics.stable;
        ++metrics_.iterations_performed;
        for (const auto edge_index : active_edges)
            previous_costs[edge_index] = costs[edge_index];
        if (config_.convergence_threshold > 0.0 && iteration_metrics.normalized_convergence_error <= config_.convergence_threshold) {
            metrics_.converged = true;
            break;
        }
    }

    const auto final_diagnostics = diagnose_flows(network, config_, true, true);
    metrics_.free_flow_total_cost = free_flow_total_cost;
    metrics_.congested_total_cost = final_diagnostics.total_cost;
    metrics_.travel_cost_index = free_flow_total_cost > 0.0 ? final_diagnostics.total_cost / free_flow_total_cost : 1.0;
    metrics_.congested_max_flow = final_diagnostics.max_flow;
    metrics_.max_volume_capacity = final_diagnostics.max_volume_capacity;
    metrics_.mean_weighted_volume_capacity = final_diagnostics.weighted_ratio_volume > 0.0 ? final_diagnostics.weighted_ratio_sum / final_diagnostics.weighted_ratio_volume : 0.0;
    metrics_.edges_over_50_percent = final_diagnostics.over_50;
    metrics_.edges_over_80_percent = final_diagnostics.over_80;
    metrics_.edges_over_100_percent = final_diagnostics.over_100;
    metrics_.edges_over_150_percent = final_diagnostics.over_150;
    metrics_.edges_over_200_percent = final_diagnostics.over_200;
    metrics_.cost_clamped_edges = final_diagnostics.clamped;
    metrics_.invalid_capacity_edges = final_diagnostics.invalid_capacity;
    metrics_.cost_clamped_flow = final_diagnostics.clamped_flow;
    const auto vc_percentiles = weighted_percentiles(final_diagnostics.vc_samples);
    metrics_.vc_p50 = vc_percentiles[0];
    metrics_.vc_p75 = vc_percentiles[1];
    metrics_.vc_p90 = vc_percentiles[2];
    metrics_.vc_p95 = vc_percentiles[3];
    metrics_.vc_p99 = vc_percentiles[4];
    if (final_diagnostics.weighted_ratio_volume > 0.0) {
        metrics_.flow_share_vc_lt_0_5 = final_diagnostics.flow_buckets[0] / final_diagnostics.weighted_ratio_volume;
        metrics_.flow_share_vc_0_5_to_0_8 = final_diagnostics.flow_buckets[1] / final_diagnostics.weighted_ratio_volume;
        metrics_.flow_share_vc_0_8_to_1 = final_diagnostics.flow_buckets[2] / final_diagnostics.weighted_ratio_volume;
        metrics_.flow_share_vc_1_to_1_5 = final_diagnostics.flow_buckets[3] / final_diagnostics.weighted_ratio_volume;
        metrics_.flow_share_vc_1_5_to_2 = final_diagnostics.flow_buckets[4] / final_diagnostics.weighted_ratio_volume;
        metrics_.flow_share_vc_gt_2 = final_diagnostics.flow_buckets[5] / final_diagnostics.weighted_ratio_volume;
    }
    metrics_.passenger_road_equivalent_volume = metrics_.passenger_volume * passenger_road_factor(config_);
    metrics_.freight_road_equivalent_volume = metrics_.freight_volume * config_.freight_equivalent_factor;
    metrics_.total_road_equivalent_volume = metrics_.passenger_road_equivalent_volume + metrics_.freight_road_equivalent_volume;

    std::vector<CongestedEdgeMetric> top_edges;
    top_edges.reserve(network.edges().size());
    for (RoadEdgeId edge_id = 0; edge_id < network.edges().size(); ++edge_id) {
        const auto& edge = network.edges()[edge_id];
        if (!edge.enabled || !std::isfinite(edge.capacity) || edge.capacity <= 0.0) continue;
        top_edges.push_back({edge_id, edge.source_segment_id, equivalent_flow(edge, config_), bounded_volume_capacity(equivalent_flow(edge, config_), edge.capacity), edge.congested_cost});
    }
    const auto top_edge_count = std::min<std::size_t>(20U, top_edges.size());
    std::partial_sort(top_edges.begin(), top_edges.begin() + top_edge_count,
        top_edges.end(), [](const auto& left, const auto& right) {
        if (left.volume_capacity != right.volume_capacity) return left.volume_capacity > right.volume_capacity;
        return left.edge < right.edge;
    });
    top_edges.resize(top_edge_count);
    metrics_.top_congested_edges = std::move(top_edges);

    if (iteration4_flows.size() == network.edges().size() && metrics_.iterations_performed > 4) {
        double difference = 0.0;
        double final_flow = 0.0;
        std::uint64_t category_matches = 0;
        std::vector<RoadEdgeId> iteration4_top(network.edges().size());
        std::vector<RoadEdgeId> final_top(network.edges().size());
        std::iota(iteration4_top.begin(), iteration4_top.end(), 0U);
        std::iota(final_top.begin(), final_top.end(), 0U);
        const auto category = [](double value) {
            if (value < 0.5) return 0;
            if (value < 0.8) return 1;
            if (value < 1.0) return 2;
            if (value < 1.5) return 3;
            if (value < 2.0) return 4;
            return 5;
        };
        for (RoadEdgeId edge_id = 0; edge_id < network.edges().size(); ++edge_id) {
            const auto final_edge_flow = equivalent_flow(network.edges()[edge_id], config_);
            const auto final_vc = bounded_volume_capacity(final_edge_flow, network.edges()[edge_id].capacity);
            difference += std::abs(iteration4_flows[edge_id] - final_edge_flow);
            if (category(iteration4_vc[edge_id]) == category(final_vc)) ++category_matches;
        }
        final_flow = 0.0;
        for (RoadEdgeId edge_id = 0; edge_id < network.edges().size(); ++edge_id) final_flow += equivalent_flow(network.edges()[edge_id], config_);
        const auto compared_edge_count = std::min<std::size_t>(20U,
            iteration4_top.size());
        std::partial_sort(iteration4_top.begin(),
            iteration4_top.begin() + compared_edge_count, iteration4_top.end(),
            [&iteration4_vc](RoadEdgeId left, RoadEdgeId right) {
                return iteration4_vc[left] > iteration4_vc[right];
            });
        std::partial_sort(final_top.begin(), final_top.begin() + compared_edge_count,
            final_top.end(), [&network, &config = config_](RoadEdgeId left, RoadEdgeId right) {
            const auto left_vc = bounded_volume_capacity(equivalent_flow(network.edges()[left], config), network.edges()[left].capacity);
            const auto right_vc = bounded_volume_capacity(equivalent_flow(network.edges()[right], config), network.edges()[right].capacity);
            return left_vc > right_vc;
        });
        std::uint64_t overlap = 0;
        for (std::size_t i = 0; i < compared_edge_count; ++i) {
            if (std::find(final_top.begin(), final_top.begin() + compared_edge_count,
                    iteration4_top[i]) != final_top.begin() + compared_edge_count)
                ++overlap;
        }
        metrics_.iteration4_vs_final_flow_relative_error = final_flow > 0.0 ? difference / final_flow : 0.0;
        metrics_.iteration4_vs_final_vc_category_agreement = network.edges().empty() ? 1.0 : static_cast<double>(category_matches) / network.edges().size();
        metrics_.iteration4_vs_final_top20_overlap =
            static_cast<double>(overlap) / 20.0;
        metrics_.iteration4_quality_reference_available = true;
    }
    metrics_.stable = metrics_.stable && std::isfinite(metrics_.travel_cost_index) && std::isfinite(metrics_.congested_total_cost);
    metrics_.state_hash = network.state_hash();
    metrics_.total_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

bool AggregateCongestionAssignment::validate_invariants(const RoadNetwork& network) const noexcept {
    if (!metrics_.stable || metrics_.iterations_performed == 0 || !std::isfinite(metrics_.travel_cost_index) || metrics_.travel_cost_index < 1.0 ||
        !std::isfinite(metrics_.passenger_conservation_residual) || !std::isfinite(metrics_.freight_conservation_residual) ||
        metrics_.passenger_conservation_residual > 1.0e-5 || metrics_.freight_conservation_residual > 1.0e-5) return false;
    for (const auto& edge : network.edges()) {
        if (!std::isfinite(edge.passenger_flow) || !std::isfinite(edge.freight_flow) || edge.passenger_flow < 0.0 || edge.freight_flow < 0.0) return false;
        if (edge.enabled && (!std::isfinite(edge.congested_cost) || edge.congested_cost <= 0.0 || edge.congested_cost < edge.free_flow_cost)) return false;
    }
    return true;
}

} // namespace metroplex::transport

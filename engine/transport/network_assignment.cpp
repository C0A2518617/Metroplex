#include "engine/transport/network_assignment.h"
#include "engine/jobs/job_system.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>
#include <numeric>
#include <queue>
#include <utility>

namespace metroplex::transport {
namespace {

constexpr RoadEdgeId invalid_edge = std::numeric_limits<RoadEdgeId>::max();
constexpr double infinity = std::numeric_limits<double>::infinity();

std::uint64_t path_key(RoadNodeId origin, RoadNodeId destination) noexcept {
    return (static_cast<std::uint64_t>(origin) << 32U) | destination;
}

struct TreeResult {
    std::vector<double> distance;
    std::vector<RoadEdgeId> predecessor;
    std::uint64_t nodes_settled = 0;
    std::uint64_t edges_relaxed = 0;
};

struct QueueItem {
    double distance = 0.0;
    RoadNodeId node = 0;

    bool operator>(const QueueItem& other) const noexcept {
        if (distance != other.distance) return distance > other.distance;
        return node > other.node;
    }
};

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash * 0x100000001B3ULL;
}

std::uint64_t double_bits(double value) noexcept { return std::bit_cast<std::uint64_t>(value); }

std::uint64_t route_hash(std::span<const RoadEdgeId> edges, bool routable) noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    hash = mix(hash, routable ? 1ULL : 0ULL);
    for (const auto edge : edges) hash = mix(hash, edge);
    return hash;
}

TreeResult dijkstra(
    const RoadNetwork& network,
    RoadNodeId origin,
    std::span<const double> edge_costs,
    std::span<const std::uint8_t> target_nodes) {
    TreeResult result;
    result.distance.assign(network.nodes().size(), infinity);
    result.predecessor.assign(network.nodes().size(), invalid_edge);
    result.distance[origin] = 0.0;
    std::priority_queue<QueueItem, std::vector<QueueItem>, std::greater<>> queue;
    queue.push({0.0, origin});
    std::size_t remaining_targets = 0;
    for (const auto target : target_nodes) remaining_targets += target != 0 ? 1U : 0U;
    while (!queue.empty()) {
        const auto current = queue.top();
        queue.pop();
        if (current.distance != result.distance[current.node]) continue;
        ++result.nodes_settled;
        if (current.node < target_nodes.size() && target_nodes[current.node] != 0) {
            if (remaining_targets > 0) --remaining_targets;
            if (remaining_targets == 0) break;
        }
        for (const auto edge_id : network.outgoing_edges(current.node)) {
            const auto& edge = network.edges()[edge_id];
            const auto cost = edge_costs.empty() ? edge.free_flow_cost : edge_costs[edge_id];
            if (!edge.enabled || !std::isfinite(cost) || cost < 0.0) continue;
            ++result.edges_relaxed;
            const auto candidate = current.distance + cost;
            if (candidate < result.distance[edge.to] ||
                (candidate == result.distance[edge.to] && edge_id < result.predecessor[edge.to])) {
                result.distance[edge.to] = candidate;
                result.predecessor[edge.to] = edge_id;
                queue.push({candidate, edge.to});
            }
        }
    }
    return result;
}

std::vector<RoadEdgeId> reconstruct_path(
    const RoadNetwork& network,
    RoadNodeId origin,
    RoadNodeId destination,
    const std::vector<RoadEdgeId>& predecessor) {
    std::vector<RoadEdgeId> path;
    if (origin == destination) return path;
    auto node = destination;
    for (std::size_t step = 0; step < network.nodes().size() && node != origin; ++step) {
        const auto edge_id = predecessor[node];
        if (edge_id == invalid_edge) return {};
        path.push_back(edge_id);
        node = network.edges()[edge_id].from;
    }
    if (node != origin) return {};
    std::reverse(path.begin(), path.end());
    return path;
}

double weighted_percentile(std::vector<std::pair<double, double>> samples, double percentile) {
    if (samples.empty()) return 0.0;
    std::sort(samples.begin(), samples.end(), [](const auto& left, const auto& right) { return left.first < right.first; });
    const auto total = std::accumulate(samples.begin(), samples.end(), 0.0, [](double sum, const auto& sample) { return sum + sample.second; });
    if (total <= 0.0) return 0.0;
    const auto target = total * percentile;
    double accumulated = 0.0;
    for (const auto& sample : samples) {
        accumulated += sample.second;
        if (accumulated >= target) return sample.first;
    }
    return samples.back().first;
}

} // namespace

AggregateNetworkAssignment::AggregateNetworkAssignment(NetworkAssignmentConfig config) : config_(config) {}

void AggregateNetworkAssignment::assign(
    RoadNetwork& network,
    const ChunkAccessMapping& mapping,
    std::span<const PassengerODFlow> passenger,
    std::span<const FreightODFlow> freight,
    std::span<const double> edge_costs) {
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

    const auto assignment_start = std::chrono::steady_clock::now();
    if (edge_costs.size() != 0 && edge_costs.size() != network.edges().size()) {
        metrics_ = {};
        metrics_.stable = false;
        return;
    }
    std::uint64_t cost_hash = 1469598103934665603ULL;
    for (std::size_t edge_index = 0; edge_index < network.edges().size(); ++edge_index) {
        const auto cost = edge_costs.empty() ? network.edges()[edge_index].free_flow_cost : edge_costs[edge_index];
        cost_hash = mix(cost_hash, double_bits(cost));
    }
    if (cache_revision_ != network.revision() || cache_cost_hash_ != cost_hash) {
        path_cache_.clear();
        cache_revision_ = network.revision();
        cache_cost_hash_ = cost_hash;
    }
    network.reset_flows();
    metrics_ = {};
    metrics_.network_version = network.revision();
    metrics_.passenger_od_pairs = passenger.size();
    metrics_.freight_od_pairs = freight.size();
    metrics_.graph_memory_bytes = network.graph_memory_bytes();
    metrics_.access_mapping_memory_bytes = mapping.memory_bytes();
    metrics_.link_flow_memory_bytes = network.edges().size() * sizeof(double) * 2U;

    std::vector<Request> requests;
    requests.reserve(passenger.size() + freight.size());
    const auto append_request = [&](RoadNodeId origin, RoadNodeId destination, double quantity, bool is_freight) {
        if (!std::isfinite(quantity) || quantity < 0.0 || origin >= network.nodes().size() || destination >= network.nodes().size()) {
            metrics_.stable = false;
            return;
        }
        requests.push_back({origin, destination, quantity, is_freight});
        if (is_freight) metrics_.freight_volume += quantity;
        else metrics_.passenger_volume += quantity;
    };
    for (const auto& flow : passenger) {
        if (flow.origin >= mapping.access_nodes.size() || flow.destination >= mapping.access_nodes.size()) {
            metrics_.stable = false;
            continue;
        }
        append_request(mapping.access_nodes[flow.origin], mapping.access_nodes[flow.destination], flow.quantity, false);
    }
    for (const auto& flow : freight) {
        if (flow.origin >= mapping.access_nodes.size() || flow.destination >= mapping.access_nodes.size()) {
            metrics_.stable = false;
            continue;
        }
        append_request(mapping.access_nodes[flow.origin], mapping.access_nodes[flow.destination], flow.quantity, true);
    }

    route_hashes_.assign(requests.size(), 0);

    std::vector<bool> origin_seen(network.nodes().size(), false);
    for (const auto& request : requests) {
        if (!origin_seen[request.origin]) {
            origin_seen[request.origin] = true;
            ++metrics_.unique_origins;
        }
    }

    std::vector<ResolvedPath> resolved(requests.size());
    const auto resolve_from_tree = [&](std::size_t request_index, const TreeResult& tree) {
        const auto reconstruction_start = std::chrono::steady_clock::now();
        const auto& request = requests[request_index];
        auto path = reconstruct_path(network, request.origin, request.destination, tree.predecessor);
        metrics_.path_reconstruction_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - reconstruction_start).count();
        if (request.origin != request.destination && std::isfinite(tree.distance[request.destination]) && path.empty()) ++metrics_.path_reconstruction_failures;
        resolved[request_index].resolved = true;
        resolved[request_index].routable = request.origin == request.destination ||
            (request.destination < tree.distance.size() && std::isfinite(tree.distance[request.destination]) &&
             (request.origin == request.destination || !path.empty()));
        resolved[request_index].edges = std::move(path);
    };

    const auto routing_wall_start = std::chrono::steady_clock::now();
    if (config_.strategy == RoutingStrategy::PerOD) {
        for (std::size_t request_index = 0; request_index < requests.size(); ++request_index) {
            auto& resolved_path = resolved[request_index];
            const auto& request = requests[request_index];
            const auto key = path_key(request.origin, request.destination);
            if (request.origin == request.destination) {
                resolved_path = {true, true, {}};
                continue;
            }
            if (config_.enable_path_cache) {
                const auto found = path_cache_.find(key);
                if (found != path_cache_.end()) {
                    ++metrics_.cache_hits;
                    resolved_path = {true, found->second.routable, found->second.edges};
                    continue;
                }
                ++metrics_.cache_misses;
            }
            const auto shortest_start = std::chrono::steady_clock::now();
            const auto tree = dijkstra(network, request.origin, edge_costs, {});
            metrics_.shortest_path_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - shortest_start).count();
            ++metrics_.routing_searches;
            metrics_.nodes_settled += tree.nodes_settled;
            metrics_.edges_relaxed += tree.edges_relaxed;
            resolve_from_tree(request_index, tree);
            if (config_.enable_path_cache) path_cache_[key] = {resolved_path.routable, resolved_path.edges};
        }
    } else if (config_.threads > 1) {
        struct OriginStats {
            std::uint64_t routing_searches = 0;
            std::uint64_t nodes_settled = 0;
            std::uint64_t edges_relaxed = 0;
            double shortest_path_ms = 0.0;
            double path_reconstruction_ms = 0.0;
            std::uint64_t path_reconstruction_failures = 0;
            std::uint64_t unreachable_destinations = 0;
        };
        std::vector<std::vector<std::size_t>> by_origin(network.nodes().size());
        for (std::size_t request_index = 0; request_index < requests.size(); ++request_index) by_origin[requests[request_index].origin].push_back(request_index);
        std::vector<std::vector<RoadNodeId>> missing_by_origin(network.nodes().size());
        for (RoadNodeId origin = 0; origin < by_origin.size(); ++origin) {
            if (by_origin[origin].empty()) continue;
            std::vector<std::uint8_t> destination_seen(network.nodes().size(), 0);
            for (const auto request_index : by_origin[origin]) {
                auto& resolved_path = resolved[request_index];
                const auto& request = requests[request_index];
                if (request.origin == request.destination) {
                    resolved_path = {true, true, {}};
                    continue;
                }
                const auto key = path_key(request.origin, request.destination);
                if (config_.enable_path_cache) {
                    const auto found = path_cache_.find(key);
                    if (found != path_cache_.end()) {
                        ++metrics_.cache_hits;
                        resolved_path = {true, found->second.routable, found->second.edges};
                        continue;
                    }
                    ++metrics_.cache_misses;
                }
                if (destination_seen[request.destination] == 0) {
                    destination_seen[request.destination] = 1;
                    missing_by_origin[origin].push_back(request.destination);
                }
            }
        }
        std::vector<OriginStats> origin_stats(network.nodes().size());
        jobs::JobSystem jobs(config_.threads);
        for (RoadNodeId origin = 0; origin < by_origin.size(); ++origin) {
            if (missing_by_origin[origin].empty()) continue;
            jobs.submit([&, origin] {
                auto& stats = origin_stats[origin];
                std::vector<std::uint8_t> targets(network.nodes().size(), 0);
                for (const auto destination : missing_by_origin[origin]) targets[destination] = 1;
                const auto shortest_start = std::chrono::steady_clock::now();
                const auto target_span = edge_costs.empty() ? std::span<const std::uint8_t>(targets) : std::span<const std::uint8_t>{};
                const auto tree = dijkstra(network, origin, edge_costs, target_span);
                stats.shortest_path_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - shortest_start).count();
                stats.routing_searches = 1;
                stats.nodes_settled = tree.nodes_settled;
                stats.edges_relaxed = tree.edges_relaxed;
                for (const auto request_index : by_origin[origin]) {
                    const auto& request = requests[request_index];
                    if (resolved[request_index].resolved) continue;
                    const auto reconstruction_start = std::chrono::steady_clock::now();
                    auto path = reconstruct_path(network, origin, request.destination, tree.predecessor);
                    stats.path_reconstruction_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - reconstruction_start).count();
                    if (request.origin != request.destination && !std::isfinite(tree.distance[request.destination])) ++stats.unreachable_destinations;
                    if (request.origin != request.destination && std::isfinite(tree.distance[request.destination]) && path.empty()) ++stats.path_reconstruction_failures;
                    const auto routable = std::isfinite(tree.distance[request.destination]) && !path.empty();
                    resolved[request_index] = {true, routable, std::move(path)};
                }
            });
        }
        jobs.wait_idle();
        for (const auto& stats : origin_stats) {
            metrics_.routing_searches += stats.routing_searches;
            metrics_.nodes_settled += stats.nodes_settled;
            metrics_.edges_relaxed += stats.edges_relaxed;
            metrics_.shortest_path_ms += stats.shortest_path_ms;
            metrics_.path_reconstruction_ms += stats.path_reconstruction_ms;
            metrics_.path_reconstruction_failures += stats.path_reconstruction_failures;
            metrics_.unreachable_destinations += stats.unreachable_destinations;
        }
        if (config_.enable_path_cache) {
            for (std::size_t request_index = 0; request_index < requests.size(); ++request_index) {
                const auto& request = requests[request_index];
                if (request.origin != request.destination && resolved[request_index].resolved) {
                    path_cache_[path_key(request.origin, request.destination)] = {resolved[request_index].routable, resolved[request_index].edges};
                }
            }
        }
    } else {
        std::vector<std::vector<std::size_t>> by_origin(network.nodes().size());
        for (std::size_t request_index = 0; request_index < requests.size(); ++request_index) by_origin[requests[request_index].origin].push_back(request_index);
        for (RoadNodeId origin = 0; origin < by_origin.size(); ++origin) {
            auto& group = by_origin[origin];
            if (group.empty()) continue;
            std::vector<RoadNodeId> missing_destinations;
            std::vector<bool> destination_seen(network.nodes().size(), false);
            std::unordered_map<std::uint64_t, CachedPath> local_group_paths;
            for (const auto request_index : group) {
                auto& resolved_path = resolved[request_index];
                const auto& request = requests[request_index];
                if (request.origin == request.destination) {
                    resolved_path = {true, true, {}};
                    continue;
                }
                const auto key = path_key(request.origin, request.destination);
                if (config_.enable_path_cache) {
                    const auto found = path_cache_.find(key);
                    if (found != path_cache_.end()) {
                        ++metrics_.cache_hits;
                        resolved_path = {true, found->second.routable, found->second.edges};
                        continue;
                    }
                    ++metrics_.cache_misses;
                }
                if (!destination_seen[request.destination]) {
                    destination_seen[request.destination] = true;
                    missing_destinations.push_back(request.destination);
                }
            }
            if (missing_destinations.empty()) continue;
            const auto shortest_start = std::chrono::steady_clock::now();
            std::vector<std::uint8_t> targets(network.nodes().size(), 0);
            for (const auto destination : missing_destinations) targets[destination] = 1;
            const auto target_span = edge_costs.empty() ? std::span<const std::uint8_t>(targets) : std::span<const std::uint8_t>{};
            const auto tree = dijkstra(network, origin, edge_costs, target_span);
            metrics_.shortest_path_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - shortest_start).count();
            ++metrics_.routing_searches;
            metrics_.nodes_settled += tree.nodes_settled;
            metrics_.edges_relaxed += tree.edges_relaxed;
            for (const auto destination : missing_destinations) {
                const auto reconstruction_start = std::chrono::steady_clock::now();
                auto path = reconstruct_path(network, origin, destination, tree.predecessor);
                metrics_.path_reconstruction_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - reconstruction_start).count();
                if (destination != origin && !std::isfinite(tree.distance[destination])) ++metrics_.unreachable_destinations;
                if (destination != origin && std::isfinite(tree.distance[destination]) && path.empty()) ++metrics_.path_reconstruction_failures;
                const auto routable = destination == origin || (std::isfinite(tree.distance[destination]) && !path.empty());
                local_group_paths[path_key(origin, destination)] = {routable, path};
                if (config_.enable_path_cache) path_cache_[path_key(origin, destination)] = {routable, path};
            }
            for (const auto request_index : group) {
                if (resolved[request_index].resolved) continue;
                const auto& request = requests[request_index];
                const auto key = path_key(request.origin, request.destination);
                if (config_.enable_path_cache) {
                    const auto found = path_cache_.find(key);
                    if (found != path_cache_.end()) resolved[request_index] = {true, found->second.routable, found->second.edges};
                } else {
                    const auto found = local_group_paths.find(key);
                    if (found != local_group_paths.end()) resolved[request_index] = {true, found->second.routable, found->second.edges};
                }
            }
        }
    }
    metrics_.routing_wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - routing_wall_start).count();

    std::vector<std::pair<double, double>> path_samples;
    path_samples.reserve(requests.size());
    double weighted_path_edges = 0.0;
    double routed_volume = 0.0;
    const auto flow_start = std::chrono::steady_clock::now();
    for (std::size_t request_index = 0; request_index < requests.size(); ++request_index) {
        const auto& request = requests[request_index];
        const auto& path = resolved[request_index];
        if (!path.resolved || !path.routable) {
            if (request.is_freight) {
                ++metrics_.unrouted_freight_pairs;
                metrics_.unrouted_freight_volume += request.quantity;
            } else {
                ++metrics_.unrouted_passenger_pairs;
                metrics_.unrouted_passenger_volume += request.quantity;
            }
            continue;
        }
        route_hashes_[request_index] = route_hash(path.edges, true);
        if (request.is_freight) {
            ++metrics_.routed_freight_pairs;
            metrics_.routed_freight_volume += request.quantity;
        } else {
            ++metrics_.routed_passenger_pairs;
            metrics_.routed_passenger_volume += request.quantity;
        }
        routed_volume += request.quantity;
        weighted_path_edges += static_cast<double>(path.edges.size()) * request.quantity;
        path_samples.emplace_back(static_cast<double>(path.edges.size()), request.quantity);
        metrics_.maximum_path_edges = std::max(metrics_.maximum_path_edges, static_cast<std::uint32_t>(path.edges.size()));
        for (const auto edge_id : path.edges) {
            if (edge_id >= network.edges().size() || !network.edges()[edge_id].enabled) {
                metrics_.stable = false;
                continue;
            }
            if (request.is_freight) network.edges()[edge_id].freight_flow += request.quantity;
            else network.edges()[edge_id].passenger_flow += request.quantity;
        }
    }
    metrics_.flow_accumulation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - flow_start).count();
    metrics_.passenger_conservation_residual = std::abs(metrics_.passenger_volume - metrics_.routed_passenger_volume - metrics_.unrouted_passenger_volume);
    metrics_.freight_conservation_residual = std::abs(metrics_.freight_volume - metrics_.routed_freight_volume - metrics_.unrouted_freight_volume);
    metrics_.mean_path_edges = routed_volume > 0.0 ? weighted_path_edges / routed_volume : 0.0;
    metrics_.p90_path_edges = weighted_percentile(std::move(path_samples), 0.90);
    metrics_.graph_memory_bytes = network.graph_memory_bytes();
    metrics_.temporary_routing_memory_bytes = network.nodes().size() * (sizeof(double) + sizeof(RoadEdgeId)) +
        requests.capacity() * sizeof(Request) + resolved.capacity() * sizeof(ResolvedPath);
    metrics_.path_cache_memory_bytes = 0;
    for (const auto& entry : path_cache_) metrics_.path_cache_memory_bytes += sizeof(entry.first) + sizeof(CachedPath) + entry.second.edges.capacity() * sizeof(RoadEdgeId);

    double weighted_ratio_sum = 0.0;
    double weighted_ratio_volume = 0.0;
    for (const auto& edge : network.edges()) {
        if (!edge.enabled || edge.capacity <= 0.0) continue;
        const auto ratio = edge.total_flow() / edge.capacity;
        if (!std::isfinite(ratio) || ratio < 0.0) {
            metrics_.stable = false;
            continue;
        }
        metrics_.max_volume_capacity = std::max(metrics_.max_volume_capacity, ratio);
        if (ratio > 0.5) ++metrics_.edges_over_50_percent;
        if (ratio > 0.8) ++metrics_.edges_over_80_percent;
        if (ratio > 1.0) ++metrics_.edges_over_100_percent;
        if (edge.total_flow() > 0.0) {
            weighted_ratio_sum += ratio * edge.total_flow();
            weighted_ratio_volume += edge.total_flow();
        }
    }
    metrics_.mean_weighted_volume_capacity = weighted_ratio_volume > 0.0 ? weighted_ratio_sum / weighted_ratio_volume : 0.0;
    metrics_.state_hash = network.state_hash();
    metrics_.assignment_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - assignment_start).count();
}

bool AggregateNetworkAssignment::validate_invariants(const RoadNetwork& network) const noexcept {
    constexpr double epsilon = 1.0e-5;
    if (!std::isfinite(metrics_.passenger_conservation_residual) || !std::isfinite(metrics_.freight_conservation_residual) ||
        metrics_.passenger_conservation_residual > epsilon || metrics_.freight_conservation_residual > epsilon) return false;
    for (const auto& edge : network.edges()) {
        if (!std::isfinite(edge.passenger_flow) || !std::isfinite(edge.freight_flow) || edge.passenger_flow < 0.0 || edge.freight_flow < 0.0) return false;
    }
    return metrics_.stable;
}

} // namespace metroplex::transport

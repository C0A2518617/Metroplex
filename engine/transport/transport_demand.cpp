#include "engine/transport/min_priority_heap.h"
#include "engine/transport/traffic_limits.h"
#include "engine/transport/transport_demand.h"
#include "engine/jobs/job_system.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>
#include <numeric>

namespace metroplex::transport {
namespace {

double finite_clamp(double value, double minimum, double maximum, double fallback) noexcept {
    return std::isfinite(value) ? std::clamp(value, minimum, maximum) : fallback;
}

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash * 0x100000001B3ULL;
}

std::uint64_t double_bits(double value) noexcept { return std::bit_cast<std::uint64_t>(value); }

double decay_cost(double cost, double decay) noexcept {
    if (!std::isfinite(cost) || cost < 0.0) return 0.0;
    return std::clamp(1.0 / (1.0 + decay * cost), 0.0, 1.0);
}

void shortest_cost_tree(const RoadNetwork& network, RoadNodeId origin,
    bool congested, std::vector<double>& distance,
    std::span<const std::uint8_t> targets, std::size_t remaining_targets) {
    distance.resize(network.nodes().size());
    std::fill(distance.begin(), distance.end(),
        std::numeric_limits<double>::infinity());
    if (origin >= distance.size()) return;
    thread_local detail::IndexedMinQueue queue;
    queue.reset(distance);
    distance[origin] = 0.0;
    queue.push_or_decrease(origin);
    while (!queue.empty()) {
        const auto node=queue.pop();
        const auto current_distance=distance[node];
        // All observed access-node distances are final at removal from the
        // queue. Unreachable targets still exhaust the reachable component.
        if (node < targets.size() && targets[node] && --remaining_targets == 0U) break;
        for (const auto edge_id : network.outgoing_edges(node)) {
            if (edge_id >= network.edges().size()) continue;
            const auto& edge = network.edges()[edge_id];
            if (edge.to >= distance.size()) continue;
            const auto cost = congested ? edge.congested_cost : edge.free_flow_cost;
            if (!edge.enabled || !std::isfinite(cost) || cost < 0.0) continue;
            const auto candidate = current_distance + cost;
            if (candidate < distance[edge.to]) {
                distance[edge.to] = candidate;
                queue.push_or_decrease(edge.to);
            }
        }
    }
}

bool valid_transport_state(std::span<const TransportChunkState> chunks,
    std::span<const PassengerODFlow> flows, const TransportDemandMetrics& metrics) noexcept {
    if (!std::isfinite(metrics.passenger_conservation_residual) || metrics.passenger_conservation_residual > 1.0e-5 ||
        !std::isfinite(metrics.job_capacity_residual) || metrics.job_capacity_residual > 1.0e-5) return false;
    for (const auto value : {metrics.average_commute_cost, metrics.average_free_flow_cost,
        metrics.congestion_delay, metrics.passenger_conservation_residual, metrics.job_capacity_residual,
        metrics.max_volume_capacity_ratio, metrics.average_network_volume_capacity_ratio,
        metrics.average_job_accessibility, metrics.average_worker_accessibility, metrics.network_travel_cost,
        metrics.total_freight_road_equivalent_volume, metrics.generation_ms, metrics.assignment_ms,
        metrics.accessibility_ms})
        if (!std::isfinite(value) || value < 0.0) return false;
    if (metrics.average_job_accessibility > 1.0 || metrics.average_worker_accessibility > 1.0) return false;
    for (const auto& state : chunks) {
        if (!std::isfinite(state.net_commuter_flow) ||
            state.road_constraint > TransportRoadConstraint::HighDemandConcentration ||
            state.employment_constraint > TransportEmploymentConstraint::Congestion ||
            state.labor_constraint > TransportLaborConstraint::Congestion) return false;
        for (const auto value : {state.resident_workers, state.local_jobs, state.inbound_commuters, state.outbound_commuters,
            state.average_commute_cost, state.average_free_flow_cost, state.congestion_delay, state.employment_accessibility,
            state.commute_burden, state.congestion_exposure, state.unreachable_commute_demand, state.traffic_volume,
            state.freight_road_equivalent_volume, state.combined_traffic_volume, state.volume_capacity_ratio}) {
            if (!std::isfinite(value) || value < 0.0) return false;
        }
        if (!std::isfinite(state.worker_accessibility) || state.worker_accessibility < 0.0 || state.worker_accessibility > 1.0) return false;
        if (state.employment_accessibility > 1.0 || state.commute_burden > 1.0 || state.congestion_exposure > 1.0) return false;
    }
    double total = 0.0;
    for (const auto& flow : flows) {
        if (flow.origin >= chunks.size() || flow.destination >= chunks.size() ||
            flow.origin == flow.destination || flow.quantity > maximum_assignment_volume - total || !std::isfinite(flow.quantity) || flow.quantity <= 0.0 ||
            !std::isfinite(flow.distance) || flow.distance < 0.0) return false;
        total += flow.quantity;
    }
    return true;
}

bool valid_transport_config(const TransportDemandConfig& config) noexcept {
    const auto within = [](double value, double low, double high) {
        return std::isfinite(value) && value >= low && value <= high;
    };
    const auto& c = config.congestion;
    const auto& m = config.mobility;
    return config.update_period > 0U &&
        within(config.accessibility_decay, 0.001, 8.0) &&
        within(config.unreachable_cost, 1.0, maximum_traffic_cost) &&
        within(config.accessibility_smoothing, 0.0, 1.0) &&
        within(config.commute_burden_smoothing, 0.0, 1.0) &&
        c.max_iterations > 0U && c.max_iterations <= maximum_congestion_iterations &&
        c.threads > 0U && c.threads <= maximum_transport_workers &&
        c.transport_interval_ticks > 0U && within(c.alpha, 0.0, 100.0) &&
        within(c.beta, 0.1, 16.0) && within(c.cost_ceiling, 1.0, maximum_traffic_cost) &&
        within(c.road_mode_share, 0.0, 1.0) && within(c.vehicle_occupancy, 0.1, 8.0) &&
        within(c.freight_equivalent_factor, 0.0, 16.0) &&
        std::isfinite(c.convergence_threshold) && c.convergence_threshold >= 0.0 &&
        m.candidate_radius <= 64U && m.top_k_destinations > 0U &&
        m.major_center_count <= 1024U && m.refresh_period > 0U && m.flow_interval_ticks > 0U &&
        within(m.local_assignment_ratio, 0.0, 1.0) && within(m.distance_decay, 0.01, 8.0) &&
        within(m.minimum_flow, 0.0, 1.0e6);
}

} // namespace

AggregateTransportDemand::AggregateTransportDemand(std::size_t chunk_count, TransportDemandConfig config)
    : config_(config),
      job_system_(config.congestion.threads > 1U ?
          std::make_shared<jobs::JobSystem>(bounded_transport_workers(config.congestion.threads)) : nullptr),
      congestion_assignment_(config.congestion, job_system_),
      chunks_(chunk_count) {
    config_.congestion = congestion_assignment_.config();
    config_.mobility = AggregateMobilityDemand(config.mobility).config();
    config_.update_period = std::max(1U, config_.update_period);
    config_.accessibility_decay = finite_clamp(config_.accessibility_decay, 0.001, 8.0, 0.12);
    config_.unreachable_cost = finite_clamp(config_.unreachable_cost, 1.0, 1.0e12, 1.0e6);
    config_.accessibility_smoothing = finite_clamp(config_.accessibility_smoothing, 0.0, 1.0, 0.25);
    config_.commute_burden_smoothing = finite_clamp(config_.commute_burden_smoothing, 0.0, 1.0, 0.25);
}

TransportDemandMetrics AggregateTransportDemand::tick(
    std::uint64_t tick_value,
    const world::ChunkWorld& world,
    const economy::AggregateEconomy& economy,
    RoadNetwork& network,
    const ChunkAccessMapping& mapping) {
    return tick(tick_value, world, economy, network, mapping, {});
}

TransportDemandMetrics AggregateTransportDemand::tick(
    std::uint64_t tick_value,
    const world::ChunkWorld& world,
    const economy::AggregateEconomy& economy,
    RoadNetwork& network,
    const ChunkAccessMapping& mapping,
    std::span<const FreightODFlow> freight) {
    const auto previous_metrics = metrics_;
    metrics_ = {};
    metrics_.tick = tick_value;
    if (!config_.enabled || (tick_value % config_.update_period != 0U &&
            !(async_enabled_ && async_refresh_required_)) ||
        chunks_.size() != world.chunks().size() || economy.chunk_count() != world.chunks().size() ||
        mapping.access_nodes.size() != world.chunks().size()) {
        metrics_ = previous_metrics;
        metrics_.tick = tick_value;
        metrics_.updated = false;
        return metrics_;
    }

    if (!valid_assignment_inputs(network, mapping, {}, freight)) {
        metrics_ = previous_metrics;
        metrics_.stable = false;
        metrics_.updated = false;
        return metrics_;
    }
    if (async_enabled_) {
        metrics_ = previous_metrics;
        metrics_.updated = false;
        enqueue_async(tick_value, world, economy, network, mapping, freight);
        async_refresh_required_ = false;
        return metrics_;
    }
    async_congestion_valid_ = false;

    const auto start = std::chrono::steady_clock::now();
    MobilityConfig mobility_config = config_.mobility;
    mobility_config.refresh_period = 1U;
    AggregateMobilityDemand demand(mobility_config,mapping.region_columns);
    if (!demand.generate(world, economy, tick_value)) return metrics_;
    std::vector<PassengerODFlow> next_commute_od(demand.passenger_od().commuting.begin(), demand.passenger_od().commuting.end());
    double road_commuters = 0.0, diverted_commuters = 0.0;
    for (auto& flow : next_commute_od) {
        const double original = flow.quantity;
        if (flow.origin < rail_shares_.size()) flow.quantity *= 1.0 - finite_clamp(rail_shares_[flow.origin], 0.0, 1.0, 0.0);
        road_commuters += flow.quantity; diverted_commuters += original - flow.quantity;
    }
    std::erase_if(next_commute_od, [](const auto& flow) { return flow.quantity <= 0.0; });
    metrics_.generation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    metrics_.total_commute_demand = static_cast<std::uint64_t>(std::max(0.0, demand.metrics().commuter_volume - diverted_commuters));
    metrics_.od_pair_count = next_commute_od.size();
    metrics_.freight_od_pairs = freight.size();
    metrics_.candidate_pairs_evaluated = demand.metrics().candidate_pairs_evaluated;

    if (!valid_assignment_inputs(network, mapping, next_commute_od, freight)) {
        metrics_ = previous_metrics;
        metrics_.stable = false;
        metrics_.updated = false;
        return metrics_;
    }
    last_commute_od_ = std::move(next_commute_od);
    const auto assignment_start = std::chrono::steady_clock::now();
    congestion_assignment_.assign(network, mapping, last_commute_od_, freight);
    const auto& assignment_metrics = congestion_assignment_.metrics();
    metrics_.assignment_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - assignment_start).count();
    metrics_.assigned_commute_demand = static_cast<std::uint64_t>(std::max(0.0, assignment_metrics.routed_passenger_volume));
    metrics_.unreachable_commute_demand = static_cast<std::uint64_t>(std::max(0.0, assignment_metrics.unrouted_passenger_volume));
    metrics_.path_searches = assignment_metrics.routing_searches;
    metrics_.total_freight_road_equivalent_volume = assignment_metrics.freight_road_equivalent_volume;
    metrics_.average_network_volume_capacity_ratio = assignment_metrics.mean_weighted_volume_capacity;
    metrics_.congested_edges = assignment_metrics.edges_over_100_percent;
    metrics_.severely_congested_edges = assignment_metrics.edges_over_200_percent;
    metrics_.network_travel_cost = assignment_metrics.congested_total_cost;
    metrics_.stable = assignment_metrics.stable;

    std::vector<double> total_jobs(world.chunks().size(), 0.0);
    std::vector<double> local_matched(world.chunks().size(), 0.0);
    double assigned_total = 0.0;
    double unreachable_total = 0.0;
    for (std::size_t index = 0; index < world.chunks().size(); ++index) {
        chunks_[index].resident_workers = std::accumulate(
            economy.chunk_at(index).household_cohorts.begin(),
            economy.chunk_at(index).household_cohorts.end(), 0.0,
            [](double total, const auto& cohort) { return total + cohort.employed; });
        // The aggregate filled-job total includes commercial, industrial, and
        // office employment. Vacancies are demand-side capacity, not commuters.
        chunks_[index].local_jobs = std::max(0.0, economy.chunk_at(index).jobs_filled);
        total_jobs[index] = chunks_[index].local_jobs;
        const auto local_commute = std::min(chunks_[index].resident_workers, chunks_[index].local_jobs) * config_.mobility.local_assignment_ratio;
        local_matched[index] = local_commute;
        assigned_total += local_commute;
        chunks_[index].inbound_commuters = 0.0;
        chunks_[index].outbound_commuters = 0.0;
        chunks_[index].net_commuter_flow = 0.0;
        chunks_[index].average_commute_cost = 0.0;
        chunks_[index].average_free_flow_cost = 0.0;
        chunks_[index].congestion_delay = 0.0;
        chunks_[index].unreachable_commute_demand = 0.0;
        chunks_[index].traffic_volume = 0.0;
        chunks_[index].freight_road_equivalent_volume = 0.0;
        chunks_[index].combined_traffic_volume = 0.0;
        chunks_[index].volume_capacity_ratio = 0.0;
    }

    std::vector<std::uint8_t> origin_seen(world.chunks().size(), 0U);
    const auto accessibility_start = std::chrono::steady_clock::now();
    constexpr auto invalid_tree_index = std::numeric_limits<std::size_t>::max();
    const bool mapping_changed =
        accessibility_mapping_nodes_.size() != mapping.access_nodes.size() ||
        !std::equal(accessibility_mapping_nodes_.begin(),
            accessibility_mapping_nodes_.end(), mapping.access_nodes.begin(),
            mapping.access_nodes.end());
    if (mapping_changed ||
        accessibility_tree_index_by_node_.size() != network.nodes().size()) {
        accessibility_mapping_nodes_.assign(mapping.access_nodes.begin(),
            mapping.access_nodes.end());
        accessibility_trees_.clear();
        accessibility_trees_.reserve(mapping.access_nodes.size());
        accessibility_tree_index_by_node_.assign(network.nodes().size(),
            invalid_tree_index);
        for (const auto node : mapping.access_nodes) {
            if (node >= accessibility_tree_index_by_node_.size() ||
                accessibility_tree_index_by_node_[node] != invalid_tree_index)
                continue;
            accessibility_tree_index_by_node_[node] = accessibility_trees_.size();
            accessibility_trees_.push_back({node});
        }
        free_flow_cache_network_revision_ = 0U;
        free_flow_cache_cost_revision_ = 0U;
    }
    for (auto& trees : accessibility_trees_)
        trees.needs_free_flow = false;
    std::vector<std::uint8_t> free_flow_needed(network.nodes().size(), 0U);
    for (const auto& flow : last_commute_od_) {
        if (flow.origin >= chunks_.size() || flow.destination >= chunks_.size() ||
            flow.origin == flow.destination || !std::isfinite(flow.quantity) ||
            flow.quantity <= 0.0) continue;
        const auto node = mapping.access_nodes[flow.origin];
        if (node < free_flow_needed.size()) free_flow_needed[node] = 1U;
    }
    for (auto& trees : accessibility_trees_)
        trees.needs_free_flow = free_flow_needed[trees.node] != 0U;
    // Reuse this existing temporary byte array after the per-origin flags have
    // been consumed, keeping the workspace and worker count unchanged.
    std::fill(free_flow_needed.begin(), free_flow_needed.end(), std::uint8_t{0});
    std::size_t access_target_count = 0U;
    for (const auto node : mapping.access_nodes) {
        if (node < free_flow_needed.size() && !free_flow_needed[node]) {
            free_flow_needed[node] = 1U;
            ++access_target_count;
        }
    }
    const bool free_flow_cache_valid =
        free_flow_cache_network_revision_ == network.revision() &&
        free_flow_cache_cost_revision_ == network.cost_capacity_revision();
    if (!free_flow_cache_valid) {
        // A tree that is not needed on this update must not retain distances
        // from an older road generation.  Clearing keeps the allocation for
        // reuse while forcing a lazy rebuild if that origin becomes active on
        // a later update of the current network.
        for (auto& trees : accessibility_trees_)
            trees.free_flow.clear();
    }
    const auto build_tree_range = [&](std::size_t begin, std::size_t end) {
        for (auto index = begin; index < end; ++index) {
            auto& trees = accessibility_trees_[index];
            shortest_cost_tree(network, trees.node, true, trees.congested, free_flow_needed, access_target_count);
            if (trees.needs_free_flow &&
                (!free_flow_cache_valid ||
                    trees.free_flow.size() != network.nodes().size()))
                shortest_cost_tree(network, trees.node, false, trees.free_flow, free_flow_needed, access_target_count);
        }
    };
    if (job_system_ && accessibility_trees_.size() > 1U) {
        const auto job_count = std::min(job_system_->worker_count() + 1U,
            accessibility_trees_.size());
        const auto trees_per_job =
            (accessibility_trees_.size() + job_count - 1U) / job_count;
        std::vector<std::function<void()>> jobs;
        jobs.reserve(job_count - 1U);
        for (std::size_t job = 1U; job < job_count; ++job) {
            const auto begin = job * trees_per_job;
            const auto end = std::min(accessibility_trees_.size(), begin + trees_per_job);
            if (begin >= end) continue;
            jobs.emplace_back([&, begin, end] { build_tree_range(begin, end); });
        }
        job_system_->submit_many(std::move(jobs));
        build_tree_range(0U, std::min(accessibility_trees_.size(), trees_per_job));
        job_system_->wait_idle();
    } else {
        build_tree_range(0U, accessibility_trees_.size());
    }
    free_flow_cache_network_revision_ = network.revision();
    free_flow_cache_cost_revision_ = network.cost_capacity_revision();
    const auto& tree_index_by_node = accessibility_tree_index_by_node_;
    double weighted_cost = 0.0;
    double weighted_free_cost = 0.0;
    for (const auto& flow : last_commute_od_) {
        if (flow.origin >= chunks_.size() || flow.destination >= chunks_.size() ||
            flow.origin == flow.destination || !std::isfinite(flow.quantity) || flow.quantity <= 0.0) continue;
        const auto origin_node = mapping.access_nodes[flow.origin];
        const auto destination_node = mapping.access_nodes[flow.destination];
        origin_seen[flow.origin] = 1U;
        const auto tree_index = origin_node < tree_index_by_node.size() ?
            tree_index_by_node[origin_node] : invalid_tree_index;
        if (tree_index == invalid_tree_index) {
            chunks_[flow.origin].unreachable_commute_demand += flow.quantity;
            unreachable_total += flow.quantity;
            continue;
        }
        const auto& congested = accessibility_trees_[tree_index].congested;
        const auto& free_flow = accessibility_trees_[tree_index].free_flow;
        const auto congested_cost = destination_node < congested.size() ? congested[destination_node] : std::numeric_limits<double>::infinity();
        const auto free_cost = destination_node < free_flow.size() ? free_flow[destination_node] : std::numeric_limits<double>::infinity();
        if (!std::isfinite(congested_cost) || congested_cost >= config_.unreachable_cost) {
            chunks_[flow.origin].unreachable_commute_demand += flow.quantity;
            unreachable_total += flow.quantity;
            continue;
        }
        chunks_[flow.origin].outbound_commuters += flow.quantity;
        chunks_[flow.destination].inbound_commuters += flow.quantity;
        chunks_[flow.origin].net_commuter_flow -= flow.quantity;
        chunks_[flow.destination].net_commuter_flow += flow.quantity;
        chunks_[flow.origin].average_commute_cost += flow.quantity * congested_cost;
        chunks_[flow.origin].average_free_flow_cost += flow.quantity * (std::isfinite(free_cost) ? free_cost : congested_cost);
        weighted_cost += flow.quantity * congested_cost;
        weighted_free_cost += flow.quantity * (std::isfinite(free_cost) ? free_cost : congested_cost);
        assigned_total += flow.quantity;
        if (flow.origin != flow.destination) metrics_.internal_commute_demand += static_cast<std::uint64_t>(flow.quantity);
    }
    metrics_.unique_origins = std::count(origin_seen.begin(), origin_seen.end(), 1U);
    double inbound_total = 0.0;
    double outbound_total = 0.0;
    for (const auto& state : chunks_) {
        inbound_total += state.inbound_commuters;
        outbound_total += state.outbound_commuters;
    }
    metrics_.inbound_commuters = static_cast<std::uint64_t>(std::max(0.0, inbound_total));
    metrics_.outbound_commuters = static_cast<std::uint64_t>(std::max(0.0, outbound_total));
    metrics_.average_commute_cost = assigned_total > 0.0 ? weighted_cost / assigned_total : 0.0;
    metrics_.average_free_flow_cost = assigned_total > 0.0 ? weighted_free_cost / assigned_total : 0.0;
    metrics_.congestion_delay = std::max(0.0, metrics_.average_commute_cost - metrics_.average_free_flow_cost);
    metrics_.assigned_commute_demand = static_cast<std::uint64_t>(std::max(0.0, assigned_total));
    metrics_.unreachable_commute_demand = static_cast<std::uint64_t>(std::max(0.0, unreachable_total));
    metrics_.passenger_conservation_residual = std::abs(std::max(0.0, demand.metrics().commuter_volume - diverted_commuters) - assigned_total - unreachable_total);
    metrics_.job_capacity_residual = std::abs(demand.metrics().destination_capacity_residual);

    constexpr std::size_t kMaximumAccessibilityDestinations = 64;
    std::vector<ChunkIndex> accessibility_destinations(world.chunks().size());
    std::iota(accessibility_destinations.begin(), accessibility_destinations.end(), 0U);
    std::sort(accessibility_destinations.begin(), accessibility_destinations.end(), [&total_jobs](ChunkIndex left, ChunkIndex right) {
        if (total_jobs[left] != total_jobs[right]) return total_jobs[left] > total_jobs[right];
        return left < right;
    });
    const auto accessibility_destination_limit = std::min<std::size_t>(
        accessibility_destinations.size(), std::min<std::size_t>(
            kMaximumAccessibilityDestinations, std::max<std::uint32_t>(1U, config_.mobility.major_center_count)));
    const auto major_center_budget = std::max<std::size_t>(1U, accessibility_destination_limit / 2U);
    accessibility_destinations.resize(std::min(accessibility_destinations.size(), major_center_budget));
    std::vector<double> destination_commute_volume(total_jobs.size(), 0.0);
    for (const auto& flow : last_commute_od_) {
        if (flow.destination < destination_commute_volume.size()) destination_commute_volume[flow.destination] += std::max(0.0, flow.quantity);
    }
    std::vector<ChunkIndex> observed_destinations;
    observed_destinations.reserve(last_commute_od_.size());
    for (ChunkIndex destination = 0; destination < destination_commute_volume.size(); ++destination) {
        if (destination_commute_volume[destination] > 0.0) observed_destinations.push_back(destination);
    }
    std::sort(observed_destinations.begin(), observed_destinations.end(), [&destination_commute_volume](ChunkIndex left, ChunkIndex right) {
        if (destination_commute_volume[left] != destination_commute_volume[right]) return destination_commute_volume[left] > destination_commute_volume[right];
        return left < right;
    });
    for (const auto destination : observed_destinations) {
        if (accessibility_destinations.size() >= accessibility_destination_limit) break;
        if (std::find(accessibility_destinations.begin(), accessibility_destinations.end(), destination) == accessibility_destinations.end()) {
            accessibility_destinations.push_back(destination);
        }
    }
    std::sort(accessibility_destinations.begin(), accessibility_destinations.end());

    std::vector<double> accessible_jobs(world.chunks().size(), 0.0);
    for (std::size_t origin = 0; origin < world.chunks().size(); ++origin) {
        const auto origin_node = mapping.access_nodes[origin];
        const auto tree_index = origin_node < tree_index_by_node.size() ?
            tree_index_by_node[origin_node] : invalid_tree_index;
        if (tree_index == invalid_tree_index) continue;
        const auto& tree = accessibility_trees_[tree_index].congested;
        for (const auto destination : accessibility_destinations) {
            const auto node = mapping.access_nodes[destination];
            if (node >= tree.size()) continue;
            ++metrics_.accessibility_destination_evaluations;
            accessible_jobs[origin] += total_jobs[destination] *
                decay_cost(tree[node], config_.accessibility_decay);
        }
    }
    const auto accessibility_job_total = std::accumulate(accessibility_destinations.begin(), accessibility_destinations.end(), 0.0,
        [&total_jobs](double total, ChunkIndex destination) { return total + total_jobs[destination]; });
    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        const auto raw_accessibility = accessibility_job_total > 0.0 ? std::clamp(accessible_jobs[index] / accessibility_job_total, 0.0, 1.0) : 0.0;
        const auto raw_cost = chunks_[index].outbound_commuters > 0.0 ? chunks_[index].average_commute_cost / chunks_[index].outbound_commuters : 0.0;
        const auto raw_free = chunks_[index].outbound_commuters > 0.0 ? chunks_[index].average_free_flow_cost / chunks_[index].outbound_commuters : 0.0;
        const auto raw_burden = std::clamp(1.0 - decay_cost(raw_cost, config_.accessibility_decay), 0.0, 1.0);
        const auto alpha = config_.accessibility_smoothing;
        const auto beta = config_.commute_burden_smoothing;
        chunks_[index].employment_accessibility += alpha * (raw_accessibility - chunks_[index].employment_accessibility);
        chunks_[index].commute_burden += beta * (raw_burden - chunks_[index].commute_burden);
        chunks_[index].average_commute_cost = raw_cost;
        chunks_[index].average_free_flow_cost = raw_free;
        chunks_[index].congestion_delay = std::max(0.0, raw_cost - raw_free);
        chunks_[index].congestion_exposure = std::clamp(raw_free > 0.0 ? chunks_[index].congestion_delay / raw_free : 0.0, 0.0, 1.0);
        const auto reachable_workers = local_matched[index] + chunks_[index].inbound_commuters;
        chunks_[index].worker_accessibility = std::clamp(
            reachable_workers / std::max(1.0, chunks_[index].local_jobs), 0.0, 1.0);
        if (chunks_[index].unreachable_commute_demand > 0.0) {
            chunks_[index].employment_constraint = TransportEmploymentConstraint::DisconnectedNetwork;
        } else if (chunks_[index].employment_accessibility < 0.25) {
            chunks_[index].employment_constraint = TransportEmploymentConstraint::InsufficientNearbyJobs;
        } else if (chunks_[index].congestion_exposure >= 0.30) {
            chunks_[index].employment_constraint = TransportEmploymentConstraint::Congestion;
        } else if (chunks_[index].average_commute_cost > 25.0) {
            chunks_[index].employment_constraint = TransportEmploymentConstraint::ExcessiveTravelTime;
        } else {
            chunks_[index].employment_constraint = TransportEmploymentConstraint::None;
        }
        if (chunks_[index].local_jobs > 0.0 && chunks_[index].worker_accessibility < 0.25) {
            chunks_[index].labor_constraint = TransportLaborConstraint::InsufficientWorkers;
        } else if (chunks_[index].congestion_exposure >= 0.30) {
            chunks_[index].labor_constraint = TransportLaborConstraint::Congestion;
        } else if (chunks_[index].worker_accessibility < 0.50) {
            chunks_[index].labor_constraint = TransportLaborConstraint::PoorTransportAccess;
        } else {
            chunks_[index].labor_constraint = TransportLaborConstraint::None;
        }
    }
    for (const auto& edge : network.edges()) {
        if (edge.from >= network.nodes().size() || edge.to >= network.nodes().size()) continue;
        if (!edge.enabled || !std::isfinite(edge.capacity) || edge.capacity <= 0.0) continue;
        const auto midpoint_x = static_cast<std::int32_t>(std::floor((network.nodes()[edge.from].x + network.nodes()[edge.to].x) * 0.5));
        const auto midpoint_y = static_cast<std::int32_t>(std::floor((network.nodes()[edge.from].y + network.nodes()[edge.to].y) * 0.5));
        const auto* chunk = world.find({midpoint_x, midpoint_y});
        if (chunk == nullptr) continue;
        const auto index = static_cast<std::size_t>(chunk - world.chunks().data());
        chunks_[index].traffic_volume += std::max(0.0, edge.passenger_flow);
        chunks_[index].freight_road_equivalent_volume += std::max(0.0, edge.freight_road_equivalent_flow);
        chunks_[index].combined_traffic_volume += std::max(0.0, edge.passenger_road_equivalent_flow + edge.freight_road_equivalent_flow);
        chunks_[index].volume_capacity_ratio = std::max(chunks_[index].volume_capacity_ratio,
            bounded_volume_capacity(edge.road_equivalent_flow(), edge.capacity));
    }
    metrics_.max_volume_capacity_ratio = 0.0;
    double job_access_weight = 0.0;
    double worker_access_weight = 0.0;
    for (const auto& state : chunks_) {
        metrics_.max_volume_capacity_ratio = std::max(metrics_.max_volume_capacity_ratio, state.volume_capacity_ratio);
        job_access_weight += state.resident_workers;
        worker_access_weight += state.local_jobs;
        metrics_.average_job_accessibility += state.employment_accessibility * state.resident_workers;
        metrics_.average_worker_accessibility += state.worker_accessibility * state.local_jobs;
        if (state.unreachable_commute_demand > 0.0) metrics_.disconnected_population += static_cast<std::uint64_t>(state.unreachable_commute_demand);
        if (state.worker_accessibility <= 0.0 && state.local_jobs > 0.0) metrics_.disconnected_jobs += static_cast<std::uint64_t>(state.local_jobs);
    }
    metrics_.average_job_accessibility = job_access_weight > 0.0 ? metrics_.average_job_accessibility / job_access_weight : 0.0;
    metrics_.average_worker_accessibility = worker_access_weight > 0.0 ? metrics_.average_worker_accessibility / worker_access_weight : 0.0;
    for (auto& state : chunks_) {
        if (state.volume_capacity_ratio >= 2.0) {
            state.road_constraint = TransportRoadConstraint::Capacity;
        } else if (state.volume_capacity_ratio >= 1.0) {
            state.road_constraint = TransportRoadConstraint::NetworkBottleneck;
        } else {
            state.road_constraint = TransportRoadConstraint::None;
        }
    }
    metrics_.accessibility_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - accessibility_start).count();
    metrics_.stable = metrics_.stable && std::isfinite(metrics_.passenger_conservation_residual) && metrics_.passenger_conservation_residual < 1.0e-5 &&
        std::isfinite(metrics_.job_capacity_residual) && metrics_.job_capacity_residual < 1.0e-5;
    metrics_.updated = true;
    last_update_tick_ = tick_value;
    has_update_tick_ = true;

    std::uint64_t hash = 1469598103934665603ULL;
    for (const auto& state : chunks_) {
        for (const auto value : {state.resident_workers, state.local_jobs, state.inbound_commuters, state.outbound_commuters,
            state.net_commuter_flow, state.average_commute_cost, state.average_free_flow_cost, state.congestion_delay,
            state.employment_accessibility, state.commute_burden, state.congestion_exposure, state.unreachable_commute_demand,
            state.traffic_volume, state.freight_road_equivalent_volume, state.combined_traffic_volume, state.volume_capacity_ratio,
            state.worker_accessibility}) hash = mix(hash, double_bits(value));
        hash = mix(hash, static_cast<std::uint8_t>(state.road_constraint));
        hash = mix(hash, static_cast<std::uint8_t>(state.employment_constraint));
        hash = mix(hash, static_cast<std::uint8_t>(state.labor_constraint));
    }
    for (const auto& flow : last_commute_od_) {
        hash = mix(hash, flow.origin); hash = mix(hash, flow.destination); hash = mix(hash, double_bits(flow.quantity));
    }
    metrics_.state_hash = hash;
    return metrics_;
}

bool AggregateTransportDemand::validate_invariants() const noexcept {
    return valid_transport_state(chunks_, last_commute_od_, metrics_);
}

TransportDemandPersistentState AggregateTransportDemand::capture_persistent_state() const {
    auto persistent_metrics = metrics_;
    persistent_metrics.generation_ms = 0.0;
    persistent_metrics.assignment_ms = 0.0;
    persistent_metrics.accessibility_ms = 0.0;
    return {config_, chunks_, last_commute_od_, persistent_metrics, last_update_tick_, has_update_tick_};
}

bool AggregateTransportDemand::restore_persistent_state(const TransportDemandPersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) {
        if (error != nullptr) *error = message;
        return false;
    };
    if (!valid_transport_config(state.config)) return fail("invalid transport configuration");
    if (!valid_transport_state(state.chunks, state.last_commute_od, state.metrics))
        return fail("transport state invariant failure");
    // Validate and allocate replacement data before invalidating a published
    // solve or touching live authority. A rejected load leaves the city intact.
    auto next_chunks = state.chunks;
    auto next_od = state.last_commute_od;
    auto next_jobs = state.config.congestion.threads > 1U ?
        std::make_shared<jobs::JobSystem>(state.config.congestion.threads) : nullptr;
    auto next_assignment = AggregateCongestionAssignment(state.config.congestion, next_jobs);
    invalidate_async();
    async_congestion_valid_ = false;
    config_ = state.config;
    job_system_ = std::move(next_jobs);
    congestion_assignment_ = std::move(next_assignment);
    accessibility_mapping_nodes_.clear();
    accessibility_trees_.clear();
    accessibility_tree_index_by_node_.clear();
    free_flow_cache_network_revision_ = 0U;
    free_flow_cache_cost_revision_ = 0U;
    chunks_ = std::move(next_chunks);
    last_commute_od_ = std::move(next_od);
    metrics_ = state.metrics;
    last_update_tick_ = state.last_update_tick;
    has_update_tick_ = state.has_update_tick;
    return true;
}

void AggregateTransportDemand::apply_economy_feedback(economy::AggregateEconomy& economy) const {
    // Async updated is a publication pulse, not validity of the committed
    // accessibility. Goods feedback blends the same firm input every tick, so
    // continue feeding committed transport values between publications.
    if (chunks_.size() != economy.chunk_count() || !feedback_available()) return;
    std::vector<economy::FirmInput> inputs(economy.firm_inputs().begin(), economy.firm_inputs().end());
    if (inputs.size() != chunks_.size()) inputs.assign(chunks_.size(), {});
    for (std::size_t index = 0; index < inputs.size(); ++index) {
        const auto worker_access = std::clamp(chunks_[index].worker_accessibility, 0.0, 1.0);
        const auto job_access = std::clamp(chunks_[index].employment_accessibility, 0.0, 1.0);
        inputs[index].accessibility = std::clamp(0.65 * worker_access + 0.35 * job_access + (index < rail_shares_.size() ? finite_clamp(rail_shares_[index], 0.0, 1.0, 0.0) * 0.25 : 0.0), 0.0, 1.0);
    }
    economy.set_firm_inputs(inputs);
}

} // namespace metroplex::transport

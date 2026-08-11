#include "engine/water/water_utility.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <queue>
#include <unordered_map>
#include <unordered_set>

namespace metroplex::water {
namespace {

struct Arc { std::size_t pipe; std::uint64_t to; };

template <typename Supply, typename Sink, typename FlowCallback>
double allocate(const std::vector<UtilityNode>& nodes, const std::vector<UtilityPipe>& pipes,
    const std::vector<Supply>& supplies, const std::vector<Sink>& sinks, FlowCallback&& on_flow) {
    std::unordered_map<std::uint64_t, std::size_t> node_index;
    node_index.reserve(nodes.size());
    for (std::size_t i = 0; i < nodes.size(); ++i) node_index.emplace(nodes[i].id, i);
    std::vector<std::vector<Arc>> adjacency(nodes.size());
    for (std::size_t i = 0; i < pipes.size(); ++i) {
        const auto from = node_index.find(pipes[i].from); const auto to = node_index.find(pipes[i].to);
        if (from == node_index.end() || to == node_index.end()) continue;
        adjacency[from->second].push_back({i, pipes[i].to});
        if (pipes[i].bidirectional) adjacency[to->second].push_back({i, pipes[i].from});
    }
    for (auto& list : adjacency) std::sort(list.begin(), list.end(), [&](const auto& a, const auto& b) {
        return pipes[a.pipe].id != pipes[b.pipe].id ? pipes[a.pipe].id < pipes[b.pipe].id : a.to < b.to;
    });
    std::vector<double> remaining_supply(supplies.size());
    for (std::size_t i = 0; i < supplies.size(); ++i) remaining_supply[i] = std::max(0.0, supplies[i].amount);
    std::vector<double> remaining_pipe(pipes.size());
    for (std::size_t i = 0; i < pipes.size(); ++i) remaining_pipe[i] = std::max(0.0, pipes[i].capacity);
    double total_flow = 0.0;
    std::vector<std::size_t> sink_order(sinks.size());
    for (std::size_t i = 0; i < sinks.size(); ++i) sink_order[i] = i;
    std::sort(sink_order.begin(), sink_order.end(), [&](auto a, auto b) { return sinks[a].id < sinks[b].id; });
    for (const auto sink_index : sink_order) {
        double remaining_demand = std::max(0.0, sinks[sink_index].amount);
        while (remaining_demand > 1.0e-9) {
            std::size_t best_supply = supplies.size(); std::vector<std::size_t> best_path; std::size_t best_distance = std::numeric_limits<std::size_t>::max();
            for (std::size_t supply_index = 0; supply_index < supplies.size(); ++supply_index) {
                if (remaining_supply[supply_index] <= 1.0e-9) continue;
                const auto source_node = node_index.find(supplies[supply_index].node); const auto sink_node = node_index.find(sinks[sink_index].node);
                if (source_node == node_index.end() || sink_node == node_index.end()) continue;
                std::vector<int> previous_node(nodes.size(), -1); std::vector<int> previous_pipe(nodes.size(), -1);
                std::queue<std::size_t> queue; queue.push(source_node->second); previous_node[source_node->second] = static_cast<int>(source_node->second);
                while (!queue.empty() && previous_node[sink_node->second] < 0) {
                    const auto current = queue.front(); queue.pop();
                    for (const auto arc : adjacency[current]) {
                        if (remaining_pipe[arc.pipe] <= 1.0e-9) continue;
                        const auto next = node_index.find(arc.to); if (next == node_index.end() || previous_node[next->second] >= 0) continue;
                        previous_node[next->second] = static_cast<int>(current); previous_pipe[next->second] = static_cast<int>(arc.pipe); queue.push(next->second);
                    }
                }
                if (previous_node[sink_node->second] < 0) continue;
                std::vector<std::size_t> path; auto cursor = sink_node->second;
                while (cursor != source_node->second) { path.push_back(static_cast<std::size_t>(previous_pipe[cursor])); cursor = static_cast<std::size_t>(previous_node[cursor]); }
                std::reverse(path.begin(), path.end());
                if (path.size() < best_distance || (path.size() == best_distance && supplies[supply_index].id < supplies[best_supply].id)) {
                    best_supply = supply_index; best_distance = path.size(); best_path = std::move(path);
                }
            }
            if (best_supply == supplies.size()) break;
            double flow = std::min(remaining_demand, remaining_supply[best_supply]);
            for (const auto pipe : best_path) flow = std::min(flow, remaining_pipe[pipe]);
            if (flow <= 1.0e-9) break;
            remaining_demand -= flow; remaining_supply[best_supply] -= flow;
            for (const auto pipe : best_path) remaining_pipe[pipe] -= flow;
            on_flow(best_supply, sink_index, best_path, flow);
            total_flow += flow;
        }
    }
    return total_flow;
}

struct Amount { std::uint64_t id; std::uint64_t node; double amount; };

bool finite_positive(double value) noexcept { return std::isfinite(value) && value >= 0.0; }

} // namespace

bool WaterNetwork::add_node(UtilityNode node) {
    if (node.id == 0 || !std::isfinite(node.x) || !std::isfinite(node.z)) return false;
    if (std::any_of(nodes_.begin(), nodes_.end(), [&](const auto& existing) { return existing.id == node.id; })) return false;
    nodes_.push_back(node); return true;
}

bool WaterNetwork::add_pipe(UtilityPipe pipe) {
    if (pipe.id == 0 || pipe.from == pipe.to || !finite_positive(pipe.capacity) ||
        std::none_of(nodes_.begin(), nodes_.end(), [&](const auto& node) { return node.id == pipe.from; }) ||
        std::none_of(nodes_.begin(), nodes_.end(), [&](const auto& node) { return node.id == pipe.to; }) ||
        std::any_of(pipes_.begin(), pipes_.end(), [&](const auto& existing) { return existing.id == pipe.id; })) return false;
    pipes_.push_back(pipe); return true;
}

bool WaterNetwork::add_source(WaterSource source) {
    if (source.id == 0 || source.node == 0 || !finite_positive(source.capacity) || !std::isfinite(source.quality) ||
        std::none_of(nodes_.begin(), nodes_.end(), [&](const auto& node) { return node.id == source.node; }) ||
        std::any_of(sources_.begin(), sources_.end(), [&](const auto& existing) { return existing.id == source.id; })) return false;
    sources_.push_back(source); return true;
}

bool WaterNetwork::add_demand(WaterDemand demand) {
    if (demand.id == 0 || demand.node == 0 || !finite_positive(demand.demand) ||
        std::none_of(nodes_.begin(), nodes_.end(), [&](const auto& node) { return node.id == demand.node; }) ||
        std::any_of(demands_.begin(), demands_.end(), [&](const auto& existing) { return existing.id == demand.id; })) return false;
    demands_.push_back(demand); return true;
}

bool WaterNetwork::validate() const noexcept {
    return std::all_of(pipes_.begin(), pipes_.end(), [&](const auto& pipe) {
        return finite_positive(pipe.capacity) && std::any_of(nodes_.begin(), nodes_.end(), [&](const auto& node) { return node.id == pipe.from; }) &&
            std::any_of(nodes_.begin(), nodes_.end(), [&](const auto& node) { return node.id == pipe.to; });
    });
}

WaterServiceMetrics WaterNetwork::solve() {
    const auto start = std::chrono::steady_clock::now();
    metrics_ = {};
    std::vector<Amount> sources; sources.reserve(sources_.size());
    for (const auto& source : sources_) { metrics_.available_supply += source.capacity; sources.push_back({source.id, source.node, source.capacity}); }
    std::vector<Amount> demands; demands.reserve(demands_.size());
    for (const auto& demand : demands_) { metrics_.total_demand += demand.demand; demands.push_back({demand.id, demand.node, demand.demand}); }
    std::vector<double> pipe_flow(pipes_.size(), 0.0); std::vector<double> delivered(demands_.size(), 0.0);
    const auto total = allocate(nodes_, pipes_, sources, demands, [&](std::size_t, std::size_t sink, const auto& path, double flow) {
        delivered[sink] += flow; for (const auto pipe : path) pipe_flow[pipe] += flow;
    });
    metrics_.delivered = total; metrics_.unmet_demand = std::max(0.0, metrics_.total_demand - total);
    for (std::size_t i = 0; i < demands_.size(); ++i) {
        if (delivered[i] + 1.0e-9 >= demands_[i].demand) metrics_.served_population += demands_[i].population;
        else metrics_.unserved_population += demands_[i].population;
    }
    for (std::size_t i = 0; i < pipes_.size(); ++i) if (pipes_[i].capacity > 0.0) metrics_.max_pipe_utilization = std::max(metrics_.max_pipe_utilization, pipe_flow[i] / pipes_[i].capacity);
    metrics_.conservation_residual = metrics_.available_supply < metrics_.delivered ? metrics_.delivered - metrics_.available_supply : 0.0;
    metrics_.solve_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    metrics_.memory_bytes = memory_bytes();
    return metrics_;
}

std::size_t WaterNetwork::memory_bytes() const noexcept {
    return nodes_.capacity() * sizeof(UtilityNode) + pipes_.capacity() * sizeof(UtilityPipe) + sources_.capacity() * sizeof(WaterSource) + demands_.capacity() * sizeof(WaterDemand);
}

bool SewageNetwork::add_node(UtilityNode node) {
    if (node.id == 0 || !std::isfinite(node.x) || !std::isfinite(node.z) || std::any_of(nodes_.begin(), nodes_.end(), [&](const auto& existing) { return existing.id == node.id; })) return false;
    nodes_.push_back(node); return true;
}

bool SewageNetwork::add_pipe(UtilityPipe pipe) {
    if (pipe.id == 0 || pipe.from == pipe.to || !finite_positive(pipe.capacity) ||
        std::none_of(nodes_.begin(), nodes_.end(), [&](const auto& node) { return node.id == pipe.from; }) ||
        std::none_of(nodes_.begin(), nodes_.end(), [&](const auto& node) { return node.id == pipe.to; }) ||
        std::any_of(pipes_.begin(), pipes_.end(), [&](const auto& existing) { return existing.id == pipe.id; })) return false;
    pipes_.push_back(pipe); return true;
}

bool SewageNetwork::add_treatment(SewageTreatment treatment) {
    if (treatment.id == 0 || treatment.node == 0 || !finite_positive(treatment.capacity) ||
        std::none_of(nodes_.begin(), nodes_.end(), [&](const auto& node) { return node.id == treatment.node; }) ||
        std::any_of(treatments_.begin(), treatments_.end(), [&](const auto& existing) { return existing.id == treatment.id; })) return false;
    treatments_.push_back(treatment); return true;
}

bool SewageNetwork::add_generation(std::uint64_t id, std::uint64_t node, double generated) {
    if (id == 0 || node == 0 || !finite_positive(generated) || std::none_of(nodes_.begin(), nodes_.end(), [&](const auto& item) { return item.id == node; }) ||
        std::any_of(generation_.begin(), generation_.end(), [&](const auto& item) { return item.id == id; })) return false;
    generation_.push_back({id, node, generated}); return true;
}

bool SewageNetwork::validate() const noexcept {
    return std::all_of(treatments_.begin(), treatments_.end(), [&](const auto& treatment) {
        return finite_positive(treatment.capacity) && std::any_of(nodes_.begin(), nodes_.end(), [&](const auto& node) { return node.id == treatment.node; });
    });
}

SewageMetrics SewageNetwork::solve() {
    const auto start = std::chrono::steady_clock::now(); metrics_ = {};
    std::vector<Amount> generation; generation.reserve(generation_.size());
    for (const auto& item : generation_) { metrics_.generated += item.generated; generation.push_back({item.id, item.node, item.generated}); }
    std::vector<Amount> treatment; treatment.reserve(treatments_.size());
    for (const auto& item : treatments_) treatment.push_back({item.id, item.node, item.capacity});
    const auto total = allocate(nodes_, pipes_, generation, treatment, [](std::size_t, std::size_t, const auto&, double) {});
    metrics_.collected = total; metrics_.treated = total; metrics_.unhandled = std::max(0.0, metrics_.generated - total);
    metrics_.conservation_residual = std::abs(metrics_.generated - metrics_.treated - metrics_.unhandled);
    metrics_.solve_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(); metrics_.memory_bytes = memory_bytes();
    return metrics_;
}

std::size_t SewageNetwork::memory_bytes() const noexcept {
    return nodes_.capacity() * sizeof(UtilityNode) + pipes_.capacity() * sizeof(UtilityPipe) + treatments_.capacity() * sizeof(SewageTreatment) + generation_.capacity() * sizeof(Generation);
}

std::vector<WaterDemand> derive_population_water_demand(const world::ChunkWorld& world, double demand_per_person) {
    std::vector<WaterDemand> demands; demands.reserve(world.chunks().size());
    if (!finite_positive(demand_per_person)) return demands;
    for (const auto& chunk : world.chunks()) {
        const auto id = (static_cast<std::uint64_t>(static_cast<std::uint32_t>(chunk.coord().x)) << 32U) ^ static_cast<std::uint32_t>(chunk.coord().y);
        demands.push_back({id + 1U, id + 1U, chunk.aggregate().population, static_cast<double>(chunk.aggregate().population) * demand_per_person});
    }
    return demands;
}

} // namespace metroplex::water

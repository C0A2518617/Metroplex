#include "engine/water/water_utility.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>
#include <numeric>
#include <queue>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace metroplex::water {
namespace {

struct Arc { std::size_t pipe; std::uint64_t to; };

// Reassign earlier flows when a greedy route strands a later demand. Signed
// pipe flow gives a bidirectional pipe one shared capacity, while a directed
// pipe's reverse residual arc can only cancel flow already sent on it.
template <typename Supply, typename Sink, typename FlowCallback>
double allocate_with_residuals(const std::vector<UtilityNode>& nodes, const std::vector<UtilityPipe>& pipes,
    const std::vector<Supply>& supplies, const std::vector<Sink>& sinks, FlowCallback&& on_flow) {
    constexpr double epsilon = 1.0e-9;
    struct ResidualArc { std::size_t to; std::size_t pipe; int direction; };
    std::unordered_map<std::uint64_t, std::size_t> index;
    index.reserve(nodes.size());
    for (std::size_t i = 0; i < nodes.size(); ++i) index.emplace(nodes[i].id, i);
    std::vector<std::vector<ResidualArc>> graph(nodes.size());
    for (std::size_t i = 0; i < pipes.size(); ++i) {
        const auto from = index.find(pipes[i].from), to = index.find(pipes[i].to);
        if (!pipes[i].enabled || from == index.end() || to == index.end() || from->second == to->second) continue;
        graph[from->second].push_back({to->second, i, 1});
        graph[to->second].push_back({from->second, i, -1});
    }
    for (auto& arcs : graph) std::sort(arcs.begin(), arcs.end(), [&](const auto& a, const auto& b) {
        return pipes[a.pipe].id != pipes[b.pipe].id ? pipes[a.pipe].id < pipes[b.pipe].id : a.to < b.to;
    });
    // Disconnected components can never exchange residual flow. Restrict the
    // augmenting search to sources in the sink's component, avoiding a scan
    // of every unrelated source and pipe for each disconnected demand.
    std::vector<std::size_t> component(nodes.size());
    std::iota(component.begin(), component.end(), 0U);
    const auto root = [&](std::size_t node) {
        while (component[node] != node) {
            component[node] = component[component[node]];
            node = component[node];
        }
        return node;
    };
    for (std::size_t node = 0; node < graph.size(); ++node) for (const auto& arc : graph[node]) {
        if (pipes[arc.pipe].capacity <= epsilon) continue;
        const auto left = root(node), right = root(arc.to);
        if (left != right) component[left] = right;
    }
    std::vector<std::size_t> source_order(supplies.size()), sink_order(sinks.size());
    std::iota(source_order.begin(), source_order.end(), 0U);
    std::iota(sink_order.begin(), sink_order.end(), 0U);
    std::stable_sort(source_order.begin(), source_order.end(), [&](auto a, auto b) { return supplies[a].id < supplies[b].id; });
    std::stable_sort(sink_order.begin(), sink_order.end(), [&](auto a, auto b) { return sinks[a].id < sinks[b].id; });
    std::vector<std::vector<std::size_t>> sources_by_component(nodes.size());
    for (const auto source : source_order) {
        const auto node = index.find(supplies[source].node);
        if (node != index.end()) sources_by_component[root(node->second)].push_back(source);
    }
    std::vector<std::vector<std::size_t>> sinks_at_node(nodes.size());
    for (const auto sink : sink_order) {
        const auto node = index.find(sinks[sink].node);
        if (node != index.end()) sinks_at_node[node->second].push_back(sink);
    }
    std::vector<double> pipe_flow(pipes.size()), source_used(supplies.size()), sink_received(sinks.size());
    std::vector<std::size_t> previous(nodes.size()), previous_pipe(nodes.size()), origin(nodes.size());
    std::vector<int> previous_direction(nodes.size());
    const auto absent = nodes.size();
    const auto residual = [&](const ResidualArc& arc) {
        const double flow = pipe_flow[arc.pipe];
        if (arc.direction > 0) return std::max(0.0, pipes[arc.pipe].capacity - flow);
        return std::max(0.0, pipes[arc.pipe].bidirectional ? pipes[arc.pipe].capacity + flow : flow);
    };
    for (const auto sink : sink_order) {
        const auto target = index.find(sinks[sink].node);
        if (target == index.end()) continue;
        while (sink_received[sink] + epsilon < sinks[sink].amount) {
            std::fill(previous.begin(), previous.end(), absent);
            std::queue<std::size_t> pending;
            for (const auto source : sources_by_component[root(target->second)]) {
                const auto node = index.find(supplies[source].node);
                if (node == index.end() || supplies[source].amount - source_used[source] <= epsilon || previous[node->second] != absent) continue;
                previous[node->second] = node->second;
                origin[node->second] = source;
                pending.push(node->second);
            }
            while (!pending.empty() && previous[target->second] == absent) {
                const auto node = pending.front(); pending.pop();
                for (const auto& arc : graph[node]) {
                    if (previous[arc.to] != absent || residual(arc) <= epsilon) continue;
                    previous[arc.to] = node; previous_pipe[arc.to] = arc.pipe;
                    previous_direction[arc.to] = arc.direction; origin[arc.to] = origin[node];
                    pending.push(arc.to);
                }
            }
            if (previous[target->second] == absent) break;
            const auto source = origin[target->second];
            double flow = std::min(sinks[sink].amount - sink_received[sink], supplies[source].amount - source_used[source]);
            for (auto node = target->second; previous[node] != node; node = previous[node])
                flow = std::min(flow, residual({node, previous_pipe[node], previous_direction[node]}));
            if (flow <= epsilon) break;
            for (auto node = target->second; previous[node] != node; node = previous[node])
                pipe_flow[previous_pipe[node]] += previous_direction[node] * flow;
            source_used[source] += flow;
            sink_received[sink] += flow;
        }
    }
    // Decompose the resulting net flow into physical source-to-sink paths.
    // This keeps source accounting, water quality and pipe utilisation tied to
    // the final routes, rather than to routes later cancelled by residual arcs.
    const auto total = std::accumulate(sink_received.begin(), sink_received.end(), 0.0);
    for (const auto source : source_order) {
        const auto start = index.find(supplies[source].node);
        if (start == index.end()) continue;
        while (source_used[source] > epsilon) {
            std::fill(previous.begin(), previous.end(), absent);
            std::queue<std::size_t> pending;
            previous[start->second] = start->second; pending.push(start->second);
            std::size_t chosen_sink = sinks.size();
            while (!pending.empty() && chosen_sink == sinks.size()) {
                const auto node = pending.front(); pending.pop();
                for (const auto sink : sinks_at_node[node])
                    if (sink_received[sink] > epsilon) { chosen_sink = sink; break; }
                if (chosen_sink != sinks.size()) break;
                for (const auto& arc : graph[node]) {
                    if (previous[arc.to] != absent || arc.direction * pipe_flow[arc.pipe] <= epsilon) continue;
                    previous[arc.to] = node; previous_pipe[arc.to] = arc.pipe;
                    previous_direction[arc.to] = arc.direction; pending.push(arc.to);
                }
            }
            if (chosen_sink == sinks.size()) throw std::logic_error("water residual flow decomposition failed");
            const auto target = index.find(sinks[chosen_sink].node)->second;
            double flow = std::min(source_used[source], sink_received[chosen_sink]);
            std::vector<std::size_t> path;
            for (auto node = target; previous[node] != node; node = previous[node]) {
                path.push_back(previous_pipe[node]);
                flow = std::min(flow, previous_direction[node] * pipe_flow[previous_pipe[node]]);
            }
            for (auto node = target; previous[node] != node; node = previous[node])
                pipe_flow[previous_pipe[node]] -= previous_direction[node] * flow;
            source_used[source] -= flow; sink_received[chosen_sink] -= flow;
            on_flow(source, chosen_sink, path, flow);
        }
    }
    return total;
}

template <typename Supply, typename Sink, typename FlowCallback>
double allocate(const std::vector<UtilityNode>& nodes, const std::vector<UtilityPipe>& pipes,
    const std::vector<Supply>& supplies, const std::vector<Sink>& sinks, FlowCallback&& on_flow) {
    std::unordered_map<std::uint64_t, std::size_t> node_index;
    node_index.reserve(nodes.size());
    for (std::size_t i = 0; i < nodes.size(); ++i) node_index.emplace(nodes[i].id, i);
    std::vector<std::vector<Arc>> adjacency(nodes.size());
    std::vector<std::vector<Arc>> reverse_adjacency(nodes.size());
    for (std::size_t i = 0; i < pipes.size(); ++i) {
        const auto from = node_index.find(pipes[i].from); const auto to = node_index.find(pipes[i].to);
        if (!pipes[i].enabled || from == node_index.end() || to == node_index.end()) continue;
        adjacency[from->second].push_back({i, pipes[i].to});
        reverse_adjacency[to->second].push_back({i, pipes[i].from});
        if (pipes[i].bidirectional) adjacency[to->second].push_back({i, pipes[i].from});
        if (pipes[i].bidirectional) reverse_adjacency[from->second].push_back({i, pipes[i].to});
    }
    for (auto& list : adjacency) std::sort(list.begin(), list.end(), [&](const auto& a, const auto& b) {
        return pipes[a.pipe].id != pipes[b.pipe].id ? pipes[a.pipe].id < pipes[b.pipe].id : a.to < b.to;
    });
    for (auto& list : reverse_adjacency) std::sort(list.begin(), list.end(), [&](const auto& a, const auto& b) {
        return pipes[a.pipe].id != pipes[b.pipe].id ? pipes[a.pipe].id < pipes[b.pipe].id : a.to < b.to;
    });
    std::vector<double> remaining_supply(supplies.size());
    for (std::size_t i = 0; i < supplies.size(); ++i) remaining_supply[i] = std::max(0.0, supplies[i].amount);
    std::vector<double> remaining_pipe(pipes.size());
    for (std::size_t i = 0; i < pipes.size(); ++i) remaining_pipe[i] = std::max(0.0, pipes[i].capacity);
    struct RouteTree { std::vector<int> previous_node; std::vector<int> previous_pipe; std::size_t source_node = 0; bool valid = false; };
    const bool reverse_mode = supplies.size() > sinks.size();
    std::vector<RouteTree> route_trees(reverse_mode ? sinks.size() : supplies.size());
    const auto& route_adjacency = reverse_mode ? reverse_adjacency : adjacency;
    const auto route_count = reverse_mode ? sinks.size() : supplies.size();
    // A route tree is reusable while its selected path has residual capacity.
    // Rebuild it only after saturation, using the remaining shared pipe budget.
    const auto rebuild_tree = [&](RouteTree& tree) {
        tree.previous_node.assign(nodes.size(), -1); tree.previous_pipe.assign(nodes.size(), -1);
        std::queue<std::size_t> queue;
        queue.push(tree.source_node); tree.previous_node[tree.source_node] = static_cast<int>(tree.source_node);
        while (!queue.empty()) {
            const auto current = queue.front(); queue.pop();
            for (const auto arc : route_adjacency[current]) {
                if (remaining_pipe[arc.pipe] <= 1.0e-9) continue;
                const auto next = node_index.find(arc.to);
                if (next == node_index.end() || tree.previous_node[next->second] >= 0) continue;
                tree.previous_node[next->second] = static_cast<int>(current);
                tree.previous_pipe[next->second] = static_cast<int>(arc.pipe); queue.push(next->second);
            }
        }
    };
    for (std::size_t route_index = 0; route_index < route_count; ++route_index) {
        const auto root_node = node_index.find(reverse_mode ? sinks[route_index].node : supplies[route_index].node);
        if (root_node == node_index.end()) continue;
        auto& tree = route_trees[route_index];
        tree.source_node = root_node->second; tree.valid = true;
        rebuild_tree(tree);
    }
    struct AllocatedPath { std::size_t source; std::size_t sink; std::vector<std::size_t> path; double amount; };
    std::vector<AllocatedPath> allocated_paths;
    double total_flow = 0.0;
    bool unmet_demand = false;
    std::vector<std::size_t> sink_order(sinks.size());
    for (std::size_t i = 0; i < sinks.size(); ++i) sink_order[i] = i;
    std::sort(sink_order.begin(), sink_order.end(), [&](auto a, auto b) { return sinks[a].id < sinks[b].id; });
    const auto path_distance = [&](std::size_t supply_index, std::size_t sink_index, std::size_t& distance) {
        auto& tree = route_trees[reverse_mode ? sink_index : supply_index];
        const auto source_node = node_index.find(supplies[supply_index].node);
        const auto sink_node = node_index.find(sinks[sink_index].node);
        if (source_node == node_index.end() || sink_node == node_index.end() || !tree.valid) return false;
        const auto target = reverse_mode ? source_node->second : sink_node->second;
        for (unsigned attempt = 0; attempt < 2; ++attempt) {
            auto cursor = target;
            if (cursor >= tree.previous_node.size() || tree.previous_node[cursor] < 0) return false;
            distance = 0;
            while (cursor != tree.source_node) {
                const auto pipe = tree.previous_pipe[cursor];
                if (pipe < 0 || remaining_pipe[static_cast<std::size_t>(pipe)] <= 1.0e-9) break;
                ++distance;
                cursor = static_cast<std::size_t>(tree.previous_node[cursor]);
            }
            if (cursor == tree.source_node) return true;
            rebuild_tree(tree);
        }
        return false;
    };
    std::vector<std::pair<std::size_t, std::size_t>> single_sink_candidates;
    if (sinks.size() == 1U) {
        for (std::size_t supply_index = 0; supply_index < supplies.size(); ++supply_index) {
            std::size_t distance = 0;
            if (path_distance(supply_index, 0U, distance)) single_sink_candidates.push_back({distance, supply_index});
        }
        std::sort(single_sink_candidates.begin(), single_sink_candidates.end(), [&](const auto& left, const auto& right) {
            return left.first != right.first ? left.first < right.first : supplies[left.second].id < supplies[right.second].id;
        });
    }
    std::size_t single_sink_cursor = 0;
    for (const auto sink_index : sink_order) {
        double remaining_demand = std::max(0.0, sinks[sink_index].amount);
        while (remaining_demand > 1.0e-9) {
            std::size_t best_supply = supplies.size(); std::vector<std::size_t> best_path; std::size_t best_distance = std::numeric_limits<std::size_t>::max();
            const auto sink_node = node_index.find(sinks[sink_index].node);
            if (sink_node == node_index.end()) break;
            if (sinks.size() == 1U) {
                while (single_sink_cursor < single_sink_candidates.size()) {
                    const auto candidate = single_sink_candidates[single_sink_cursor].second;
                    std::size_t distance = 0;
                    if (remaining_supply[candidate] > 1.0e-9 && path_distance(candidate, sink_index, distance)) {
                        best_supply = candidate; best_distance = distance; break;
                    }
                    ++single_sink_cursor;
                }
            } else {
                for (std::size_t supply_index = 0; supply_index < supplies.size(); ++supply_index) {
                    if (remaining_supply[supply_index] <= 1.0e-9) continue;
                    std::size_t distance = 0;
                    if (!path_distance(supply_index, sink_index, distance)) continue;
                    if (distance < best_distance || (distance == best_distance && supplies[supply_index].id < supplies[best_supply].id)) {
                        best_supply = supply_index; best_distance = distance;
                    }
                }
            }
            if (best_supply == supplies.size()) break;
            const auto& tree = route_trees[reverse_mode ? sink_index : best_supply];
            const auto source_node = node_index.find(supplies[best_supply].node);
            auto cursor = reverse_mode ? source_node->second : sink_node->second;
            best_path.reserve(best_distance);
            while (cursor != tree.source_node) {
                best_path.push_back(static_cast<std::size_t>(tree.previous_pipe[cursor]));
                cursor = static_cast<std::size_t>(tree.previous_node[cursor]);
            }
            double flow = std::min(remaining_demand, remaining_supply[best_supply]);
            for (const auto pipe : best_path) flow = std::min(flow, remaining_pipe[pipe]);
            if (flow <= 1.0e-9) break;
            remaining_demand -= flow; remaining_supply[best_supply] -= flow;
            for (const auto pipe : best_path) remaining_pipe[pipe] -= flow;
            allocated_paths.push_back({best_supply, sink_index, std::move(best_path), flow});
            total_flow += flow;
        }
        unmet_demand = unmet_demand || remaining_demand > 1.0e-9;
    }
    if (total_flow > 1.0e-9 && unmet_demand &&
        std::any_of(remaining_supply.begin(), remaining_supply.end(), [](double value) { return value > 1.0e-9; }))
        return allocate_with_residuals(nodes, pipes, supplies, sinks, std::forward<FlowCallback>(on_flow));
    for (const auto& item : allocated_paths) on_flow(item.source, item.sink, item.path, item.amount);
    return total_flow;
}

struct Amount { std::uint64_t id; std::uint64_t node; double amount; };

std::uint64_t active_component_count(const std::vector<UtilityNode>& nodes, const std::vector<UtilityPipe>& pipes) {
    std::unordered_map<std::uint64_t, std::size_t> index;
    index.reserve(nodes.size());
    for (std::size_t i = 0; i < nodes.size(); ++i) index.emplace(nodes[i].id, i);
    std::vector<std::size_t> parent(nodes.size());
    for (std::size_t i = 0; i < parent.size(); ++i) parent[i] = i;
    const auto find = [&parent](std::size_t value) {
        auto root = value;
        while (parent[root] != root) root = parent[root];
        while (parent[value] != value) { const auto next = parent[value]; parent[value] = root; value = next; }
        return root;
    };
    for (const auto& pipe : pipes) {
        if (!pipe.enabled) continue;
        const auto from = index.find(pipe.from), to = index.find(pipe.to);
        if (from == index.end() || to == index.end()) continue;
        const auto left = find(from->second), right = find(to->second);
        if (left != right) parent[left] = right;
    }
    std::unordered_set<std::size_t> roots;
    for (std::size_t i = 0; i < parent.size(); ++i) roots.insert(find(i));
    return static_cast<std::uint64_t>(roots.size());
}

bool finite_positive(double value) noexcept { return std::isfinite(value) && value >= 0.0; }

bool equal_population_utility_demand_inputs(std::span<const PopulationUtilityDemandInput> left,
    std::span<const PopulationUtilityDemandInput> right) noexcept {
    if (left.size() != right.size()) return false;
    for (std::size_t index = 0; index < left.size(); ++index) {
        const auto& a = left[index];
        const auto& b = right[index];
        // Inputs are simulation state, so preserve bit-exact behavior for -0
        // and NaN payloads instead of using an epsilon comparison.
        if (std::bit_cast<std::uint64_t>(a.commercial_activity) != std::bit_cast<std::uint64_t>(b.commercial_activity) ||
            std::bit_cast<std::uint64_t>(a.industrial_activity) != std::bit_cast<std::uint64_t>(b.industrial_activity) ||
            std::bit_cast<std::uint64_t>(a.industrial_production) != std::bit_cast<std::uint64_t>(b.industrial_production) ||
            std::bit_cast<std::uint64_t>(a.office_activity) != std::bit_cast<std::uint64_t>(b.office_activity)) return false;
    }
    return true;
}

} // namespace

bool WaterNetwork::set_node_type(std::uint64_t id, UtilityNodeType type) {
    for(auto& n:nodes_) if(n.id==id) {n.type=type;++network_generation_;return true;}
    return false;
}

bool WaterNetwork::add_node(UtilityNode node) {
    if (node.id == 0 || !std::isfinite(node.x) || !std::isfinite(node.z)) return false;
    if (!node_ids_.insert(node.id).second) return false;
    nodes_.push_back(node); ++network_generation_; return true;
}

bool WaterNetwork::add_pipe(UtilityPipe pipe) {
    if (pipe.id == 0 || pipe.from == pipe.to || !finite_positive(pipe.capacity) ||
        !node_ids_.contains(pipe.from) || !node_ids_.contains(pipe.to) ||
        !pipe_ids_.insert(pipe.id).second) return false;
    pipes_.push_back(pipe); ++network_generation_; return true;
}

bool WaterNetwork::add_source(WaterSource source) {
    if (source.id == 0 || source.node == 0 || !finite_positive(source.capacity) || !std::isfinite(source.quality) ||
        !node_ids_.contains(source.node) || !source_ids_.insert(source.id).second) return false;
    sources_.push_back(source); ++network_generation_; return true;
}

bool WaterNetwork::add_treatment(WaterTreatment treatment) {
    if (treatment.id == 0 || treatment.node == 0 || !finite_positive(treatment.capacity) ||
        !node_ids_.contains(treatment.node) || !treatment_ids_.insert(treatment.id).second) return false;
    treatments_.push_back(treatment); ++network_generation_; return true;
}

bool WaterNetwork::add_demand(WaterDemand demand) {
    if (demand.id == 0 || demand.node == 0 || !finite_positive(demand.demand) ||
        !node_ids_.contains(demand.node) || !demand_ids_.insert(demand.id).second) return false;
    demands_.push_back(demand); ++network_generation_; return true;
}

bool WaterNetwork::remove_pipe(std::uint64_t pipe_id) {
    const auto found = std::find_if(pipes_.begin(), pipes_.end(), [pipe_id](const auto& pipe) { return pipe.id == pipe_id; });
    if (found == pipes_.end()) return false;
    pipe_ids_.erase(pipe_id); pipes_.erase(found); ++network_generation_; return true;
}

bool WaterNetwork::remove_source(std::uint64_t source_id) {
    const auto found = std::find_if(sources_.begin(), sources_.end(), [source_id](const auto& source) { return source.id == source_id; });
    if (found == sources_.end()) return false;
    source_ids_.erase(source_id); sources_.erase(found); ++network_generation_; return true;
}

bool WaterNetwork::remove_treatment(std::uint64_t treatment_id) {
    const auto found = std::find_if(treatments_.begin(), treatments_.end(), [treatment_id](const auto& treatment) { return treatment.id == treatment_id; });
    if (found == treatments_.end()) return false;
    treatment_ids_.erase(treatment_id); treatments_.erase(found); ++network_generation_; return true;
}

bool WaterNetwork::remove_node(std::uint64_t node_id) {
    if (!node_ids_.contains(node_id)) return false;
    const auto has_pipe = std::any_of(pipes_.begin(), pipes_.end(), [node_id](const auto& pipe) { return pipe.from == node_id || pipe.to == node_id; });
    const auto has_source = std::any_of(sources_.begin(), sources_.end(), [node_id](const auto& source) { return source.node == node_id; });
    const auto has_treatment = std::any_of(treatments_.begin(), treatments_.end(), [node_id](const auto& treatment) { return treatment.node == node_id; });
    const auto has_demand = std::any_of(demands_.begin(), demands_.end(), [node_id](const auto& demand) { return demand.node == node_id; });
    if (has_pipe || has_source || has_treatment || has_demand) return false;
    node_ids_.erase(node_id); nodes_.erase(std::remove_if(nodes_.begin(), nodes_.end(), [node_id](const auto& node) { return node.id == node_id; }), nodes_.end()); ++network_generation_; return true;
}

bool WaterNetwork::set_source_capacity(std::uint64_t source_id, double capacity) {
    if (!finite_positive(capacity)) return false;
    for (auto& source : sources_) if (source.id == source_id) {
        if(source.capacity!=capacity) {source.capacity=capacity;++network_generation_;} return true;
    }
    return false;
}

bool WaterNetwork::set_source_active(std::uint64_t source_id, bool active) {
    for (auto& source : sources_) if (source.id == source_id) {
        if(source.active!=active) {source.active=active;++network_generation_;} return true;
    }
    return false;
}
bool WaterNetwork::set_source_quality(std::uint64_t source_id, double quality) {
    if(!std::isfinite(quality)) return false;
    quality=std::clamp(quality,0.0,1.0);
    for(auto& source:sources_) if(source.id==source_id) {
        if(std::abs(source.quality-quality)>1e-6) { source.quality=quality; ++network_generation_; }
        return true;
    }
    return false;
}

bool WaterNetwork::set_treatment_capacity(std::uint64_t treatment_id, double capacity) {
    if (!finite_positive(capacity)) return false;
    for (auto& treatment : treatments_) if (treatment.id == treatment_id) { treatment.capacity = capacity; ++network_generation_; return true; }
    return false;
}

bool WaterNetwork::set_treatment_active(std::uint64_t treatment_id, bool active) {
    for (auto& treatment : treatments_) if (treatment.id == treatment_id) { treatment.active = active; ++network_generation_; return true; }
    return false;
}

bool WaterNetwork::validate() const noexcept {
    const auto node_exists = [&](std::uint64_t id) { return std::any_of(nodes_.begin(), nodes_.end(), [id](const auto& node) { return node.id == id; }); };
    return std::all_of(pipes_.begin(), pipes_.end(), [&](const auto& pipe) { return finite_positive(pipe.capacity) && node_exists(pipe.from) && node_exists(pipe.to); }) &&
        std::all_of(sources_.begin(), sources_.end(), [&](const auto& source) { return finite_positive(source.capacity) && node_exists(source.node); }) &&
        std::all_of(treatments_.begin(), treatments_.end(), [&](const auto& treatment) { return finite_positive(treatment.capacity) && node_exists(treatment.node); }) &&
        std::all_of(demands_.begin(), demands_.end(), [&](const auto& demand) { return finite_positive(demand.demand) && std::all_of(demand.category_demand.begin(), demand.category_demand.end(), finite_positive) && node_exists(demand.node); });
}

WaterServiceMetrics WaterNetwork::solve() {
    const auto start = std::chrono::steady_clock::now();
    metrics_ = {};
    if (last_topology_generation_ != network_generation_) {
        ++topology_rebuild_count_;
        last_topology_generation_ = network_generation_;
    }
    metrics_.topology_rebuild_count = topology_rebuild_count_;
    std::vector<Amount> sources; sources.reserve(sources_.size());
    std::vector<double> source_quality;
    double raw_supply = 0.0;
    for (const auto& source : sources_) if (source.active) raw_supply += source.capacity;
    double treatment_capacity = 0.0;
    for (const auto& treatment : treatments_) if (treatment.active) treatment_capacity += treatment.capacity;
    const auto treatment_limited_supply = treatments_.empty() ? raw_supply : std::min(raw_supply, treatment_capacity);
    const auto source_factor = raw_supply > 0.0 ? treatment_limited_supply / raw_supply : 0.0;
    metrics_.raw_source_capacity = raw_supply;
    metrics_.treatment_capacity = treatments_.empty() ? raw_supply : treatment_capacity;
    auto distribution_pipes=pipes_;
    std::vector<Amount> raw_intakes,treatment_sinks;
    std::vector<double> raw_quality;
    double contamination=0;
    for(const auto& s:sources_) if(s.active && s.type==WaterSourceType::RiverIntake) {
        raw_intakes.push_back({s.id,s.node,s.capacity});raw_quality.push_back(s.quality);
        contamination+=s.capacity*(1.0-s.quality);
    }
    const double burden=raw_supply>0?contamination/raw_supply:0;
    metrics_.treatment_cost_multiplier=1.0+3.0*burden;
    for(const auto& t:treatments_) if(t.active) treatment_sinks.push_back({t.id,t.node,t.capacity/(1.0+2.0*burden)});
    // Intakes cannot supply consumers until a real pipe route reaches treatment.
    (void)allocate(nodes_,pipes_,raw_intakes,treatment_sinks,[&](std::size_t source,std::size_t sink,const auto& path,double flow){
        sources.push_back({raw_intakes[source].id,treatment_sinks[sink].node,flow});
        source_quality.push_back(std::clamp(raw_quality[source]+.65,0.0,1.0));
        for(auto p:path) distribution_pipes[p].capacity=std::max(0.0,distribution_pipes[p].capacity-flow);
        metrics_.available_supply+=flow;
    });
    for (const auto& source : sources_) if (source.active && source.type!=WaterSourceType::RiverIntake) {
        const auto amount = source.capacity * (raw_intakes.empty()?source_factor:1.0);
        metrics_.available_supply += amount; sources.push_back({source.id, source.node, amount});
        source_quality.push_back(std::clamp(source.quality,0.0,1.0));
    }
    std::vector<Amount> demands; demands.reserve(demands_.size());
    for (const auto& demand : demands_) {
        metrics_.total_demand += demand.demand;
        const auto categories = demand.category_demand[0] + demand.category_demand[1] + demand.category_demand[2] > 0.0 ? demand.category_demand : std::array<double, 3>{demand.demand, 0.0, 0.0};
        for (std::size_t category = 0; category < categories.size(); ++category) metrics_.demand_by_category[category] += std::max(0.0, categories[category]);
        demands.push_back({demand.id, demand.node, demand.demand});
    }
    std::vector<double> pipe_flow(pipes_.size(), 0.0); std::vector<double> delivered(demands_.size(), 0.0);
    std::vector<double> quality_mass(demands_.size(),0.0);
    metrics_.source_deliveries.reserve(sources.size());
    for (const auto& source : sources) metrics_.source_deliveries.push_back({source.id, 0.0});
    const auto total = allocate(nodes_, distribution_pipes, sources, demands, [&](std::size_t source, std::size_t sink, const auto& path, double flow) {
        metrics_.source_deliveries[source].delivered += flow;
        quality_mass[sink]+=flow*source_quality[source];
        delivered[sink] += flow; for (const auto pipe : path) pipe_flow[pipe] += flow;
    });
    metrics_.delivered = total; metrics_.unmet_demand = std::max(0.0, metrics_.total_demand - total);
    for (std::size_t i = 0; i < demands_.size(); ++i) {
        const auto categories = demands_[i].category_demand[0] + demands_[i].category_demand[1] + demands_[i].category_demand[2] > 0.0 ? demands_[i].category_demand : std::array<double, 3>{demands_[i].demand, 0.0, 0.0};
        std::array<double, 3> delivered_categories{};
        if (demands_[i].demand > 0.0) for (std::size_t category = 0; category < categories.size(); ++category) delivered_categories[category] = delivered[i] * std::max(0.0, categories[category]) / demands_[i].demand;
        for (std::size_t category = 0; category < categories.size(); ++category) metrics_.delivered_by_category[category] += delivered_categories[category];
        metrics_.demand_services.push_back({demands_[i].id, demands_[i].population, demands_[i].demand, delivered[i], categories, delivered_categories});
        metrics_.demand_services.back().quality=delivered[i]>0 ? quality_mass[i]/delivered[i]:1.0;
        if (delivered[i] + 1.0e-9 >= demands_[i].demand) metrics_.served_population += demands_[i].population;
        else metrics_.unserved_population += demands_[i].population;
    }
    for (std::size_t i = 0; i < pipes_.size(); ++i) if (pipes_[i].capacity > 0.0) metrics_.max_pipe_utilization = std::max(metrics_.max_pipe_utilization, pipe_flow[i] / pipes_[i].capacity);
    metrics_.conservation_residual = metrics_.available_supply < metrics_.delivered ? metrics_.delivered - metrics_.available_supply : 0.0;
    metrics_.water_reserve_margin = std::max(0.0, metrics_.available_supply - metrics_.total_demand);
    metrics_.service_reliability = metrics_.total_demand > 0.0 ? std::clamp(metrics_.delivered / metrics_.total_demand, 0.0, 1.0) : 1.0;
    metrics_.disconnected_demands = static_cast<std::uint64_t>(std::count_if(metrics_.demand_services.begin(), metrics_.demand_services.end(), [](const auto& item) { return item.delivered <= 1.0e-9 && item.demand > 1.0e-9; }));
    metrics_.overloaded_pipes = 0;
    for (std::size_t i = 0; i < pipes_.size(); ++i) if (pipes_[i].enabled && pipes_[i].capacity > 0.0 && pipe_flow[i] > pipes_[i].capacity + 1.0e-9) ++metrics_.overloaded_pipes;
    metrics_.connected_components = active_component_count(nodes_, pipes_);
    metrics_.state_hash = 0x57415445525F5354ULL;
    for (const auto& item : metrics_.demand_services) { metrics_.state_hash ^= item.id + 0x9E3779B97F4A7C15ULL + (metrics_.state_hash << 6U) + (metrics_.state_hash >> 2U); metrics_.state_hash ^= std::bit_cast<std::uint64_t>(item.delivered) + 0x9E3779B97F4A7C15ULL + (metrics_.state_hash << 6U) + (metrics_.state_hash >> 2U); }
    // Preserve legacy clean-water hashes, but distinguish equal-volume supplies
    // with different contamination for downstream change detection.
    for (const auto& item : metrics_.demand_services) if(item.quality<1.0)
        metrics_.state_hash ^= std::bit_cast<std::uint64_t>(item.quality) + item.id + 0x9E3779B97F4A7C15ULL + (metrics_.state_hash << 6U) + (metrics_.state_hash >> 2U);
    metrics_.solve_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    metrics_.memory_bytes = memory_bytes();
    return metrics_;
}

std::size_t WaterNetwork::memory_bytes() const noexcept {
    const auto hash_bytes = [](const auto& set) {
        return set.bucket_count() * sizeof(void*) + set.size() * (sizeof(std::uint64_t) + 2U * sizeof(void*));
    };
    return nodes_.capacity() * sizeof(UtilityNode) + pipes_.capacity() * sizeof(UtilityPipe) +
        sources_.capacity() * sizeof(WaterSource) + treatments_.capacity() * sizeof(WaterTreatment) + demands_.capacity() * sizeof(WaterDemand) +
        metrics_.demand_services.capacity() * sizeof(WaterDemandService) + hash_bytes(node_ids_) + hash_bytes(pipe_ids_) +
        hash_bytes(source_ids_) + hash_bytes(treatment_ids_) + hash_bytes(demand_ids_);
}

bool SewageNetwork::set_node_type(std::uint64_t id, UtilityNodeType type) {
    for(auto& n:nodes_) if(n.id==id) {n.type=type;++network_generation_;return true;}
    return false;
}

bool SewageNetwork::add_node(UtilityNode node) {
    if (node.id == 0 || !std::isfinite(node.x) || !std::isfinite(node.z) || !node_ids_.insert(node.id).second) return false;
    nodes_.push_back(node); ++network_generation_; return true;
}

bool SewageNetwork::add_pipe(UtilityPipe pipe) {
    if (pipe.id == 0 || pipe.from == pipe.to || !finite_positive(pipe.capacity) ||
        !node_ids_.contains(pipe.from) || !node_ids_.contains(pipe.to) ||
        !pipe_ids_.insert(pipe.id).second) return false;
    pipes_.push_back(pipe); ++network_generation_; return true;
}

bool SewageNetwork::add_treatment(SewageTreatment treatment) {
    if (treatment.id == 0 || treatment.node == 0 || !finite_positive(treatment.capacity) ||
        !node_ids_.contains(treatment.node) || !treatment_ids_.insert(treatment.id).second) return false;
    treatments_.push_back(treatment); ++network_generation_; return true;
}

bool SewageNetwork::add_generation(std::uint64_t id, std::uint64_t node, double generated) {
    return add_generation(id, node, generated, {});
}

bool SewageNetwork::add_generation(std::uint64_t id, std::uint64_t node, double generated, std::array<double, 3> category_generation) {
    if (id == 0 || node == 0 || !finite_positive(generated) || !node_ids_.contains(node) || !generation_ids_.insert(id).second) return false;
    generation_.push_back({id, node, generated, category_generation}); ++network_generation_; return true;
}

bool SewageNetwork::remove_pipe(std::uint64_t pipe_id) {
    const auto found = std::find_if(pipes_.begin(), pipes_.end(), [pipe_id](const auto& pipe) { return pipe.id == pipe_id; });
    if (found == pipes_.end()) return false;
    pipe_ids_.erase(pipe_id); pipes_.erase(found); ++network_generation_; return true;
}

bool SewageNetwork::remove_treatment(std::uint64_t treatment_id) {
    const auto found = std::find_if(treatments_.begin(), treatments_.end(), [treatment_id](const auto& item) { return item.id == treatment_id; });
    if (found == treatments_.end()) return false;
    treatment_ids_.erase(treatment_id); treatments_.erase(found); ++network_generation_; return true;
}

bool SewageNetwork::remove_generation(std::uint64_t generation_id) {
    const auto found = std::find_if(generation_.begin(), generation_.end(), [generation_id](const auto& item) { return item.id == generation_id; });
    if (found == generation_.end()) return false;
    generation_ids_.erase(generation_id); generation_.erase(found); ++network_generation_; return true;
}

bool SewageNetwork::remove_node(std::uint64_t node_id) {
    if (!node_ids_.contains(node_id)) return false;
    if (std::any_of(pipes_.begin(), pipes_.end(), [node_id](const auto& pipe) { return pipe.from == node_id || pipe.to == node_id; }) ||
        std::any_of(treatments_.begin(), treatments_.end(), [node_id](const auto& item) { return item.node == node_id; }) ||
        std::any_of(generation_.begin(), generation_.end(), [node_id](const auto& item) { return item.node == node_id; })) return false;
    node_ids_.erase(node_id); nodes_.erase(std::remove_if(nodes_.begin(), nodes_.end(), [node_id](const auto& node) { return node.id == node_id; }), nodes_.end()); ++network_generation_; return true;
}

bool SewageNetwork::set_treatment_capacity(std::uint64_t treatment_id, double capacity) {
    if (!finite_positive(capacity)) return false;
    for (auto& treatment : treatments_) if (treatment.id == treatment_id) { treatment.capacity = capacity; ++network_generation_; return true; }
    return false;
}

bool SewageNetwork::set_treatment_active(std::uint64_t treatment_id, bool active) {
    for (auto& treatment : treatments_) if (treatment.id == treatment_id) { treatment.active = active; ++network_generation_; return true; }
    return false;
}

bool SewageNetwork::validate() const noexcept {
    const auto node_exists = [&](std::uint64_t id) { return std::any_of(nodes_.begin(), nodes_.end(), [id](const auto& node) { return node.id == id; }); };
    return std::all_of(pipes_.begin(), pipes_.end(), [&](const auto& pipe) { return finite_positive(pipe.capacity) && node_exists(pipe.from) && node_exists(pipe.to); }) &&
        std::all_of(treatments_.begin(), treatments_.end(), [&](const auto& treatment) { return finite_positive(treatment.capacity) && node_exists(treatment.node); }) &&
        std::all_of(generation_.begin(), generation_.end(), [&](const auto& item) { return finite_positive(item.generated) && std::all_of(item.category_generation.begin(), item.category_generation.end(), finite_positive) && node_exists(item.node); });
}

SewageMetrics SewageNetwork::solve() {
    const auto start = std::chrono::steady_clock::now(); metrics_ = {};
    if (last_topology_generation_ != network_generation_) { ++topology_rebuild_count_; last_topology_generation_ = network_generation_; }
    metrics_.topology_rebuild_count = topology_rebuild_count_;
    std::vector<Amount> generation; generation.reserve(generation_.size());
    for (const auto& item : generation_) if (item.generated > 0.0) { metrics_.generated += item.generated; for (std::size_t category = 0; category < item.category_generation.size(); ++category) metrics_.generated_by_category[category] += item.category_generation[category]; generation.push_back({item.id, item.node, item.generated}); }
    std::vector<Amount> treatment; treatment.reserve(treatments_.size());
    double collection_capacity = 0.0;
    for (const auto& item : treatments_) if (item.active) { const auto effective = item.treatment_capacity >= 0.0 ? item.treatment_capacity : item.capacity; treatment.push_back({item.id, item.node, std::max(0.0, effective)}); collection_capacity += item.collection_capacity >= 0.0 ? item.collection_capacity : item.capacity; }
    std::vector<double> reachable(generation.size(), 0.0);
    std::vector<Amount> collection_probe_treatment = treatment;
    for (auto& item : collection_probe_treatment) item.amount = std::max(item.amount, metrics_.generated);
    (void)allocate(nodes_, pipes_, generation, collection_probe_treatment, [&](std::size_t source, std::size_t, const auto&, double flow) {
        reachable[source] += flow;
    });
    std::vector<double> treated_by_generation(generation.size(), 0.0);
    std::vector<double> sewage_pipe_flow(pipes_.size(), 0.0);
    std::vector<double> plant_received(treatment.size(),0);
    (void)allocate(nodes_, pipes_, generation, treatment, [&](std::size_t source, std::size_t sink, const auto& path, double flow) {
        plant_received[sink]+=flow;
        treated_by_generation[source] += flow;
        for (const auto pipe : path) sewage_pipe_flow[pipe] += flow;
    });
    std::vector<double> collected(generation.size(), 0.0);
    double collection_remaining = std::max(0.0, collection_capacity);
    for (std::size_t index = 0; index < generation.size(); ++index) {
        collected[index] = std::min(reachable[index], collection_remaining);
        collection_remaining -= collected[index];
    }
    metrics_.collected = 0.0; for (const auto value : collected) metrics_.collected += value;
    metrics_.treated = 0.0;
    for (std::size_t index = 0; index < generation.size(); ++index) metrics_.treated += std::min(collected[index], treated_by_generation[index]);
    metrics_.treated = std::clamp(metrics_.treated, 0.0, metrics_.collected);
    metrics_.uncollected = std::max(0.0, metrics_.generated - metrics_.collected);
    metrics_.untreated = std::max(0.0, metrics_.collected - metrics_.treated);
    metrics_.unhandled = metrics_.uncollected + metrics_.untreated;
    for (std::size_t index = 0; index < generation.size(); ++index) {
        metrics_.generation_services.push_back({generation[index].id, generation[index].amount,
            std::clamp(collected[index], 0.0, generation[index].amount),
            std::clamp(std::min(collected[index], treated_by_generation[index]), 0.0, generation[index].amount)});
    }
    // Route processed water through actual directed pipes; unconnected plants
    // retain their historical local discharge. No teleport to a nearby outfall.
    std::vector<Amount> effluent,outfalls;
    const double processed=std::accumulate(plant_received.begin(),plant_received.end(),0.0);
    for(std::size_t i=0;i<treatment.size();++i)
        effluent.push_back({treatment[i].id,treatment[i].node,processed>0?plant_received[i]*metrics_.treated/processed:0});
    for(const auto& n:nodes_) if(n.type==UtilityNodeType::Outfall) outfalls.push_back({n.id,n.id,2500});
    auto discharge_pipes=pipes_;
    for(std::size_t i=0;i<discharge_pipes.size();++i) discharge_pipes[i].capacity=std::max(0.0,discharge_pipes[i].capacity-sewage_pipe_flow[i]);
    std::vector<double> routed(effluent.size(),0);
    (void)allocate(nodes_,discharge_pipes,effluent,outfalls,[&](std::size_t source,std::size_t sink,const auto&,double flow){
        routed[source]+=flow;metrics_.discharges.push_back({outfalls[sink].node,flow});
    });
    for(std::size_t i=0;i<effluent.size();++i) if(effluent[i].amount>routed[i])
        metrics_.discharges.push_back({effluent[i].node,effluent[i].amount-routed[i]});
    for (std::size_t category = 0; category < metrics_.generated_by_category.size(); ++category) metrics_.treated_by_category[category] = metrics_.generated_by_category[category] * (metrics_.generated > 0.0 ? metrics_.treated / metrics_.generated : 1.0);
    metrics_.service_reliability = metrics_.generated > 0.0 ? std::clamp(metrics_.treated / metrics_.generated, 0.0, 1.0) : 1.0;
    metrics_.overloaded_pipes = 0;
    for (std::size_t i = 0; i < pipes_.size(); ++i) if (pipes_[i].enabled && pipes_[i].capacity > 0.0 && sewage_pipe_flow[i] > pipes_[i].capacity + 1.0e-9) ++metrics_.overloaded_pipes;
    metrics_.connected_components = active_component_count(nodes_, pipes_);
    metrics_.conservation_residual = std::abs(metrics_.generated - metrics_.treated - metrics_.unhandled);
    metrics_.state_hash = 0x5345574147455F53ULL;
    for (const auto& item : metrics_.generation_services) { metrics_.state_hash ^= item.id + 0x9E3779B97F4A7C15ULL + (metrics_.state_hash << 6U) + (metrics_.state_hash >> 2U); metrics_.state_hash ^= std::bit_cast<std::uint64_t>(item.collected) + 0x9E3779B97F4A7C15ULL + (metrics_.state_hash << 6U) + (metrics_.state_hash >> 2U); metrics_.state_hash ^= std::bit_cast<std::uint64_t>(item.treated) + 0x9E3779B97F4A7C15ULL + (metrics_.state_hash << 6U) + (metrics_.state_hash >> 2U); }
    metrics_.solve_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(); metrics_.memory_bytes = memory_bytes();
    return metrics_;
}

std::size_t SewageNetwork::memory_bytes() const noexcept {
    const auto hash_bytes = [](const auto& set) {
        return set.bucket_count() * sizeof(void*) + set.size() * (sizeof(std::uint64_t) + 2U * sizeof(void*));
    };
    return nodes_.capacity() * sizeof(UtilityNode) + pipes_.capacity() * sizeof(UtilityPipe) +
        treatments_.capacity() * sizeof(SewageTreatment) + generation_.capacity() * sizeof(SewageGeneration) +
        metrics_.generation_services.capacity() * sizeof(SewageGenerationService) + hash_bytes(node_ids_) + hash_bytes(pipe_ids_) +
        hash_bytes(treatment_ids_) + hash_bytes(generation_ids_);
}

std::vector<WaterDemand> derive_population_water_demand(const world::ChunkWorld& world, double demand_per_person) {
    std::vector<WaterDemand> demands; demands.reserve(world.chunks().size());
    if (!finite_positive(demand_per_person)) return demands;
    for (const auto& chunk : world.chunks()) {
        const auto id = chunk_utility_node_id(chunk.coord());
        demands.push_back({id, id, chunk.aggregate().population, static_cast<double>(chunk.aggregate().population) * demand_per_person});
    }
    return demands;
}

std::uint64_t chunk_utility_node_id(world::ChunkCoord coord) noexcept {
    std::uint64_t value = (static_cast<std::uint64_t>(static_cast<std::uint32_t>(coord.x)) << 32U) ^ static_cast<std::uint32_t>(coord.y);
    value ^= value >> 30U; value *= 0xBF58476D1CE4E5B9ULL; value ^= value >> 27U;
    return value == 0 ? 1U : value;
}

PopulationUtilityLoop::PopulationUtilityLoop(world::ChunkWorld& world, WaterNetwork& water, SewageNetwork& sewage,
    PopulationUtilityConfig config) : world_(world), water_(water), sewage_(sewage), config_(config) {
    if (!finite_positive(config_.water_per_person) || !finite_positive(config_.sewage_return_fraction) || config_.sewage_return_fraction > 1.0 || config_.solve_period_ticks == 0) {
        throw std::invalid_argument("invalid population utility configuration");
    }
    config_.commercial_water_per_activity = std::max(0.0, std::isfinite(config_.commercial_water_per_activity) ? config_.commercial_water_per_activity : 0.20);
    config_.industrial_water_per_activity = std::max(0.0, std::isfinite(config_.industrial_water_per_activity) ? config_.industrial_water_per_activity : 0.35);
    config_.office_water_per_activity = std::max(0.0, std::isfinite(config_.office_water_per_activity) ? config_.office_water_per_activity : 0.18);
    config_.reliability_smoothing = std::clamp(std::isfinite(config_.reliability_smoothing) ? config_.reliability_smoothing : 0.20, 0.0, 1.0);
    config_.shortage_health_stress_rate = std::clamp(std::isfinite(config_.shortage_health_stress_rate) ? config_.shortage_health_stress_rate : 0.015, 0.0, 1.0);
    demand_inputs_.resize(world_.chunks().size());
}

void PopulationUtilityLoop::set_demand_inputs(std::span<const PopulationUtilityDemandInput> inputs) {
    if (inputs.size() != world_.chunks().size()) return;
    // main may publish a freshly-built vector on every fixed tick. Only make
    // that publication dirty when the simulation inputs actually changed.
    if (equal_population_utility_demand_inputs(inputs, demand_inputs_)) return;
    demand_inputs_.assign(inputs.begin(), inputs.end());
    last_demand_hash_ = 0;
}

std::vector<double> PopulationUtilityLoop::health_stress() const {
    std::vector<double> result;
    result.reserve(services_.size());
    for (const auto& service : services_) result.push_back(service.health_stress);
    return result;
}

std::uint64_t PopulationUtilityLoop::demand_hash() const noexcept {
    std::uint64_t hash = 0x504F505F5554494CULL;
    for (const auto& chunk : world_.chunks()) {
        hash ^= chunk_utility_node_id(chunk.coord()) + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
        hash ^= chunk.aggregate().population + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
        hash ^= chunk.aggregate().households + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    }
    for (const auto& input : demand_inputs_) {
        hash ^= std::bit_cast<std::uint64_t>(input.commercial_activity) + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
        hash ^= std::bit_cast<std::uint64_t>(input.industrial_activity) + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
        hash ^= std::bit_cast<std::uint64_t>(input.industrial_production) + 0x9E3779B97F4A15ULL + (hash << 6U) + (hash >> 2U);
        hash ^= std::bit_cast<std::uint64_t>(input.office_activity) + 0x9E3779B97F4A15ULL + (hash << 6U) + (hash >> 2U);
    }
    return hash;
}

void PopulationUtilityLoop::solve(std::uint64_t tick, std::uint64_t population_hash) {
    const auto start = std::chrono::steady_clock::now();
    const auto demand_start = std::chrono::steady_clock::now();
    std::unordered_map<std::uint64_t, ChunkUtilityService> previous_services;
    previous_services.reserve(services_.size());
    for (const auto& service : services_)
        previous_services.emplace(chunk_utility_node_id(service.chunk), service);
    services_.clear(); services_.reserve(world_.chunks().size());
    water_.clear_demands(); sewage_.clear_generation();
    std::unordered_map<std::uint64_t, std::size_t> service_index;
    std::unordered_map<std::uint64_t, std::uint64_t> demand_nodes;
    std::uint64_t routed_id=1;
    const bool first_solve = metrics_.solve_count == 0;
    for (const auto& chunk : world_.chunks()) {
        const auto id = chunk_utility_node_id(chunk.coord());
        if (first_solve) {
            water_.add_node({id, static_cast<double>(chunk.coord().x), static_cast<double>(chunk.coord().y)});
            sewage_.add_node({id, static_cast<double>(chunk.coord().x), static_cast<double>(chunk.coord().y)});
        }
        const auto index = services_.size();
        const auto residential = static_cast<double>(chunk.aggregate().population) * config_.water_per_person;
        const auto commercial = index < demand_inputs_.size() ? std::max(0.0, demand_inputs_[index].commercial_activity) * config_.commercial_water_per_activity : 0.0;
        const auto industrial_activity = index < demand_inputs_.size() ? std::max(0.0, demand_inputs_[index].industrial_activity) : 0.0;
        const auto industrial_production = index < demand_inputs_.size() ? std::max(0.0, demand_inputs_[index].industrial_production) : 0.0;
        const auto industrial = std::max(industrial_activity, industrial_production) * config_.industrial_water_per_activity;
        const auto office_activity = index < demand_inputs_.size() ? std::max(0.0, demand_inputs_[index].office_activity) : 0.0;
        const auto office = office_activity * config_.office_water_per_activity;
        // Preserve the historical three network buckets while carrying Office
        // through the authoritative non-residential demand total.
        const std::array<double, 3> categories{residential, commercial + office, industrial};
        const auto demand = residential + commercial + office + industrial;
        if (distribution_.empty()) {
            water_.add_demand({id, id, chunk.aggregate().population, demand, categories});
            service_index.emplace(id,index); demand_nodes.emplace(id,id);
        } else {
            const auto fallback=std::array{utilities::DemandDestination{id}};
            const auto destinations=index<distribution_.size() && !distribution_[index].empty() ?
                std::span<const utilities::DemandDestination>(distribution_[index]) : std::span<const utilities::DemandDestination>(fallback);
            auto remaining_population=chunk.aggregate().population;
            for (std::size_t n=0;n<destinations.size();++n) {
                const auto& destination=destinations[n];
                const auto people=n+1==destinations.size() ? remaining_population :
                    std::min(remaining_population,static_cast<std::uint64_t>(static_cast<double>(chunk.aggregate().population)*destination.share[0]));
                remaining_population-=people;
                const std::array<double,3> split{categories[0]*destination.share[0],categories[1]*destination.share[1],categories[2]*destination.share[2]};
                water_.add_demand({routed_id,destination.node,people,split[0]+split[1]+split[2],split});
                service_index.emplace(routed_id,index); demand_nodes.emplace(routed_id++,destination.node);
            }
        }
        ChunkUtilityService service{};
        if (const auto previous = previous_services.find(id); previous != previous_services.end()) {
            service.water_service_reliability = previous->second.water_service_reliability;
            service.water_shortage_duration = previous->second.water_shortage_duration;
            service.sewage_service_reliability = previous->second.sewage_service_reliability;
            service.sewage_shortage_duration = previous->second.sewage_shortage_duration;
        }
        service.chunk = chunk.coord(); service.population = chunk.aggregate().population; service.water_demand = demand;
        service.water_demand_by_category = categories; service.water_category = demand <= 0.0 ? WaterServiceCategory::Served : WaterServiceCategory::Unserved;
        services_.push_back(service);
    }
    metrics_.demand_derivation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - demand_start).count();
    const auto water_result = water_.solve();
    std::vector<double> contaminated_water(services_.size(),0.0);
    for(const auto& delivered:water_result.demand_services) {
        const auto found=service_index.find(delivered.id);
        if(found!=service_index.end()) contaminated_water[found->second]+=delivered.delivered*(1.0-delivered.quality);
    }
    metrics_.water_solve_ms = water_result.solve_ms;
    const auto sewage_generation_start = std::chrono::steady_clock::now();
    for (const auto& demand_service : water_result.demand_services) {
        const auto found = service_index.find(demand_service.id);
        if (found == service_index.end()) continue;
        auto& service = services_[found->second];
        service.water_delivered += std::clamp(demand_service.delivered,0.0,demand_service.demand);
        std::array<double,3> sewage_categories{};
        for (std::size_t c=0;c<3;++c) {
            service.water_delivered_by_category[c]+=demand_service.delivered_by_category[c];
            sewage_categories[c]=demand_service.delivered_by_category[c]*config_.sewage_return_fraction;
        }
        sewage_.add_generation(demand_service.id,demand_nodes.at(demand_service.id),
            demand_service.delivered*config_.sewage_return_fraction,sewage_categories);
    }
    for (auto& service : services_) {
        service.water_service_ratio = service.water_demand > 0.0 ? std::clamp(service.water_delivered / service.water_demand, 0.0, 1.0) : 1.0;
        service.water_category = service.water_service_ratio >= 1.0 - 1.0e-9 ? WaterServiceCategory::Served :
            service.water_service_ratio > 1.0e-9 ? WaterServiceCategory::PartiallyServed : WaterServiceCategory::Unserved;
        const auto previous_water_reliability = service.water_service_reliability;
        service.water_service_reliability = previous_water_reliability == 0.0 && metrics_.solve_count == 0 ? service.water_service_ratio :
            previous_water_reliability + (service.water_service_ratio - previous_water_reliability) * config_.reliability_smoothing;
        service.water_shortage_duration = service.water_service_ratio < 1.0 - 1.0e-9 ? std::min(config_.maximum_shortage_duration, service.water_shortage_duration + 1U) : 0U;
        service.sewage_generated = service.water_delivered * config_.sewage_return_fraction;
        for (std::size_t category = 0; category < service.sewage_generated_by_category.size(); ++category) service.sewage_generated_by_category[category] = service.water_delivered_by_category[category] * config_.sewage_return_fraction;
    }
    metrics_.sewage_generation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - sewage_generation_start).count();
    const auto sewage_result = sewage_.solve();
    metrics_.sewage_solve_ms = sewage_result.solve_ms;
    for (const auto& generation : sewage_result.generation_services) {
        const auto found = service_index.find(generation.id);
        if (found == service_index.end()) continue;
        auto& service = services_[found->second];
        service.sewage_collected += generation.collected;
        service.sewage_treated += generation.treated;
    }
    for (auto& service : services_) {
        const auto treated_ratio = service.sewage_generated > 0.0 ? std::clamp(service.sewage_treated / service.sewage_generated, 0.0, 1.0) : 1.0;
        for (std::size_t category = 0; category < service.sewage_generated_by_category.size(); ++category)
            service.sewage_treated_by_category[category] = service.sewage_generated_by_category[category] * treated_ratio;
        service.sewage_unhandled = std::max(0.0, service.sewage_generated - service.sewage_treated);
        service.sewage_service_ratio = service.sewage_generated > 0.0 ?
            std::clamp(service.sewage_treated / service.sewage_generated, 0.0, 1.0) : 1.0;
        service.sewage_service_reliability = service.sewage_service_reliability + (service.sewage_service_ratio - service.sewage_service_reliability) * config_.reliability_smoothing;
        service.sewage_shortage_duration = service.sewage_service_ratio < 1.0 - 1.0e-9 ? std::min(config_.maximum_shortage_duration, service.sewage_shortage_duration + 1U) : 0U;
    }
    average_reliability_ = 0.0;
    for (auto& service : services_) {
        const auto service_index_value=static_cast<std::size_t>(&service-services_.data());
        service.drinking_water_quality=service.water_delivered>0 ? std::clamp(1.0-contaminated_water[service_index_value]/service.water_delivered,0.0,1.0):1.0;
        service.combined_reliability = std::sqrt(std::clamp(service.water_service_reliability * service.sewage_service_reliability, 0.0, 1.0));
        service.health_stress = std::clamp((1.0 - service.combined_reliability) * config_.shortage_health_stress_rate *
            (1.0 + std::min(100.0, static_cast<double>(service.water_shortage_duration) + static_cast<double>(service.sewage_shortage_duration)) / 100.0), 0.0, 1.0);
        average_reliability_ += service.combined_reliability;
        service.health_stress=std::clamp(service.health_stress+.6*(1.0-service.drinking_water_quality),0.0,1.0);
    }
    if (!services_.empty()) average_reliability_ /= static_cast<double>(services_.size());
    metrics_.full_solve_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    ++metrics_.solve_count; metrics_.last_solve_tick = tick; metrics_.service_state_age = 0;
    metrics_.demand_generation = population_hash;
    metrics_.water_solve_generation = water_.network_generation();
    metrics_.sewage_solve_generation = sewage_.network_generation();
    metrics_.state_hash = 0x5554494C5F535441ULL;
    for (const auto& service : services_) {
        metrics_.state_hash ^= chunk_utility_node_id(service.chunk) + 0x9E3779B97F4A7C15ULL + (metrics_.state_hash << 6U) + (metrics_.state_hash >> 2U);
        metrics_.state_hash ^= std::bit_cast<std::uint64_t>(service.water_delivered) + 0x9E3779B97F4A7C15ULL + (metrics_.state_hash << 6U) + (metrics_.state_hash >> 2U);
        metrics_.state_hash ^= std::bit_cast<std::uint64_t>(service.sewage_treated) + 0x9E3779B97F4A7C15ULL + (metrics_.state_hash << 6U) + (metrics_.state_hash >> 2U);
        if(service.drinking_water_quality<1.0)
            metrics_.state_hash ^= std::bit_cast<std::uint64_t>(service.drinking_water_quality) + 0x9E3779B97F4A7C15ULL + (metrics_.state_hash << 6U) + (metrics_.state_hash >> 2U);
    }
    last_demand_hash_ = population_hash;
    last_water_network_generation_ = water_.network_generation();
    last_sewage_network_generation_ = sewage_.network_generation();
    distribution_dirty_=false;
}

PopulationUtilityLoop::UpdateDecision PopulationUtilityLoop::evaluate_update(std::uint64_t tick, bool force) const noexcept {
    const auto current_hash = demand_hash();
    if (force) return {PopulationUtilityUpdateReason::Forced, current_hash};
    if (metrics_.solve_count == 0) return {PopulationUtilityUpdateReason::Initial, current_hash};
    if (distribution_dirty_) return {PopulationUtilityUpdateReason::NetworkChanged,current_hash};
    if (current_hash != last_demand_hash_) return {PopulationUtilityUpdateReason::DemandChanged, current_hash};
    if (water_.network_generation() != last_water_network_generation_ ||
        sewage_.network_generation() != last_sewage_network_generation_) {
        return {PopulationUtilityUpdateReason::NetworkChanged, current_hash};
    }
    const bool due = tick >= metrics_.last_solve_tick &&
        tick - metrics_.last_solve_tick >= config_.solve_period_ticks;
    return {due ? PopulationUtilityUpdateReason::Cadence : PopulationUtilityUpdateReason::Reused, current_hash};
}

PopulationUtilityUpdateReason PopulationUtilityLoop::update_reason(std::uint64_t tick, bool force) const noexcept {
    return evaluate_update(tick, force).reason;
}

bool PopulationUtilityLoop::update_if_needed(std::uint64_t tick) {
    return update(tick, false);
}

bool PopulationUtilityLoop::update(std::uint64_t tick, bool force) {
    const auto decision = evaluate_update(tick, force);
    if (decision.reason == PopulationUtilityUpdateReason::Reused) {
        metrics_.service_state_age = tick >= metrics_.last_solve_tick ? tick - metrics_.last_solve_tick : 0;
        metrics_.max_service_state_age = std::max(metrics_.max_service_state_age, metrics_.service_state_age);
        return false;
    }
    solve(tick, decision.demand_hash);
    return true;
}

void PopulationUtilityLoop::refresh_routes_preserving_reliability(std::uint64_t tick) {
    const auto previous_services = services_;
    if (!update(tick, false)) return;
    std::unordered_map<std::uint64_t, const ChunkUtilityService*> by_chunk;
    by_chunk.reserve(previous_services.size());
    for (const auto& service : previous_services)
        by_chunk.emplace(chunk_utility_node_id(service.chunk), &service);
    average_reliability_ = 0.0;
    for (auto& service : services_) {
        if (const auto found = by_chunk.find(chunk_utility_node_id(service.chunk)); found != by_chunk.end()) {
            const auto& previous = *found->second;
            service.water_service_reliability = previous.water_service_reliability;
            service.water_shortage_duration = previous.water_shortage_duration;
            service.sewage_service_reliability = previous.sewage_service_reliability;
            service.sewage_shortage_duration = previous.sewage_shortage_duration;
            service.combined_reliability = std::sqrt(std::clamp(
                service.water_service_reliability * service.sewage_service_reliability, 0.0, 1.0));
            service.health_stress = std::clamp((1.0 - service.combined_reliability) *
                config_.shortage_health_stress_rate *
                (1.0 + std::min(100.0, static_cast<double>(service.water_shortage_duration) +
                    static_cast<double>(service.sewage_shortage_duration)) / 100.0), 0.0, 1.0);
            service.health_stress = std::clamp(service.health_stress +
                .6 * (1.0 - service.drinking_water_quality), 0.0, 1.0);
        }
        average_reliability_ += service.combined_reliability;
    }
    if (!services_.empty()) average_reliability_ /= static_cast<double>(services_.size());
}

WaterNetworkPersistentState WaterNetwork::capture_persistent_state() const {
    return {nodes_, pipes_, sources_, treatments_, demands_, network_generation_, topology_rebuild_count_};
}

bool WaterNetwork::restore_persistent_state(const WaterNetworkPersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) { if (error != nullptr) *error = message; return false; };
    WaterNetwork rebuilt;
    for (const auto& value : state.nodes) if (!rebuilt.add_node(value)) return fail("invalid water node");
    for (const auto& value : state.pipes) if (!rebuilt.add_pipe(value)) return fail("invalid water pipe");
    for (const auto& value : state.sources) if (!rebuilt.add_source(value)) return fail("invalid water source");
    for (const auto& value : state.treatments) if (!rebuilt.add_treatment(value)) return fail("invalid water treatment");
    for (const auto& value : state.demands) if (!rebuilt.add_demand(value)) return fail("invalid water demand");
    rebuilt.network_generation_ = std::max<std::uint64_t>(1U, state.network_generation);
    rebuilt.topology_rebuild_count_ = state.topology_rebuild_count;
    if (!rebuilt.validate()) return fail("restored water invariant failure");
    // Restoring this topology is not a new simulation-side topology change.
    // A derived service refresh must not increment a serialized counter.
    rebuilt.last_topology_generation_ = rebuilt.network_generation_;
    *this = std::move(rebuilt);
    return true;
}

SewageNetworkPersistentState SewageNetwork::capture_persistent_state() const {
    return {nodes_, pipes_, treatments_, generation_, network_generation_, topology_rebuild_count_};
}

bool SewageNetwork::restore_persistent_state(const SewageNetworkPersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) { if (error != nullptr) *error = message; return false; };
    SewageNetwork rebuilt;
    for (const auto& value : state.nodes) if (!rebuilt.add_node(value)) return fail("invalid sewage node");
    for (const auto& value : state.pipes) if (!rebuilt.add_pipe(value)) return fail("invalid sewage pipe");
    for (const auto& value : state.treatments) if (!rebuilt.add_treatment(value)) return fail("invalid sewage treatment");
    for (const auto& value : state.generation) if (!rebuilt.add_generation(value.id, value.node, value.generated, value.category_generation)) return fail("invalid sewage generation");
    rebuilt.network_generation_ = std::max<std::uint64_t>(1U, state.network_generation);
    rebuilt.topology_rebuild_count_ = state.topology_rebuild_count;
    if (!rebuilt.validate()) return fail("restored sewage invariant failure");
    rebuilt.last_topology_generation_ = rebuilt.network_generation_;
    *this = std::move(rebuilt);
    return true;
}

PopulationUtilityPersistentState PopulationUtilityLoop::capture_persistent_state() const {
    auto persistent_metrics = metrics_;
    // Wall-clock timings are diagnostics, not simulation state. Excluding them is
    // required for continuation hashes to be independent of machine load.
    persistent_metrics.demand_derivation_ms = 0.0;
    persistent_metrics.water_solve_ms = 0.0;
    persistent_metrics.sewage_generation_ms = 0.0;
    persistent_metrics.sewage_solve_ms = 0.0;
    persistent_metrics.full_solve_ms = 0.0;
    return {config_, services_, demand_inputs_, persistent_metrics, last_demand_hash_, last_water_network_generation_, last_sewage_network_generation_, average_reliability_};
}

bool PopulationUtilityLoop::restore_persistent_state(const PopulationUtilityPersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) { if (error != nullptr) *error = message; return false; };
    if ((!state.services.empty() && state.services.size() != world_.chunks().size()) || state.demand_inputs.size() != world_.chunks().size()) return fail("water loop state size mismatch");
    config_ = state.config; services_ = state.services; demand_inputs_ = state.demand_inputs; metrics_ = state.metrics;
    last_demand_hash_ = state.last_demand_hash; last_water_network_generation_ = state.last_water_network_generation;
    last_sewage_network_generation_ = state.last_sewage_network_generation;
    average_reliability_ = std::clamp(std::isfinite(state.average_reliability) ? state.average_reliability : 1.0, 0.0, 1.0);
    return true;
}

} // namespace metroplex::water

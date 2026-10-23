#include "engine/power/power_utility.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>
#include <queue>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace metroplex::power {
namespace {

struct Arc { std::size_t line = 0; std::uint64_t to = 0; };
struct Amount { std::uint64_t id = 0; std::uint64_t node = 0; double amount = 0.0; };

bool finite_nonnegative(double value) noexcept { return std::isfinite(value) && value >= 0.0; }

template <typename FlowCallback>
double allocate(const std::vector<PowerNode>& nodes, const std::vector<PowerLine>& lines,
    const std::vector<Amount>& supplies, const std::vector<Amount>& sinks, FlowCallback&& on_flow) {
    std::unordered_map<std::uint64_t, std::size_t> node_index;
    node_index.reserve(nodes.size());
    for (std::size_t index = 0; index < nodes.size(); ++index) node_index.emplace(nodes[index].id, index);
    std::vector<std::vector<Arc>> adjacency(nodes.size());
    std::vector<std::vector<Arc>> reverse_adjacency(nodes.size());
    for (std::size_t line_index = 0; line_index < lines.size(); ++line_index) {
        const auto& line = lines[line_index];
        if (!line.enabled) continue;
        const auto from = node_index.find(line.from);
        const auto to = node_index.find(line.to);
        if (from == node_index.end() || to == node_index.end()) continue;
        adjacency[from->second].push_back({line_index, line.to});
        reverse_adjacency[to->second].push_back({line_index, line.from});
        if (line.bidirectional) {
            adjacency[to->second].push_back({line_index, line.from});
            reverse_adjacency[from->second].push_back({line_index, line.to});
        }
    }
    const auto arc_order = [&](const Arc& left, const Arc& right) {
        return lines[left.line].id != lines[right.line].id ? lines[left.line].id < lines[right.line].id : left.to < right.to;
    };
    for (auto& arcs : adjacency) std::sort(arcs.begin(), arcs.end(), arc_order);
    for (auto& arcs : reverse_adjacency) std::sort(arcs.begin(), arcs.end(), arc_order);
    std::vector<double> remaining_supply(supplies.size(), 0.0);
    for (std::size_t index = 0; index < supplies.size(); ++index) remaining_supply[index] = supplies[index].amount;
    std::vector<double> remaining_line(lines.size(), 0.0);
    for (std::size_t index = 0; index < lines.size(); ++index) remaining_line[index] = lines[index].enabled ? lines[index].capacity : 0.0;

    struct RouteTree { std::vector<int> previous_node; std::vector<int> previous_line; std::size_t root = 0; bool valid = false; };
    const bool reverse_mode = supplies.size() > sinks.size();
    std::vector<RouteTree> routes(reverse_mode ? sinks.size() : supplies.size());
    const auto& route_adjacency = reverse_mode ? reverse_adjacency : adjacency;
    const auto route_count = reverse_mode ? sinks.size() : supplies.size();
    for (std::size_t route_index = 0; route_index < route_count; ++route_index) {
        const auto root = node_index.find(reverse_mode ? sinks[route_index].node : supplies[route_index].node);
        if (root == node_index.end()) continue;
        auto& route = routes[route_index];
        route.root = root->second;
        route.valid = true;
        route.previous_node.assign(nodes.size(), -1);
        route.previous_line.assign(nodes.size(), -1);
        std::queue<std::size_t> pending;
        pending.push(root->second);
        route.previous_node[root->second] = static_cast<int>(root->second);
        while (!pending.empty()) {
            const auto current = pending.front(); pending.pop();
            for (const auto arc : route_adjacency[current]) {
                const auto next = node_index.find(arc.to);
                if (next == node_index.end() || route.previous_node[next->second] >= 0) continue;
                route.previous_node[next->second] = static_cast<int>(current);
                route.previous_line[next->second] = static_cast<int>(arc.line);
                pending.push(next->second);
            }
        }
    }
    const auto path_distance = [&](std::size_t supply_index, std::size_t sink_index, std::size_t& distance) {
        const auto& route = routes[reverse_mode ? sink_index : supply_index];
        const auto source = node_index.find(supplies[supply_index].node);
        const auto sink = node_index.find(sinks[sink_index].node);
        if (source == node_index.end() || sink == node_index.end() || !route.valid) return false;
        auto cursor = reverse_mode ? source->second : sink->second;
        if (cursor >= route.previous_node.size() || route.previous_node[cursor] < 0) return false;
        distance = 0;
        while (cursor != route.root) {
            if (cursor >= route.previous_line.size() || route.previous_line[cursor] < 0 ||
                static_cast<std::size_t>(route.previous_line[cursor]) >= remaining_line.size() ||
                route.previous_node[cursor] < 0 || static_cast<std::size_t>(route.previous_node[cursor]) >= route.previous_node.size() ||
                remaining_line[static_cast<std::size_t>(route.previous_line[cursor])] <= 1.0e-9) return false;
            ++distance;
            cursor = static_cast<std::size_t>(route.previous_node[cursor]);
        }
        return true;
    };
    std::vector<std::size_t> sink_order(sinks.size());
    for (std::size_t index = 0; index < sinks.size(); ++index) sink_order[index] = index;
    std::sort(sink_order.begin(), sink_order.end(), [&](auto left, auto right) { return sinks[left].id < sinks[right].id; });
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
    double total_flow = 0.0;
    for (const auto sink_index : sink_order) {
        double remaining_demand = sinks[sink_index].amount;
        while (remaining_demand > 1.0e-9) {
            std::size_t best_supply = supplies.size();
            std::size_t best_distance = std::numeric_limits<std::size_t>::max();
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
            const auto& route = routes[reverse_mode ? sink_index : best_supply];
            const auto source = node_index.find(supplies[best_supply].node);
            const auto sink = node_index.find(sinks[sink_index].node);
            auto cursor = reverse_mode ? source->second : sink->second;
            std::vector<std::size_t> path;
            path.reserve(best_distance);
            while (cursor != route.root) {
                path.push_back(static_cast<std::size_t>(route.previous_line[cursor]));
                cursor = static_cast<std::size_t>(route.previous_node[cursor]);
            }
            double flow = std::min(remaining_demand, remaining_supply[best_supply]);
            for (const auto line : path) flow = std::min(flow, remaining_line[line]);
            if (flow <= 1.0e-9) break;
            remaining_demand -= flow;
            remaining_supply[best_supply] -= flow;
            for (const auto line : path) remaining_line[line] -= flow;
            on_flow(best_supply, sink_index, path, flow);
            total_flow += flow;
        }
    }
    return total_flow;
}

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash * 0x100000001B3ULL;
}
std::uint64_t double_bits(double value) noexcept { return std::bit_cast<std::uint64_t>(value); }

} // namespace

bool PowerNetwork::add_node(PowerNode node) {
    if (node.id == 0 || !std::isfinite(node.x) || !std::isfinite(node.z) || !node_ids_.insert(node.id).second) return false;
    nodes_.push_back(node); ++network_generation_; return true;
}

bool PowerNetwork::add_line(PowerLine line) {
    if (line.id == 0 || line.from == line.to || !finite_nonnegative(line.capacity) || !node_ids_.contains(line.from) ||
        !node_ids_.contains(line.to) || !line_ids_.insert(line.id).second) return false;
    lines_.push_back(line); ++network_generation_; return true;
}

bool PowerNetwork::add_generator(PowerGenerator generator) {
    if (generator.id == 0 || generator.node == 0 || !finite_nonnegative(generator.capacity) ||
        generator.type > PowerGeneratorType::Nuclear ||
        !std::isfinite(generator.condition) || generator.condition < 0.0 || generator.condition > 1.0 ||
        !std::isfinite(generator.minimum_output_fraction) || generator.minimum_output_fraction < 0.0 || generator.minimum_output_fraction > 1.0 ||
        !node_ids_.contains(generator.node) || !generator_ids_.insert(generator.id).second) return false;
    generators_.push_back(generator); ++network_generation_; return true;
}

bool PowerNetwork::add_demand(PowerDemand demand) {
    if (demand.id == 0 || demand.node == 0 || !finite_nonnegative(demand.demand) ||
        !finite_nonnegative(demand.residential) || !finite_nonnegative(demand.services) ||
        !finite_nonnegative(demand.manufacturing) || !node_ids_.contains(demand.node) ||
        !demand_ids_.insert(demand.id).second) return false;
    demands_.push_back(demand); ++network_generation_; return true;
}

bool PowerNetwork::remove_line(std::uint64_t line_id) {
    const auto found = std::find_if(lines_.begin(), lines_.end(),
        [line_id](const auto& line) { return line.id == line_id; });
    if (found == lines_.end()) return false;
    line_ids_.erase(line_id);
    lines_.erase(found);
    ++network_generation_;
    return true;
}

bool PowerNetwork::remove_generator(std::uint64_t generator_id) {
    const auto found = std::find_if(generators_.begin(), generators_.end(),
        [generator_id](const auto& generator) { return generator.id == generator_id; });
    if (found == generators_.end()) return false;
    generator_ids_.erase(generator_id);
    generators_.erase(found);
    ++network_generation_;
    return true;
}

bool PowerNetwork::remove_node(std::uint64_t node_id) {
    if (!node_ids_.contains(node_id)) return false;
    if (std::any_of(lines_.begin(), lines_.end(), [node_id](const auto& line) {
            return line.from == node_id || line.to == node_id;
        }) || std::any_of(generators_.begin(), generators_.end(), [node_id](const auto& generator) {
            return generator.node == node_id;
        }) || std::any_of(demands_.begin(), demands_.end(), [node_id](const auto& demand) {
            return demand.node == node_id;
        })) return false;
    node_ids_.erase(node_id);
    nodes_.erase(std::remove_if(nodes_.begin(), nodes_.end(), [node_id](const auto& node) {
        return node.id == node_id;
    }), nodes_.end());
    ++network_generation_;
    return true;
}

bool PowerNetwork::set_generator_capacity(std::uint64_t generator_id, double capacity) {
    if (!finite_nonnegative(capacity)) return false;
    for (auto& generator : generators_) if (generator.id == generator_id) {
        if (generator.capacity != capacity) { generator.capacity = capacity; ++network_generation_; }
        return true;
    }
    return false;
}

bool PowerNetwork::set_generator_enabled(std::uint64_t generator_id, bool enabled) {
    for (auto& generator : generators_) if (generator.id == generator_id) {
        if (generator.enabled != enabled) { generator.enabled = enabled; ++network_generation_; }
        return true;
    }
    return false;
}

bool PowerNetwork::advance_generator_age(std::uint64_t elapsed_ticks, GeneratorAgeingConfig config) {
    if (elapsed_ticks == 0 || config.service_life_ticks == 0 ||
        !std::isfinite(config.minimum_output_fraction) || config.minimum_output_fraction < 0.0 ||
        config.minimum_output_fraction > 1.0 || !std::isfinite(config.failure_condition) ||
        config.failure_condition < 0.0 || config.failure_condition > 1.0) return false;
    bool changed = false;
    for (auto& generator : generators_) {
        if (generator.failed) continue;
        generator.age_ticks = elapsed_ticks > std::numeric_limits<std::uint64_t>::max() - generator.age_ticks ?
            std::numeric_limits<std::uint64_t>::max() : generator.age_ticks + elapsed_ticks;
        generator.condition = std::clamp(1.0 - static_cast<double>(generator.age_ticks) /
            static_cast<double>(config.service_life_ticks), 0.0, 1.0);
        generator.minimum_output_fraction = config.minimum_output_fraction;
        if (generator.condition <= config.failure_condition) generator.failed = true;
        changed = true;
    }
    if (changed) ++network_generation_;
    return changed;
}

bool PowerNetwork::fail_generator(std::uint64_t generator_id) {
    for (auto& generator : generators_) if (generator.id == generator_id) {
        if (!generator.failed || generator.condition != 0.0) {
            generator.failed = true;
            generator.condition = 0.0;
            ++network_generation_;
        }
        return true;
    }
    return false;
}

bool PowerNetwork::repair_generator(std::uint64_t generator_id) {
    for (auto& generator : generators_) if (generator.id == generator_id) {
        if (generator.condition >= 1.0 && !generator.failed && generator.age_ticks == 0) return false;
        generator.age_ticks = 0;
        generator.condition = 1.0;
        generator.failed = false;
        ++network_generation_;
        return true;
    }
    return false;
}

bool PowerNetwork::set_line_enabled(std::uint64_t line_id, bool enabled) {
    for (auto& line : lines_) if (line.id == line_id) {
        if (line.enabled != enabled) { line.enabled = enabled; ++network_generation_; }
        return true;
    }
    return false;
}

bool PowerNetwork::validate() const noexcept {
    for (const auto& line : lines_) if (!finite_nonnegative(line.capacity) || !node_ids_.contains(line.from) || !node_ids_.contains(line.to)) return false;
    for (const auto& generator : generators_) if (!finite_nonnegative(generator.capacity) ||
        generator.type > PowerGeneratorType::Nuclear ||
        !std::isfinite(generator.condition) || generator.condition < 0.0 || generator.condition > 1.0 ||
        !std::isfinite(generator.minimum_output_fraction) || generator.minimum_output_fraction < 0.0 || generator.minimum_output_fraction > 1.0 ||
        !node_ids_.contains(generator.node)) return false;
    for (const auto& demand : demands_) if (!finite_nonnegative(demand.demand) || !node_ids_.contains(demand.node)) return false;
    return true;
}

PowerServiceMetrics PowerNetwork::solve() {
    const auto start = std::chrono::steady_clock::now();
    metrics_ = {};
    std::unordered_map<std::uint64_t, std::size_t> node_index;
    node_index.reserve(nodes_.size());
    for (std::size_t index = 0; index < nodes_.size(); ++index) node_index.emplace(nodes_[index].id, index);
    std::vector<std::vector<std::size_t>> island_adjacency(nodes_.size());
    for (std::size_t line_index = 0; line_index < lines_.size(); ++line_index) {
        const auto& line = lines_[line_index];
        if (!line.enabled) continue;
        const auto from = node_index.find(line.from); const auto to = node_index.find(line.to);
        if (from == node_index.end() || to == node_index.end()) continue;
        island_adjacency[from->second].push_back(to->second);
        island_adjacency[to->second].push_back(from->second);
    }
    for (auto& arcs : island_adjacency) std::sort(arcs.begin(), arcs.end(), [&](auto left, auto right) { return nodes_[left].id < nodes_[right].id; });
    std::vector<std::uint64_t> island_for_node(nodes_.size(), 0);
    for (std::size_t start_node = 0; start_node < nodes_.size(); ++start_node) {
        if (island_for_node[start_node] != 0) continue;
        std::vector<std::size_t> component;
        std::queue<std::size_t> pending; pending.push(start_node); island_for_node[start_node] = nodes_[start_node].id;
        while (!pending.empty()) {
            const auto current = pending.front(); pending.pop(); component.push_back(current);
            for (const auto next : island_adjacency[current]) if (island_for_node[next] == 0) { island_for_node[next] = nodes_[start_node].id; pending.push(next); }
        }
        const auto minimum = *std::min_element(component.begin(), component.end(), [&](auto left, auto right) { return nodes_[left].id < nodes_[right].id; });
        const auto island_id = nodes_[minimum].id;
        for (const auto node : component) island_for_node[node] = island_id;
        metrics_.islands.push_back({island_id, component.size(), 0.0, 0.0, 0.0, 0.0, 0.0});
    }
    std::sort(metrics_.islands.begin(), metrics_.islands.end(), [](const auto& left, const auto& right) { return left.id < right.id; });
    std::unordered_map<std::uint64_t, std::size_t> island_index;
    island_index.reserve(metrics_.islands.size());
    for (std::size_t index = 0; index < metrics_.islands.size(); ++index) island_index.emplace(metrics_.islands[index].id, index);
    std::vector<Amount> supplies; supplies.reserve(generators_.size());
    for (const auto& generator : generators_) if (generator.enabled && !generator.failed) {
        const double effective_capacity = generator.capacity * (generator.minimum_output_fraction +
            (1.0 - generator.minimum_output_fraction) * generator.condition);
        metrics_.available_generation += effective_capacity;
        supplies.push_back({generator.id, generator.node, effective_capacity});
        metrics_.generator_dispatch.push_back({generator.id, effective_capacity, 0.0});
        const auto node = node_index.find(generator.node);
        if (node != node_index.end()) metrics_.islands[island_index[island_for_node[node->second]]].available_generation += effective_capacity;
    }
    std::vector<Amount> sinks; sinks.reserve(demands_.size());
    for (const auto& demand : demands_) {
        metrics_.total_demand += demand.demand;
        sinks.push_back({demand.id, demand.node, demand.demand});
        const auto node = node_index.find(demand.node);
        if (node != node_index.end()) metrics_.islands[island_index[island_for_node[node->second]]].demand += demand.demand;
    }
    std::vector<double> delivered(demands_.size(), 0.0);
    std::vector<double> line_flow(lines_.size(), 0.0);
    const auto dispatched = allocate(nodes_, lines_, supplies, sinks, [&](std::size_t source, std::size_t sink, const auto& path, double flow) {
        metrics_.generator_dispatch[source].dispatched += flow;
        delivered[sink] += flow; for (const auto line : path) line_flow[line] += flow;
    });
    metrics_.dispatched_generation = dispatched; metrics_.delivered = dispatched;
    metrics_.unserved = std::max(0.0, metrics_.total_demand - dispatched);
    metrics_.unused_generation = std::max(0.0, metrics_.available_generation - dispatched);
    for (std::size_t index = 0; index < demands_.size(); ++index) {
        const auto& demand = demands_[index];
        const auto node = node_index.find(demand.node);
        const auto island_id = node == node_index.end() ? 0 : island_for_node[node->second];
        const auto unserved = std::max(0.0, demand.demand - delivered[index]);
        const auto ratio = demand.demand > 0.0 ? std::clamp(delivered[index] / demand.demand, 0.0, 1.0) : 1.0;
        const auto category = ratio >= 1.0 - 1.0e-9 ? PowerServiceCategory::Powered : ratio > 1.0e-9 ? PowerServiceCategory::PartiallyServed : PowerServiceCategory::Unpowered;
        metrics_.demand_services.push_back({demand.id, demand.population, demand.residential, demand.services, demand.manufacturing, demand.demand, delivered[index], unserved, ratio, island_id, category});
        if (category == PowerServiceCategory::Powered) metrics_.served_population += demand.population; else metrics_.unserved_population += demand.population;
        const auto found = island_index.find(island_id);
        if (found != island_index.end()) { metrics_.islands[found->second].delivered += delivered[index]; metrics_.islands[found->second].unserved += unserved; }
    }
    for (auto& island : metrics_.islands) island.dispatched_generation = island.delivered;
    for (std::size_t index = 0; index < lines_.size(); ++index) if (lines_[index].enabled && lines_[index].capacity > 0.0) metrics_.max_line_utilization = std::max(metrics_.max_line_utilization, line_flow[index] / lines_[index].capacity);
    metrics_.generation_residual = std::abs(metrics_.dispatched_generation - metrics_.delivered);
    metrics_.demand_residual = std::abs(metrics_.total_demand - metrics_.delivered - metrics_.unserved);
    metrics_.state_hash = 0x504F5745525F5348ULL;
    for (const auto& island : metrics_.islands) { metrics_.state_hash = mix(metrics_.state_hash, island.id); metrics_.state_hash = mix(metrics_.state_hash, double_bits(island.delivered)); metrics_.state_hash = mix(metrics_.state_hash, double_bits(island.unserved)); }
    for (const auto& demand : metrics_.demand_services) { metrics_.state_hash = mix(metrics_.state_hash, demand.id); metrics_.state_hash = mix(metrics_.state_hash, double_bits(demand.delivered)); metrics_.state_hash = mix(metrics_.state_hash, demand.island_id); }
    metrics_.solve_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    metrics_.memory_bytes = memory_bytes() + metrics_.generator_dispatch.capacity() * sizeof(PowerServiceMetrics::GeneratorDispatch);
    return metrics_;
}

std::size_t PowerNetwork::memory_bytes() const noexcept {
    const auto hash_bytes = [](const auto& set) { return set.bucket_count() * sizeof(void*) + set.size() * (sizeof(std::uint64_t) + 2U * sizeof(void*)); };
    return nodes_.capacity() * sizeof(PowerNode) + lines_.capacity() * sizeof(PowerLine) + generators_.capacity() * sizeof(PowerGenerator) + demands_.capacity() * sizeof(PowerDemand) + metrics_.demand_services.capacity() * sizeof(PowerDemandService) + metrics_.islands.capacity() * sizeof(PowerIslandMetrics) + hash_bytes(node_ids_) + hash_bytes(line_ids_) + hash_bytes(generator_ids_) + hash_bytes(demand_ids_);
}

std::uint64_t chunk_power_node_id(world::ChunkCoord coord) noexcept {
    std::uint64_t value = (static_cast<std::uint64_t>(static_cast<std::uint32_t>(coord.x)) << 32U) ^ static_cast<std::uint32_t>(coord.y);
    value ^= value >> 30U; value *= 0xBF58476D1CE4E5B9ULL; value ^= value >> 27U;
    return value == 0 ? 1U : value;
}

PopulationPowerLoop::PopulationPowerLoop(world::ChunkWorld& world, PowerNetwork& power, const economy::AggregateEconomy* economy, PowerDemandConfig config)
    : world_(world), power_(power), economy_(economy), config_(config) {
    if (!finite_nonnegative(config_.residential_per_person) || !finite_nonnegative(config_.services_per_employment) || !finite_nonnegative(config_.office_per_employment) || !finite_nonnegative(config_.manufacturing_per_employment) || config_.solve_period_ticks == 0) throw std::invalid_argument("invalid power demand configuration");
    if (economy_ != nullptr && economy_->chunk_count() != world_.chunks().size()) throw std::invalid_argument("power economy/world chunk mismatch");
}

bool PopulationPowerLoop::set_facility_demands(std::span<const PowerDemand> demands) {
    const auto equal = [](const PowerDemand& a, const PowerDemand& b) {
        return a.id == b.id && a.node == b.node && a.population == b.population &&
            a.residential == b.residential && a.services == b.services &&
            a.manufacturing == b.manufacturing && a.demand == b.demand;
    };
    if (demands.size() == facility_demands_.size() &&
        std::equal(demands.begin(),demands.end(),facility_demands_.begin(),equal)) return true;
    std::vector<PowerDemand> rebuilt(demands.begin(),demands.end());
    std::sort(rebuilt.begin(),rebuilt.end(),[](const auto& a,const auto& b) { return a.id < b.id; });
    for (std::size_t index = 0; index < rebuilt.size(); ++index) {
        const auto& demand = rebuilt[index];
        if ((demand.id & (1ULL << 63U)) == 0 || demand.node == 0 || demand.population != 0 ||
            demand.residential != 0.0 || demand.manufacturing != 0.0 ||
            !finite_nonnegative(demand.services) || demand.services <= 0.0 ||
            demand.demand != demand.services || (index > 0 && rebuilt[index-1].id == demand.id)) return false;
    }
    if (rebuilt.size() == facility_demands_.size() &&
        std::equal(rebuilt.begin(),rebuilt.end(),facility_demands_.begin(),equal)) return true;
    // Chunk IDs are hashes, so a high-bit namespace alone cannot prove that a
    // facility ID is distinct from every legacy per-chunk population demand.
    for (const auto& chunk : world_.chunks()) {
        const auto id = chunk_power_node_id(chunk.coord());
        const auto found = std::lower_bound(rebuilt.begin(),rebuilt.end(),id,
            [](const PowerDemand& demand,std::uint64_t value) { return demand.id < value; });
        if (found != rebuilt.end() && found->id == id) return false;
    }
    facility_demands_ = std::move(rebuilt);
    facility_demands_dirty_ = true;
    return true;
}

std::uint64_t PopulationPowerLoop::demand_hash() const noexcept {
    std::uint64_t hash = 0x504F5745525F444DULL;
    for (std::size_t index = 0; index < world_.chunks().size(); ++index) {
        const auto& chunk = world_.chunks()[index];
        hash = mix(hash, chunk_power_node_id(chunk.coord())); hash = mix(hash, chunk.aggregate().population); hash = mix(hash, chunk.aggregate().households);
        if (economy_ != nullptr) { for (const auto& sector : economy_->chunk_at(index).sectors) hash = mix(hash, double_bits(sector.employment)); hash = mix(hash, double_bits(economy_->chunk_at(index).office_jobs_filled)); }
    }
    if (!facility_demands_.empty()) {
        hash = mix(hash,0x464143494c495459ULL);
        for (const auto& demand : facility_demands_) {
            hash = mix(hash,demand.id); hash = mix(hash,demand.node);
            hash = mix(hash,double_bits(demand.demand));
        }
    }
    return hash;
}

void PopulationPowerLoop::solve(std::uint64_t tick, std::uint64_t population_hash) {
    const auto start = std::chrono::steady_clock::now();
    const auto demand_start = std::chrono::steady_clock::now();
    services_.clear(); services_.reserve(world_.chunks().size()); power_.clear_demands();
    std::unordered_map<std::uint64_t, std::size_t> service_index;
    std::uint64_t routed_id = 1;
    const bool first_solve = metrics_.solve_count == 0;
    for (std::size_t index = 0; index < world_.chunks().size(); ++index) {
        const auto& chunk = world_.chunks()[index]; const auto id = chunk_power_node_id(chunk.coord());
        if (first_solve) power_.add_node({id, static_cast<double>(chunk.coord().x), static_cast<double>(chunk.coord().y)});
        const auto population = static_cast<double>(chunk.aggregate().population);
        const auto services_employment = economy_ == nullptr ? 0.0 : std::max(0.0, economy_->chunk_at(index).sectors[static_cast<std::size_t>(economy::Sector::Services)].employment);
        const auto office_employment = economy_ == nullptr ? 0.0 : std::clamp(economy_->chunk_at(index).office_jobs_filled, 0.0, services_employment);
        const auto services = std::max(0.0, services_employment - office_employment) * config_.services_per_employment + office_employment * config_.office_per_employment;
        const auto manufacturing = economy_ == nullptr ? 0.0 : std::max(0.0, economy_->chunk_at(index).sectors[static_cast<std::size_t>(economy::Sector::Manufacturing)].employment) * config_.manufacturing_per_employment;
        const auto residential = population * config_.residential_per_person; const auto demand = residential + services + manufacturing;
        if (distribution_.empty()) {
            power_.add_demand({id, id, chunk.aggregate().population, residential, services, manufacturing, demand});
            service_index.emplace(id,index);
        } else {
            const auto fallback = std::array{utilities::DemandDestination{id}};
            const auto destinations = index < distribution_.size() && !distribution_[index].empty() ?
                std::span<const utilities::DemandDestination>(distribution_[index]) : std::span<const utilities::DemandDestination>(fallback);
            auto remaining_population = chunk.aggregate().population;
            for (std::size_t n=0;n<destinations.size();++n) {
                const auto& destination=destinations[n];
                const auto people=n+1==destinations.size() ? remaining_population :
                    std::min(remaining_population,static_cast<std::uint64_t>(population*destination.share[0]));
                remaining_population-=people;
                const auto r=residential*destination.share[0], s=services*destination.share[1], m=manufacturing*destination.share[2];
                power_.add_demand({routed_id,destination.node,people,r,s,m,r+s+m});
                service_index.emplace(routed_id++,index);
            }
        }
        services_.push_back({chunk.coord(), chunk.aggregate().population, residential, services, manufacturing, demand, 0.0, demand, 1.0, 0, PowerServiceCategory::Powered});
    }
    // Facility demand remains a separate sink: its delivery is visible in the
    // network diagnostics and never added to a resident chunk's service totals.
    for (const auto& demand : facility_demands_) power_.add_demand(demand);
    metrics_.demand_derivation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - demand_start).count();
    const auto result = power_.solve(); metrics_.power_solve_ms = result.solve_ms;
    for (const auto& demand : result.demand_services) {
        const auto found = service_index.find(demand.id); if (found == service_index.end()) continue;
        auto& service = services_[found->second]; service.delivered += std::clamp(demand.delivered, 0.0, demand.demand);
        service.island_id = demand.island_id;
    }
    for (auto& service : services_) {
        service.delivered=std::min(service.delivered,service.demand);
        service.unserved=std::max(0.0,service.demand-service.delivered);
        service.service_ratio=service.demand>0 ? service.delivered/service.demand : 1.0;
        service.category=service.service_ratio>=1.0-1e-9 ? PowerServiceCategory::Powered :
            service.service_ratio>1e-9 ? PowerServiceCategory::PartiallyServed : PowerServiceCategory::Unpowered;
    }
    distribution_dirty_=false;
    facility_demands_dirty_=false;
    metrics_.full_solve_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(); ++metrics_.solve_count; metrics_.last_solve_tick = tick; metrics_.service_state_age = 0; metrics_.demand_generation = population_hash; metrics_.power_solve_generation = power_.network_generation();
    metrics_.state_hash = 0x504F575F53544154ULL;
    for (const auto& service : services_) { metrics_.state_hash = mix(metrics_.state_hash, chunk_power_node_id(service.chunk)); metrics_.state_hash = mix(metrics_.state_hash, double_bits(service.delivered)); metrics_.state_hash = mix(metrics_.state_hash, double_bits(service.unserved)); metrics_.state_hash = mix(metrics_.state_hash, service.island_id); }
    last_demand_hash_ = population_hash; last_power_network_generation_ = power_.network_generation();
}

bool PopulationPowerLoop::update(std::uint64_t tick, bool force) {
    const auto current_hash = demand_hash(); const bool demand_changed = current_hash != last_demand_hash_; const bool network_changed = power_.network_generation() != last_power_network_generation_; const bool due = metrics_.solve_count == 0 || tick >= metrics_.last_solve_tick + config_.solve_period_ticks;
    if (!force && !distribution_dirty_ && !facility_demands_dirty_ && !demand_changed && !network_changed && !due) { metrics_.service_state_age = tick >= metrics_.last_solve_tick ? tick - metrics_.last_solve_tick : 0; metrics_.max_service_state_age = std::max(metrics_.max_service_state_age, metrics_.service_state_age); return false; }
    solve(tick, current_hash); return true;
}

PowerNetworkPersistentState PowerNetwork::capture_persistent_state() const {
    return {nodes_, lines_, generators_, demands_, network_generation_};
}

bool PowerNetwork::restore_persistent_state(const PowerNetworkPersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) { if (error != nullptr) *error = message; return false; };
    PowerNetwork rebuilt;
    for (const auto& value : state.nodes) if (!rebuilt.add_node(value)) return fail("invalid power node");
    for (const auto& value : state.lines) if (!rebuilt.add_line(value)) return fail("invalid power line");
    for (const auto& value : state.generators) if (!rebuilt.add_generator(value)) return fail("invalid power generator");
    for (const auto& value : state.demands) if (!rebuilt.add_demand(value)) return fail("invalid power demand");
    rebuilt.network_generation_ = std::max<std::uint64_t>(1U, state.network_generation);
    if (!rebuilt.validate()) return fail("restored power invariant failure");
    *this = std::move(rebuilt);
    return true;
}

PopulationPowerPersistentState PopulationPowerLoop::capture_persistent_state() const {
    auto persistent_metrics = metrics_;
    // Wall-clock timings are diagnostics, not simulation state.
    persistent_metrics.demand_derivation_ms = 0.0;
    persistent_metrics.power_solve_ms = 0.0;
    persistent_metrics.full_solve_ms = 0.0;
    return {config_, services_, persistent_metrics, last_demand_hash_, last_power_network_generation_};
}

bool PopulationPowerLoop::restore_persistent_state(const PopulationPowerPersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) { if (error != nullptr) *error = message; return false; };
    if (state.services.size() != world_.chunks().size()) return fail("power loop state size mismatch");
    config_ = state.config; services_ = state.services; metrics_ = state.metrics;
    last_demand_hash_ = state.last_demand_hash; last_power_network_generation_ = state.last_power_network_generation;
    facility_demands_.clear(); facility_demands_dirty_ = false;
    return true;
}

} // namespace metroplex::power

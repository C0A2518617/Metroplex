#include "engine/water/water_utility.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>
#include <queue>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>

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
    std::vector<std::vector<Arc>> reverse_adjacency(nodes.size());
    for (std::size_t i = 0; i < pipes.size(); ++i) {
        const auto from = node_index.find(pipes[i].from); const auto to = node_index.find(pipes[i].to);
        if (from == node_index.end() || to == node_index.end()) continue;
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
    for (std::size_t route_index = 0; route_index < route_count; ++route_index) {
        const auto root_node = node_index.find(reverse_mode ? sinks[route_index].node : supplies[route_index].node);
        if (root_node == node_index.end()) continue;
        auto& tree = route_trees[route_index];
        tree.source_node = root_node->second; tree.valid = true;
        tree.previous_node.assign(nodes.size(), -1); tree.previous_pipe.assign(nodes.size(), -1);
        std::queue<std::size_t> queue; queue.push(root_node->second); tree.previous_node[root_node->second] = static_cast<int>(root_node->second);
        while (!queue.empty()) {
            const auto current = queue.front(); queue.pop();
            for (const auto arc : route_adjacency[current]) {
                const auto next = node_index.find(arc.to);
                if (next == node_index.end() || tree.previous_node[next->second] >= 0) continue;
                tree.previous_node[next->second] = static_cast<int>(current); tree.previous_pipe[next->second] = static_cast<int>(arc.pipe); queue.push(next->second);
            }
        }
    }
    double total_flow = 0.0;
    std::vector<std::size_t> sink_order(sinks.size());
    for (std::size_t i = 0; i < sinks.size(); ++i) sink_order[i] = i;
    std::sort(sink_order.begin(), sink_order.end(), [&](auto a, auto b) { return sinks[a].id < sinks[b].id; });
    const auto path_distance = [&](std::size_t supply_index, std::size_t sink_index, std::size_t& distance) {
        const auto& tree = route_trees[reverse_mode ? sink_index : supply_index];
        const auto source_node = node_index.find(supplies[supply_index].node);
        const auto sink_node = node_index.find(sinks[sink_index].node);
        if (source_node == node_index.end() || sink_node == node_index.end() || !tree.valid) return false;
        auto cursor = reverse_mode ? source_node->second : sink_node->second;
        if (cursor >= tree.previous_node.size() || tree.previous_node[cursor] < 0) return false;
        distance = 0;
        while (cursor != tree.source_node) {
            if (cursor >= tree.previous_pipe.size() || tree.previous_pipe[cursor] < 0 ||
                static_cast<std::size_t>(tree.previous_pipe[cursor]) >= remaining_pipe.size() ||
                tree.previous_node[cursor] < 0 || static_cast<std::size_t>(tree.previous_node[cursor]) >= tree.previous_node.size() ||
                remaining_pipe[static_cast<std::size_t>(tree.previous_pipe[cursor])] <= 1.0e-9) return false;
            ++distance;
            cursor = static_cast<std::size_t>(tree.previous_node[cursor]);
        }
        return true;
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

bool WaterNetwork::add_demand(WaterDemand demand) {
    if (demand.id == 0 || demand.node == 0 || !finite_positive(demand.demand) ||
        !node_ids_.contains(demand.node) || !demand_ids_.insert(demand.id).second) return false;
    demands_.push_back(demand); ++network_generation_; return true;
}

bool WaterNetwork::set_source_capacity(std::uint64_t source_id, double capacity) {
    if (!finite_positive(capacity)) return false;
    for (auto& source : sources_) if (source.id == source_id) { source.capacity = capacity; ++network_generation_; return true; }
    return false;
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
        metrics_.demand_services.push_back({demands_[i].id, demands_[i].population, demands_[i].demand, delivered[i]});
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
    const auto hash_bytes = [](const auto& set) {
        return set.bucket_count() * sizeof(void*) + set.size() * (sizeof(std::uint64_t) + 2U * sizeof(void*));
    };
    return nodes_.capacity() * sizeof(UtilityNode) + pipes_.capacity() * sizeof(UtilityPipe) +
        sources_.capacity() * sizeof(WaterSource) + demands_.capacity() * sizeof(WaterDemand) +
        metrics_.demand_services.capacity() * sizeof(WaterDemandService) + hash_bytes(node_ids_) + hash_bytes(pipe_ids_) +
        hash_bytes(source_ids_) + hash_bytes(demand_ids_);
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
    if (id == 0 || node == 0 || !finite_positive(generated) || !node_ids_.contains(node) || !generation_ids_.insert(id).second) return false;
    generation_.push_back({id, node, generated}); ++network_generation_; return true;
}

bool SewageNetwork::set_treatment_capacity(std::uint64_t treatment_id, double capacity) {
    if (!finite_positive(capacity)) return false;
    for (auto& treatment : treatments_) if (treatment.id == treatment_id) { treatment.capacity = capacity; ++network_generation_; return true; }
    return false;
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
    std::vector<double> collected(generation.size(), 0.0);
    const auto total = allocate(nodes_, pipes_, generation, treatment, [&](std::size_t source, std::size_t, const auto&, double flow) {
        collected[source] += flow;
    });
    metrics_.collected = total; metrics_.treated = total; metrics_.unhandled = std::max(0.0, metrics_.generated - total);
    for (std::size_t index = 0; index < generation.size(); ++index) metrics_.generation_services.push_back({generation[index].id, generation[index].amount, collected[index]});
    metrics_.conservation_residual = std::abs(metrics_.generated - metrics_.treated - metrics_.unhandled);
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
}

std::uint64_t PopulationUtilityLoop::demand_hash() const noexcept {
    std::uint64_t hash = 0x504F505F5554494CULL;
    for (const auto& chunk : world_.chunks()) {
        hash ^= chunk_utility_node_id(chunk.coord()) + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
        hash ^= chunk.aggregate().population + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
        hash ^= chunk.aggregate().households + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    }
    return hash;
}

void PopulationUtilityLoop::solve(std::uint64_t tick, std::uint64_t population_hash) {
    const auto start = std::chrono::steady_clock::now();
    const auto demand_start = std::chrono::steady_clock::now();
    services_.clear(); services_.reserve(world_.chunks().size());
    water_.clear_demands(); sewage_.clear_generation();
    const bool first_solve = metrics_.solve_count == 0;
    for (const auto& chunk : world_.chunks()) {
        const auto id = chunk_utility_node_id(chunk.coord());
        if (first_solve) {
            water_.add_node({id, static_cast<double>(chunk.coord().x), static_cast<double>(chunk.coord().y)});
            sewage_.add_node({id, static_cast<double>(chunk.coord().x), static_cast<double>(chunk.coord().y)});
        }
        const auto demand = static_cast<double>(chunk.aggregate().population) * config_.water_per_person;
        water_.add_demand({id, id, chunk.aggregate().population, demand});
        services_.push_back({chunk.coord(), chunk.aggregate().population, demand, 0.0, 0.0,
            demand <= 0.0 ? WaterServiceCategory::Served : WaterServiceCategory::Unserved, 0.0, 0.0, 0.0, 0.0});
    }
    metrics_.demand_derivation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - demand_start).count();
    const auto water_result = water_.solve();
    metrics_.water_solve_ms = water_result.solve_ms;
    const auto sewage_generation_start = std::chrono::steady_clock::now();
    std::unordered_map<std::uint64_t, std::size_t> service_index;
    service_index.reserve(services_.size());
    for (std::size_t index = 0; index < services_.size(); ++index) service_index.emplace(chunk_utility_node_id(services_[index].chunk), index);
    for (const auto& demand_service : water_result.demand_services) {
        const auto found = service_index.find(demand_service.id);
        if (found == service_index.end()) continue;
        auto& service = services_[found->second];
        service.water_delivered = std::clamp(demand_service.delivered, 0.0, service.water_demand);
        service.water_service_ratio = service.water_demand > 0.0 ? std::clamp(service.water_delivered / service.water_demand, 0.0, 1.0) : 1.0;
        service.water_category = service.water_service_ratio >= 1.0 - 1.0e-9 ? WaterServiceCategory::Served :
            service.water_service_ratio > 1.0e-9 ? WaterServiceCategory::PartiallyServed : WaterServiceCategory::Unserved;
        service.sewage_generated = service.water_delivered * config_.sewage_return_fraction;
        sewage_.add_generation(demand_service.id, demand_service.id, service.sewage_generated);
    }
    metrics_.sewage_generation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - sewage_generation_start).count();
    const auto sewage_result = sewage_.solve();
    metrics_.sewage_solve_ms = sewage_result.solve_ms;
    for (const auto& generation : sewage_result.generation_services) {
        const auto found = service_index.find(generation.id);
        if (found == service_index.end()) continue;
        auto& service = services_[found->second];
        service.sewage_collected = generation.collected;
        service.sewage_treated = generation.collected;
        service.sewage_unhandled = std::max(0.0, service.sewage_generated - service.sewage_collected);
        service.sewage_service_ratio = service.sewage_generated > 0.0 ?
            std::clamp(service.sewage_treated / service.sewage_generated, 0.0, 1.0) : 1.0;
    }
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
    }
    last_demand_hash_ = population_hash;
    last_water_network_generation_ = water_.network_generation();
    last_sewage_network_generation_ = sewage_.network_generation();
}

bool PopulationUtilityLoop::update(std::uint64_t tick, bool force) {
    const auto current_hash = demand_hash();
    const bool demand_changed = current_hash != last_demand_hash_;
    const bool network_changed = water_.network_generation() != last_water_network_generation_ || sewage_.network_generation() != last_sewage_network_generation_;
    const bool due = metrics_.solve_count == 0 || tick >= metrics_.last_solve_tick + config_.solve_period_ticks;
    if (!force && !demand_changed && !network_changed && !due) {
        metrics_.service_state_age = tick >= metrics_.last_solve_tick ? tick - metrics_.last_solve_tick : 0;
        metrics_.max_service_state_age = std::max(metrics_.max_service_state_age, metrics_.service_state_age);
        return false;
    }
    solve(tick, current_hash);
    return true;
}

WaterNetworkPersistentState WaterNetwork::capture_persistent_state() const {
    return {nodes_, pipes_, sources_, demands_, network_generation_};
}

bool WaterNetwork::restore_persistent_state(const WaterNetworkPersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) { if (error != nullptr) *error = message; return false; };
    WaterNetwork rebuilt;
    for (const auto& value : state.nodes) if (!rebuilt.add_node(value)) return fail("invalid water node");
    for (const auto& value : state.pipes) if (!rebuilt.add_pipe(value)) return fail("invalid water pipe");
    for (const auto& value : state.sources) if (!rebuilt.add_source(value)) return fail("invalid water source");
    for (const auto& value : state.demands) if (!rebuilt.add_demand(value)) return fail("invalid water demand");
    rebuilt.network_generation_ = std::max<std::uint64_t>(1U, state.network_generation);
    if (!rebuilt.validate()) return fail("restored water invariant failure");
    *this = std::move(rebuilt);
    return true;
}

SewageNetworkPersistentState SewageNetwork::capture_persistent_state() const {
    return {nodes_, pipes_, treatments_, generation_, network_generation_};
}

bool SewageNetwork::restore_persistent_state(const SewageNetworkPersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) { if (error != nullptr) *error = message; return false; };
    SewageNetwork rebuilt;
    for (const auto& value : state.nodes) if (!rebuilt.add_node(value)) return fail("invalid sewage node");
    for (const auto& value : state.pipes) if (!rebuilt.add_pipe(value)) return fail("invalid sewage pipe");
    for (const auto& value : state.treatments) if (!rebuilt.add_treatment(value)) return fail("invalid sewage treatment");
    for (const auto& value : state.generation) if (!rebuilt.add_generation(value.id, value.node, value.generated)) return fail("invalid sewage generation");
    rebuilt.network_generation_ = std::max<std::uint64_t>(1U, state.network_generation);
    if (!rebuilt.validate()) return fail("restored sewage invariant failure");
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
    return {config_, services_, persistent_metrics, last_demand_hash_, last_water_network_generation_, last_sewage_network_generation_};
}

bool PopulationUtilityLoop::restore_persistent_state(const PopulationUtilityPersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) { if (error != nullptr) *error = message; return false; };
    if (state.services.size() != world_.chunks().size()) return fail("water loop state size mismatch");
    config_ = state.config; services_ = state.services; metrics_ = state.metrics;
    last_demand_hash_ = state.last_demand_hash; last_water_network_generation_ = state.last_water_network_generation;
    last_sewage_network_generation_ = state.last_sewage_network_generation;
    return true;
}

} // namespace metroplex::water

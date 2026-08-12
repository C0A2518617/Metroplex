#include "engine/freight/logistics_system.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace metroplex::freight {
namespace {
constexpr std::uint64_t Offset = 1469598103934665603ULL;
constexpr std::uint64_t Prime = 1099511628211ULL;
std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept { return (hash ^ value) * Prime; }
std::uint64_t bits(double value) noexcept { return std::bit_cast<std::uint64_t>(value); }
bool finite_nonnegative(double value) noexcept { return std::isfinite(value) && value >= 0.0; }
std::size_t category_index(transport::GoodsCategory value) noexcept { return static_cast<std::size_t>(value); }
}

LogisticsSystem::LogisticsSystem(std::size_t chunk_count, LogisticsConfig config) : config_(config), chunks_(chunk_count) {
    if (config_.update_period == 0U) config_.update_period = 1U;
    config_.inventory_carryover = std::clamp(config_.inventory_carryover, 0.0, 1.0);
    config_.shortage_feedback_floor = std::clamp(config_.shortage_feedback_floor, 0.05, 1.0);
    recompute_hash();
}

bool LogisticsSystem::add_connection(ExternalConnection connection) {
    if (connection.id == 0U || connection.chunk_index >= chunks_.size() || static_cast<std::uint8_t>(connection.mode) > static_cast<std::uint8_t>(ConnectionMode::Airport) ||
        !finite_nonnegative(connection.import_capacity) || !finite_nonnegative(connection.export_capacity) || !finite_nonnegative(connection.generalized_cost) ||
        !finite_nonnegative(connection.external_demand) || std::any_of(connections_.begin(), connections_.end(), [&](const auto& value) { return value.id == connection.id; })) return false;
    connections_.push_back(connection);
    std::sort(connections_.begin(), connections_.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
    recompute_hash(); return true;
}

bool LogisticsSystem::set_connection_enabled(std::uint64_t id, bool enabled) noexcept {
    const auto it = std::lower_bound(connections_.begin(), connections_.end(), id, [](const auto& value, std::uint64_t key) { return value.id < key; });
    if (it == connections_.end() || it->id != id) return false; it->enabled = enabled; recompute_hash(); return true;
}

bool LogisticsSystem::set_connection_capacity(std::uint64_t id, double imports, double exports) noexcept {
    if (!finite_nonnegative(imports) || !finite_nonnegative(exports)) return false;
    const auto it = std::lower_bound(connections_.begin(), connections_.end(), id, [](const auto& value, std::uint64_t key) { return value.id < key; });
    if (it == connections_.end() || it->id != id) return false; it->import_capacity = imports; it->export_capacity = exports; recompute_hash(); return true;
}

LogisticsMetrics LogisticsSystem::tick(std::uint64_t tick_value, const world::ChunkWorld& world,
    const economy::AggregateEconomy& economy, double road_congestion) {
    metrics_.updated = false;
    if (world.chunks().size() != chunks_.size() || economy.chunks().size() != chunks_.size()) { metrics_.stable = false; return metrics_; }
    if (has_update_tick_ && tick_value - last_update_tick_ < config_.update_period) return metrics_;
    road_congestion = std::clamp(std::isfinite(road_congestion) ? road_congestion : 0.0, 0.0, 10.0);
    metrics_ = {}; metrics_.updated = true; metrics_.stable = true; metrics_.tick = tick_value;
    flows_.clear(); throughput_.assign(connections_.size(), {});
    std::vector<std::size_t> connection_order(connections_.size());
    for (std::size_t i = 0; i < connection_order.size(); ++i) connection_order[i] = i;
    std::stable_sort(connection_order.begin(), connection_order.end(), [&](std::size_t a, std::size_t b) {
        if (connections_[a].generalized_cost != connections_[b].generalized_cost) return connections_[a].generalized_cost < connections_[b].generalized_cost;
        return connections_[a].id < connections_[b].id;
    });
    std::array<double, transport::GoodsCategoryCount> initial_inventory{};
    for (std::size_t chunk_index = 0; chunk_index < chunks_.size(); ++chunk_index) {
        auto& state = chunks_[chunk_index];
        const auto population = static_cast<double>(world.chunks()[chunk_index].aggregate().population);
        const auto& economic = economy.chunks()[chunk_index];
        for (std::size_t category = 0; category < transport::GoodsCategoryCount; ++category) {
            initial_inventory[category] += state.inventory[category];
            state.inventory[category] *= config_.inventory_carryover;
            const double activity = category == category_index(transport::GoodsCategory::Consumer) ? economic.sectors[0].production : economic.industrial_activity;
            state.production[category] = std::max(0.0, activity * config_.production_multiplier[category]);
            state.demand[category] = std::max(0.0, population * config_.population_demand[category] + economic.industrial_activity * config_.industrial_demand[category]);
            state.imports[category] = 0.0; state.exports[category] = 0.0; state.shortage[category] = 0.0;
            metrics_.domestic_production[category] += state.production[category];
        }
    }
    double road_remaining = config_.road_capacity;
    double rail_remaining = config_.rail_capacity;
    double cost_quantity = 0.0;
    for (std::size_t category = 0; category < transport::GoodsCategoryCount; ++category) {
        struct Quantity { std::uint32_t chunk = 0; double value = 0.0; };
        std::vector<Quantity> supply, demand;
        for (std::size_t chunk_index = 0; chunk_index < chunks_.size(); ++chunk_index) {
            auto& state = chunks_[chunk_index];
            const double available = state.production[category] + state.inventory[category];
            const double local = std::min(available, state.demand[category]);
            const double inventory_used = std::min(state.inventory[category], local);
            state.inventory[category] -= inventory_used;
            const double remaining_supply = available - local;
            const double remaining_demand = state.demand[category] - local;
            metrics_.consumption[category] += local;
            if (remaining_supply > 1.0e-9) supply.push_back({static_cast<std::uint32_t>(chunk_index), remaining_supply});
            if (remaining_demand > 1.0e-9) demand.push_back({static_cast<std::uint32_t>(chunk_index), remaining_demand});
        }
        std::size_t source = 0, sink = 0;
        while (source < supply.size() && sink < demand.size()) {
            const double quantity = std::min(supply[source].value, demand[sink].value);
            const auto distance = static_cast<double>(std::abs(static_cast<std::int64_t>(supply[source].chunk) - static_cast<std::int64_t>(demand[sink].chunk)) + 1);
            const double road_cost = distance * config_.road_cost_per_chunk * (1.0 + road_congestion * config_.congestion_cost_multiplier);
            const double rail_cost = distance * config_.rail_cost_per_chunk;
            FreightMode mode = FreightMode::Road;
            double shipped = std::min(quantity, road_remaining);
            double cost = road_cost;
            if (rail_remaining > 0.0 && rail_cost < road_cost) { mode = FreightMode::Rail; shipped = std::min(quantity, rail_remaining); cost = rail_cost; }
            if (shipped <= 1.0e-9) break;
            flows_.push_back({supply[source].chunk, demand[sink].chunk, static_cast<transport::GoodsCategory>(category), mode, shipped, cost, false});
            if (mode == FreightMode::Rail) { rail_remaining -= shipped; metrics_.rail_freight += shipped; }
            else { road_remaining -= shipped; metrics_.road_freight += shipped; }
            metrics_.consumption[category] += shipped; cost_quantity += shipped * cost;
            supply[source].value -= shipped; demand[sink].value -= shipped;
            if (supply[source].value <= 1.0e-9) ++source;
            if (demand[sink].value <= 1.0e-9) ++sink;
        }
        for (auto& deficit : demand) {
            if (deficit.value <= 1.0e-9) continue;
            for (const auto connection_index : connection_order) {
                if (deficit.value <= 1.0e-9) break;
                const auto& connection = connections_[connection_index];
                if (!connection.enabled) continue;
                auto& through = throughput_[connection_index]; through.connection_id = connection.id;
                const double remaining = std::max(0.0, connection.import_capacity - through.imports);
                const double quantity = std::min(deficit.value, remaining);
                if (quantity <= 1.0e-9) continue;
                const FreightMode mode = connection.mode == ConnectionMode::Rail ? FreightMode::Rail : FreightMode::Road;
                flows_.push_back({connection.chunk_index, deficit.chunk, static_cast<transport::GoodsCategory>(category), mode, quantity, connection.generalized_cost, true});
                chunks_[deficit.chunk].imports[category] += quantity; metrics_.imports[category] += quantity; metrics_.consumption[category] += quantity;
                through.imports += quantity; deficit.value -= quantity; cost_quantity += quantity * connection.generalized_cost;
                if (mode == FreightMode::Rail) metrics_.rail_freight += quantity; else metrics_.road_freight += quantity;
            }
            chunks_[deficit.chunk].shortage[category] += deficit.value; metrics_.shortages[category] += deficit.value;
        }
        for (auto& surplus : supply) {
            if (surplus.value <= 1.0e-9) continue;
            for (const auto connection_index : connection_order) {
                if (surplus.value <= 1.0e-9) break;
                const auto& connection = connections_[connection_index];
                if (!connection.enabled || connection.external_demand <= 0.0) continue;
                auto& through = throughput_[connection_index]; through.connection_id = connection.id;
                const double remaining = std::max(0.0, std::min(connection.export_capacity, connection.external_demand) - through.exports);
                const double quantity = std::min(surplus.value, remaining);
                if (quantity <= 1.0e-9) continue;
                const FreightMode mode = connection.mode == ConnectionMode::Rail ? FreightMode::Rail : FreightMode::Road;
                flows_.push_back({surplus.chunk, connection.chunk_index, static_cast<transport::GoodsCategory>(category), mode, quantity, connection.generalized_cost, true});
                chunks_[surplus.chunk].exports[category] += quantity; metrics_.exports[category] += quantity; through.exports += quantity;
                surplus.value -= quantity; cost_quantity += quantity * connection.generalized_cost;
                if (mode == FreightMode::Rail) metrics_.rail_freight += quantity; else metrics_.road_freight += quantity;
            }
            chunks_[surplus.chunk].inventory[category] = std::min(config_.inventory_capacity_per_chunk, chunks_[surplus.chunk].inventory[category] + surplus.value);
        }
    }
    double total_demand = 0.0, total_shortage = 0.0, total_flow = 0.0;
    for (auto& state : chunks_) {
        double chunk_demand = 0.0, chunk_shortage = 0.0;
        for (std::size_t category = 0; category < transport::GoodsCategoryCount; ++category) { chunk_demand += state.demand[category]; chunk_shortage += state.shortage[category]; }
        state.availability = chunk_demand > 0.0 ? std::clamp(1.0 - chunk_shortage / chunk_demand, config_.shortage_feedback_floor, 1.0) : 1.0;
        state.logistics_cost = state.availability > 0.0 ? 1.0 / state.availability : 1.0;
        total_demand += chunk_demand; total_shortage += chunk_shortage;
    }
    for (std::size_t i = 0; i < connections_.size(); ++i) {
        const auto& connection = connections_[i]; auto& through = throughput_[i]; through.connection_id = connection.id;
        const auto capacity = connection.import_capacity + connection.export_capacity;
        through.utilization = capacity > 0.0 ? (through.imports + through.exports) / capacity : 0.0;
        metrics_.external_throughput += through.imports + through.exports;
    }
    for (const auto& flow : flows_) total_flow += flow.quantity;
    metrics_.average_logistics_cost = total_flow > 0.0 ? cost_quantity / total_flow : 0.0;
    metrics_.representative_vehicle_units = std::min(10000.0, metrics_.road_freight / 100.0 + metrics_.rail_freight / 1000.0);
    double final_inventory = 0.0, production = 0.0, consumption = 0.0, imports = 0.0, exports = 0.0;
    for (std::size_t category = 0; category < transport::GoodsCategoryCount; ++category) { production += metrics_.domestic_production[category]; consumption += metrics_.consumption[category]; imports += metrics_.imports[category]; exports += metrics_.exports[category]; }
    for (const auto& state : chunks_) for (const auto value : state.inventory) final_inventory += value;
    double initial = 0.0; for (const auto value : initial_inventory) initial += value * config_.inventory_carryover;
    metrics_.conservation_residual = std::abs(initial + production + imports - consumption - exports - final_inventory);
    metrics_.memory_bytes = connections_.capacity() * sizeof(ExternalConnection) + chunks_.capacity() * sizeof(CommodityChunkState) + flows_.capacity() * sizeof(AggregateFreightFlow) + throughput_.capacity() * sizeof(ConnectionThroughput);
    last_update_tick_ = tick_value; has_update_tick_ = true; recompute_hash(); metrics_.stable = validate_invariants();
    return metrics_;
}

void LogisticsSystem::apply_economy_feedback(economy::AggregateEconomy& economy) const noexcept {
    auto external = economy.external_economy();
    double imports = 0.0, exports = 0.0, shortages = 0.0, demand = 0.0;
    for (std::size_t category = 0; category < transport::GoodsCategoryCount; ++category) { imports += metrics_.imports[category]; exports += metrics_.exports[category]; shortages += metrics_.shortages[category]; }
    for (const auto& state : chunks_) for (const auto value : state.demand) demand += value;
    external.import_capacity = std::clamp(imports / std::max(1.0, demand), 0.0, 1.0);
    external.export_capacity = std::clamp(exports / std::max(1.0, exports + 1.0), 0.0, 1.0);
    external.goods_supply_index = std::clamp(1.0 - shortages / std::max(1.0, demand), config_.shortage_feedback_floor, 1.0);
    economy.set_external_economy(external);
}

bool LogisticsSystem::validate_invariants() const noexcept {
    if (config_.update_period == 0U || !finite_nonnegative(config_.inventory_capacity_per_chunk) || !finite_nonnegative(config_.inventory_carryover) || config_.inventory_carryover > 1.0 ||
        !finite_nonnegative(config_.road_capacity) || !finite_nonnegative(config_.rail_capacity) || !finite_nonnegative(config_.road_cost_per_chunk) || !finite_nonnegative(config_.rail_cost_per_chunk)) return false;
    std::unordered_set<std::uint64_t> ids;
    for (const auto& connection : connections_) if (connection.id == 0U || connection.chunk_index >= chunks_.size() || !ids.insert(connection.id).second ||
        static_cast<std::uint8_t>(connection.mode) > static_cast<std::uint8_t>(ConnectionMode::Airport) || !finite_nonnegative(connection.import_capacity) ||
        !finite_nonnegative(connection.export_capacity) || !finite_nonnegative(connection.generalized_cost) || !finite_nonnegative(connection.external_demand)) return false;
    for (const auto& state : chunks_) { for (const auto& values : {state.production, state.demand, state.inventory, state.imports, state.exports, state.shortage}) for (const auto value : values) if (!finite_nonnegative(value)) return false; if (!finite_nonnegative(state.logistics_cost) || !finite_nonnegative(state.availability) || state.availability > 1.0) return false; }
    for (const auto& flow : flows_) if (flow.origin_chunk >= chunks_.size() || flow.destination_chunk >= chunks_.size() || category_index(flow.category) >= transport::GoodsCategoryCount ||
        static_cast<std::uint8_t>(flow.mode) > static_cast<std::uint8_t>(FreightMode::Rail) || !finite_nonnegative(flow.quantity) || flow.quantity <= 0.0 || !finite_nonnegative(flow.generalized_cost)) return false;
    for (const auto& value : throughput_) if (!finite_nonnegative(value.imports) || !finite_nonnegative(value.exports) || !finite_nonnegative(value.utilization) || value.utilization > 1.0 + 1.0e-9) return false;
    return finite_nonnegative(metrics_.conservation_residual) && finite_nonnegative(metrics_.average_logistics_cost);
}

LogisticsPersistentState LogisticsSystem::capture_persistent_state() const { return {config_, connections_, chunks_, flows_, throughput_, metrics_, last_update_tick_, has_update_tick_}; }
bool LogisticsSystem::restore_persistent_state(const LogisticsPersistentState& state, std::string* error) {
    const auto fail = [&](const char* message) { if (error != nullptr) *error = message; return false; };
    LogisticsSystem candidate(state.chunks.size(), state.config); candidate.connections_ = state.connections; candidate.chunks_ = state.chunks;
    candidate.flows_ = state.flows; candidate.throughput_ = state.throughput; candidate.metrics_ = state.metrics; candidate.last_update_tick_ = state.last_update_tick; candidate.has_update_tick_ = state.has_update_tick;
    if (!candidate.validate_invariants()) return fail("invalid logistics persistent state"); candidate.recompute_hash();
    if (state.metrics.state_hash != 0U && candidate.state_hash() != state.metrics.state_hash) return fail("logistics state hash mismatch"); *this = std::move(candidate); return true;
}

void LogisticsSystem::recompute_hash() noexcept {
    auto hash = Offset; hash = mix(hash, last_update_tick_); hash = mix(hash, has_update_tick_ ? 1U : 0U);
    for (const auto& connection : connections_) { hash = mix(hash, connection.id); hash = mix(hash, static_cast<std::uint8_t>(connection.mode)); hash = mix(hash, connection.chunk_index); hash = mix(hash, bits(connection.import_capacity)); hash = mix(hash, bits(connection.export_capacity)); hash = mix(hash, bits(connection.generalized_cost)); hash = mix(hash, connection.enabled ? 1U : 0U); }
    for (const auto& state : chunks_) { for (const auto& values : {state.production, state.demand, state.inventory, state.imports, state.exports, state.shortage}) for (const auto value : values) hash = mix(hash, bits(value)); hash = mix(hash, bits(state.logistics_cost)); hash = mix(hash, bits(state.availability)); }
    for (const auto& flow : flows_) { hash = mix(hash, flow.origin_chunk); hash = mix(hash, flow.destination_chunk); hash = mix(hash, static_cast<std::uint8_t>(flow.category)); hash = mix(hash, static_cast<std::uint8_t>(flow.mode)); hash = mix(hash, bits(flow.quantity)); hash = mix(hash, bits(flow.generalized_cost)); hash = mix(hash, flow.external ? 1U : 0U); }
    metrics_.state_hash = hash;
}

} // namespace metroplex::freight

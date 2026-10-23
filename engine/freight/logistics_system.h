#pragma once

#include "engine/economy/aggregate_economy.h"
#include "engine/transport/goods_flow.h"
#include "engine/world/chunk_world.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace metroplex::freight {

enum class ConnectionMode : std::uint8_t { Road, Rail, Port, Airport };
enum class FreightMode : std::uint8_t { Road, Rail };

struct ExternalConnection {
    std::uint64_t id = 0;
    ConnectionMode mode = ConnectionMode::Road;
    std::uint32_t chunk_index = 0;
    double import_capacity = 0.0;
    double export_capacity = 0.0;
    double generalized_cost = 1.0;
    double external_demand = 0.0;
    bool enabled = true;
};

struct CommodityChunkState {
    std::array<double, transport::GoodsCategoryCount> production{};
    std::array<double, transport::GoodsCategoryCount> demand{};
    std::array<double, transport::GoodsCategoryCount> inventory{};
    std::array<double, transport::GoodsCategoryCount> imports{};
    std::array<double, transport::GoodsCategoryCount> exports{};
    std::array<double, transport::GoodsCategoryCount> shortage{};
    double logistics_cost = 0.0;
    double availability = 1.0;
};

struct AggregateFreightFlow {
    std::uint32_t origin_chunk = 0;
    std::uint32_t destination_chunk = 0;
    transport::GoodsCategory category = transport::GoodsCategory::Consumer;
    FreightMode mode = FreightMode::Road;
    double quantity = 0.0;
    double generalized_cost = 0.0;
    bool external = false;
};

struct ConnectionThroughput {
    std::uint64_t connection_id = 0;
    double imports = 0.0;
    double exports = 0.0;
    double utilization = 0.0;
};

struct LogisticsConfig {
    std::uint32_t update_period = 8;
    std::array<double, transport::GoodsCategoryCount> population_demand{0.16, 0.015, 0.06, 0.025};
    std::array<double, transport::GoodsCategoryCount> industrial_demand{0.04, 0.45, 0.10, 0.30};
    std::array<double, transport::GoodsCategoryCount> production_multiplier{0.25, 0.20, 0.85, 0.35};
    double inventory_capacity_per_chunk = 10000.0;
    double inventory_carryover = 0.98;
    double road_capacity = 1.0e9;
    double rail_capacity = 0.0;
    double road_cost_per_chunk = 1.0;
    double rail_cost_per_chunk = 0.65;
    double congestion_cost_multiplier = 1.0;
    double shortage_feedback_floor = 0.45;
};

struct LogisticsMetrics {
    bool updated = false;
    bool stable = true;
    std::uint64_t tick = 0;
    std::array<double, transport::GoodsCategoryCount> domestic_production{};
    std::array<double, transport::GoodsCategoryCount> consumption{};
    std::array<double, transport::GoodsCategoryCount> imports{};
    std::array<double, transport::GoodsCategoryCount> exports{};
    std::array<double, transport::GoodsCategoryCount> shortages{};
    double road_freight = 0.0;
    double rail_freight = 0.0;
    double external_throughput = 0.0;
    double average_logistics_cost = 0.0;
    double representative_vehicle_units = 0.0;
    double conservation_residual = 0.0;
    std::size_t memory_bytes = 0;
    std::uint64_t state_hash = 0;
};

struct LogisticsPersistentState {
    LogisticsConfig config{};
    std::vector<ExternalConnection> connections;
    std::vector<CommodityChunkState> chunks;
    std::vector<AggregateFreightFlow> flows;
    std::vector<ConnectionThroughput> throughput;
    LogisticsMetrics metrics{};
    std::uint64_t last_update_tick = 0;
    bool has_update_tick = false;
};

class LogisticsSystem {
public:
    using RouteCost = std::function<double(std::uint32_t, std::uint32_t, FreightMode)>;
    explicit LogisticsSystem(std::size_t chunk_count, LogisticsConfig config = {});
    bool set_config(const LogisticsConfig& config) noexcept;
    bool replace_connections(std::span<const ExternalConnection> connections);
    bool add_connection(ExternalConnection connection);
    bool set_connection_enabled(std::uint64_t id, bool enabled) noexcept;
    bool set_connection_capacity(std::uint64_t id, double import_capacity, double export_capacity) noexcept;

    LogisticsMetrics tick(std::uint64_t tick, const world::ChunkWorld& world,
        const economy::AggregateEconomy& economy, double road_congestion = 0.0,
        const RouteCost& route_cost = {});
    void apply_economy_feedback(economy::AggregateEconomy& economy) const noexcept;

    [[nodiscard]] std::span<const ExternalConnection> connections() const noexcept { return connections_; }
    [[nodiscard]] std::span<const CommodityChunkState> chunks() const noexcept { return chunks_; }
    [[nodiscard]] std::span<const AggregateFreightFlow> flows() const noexcept { return flows_; }
    [[nodiscard]] std::span<const ConnectionThroughput> connection_throughput() const noexcept { return throughput_; }
    [[nodiscard]] const LogisticsMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] const LogisticsConfig& config() const noexcept { return config_; }
    [[nodiscard]] bool has_update_tick() const noexcept { return has_update_tick_; }
    [[nodiscard]] std::uint64_t last_update_tick() const noexcept { return last_update_tick_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept { return metrics_.state_hash; }
    [[nodiscard]] bool validate_invariants() const noexcept;
    [[nodiscard]] LogisticsPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const LogisticsPersistentState& state, std::string* error = nullptr);

private:
    void recompute_hash() noexcept;
    LogisticsConfig config_{};
    std::vector<ExternalConnection> connections_;
    std::vector<CommodityChunkState> chunks_;
    std::vector<AggregateFreightFlow> flows_;
    std::vector<ConnectionThroughput> throughput_;
    LogisticsMetrics metrics_{};
    std::uint64_t last_update_tick_ = 0;
    bool has_update_tick_ = false;
};

} // namespace metroplex::freight

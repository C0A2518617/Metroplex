#pragma once

#include "engine/economy/aggregate_economy.h"
#include "engine/land_use/generalized_land_use.h"
#include "engine/transport/transport_demand.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace metroplex::transport {

struct GoodsFlowConfig {
    bool enabled = true;
    std::uint32_t update_period = 8;
    std::uint32_t candidate_radius = 4;
    std::uint32_t top_k_suppliers = 8;
    std::uint32_t region_radius = 4;
    double production_per_industrial_job = 1.0;
    double household_demand_per_person = 0.18;
    double commercial_demand_per_job = 0.35;
    double commercial_demand_per_space = 0.015;
    double external_import_penalty = 1.25;
    double external_export_penalty = 1.10;
    double accessibility_smoothing = 0.25;
    double shortage_smoothing = 0.25;
    double production_smoothing = 0.25;
    double shipment_minimum = 1.0e-9;
    double external_demand_scale = 1.0;
    double freight_distance_sensitivity = 1.0;
};

struct GoodsGateway {
    std::uint64_t id = 0;
    std::uint32_t chunk_index = 0;
    double import_capacity = 0.0;
    double export_capacity = 0.0;
    double external_import_demand = 0.0;
    double external_export_demand = 0.0;
    double import_cost = 1.0;
    double export_cost = 1.0;
    bool enabled = true;
};

struct GoodsChunkState {
    double goods_production_potential = 0.0;
    double goods_production = 0.0;
    double goods_demand = 0.0;
    double household_goods_demand = 0.0;
    double commercial_goods_demand = 0.0;
    double goods_supplied = 0.0;
    double goods_unmet_demand = 0.0;
    double goods_surplus = 0.0;
    double imported_goods = 0.0;
    double exported_goods = 0.0;
    double local_supply_share = 0.0;
    double intra_region_supply_share = 0.0;
    double industrial_logistics_accessibility = 0.0;
    double commercial_goods_accessibility = 0.0;
    double external_gateway_accessibility = 0.0;
    double freight_transport_cost = 0.0;
    double freight_generated = 0.0;
    double freight_received = 0.0;
};

struct GoodsFlowMetrics {
    bool updated = false;
    bool stable = true;
    std::uint64_t tick = 0;
    double total_production = 0.0;
    double total_potential_production = 0.0;
    double total_demand = 0.0;
    double total_supplied = 0.0;
    double total_unmet_demand = 0.0;
    double total_surplus = 0.0;
    double imports = 0.0;
    double exports = 0.0;
    double internal_freight = 0.0;
    double local_supply_share = 0.0;
    double intra_region_freight = 0.0;
    double inter_region_freight = 0.0;
    double average_freight_cost = 0.0;
    double freight_road_equivalent_flow = 0.0;
    double max_freight_vc_contribution = 0.0;
    std::uint64_t freight_od_pairs = 0;
    std::uint64_t freight_route_searches = 0;
    std::uint64_t gateway_count = 0;
    std::uint64_t connected_gateways = 0;
    double internal_flow_conservation_residual = 0.0;
    double supply_capacity_residual = 0.0;
    double demand_accounting_residual = 0.0;
    double import_capacity_residual = 0.0;
    double export_capacity_residual = 0.0;
    double production_ms = 0.0;
    double allocation_ms = 0.0;
    double assignment_ms = 0.0;
    std::uint64_t state_hash = 0;
};

struct GoodsFlowPersistentState {
    GoodsFlowConfig config{};
    std::vector<GoodsChunkState> chunks;
    std::vector<GoodsGateway> gateways;
    std::vector<FreightODFlow> last_freight_od;
    GoodsFlowMetrics metrics{};
    std::uint64_t last_update_tick = 0;
    bool has_update_tick = false;
};

class AggregateGoodsFlow {
public:
    explicit AggregateGoodsFlow(std::size_t chunk_count, GoodsFlowConfig config = {});

    [[nodiscard]] const GoodsFlowConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::span<const GoodsChunkState> chunks() const noexcept { return chunks_; }
    [[nodiscard]] std::span<const GoodsGateway> gateways() const noexcept { return gateways_; }
    [[nodiscard]] std::span<const FreightODFlow> freight_od() const noexcept { return last_freight_od_; }
    [[nodiscard]] const GoodsFlowMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept { return metrics_.state_hash; }
    [[nodiscard]] bool validate_invariants() const noexcept;
    [[nodiscard]] GoodsFlowPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const GoodsFlowPersistentState& state, std::string* error = nullptr);

    bool add_gateway(GoodsGateway gateway);
    bool set_gateway_enabled(std::uint64_t id, bool enabled) noexcept;

    GoodsFlowMetrics tick(
        std::uint64_t tick,
        const world::ChunkWorld& world,
        const economy::AggregateEconomy& economy,
        land_use::GeneralizedLandUseSystem& land_use,
        AggregateTransportDemand& transport,
        RoadNetwork& network,
        const ChunkAccessMapping& mapping);

private:
    GoodsFlowConfig config_{};
    std::vector<GoodsChunkState> chunks_;
    std::vector<GoodsGateway> gateways_;
    std::vector<FreightODFlow> last_freight_od_;
    GoodsFlowMetrics metrics_{};
    std::uint64_t last_update_tick_ = 0;
    bool has_update_tick_ = false;
};

} // namespace metroplex::transport

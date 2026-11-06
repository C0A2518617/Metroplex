#pragma once

#include "engine/economy/aggregate_economy.h"
#include "engine/land_use/generalized_land_use.h"
#include "engine/transport/transport_demand.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace metroplex::transport {

enum class GoodsCategory : std::uint8_t {
    Consumer,
    IndustrialInput,
    IndustrialOutput,
    Bulk,
};

inline constexpr std::size_t GoodsCategoryCount = 4;

enum class GoodsConstraint : std::uint8_t {
    None,
    GoodsShortage,
    LogisticsCost,
    GatewayCapacity,
    DisconnectedGateway,
    ExternalDemand,
};

struct GoodsCategoryState {
    double demand = 0.0;
    double supply = 0.0;
    double unmet_demand = 0.0;
    double surplus = 0.0;
    double imported = 0.0;
    double exported = 0.0;
};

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
    double inventory_capacity_per_chunk = 5000.0;
    double inventory_carryover = 1.0;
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

// Derived physical routing, rebuilt from the current road graph and actual
// building frontage. Fractions run from the source segment's from-node to
// its to-node. These records are not serialized: saved gateways and parcels
// remain authoritative.
struct PhysicalGoodsGateway {
    std::uint64_t id = 0;
    RoadSegmentId segment = 0;
    double fraction = 0.0;
};
struct PhysicalGoodsDemand {
    std::uint32_t chunk = 0;
    RoadSegmentId segment = 0;
    double fraction = 0.0;
    double weight = 0.0; // Household and commercial import demand.
    double export_weight = 0.0; // Occupied industrial production.
};
struct PhysicalGoodsWeight { double imports = 0.0, exports = 0.0; };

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
    double inventory = 0.0;
    double inventory_loss = 0.0;
    std::array<GoodsCategoryState, GoodsCategoryCount> categories{};
    GoodsConstraint industrial_constraint = GoodsConstraint::None;
    GoodsConstraint commercial_constraint = GoodsConstraint::None;
    GoodsConstraint gateway_constraint = GoodsConstraint::None;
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
    double average_freight_accessibility = 0.0;
    double gateway_inbound_flow = 0.0;
    double gateway_outbound_flow = 0.0;
    double max_gateway_vc = 0.0;
    std::uint64_t freight_od_pairs = 0;
    std::uint64_t freight_route_searches = 0;
    std::uint64_t freight_candidate_pairs_evaluated = 0;
    std::uint64_t gateway_count = 0;
    std::uint64_t connected_gateways = 0;
    double internal_flow_conservation_residual = 0.0;
    double supply_capacity_residual = 0.0;
    double demand_accounting_residual = 0.0;
    double import_capacity_residual = 0.0;
    double export_capacity_residual = 0.0;
    double inventory_conservation_residual = 0.0;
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
    // Runtime-only, disjoint tick phases: preparation, internal allocation,
    // gateway allocation, accounting, transport, publication, construction, hash.
    [[nodiscard]] const std::array<double, 8>& tick_profile_ms() const noexcept { return tick_profile_ms_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept { return metrics_.state_hash; }
    [[nodiscard]] bool validate_invariants() const noexcept;
    // Ephemeral, shared gateway-1 capacity remaining AFTER ordinary goods allocation.
    // Caller dispatches once per goods tick and owns material/payment persistence.
    // Repeated queries do not reserve capacity; never sum the headroom per parcel.
    [[nodiscard]] double construction_import_headroom(
        std::uint64_t goods_tick, const RoadNetwork& network) const noexcept;
    [[nodiscard]] bool construction_gateway_reachable(
        std::uint64_t goods_tick, std::uint32_t chunk_index,
        const RoadNetwork& network, const ChunkAccessMapping& mapping) const noexcept;
    // One entry per PhysicalGoodsDemand, in the order passed to
    // set_physical_access. Only valid for this live goods update. All entries
    // share the single residual capacity returned above.
    [[nodiscard]] std::span<const std::uint8_t> construction_reachable_frontages(
        std::uint64_t goods_tick, const RoadNetwork& network) const noexcept;
    [[nodiscard]] GoodsFlowPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const GoodsFlowPersistentState& state, std::string* error = nullptr);

    bool add_gateway(GoodsGateway gateway);
    bool set_gateway_enabled(std::uint64_t id, bool enabled) noexcept;
    bool set_gateway_chunk(std::uint64_t id, std::uint32_t chunk_index) noexcept;
    bool set_gateway_capacity(std::uint64_t id, double import_capacity, double export_capacity) noexcept;
    void set_physical_access(std::vector<PhysicalGoodsGateway> gateways,
        std::vector<PhysicalGoodsDemand> demand);
    bool set_physical_weights(std::span<const PhysicalGoodsWeight> weights) noexcept;
    void clear_physical_access() noexcept;

    // Feeds bounded freight accessibility and logistics cost into the next economy tick.
    void apply_economy_feedback(economy::AggregateEconomy& economy) const;
    // Refresh display diagnostics when a delayed transport result publishes.
    // Inventory and shipment accounting remain owned by goods ticks.
    void refresh_transport_metrics(const AggregateTransportDemand& transport, const RoadNetwork& network);

    GoodsFlowMetrics tick(
        std::uint64_t tick,
        const world::ChunkWorld& world,
        const economy::AggregateEconomy& economy,
        land_use::GeneralizedLandUseSystem& land_use,
        AggregateTransportDemand& transport,
        RoadNetwork& network,
        const ChunkAccessMapping& mapping);

private:
    void invalidate_construction_supply() noexcept;
    // Derived only from a completed live goods update, never restored or hashed.
    bool construction_supply_valid_ = false;
    bool construction_reachability_cached_ = false;
    RoadNodeId construction_gateway_node_ = 0U;
    std::uint64_t construction_supply_tick_ = 0;
    std::uint64_t construction_network_revision_ = 0;
    std::uint64_t construction_cost_revision_ = 0;
    double construction_import_headroom_ = 0.0;
    std::vector<RoadNodeId> construction_access_nodes_;
    std::vector<bool> construction_reachable_chunks_;
    std::vector<std::uint8_t> construction_reachable_frontages_;
    bool physical_access_enabled_ = false;
    std::vector<PhysicalGoodsGateway> physical_gateways_;
    std::vector<PhysicalGoodsDemand> physical_demand_;
    struct PhysicalRoute {
        std::uint64_t id = 0;
        bool connected = false;
        std::vector<double> inbound;
        std::vector<double> outbound;
    };
    std::vector<PhysicalRoute> physical_routes_;
    bool physical_routes_valid_ = false;
    std::uint64_t physical_network_revision_ = 0;
    std::uint64_t physical_cost_revision_ = 0;
    GoodsFlowConfig config_{};
    std::vector<GoodsChunkState> chunks_;
    std::vector<GoodsGateway> gateways_;
    std::vector<FreightODFlow> last_freight_od_;
    GoodsFlowMetrics metrics_{};
    std::array<double, 8> tick_profile_ms_{};
    std::uint64_t last_update_tick_ = 0;
    bool has_update_tick_ = false;
    // Free-flow path costs are invariant while the compiled road topology and
    // cost/capacity revision are unchanged.  Keeping one tree per requested
    // origin avoids repeating the same whole-network Dijkstra searches every
    // goods cadence tick in large cities.  This is derived runtime state and is
    // intentionally excluded from persistence and authoritative hashes.
    std::unordered_map<RoadNodeId, std::vector<double>> freight_distance_cache_;
    std::uint64_t freight_cache_network_revision_ = 0U;
    std::uint64_t freight_cache_cost_capacity_revision_ = 0U;
};

} // namespace metroplex::transport

#pragma once

#include "engine/freight/logistics_system.h"
#include "engine/transport/multimodal_transport.h"
#include <unordered_map>

namespace metroplex::simulation {

// Reservation fractions of existing physical capacity. They create neither
// infrastructure nor municipal revenue and are safe to change while paused.
struct CityNetworkPolicy {
    double freight_road_allocation = 0.15;
    double freight_rail_allocation = 0.35;
};

struct CityNetworkPersistentState {
    CityNetworkPolicy policy{};
    freight::LogisticsPersistentState logistics;
    transport::MultimodalPersistentState multimodal;
    std::vector<double> rail_shares;
};

class CityNetworkSystems {
public:
    explicit CityNetworkSystems(std::size_t chunk_count);
    bool set_policy(CityNetworkPolicy policy) noexcept;
    // Derived from saved physical gateways, never a second economic ledger.
    void set_gateway_modes(std::vector<std::pair<std::uint64_t,freight::ConnectionMode>> modes) { gateway_modes_=std::move(modes); }
    [[nodiscard]] const CityNetworkPolicy& policy() const noexcept { return policy_; }
    // Run after RailNetwork::update_passenger_demand and before the normal
    // goods/road assignment. Returns false between the 120-tick updates.
    bool tick(std::uint64_t tick, const world::ChunkWorld& world,
        const economy::AggregateEconomy& economy, const rail::RailNetwork& rail,
        const transport::RoadNetwork& roads, const transport::ChunkAccessMapping& mapping,
        std::span<const transport::GoodsGateway> gateways, double road_congestion = 0.0);
    [[nodiscard]] std::span<const double> rail_shares() const noexcept { return rail_shares_; }
    // Merge with the goods system's already-published inputs once. These are
    // bottleneck signals; commodity forecasts never debit product goods stock
    // or post a second trade/cash transaction.
    void merge_logistics_inputs(std::span<land_use::LandUseLogisticsInput> inputs) const noexcept;
    [[nodiscard]] const freight::LogisticsSystem& logistics() const noexcept { return logistics_; }
    [[nodiscard]] const transport::MultimodalTransportSystem& multimodal() const noexcept { return multimodal_; }
    [[nodiscard]] bool validate_invariants() const noexcept;
    [[nodiscard]] CityNetworkPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const CityNetworkPersistentState& state, std::string* error = nullptr);

private:
    CityNetworkPolicy policy_{};
    freight::LogisticsSystem logistics_;
    transport::MultimodalTransportSystem multimodal_;
    std::vector<double> rail_shares_;
    // Derived shortest path trees are reused while the road graph is unchanged.
    std::unordered_map<transport::RoadNodeId, std::vector<double>> road_distances_;
    std::uint64_t road_revision_ = 0;
    std::uint64_t road_cost_revision_ = 0;
    std::uint64_t mapping_hash_ = 0;
    std::vector<std::pair<std::uint64_t,freight::ConnectionMode>> gateway_modes_;
};

} // namespace metroplex::simulation

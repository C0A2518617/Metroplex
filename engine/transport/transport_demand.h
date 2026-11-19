#pragma once

#include "engine/economy/aggregate_economy.h"
#include "engine/transport/congestion_assignment.h"
#include "engine/transport/mobility_demand.h"
#include "engine/transport/road_network.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace metroplex::transport {

enum class TransportRoadConstraint : std::uint8_t {
    None,
    Capacity,
    NetworkBottleneck,
    DisconnectedLink,
    HighDemandConcentration,
};

enum class TransportEmploymentConstraint : std::uint8_t {
    None,
    InsufficientNearbyJobs,
    DisconnectedNetwork,
    ExcessiveTravelTime,
    Congestion,
};

enum class TransportLaborConstraint : std::uint8_t {
    None,
    InsufficientWorkers,
    PoorTransportAccess,
    Congestion,
};

struct TransportDemandConfig {
    bool enabled = true;
    std::uint32_t update_period = 8;
    MobilityConfig mobility{};
    CongestionConfig congestion{};
    double accessibility_decay = 0.12;
    double unreachable_cost = 1.0e6;
    double accessibility_smoothing = 0.25;
    double commute_burden_smoothing = 0.25;
};

struct TransportChunkState {
    double resident_workers = 0.0;
    double local_jobs = 0.0;
    double inbound_commuters = 0.0;
    double outbound_commuters = 0.0;
    double net_commuter_flow = 0.0;
    double average_commute_cost = 0.0;
    double average_free_flow_cost = 0.0;
    double congestion_delay = 0.0;
    double employment_accessibility = 0.0;
    double commute_burden = 0.0;
    double congestion_exposure = 0.0;
    double unreachable_commute_demand = 0.0;
    double traffic_volume = 0.0;
    double freight_road_equivalent_volume = 0.0;
    double combined_traffic_volume = 0.0;
    double volume_capacity_ratio = 0.0;
    double worker_accessibility = 0.0;
    TransportRoadConstraint road_constraint = TransportRoadConstraint::None;
    TransportEmploymentConstraint employment_constraint = TransportEmploymentConstraint::None;
    TransportLaborConstraint labor_constraint = TransportLaborConstraint::None;
};

struct TransportDemandMetrics {
    bool updated = false;
    bool stable = true;
    std::uint64_t tick = 0;
    std::uint64_t total_commute_demand = 0;
    std::uint64_t assigned_commute_demand = 0;
    std::uint64_t unreachable_commute_demand = 0;
    std::uint64_t internal_commute_demand = 0;
    std::uint64_t inbound_commuters = 0;
    std::uint64_t outbound_commuters = 0;
    std::uint64_t od_pair_count = 0;
    std::uint64_t unique_origins = 0;
    std::uint64_t candidate_pairs_evaluated = 0;
    std::uint64_t path_searches = 0;
    std::uint64_t freight_od_pairs = 0;
    double average_commute_cost = 0.0;
    double average_free_flow_cost = 0.0;
    double congestion_delay = 0.0;
    double passenger_conservation_residual = 0.0;
    double job_capacity_residual = 0.0;
    double max_volume_capacity_ratio = 0.0;
    double average_network_volume_capacity_ratio = 0.0;
    std::uint64_t congested_edges = 0;
    std::uint64_t severely_congested_edges = 0;
    std::uint64_t disconnected_population = 0;
    std::uint64_t disconnected_jobs = 0;
    double average_job_accessibility = 0.0;
    double average_worker_accessibility = 0.0;
    double network_travel_cost = 0.0;
    std::uint64_t accessibility_destination_evaluations = 0;
    double total_freight_road_equivalent_volume = 0.0;
    double generation_ms = 0.0;
    double assignment_ms = 0.0;
    double accessibility_ms = 0.0;
    std::uint64_t state_hash = 0;
};

struct TransportDemandPersistentState {
    TransportDemandConfig config{};
    std::vector<TransportChunkState> chunks;
    std::vector<PassengerODFlow> last_commute_od;
    TransportDemandMetrics metrics{};
    std::uint64_t last_update_tick = 0;
    bool has_update_tick = false;
};

struct AsyncTransportMetrics {
    std::uint64_t submitted = 0, completed = 0, discarded = 0, coalesced = 0;
    std::uint64_t input_tick = 0, published_tick = 0, max_age_ticks = 0;
    double snapshot_ms = 0.0, solve_ms = 0.0, publish_ms = 0.0;
    bool pending = false;
};

class AggregateTransportDemand {
public:
    explicit AggregateTransportDemand(std::size_t chunk_count, TransportDemandConfig config = {});

    [[nodiscard]] const TransportDemandConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::span<const TransportChunkState> chunks() const noexcept { return chunks_; }
    [[nodiscard]] std::span<const PassengerODFlow> last_commute_od() const noexcept { return last_commute_od_; }
    [[nodiscard]] const TransportDemandMetrics& metrics() const noexcept { return metrics_; }
    // Async publication is a one-tick pulse; consumers still have the last
    // committed result between pulses. Retain synchronous availability behavior.
    [[nodiscard]] bool feedback_available() const noexcept {
        return metrics_.updated || (has_update_tick_ && metrics_.stable);
    }
    [[nodiscard]] const CongestionMetrics& congestion_metrics() const noexcept {
        return async_congestion_valid_ ? async_congestion_metrics_ : congestion_assignment_.metrics();
    }
    // Runtime-only execution policy. Saves contain only the last published
    // authoritative result. Owner polls at simulation boundaries; never waits.
    void set_async_enabled(bool enabled, std::uint32_t publication_delay_ticks = 1U);
    [[nodiscard]] std::uint32_t async_publication_delay_ticks() const noexcept {
        return async_publication_delay_ticks_;
    }
    [[nodiscard]] bool async_enabled() const noexcept { return async_enabled_; }
    [[nodiscard]] const AsyncTransportMetrics& async_metrics() const noexcept { return async_metrics_; }
    // Publish at input tick + the fixed runtime delay, never on worker timing.
    // The owner can advance through that overlap window using committed rates.
    // Only a missed deadline yields simulation work, not rendering or input.
    [[nodiscard]] bool can_advance_async(std::uint64_t tick) const;
    bool poll_async(RoadNetwork& network, std::uint64_t tick);
    void invalidate_async();
    [[nodiscard]] std::uint64_t state_hash() const noexcept { return metrics_.state_hash; }
    [[nodiscard]] bool validate_invariants() const noexcept;
    [[nodiscard]] TransportDemandPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const TransportDemandPersistentState& state, std::string* error = nullptr);

    // Applies the latest bounded transport accessibility to the next economy tick.
    void apply_economy_feedback(economy::AggregateEconomy& economy) const;

    TransportDemandMetrics tick(
        std::uint64_t tick,
        const world::ChunkWorld& world,
        const economy::AggregateEconomy& economy,
        RoadNetwork& network,
        const ChunkAccessMapping& mapping);

    TransportDemandMetrics tick(
        std::uint64_t tick,
        const world::ChunkWorld& world,
        const economy::AggregateEconomy& economy,
        RoadNetwork& network,
        const ChunkAccessMapping& mapping,
        std::span<const FreightODFlow> freight);

public:
    void set_rail_shares(std::span<const double> shares) { rail_shares_.assign(shares.begin(), shares.end()); }
private:
    struct AsyncState;
    std::shared_ptr<AsyncState> async_state_;
    AsyncTransportMetrics async_metrics_{};
    CongestionMetrics async_congestion_metrics_{};
    bool async_enabled_ = false;
    std::uint32_t async_publication_delay_ticks_ = 1U;
    bool async_congestion_valid_ = false;
    bool async_refresh_required_ = false;
    void enqueue_async(std::uint64_t tick, const world::ChunkWorld& world,
        const economy::AggregateEconomy& economy, const RoadNetwork& network,
        const ChunkAccessMapping& mapping, std::span<const FreightODFlow> freight);
    void launch_async();
    std::vector<double> rail_shares_;
    struct AccessibilityTreeWorkspace {
        RoadNodeId node = 0U;
        std::vector<double> congested;
        std::vector<double> free_flow;
        bool needs_free_flow = false;
    };

    TransportDemandConfig config_{};
    std::shared_ptr<jobs::JobSystem> job_system_;
    AggregateCongestionAssignment congestion_assignment_;
    std::vector<RoadNodeId> accessibility_mapping_nodes_;
    std::vector<AccessibilityTreeWorkspace> accessibility_trees_;
    std::vector<std::size_t> accessibility_tree_index_by_node_;
    std::uint64_t free_flow_cache_network_revision_ = 0U;
    std::uint64_t free_flow_cache_cost_revision_ = 0U;
    std::vector<TransportChunkState> chunks_;
    std::vector<PassengerODFlow> last_commute_od_;
    TransportDemandMetrics metrics_{};
    std::uint64_t last_update_tick_ = 0;
    bool has_update_tick_ = false;
};

} // namespace metroplex::transport

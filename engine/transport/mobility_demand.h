#pragma once

#include "engine/economy/aggregate_economy.h"
#include "engine/world/chunk_world.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace metroplex::transport {

using ChunkIndex = std::uint32_t;

struct PassengerODFlow {
    ChunkIndex origin = 0;
    ChunkIndex destination = 0;
    double quantity = 0.0;
    double distance = 0.0;
};

struct FreightODFlow {
    ChunkIndex origin = 0;
    ChunkIndex destination = 0;
    economy::Sector sector = economy::Sector::Food;
    double quantity = 0.0;
    double distance = 0.0;
};

struct PassengerOD {
    std::vector<PassengerODFlow> commuting;
};

struct FreightOD {
    std::vector<FreightODFlow> trade;
};

enum class MobilityShockKind : std::uint8_t {
    None,
    Employment,
    Population,
    Trade,
};

struct MobilityShock {
    MobilityShockKind kind = MobilityShockKind::None;
    ChunkIndex chunk_index = 0;
    std::uint64_t first_tick = 0;
    std::uint64_t last_tick = 0;
    double multiplier = 1.0;
};

struct MobilityConfig {
    std::uint32_t candidate_radius = 4;
    std::uint32_t top_k_destinations = 8;
    std::uint32_t major_center_count = 16;
    std::uint32_t refresh_period = 1;
    std::uint32_t flow_interval_ticks = 1;
    double local_assignment_ratio = 0.70;
    double distance_decay = 1.0;
    double minimum_flow = 1.0e-9;
    bool include_major_centers = true;
};

struct MobilityMetrics {
    std::uint64_t tick = 0;
    std::uint64_t generation_count = 0;
    bool refreshed = false;
    std::uint64_t population = 0;
    double employed_population = 0.0;
    double job_capacity = 0.0;
    double local_worker_volume = 0.0;
    double cross_chunk_commuters = 0.0;
    double commuter_volume = 0.0;
    double unmatched_workers = 0.0;
    double unfilled_jobs = 0.0;
    double passenger_conservation_residual = 0.0;
    double destination_capacity_residual = 0.0;
    std::size_t passenger_od_pairs = 0;
    double mean_commute_distance = 0.0;
    double p90_commute_distance = 0.0;
    double maximum_commute_distance = 0.0;
    std::uint64_t candidate_pairs_evaluated = 0;
    double dropped_passenger_quantity = 0.0;
    double economic_trade_volume = 0.0;
    double freight_volume = 0.0;
    double freight_unmatched = 0.0;
    double freight_conservation_residual = 0.0;
    std::size_t freight_od_pairs = 0;
    double mean_freight_distance = 0.0;
    double largest_freight_flow = 0.0;
    std::uint64_t freight_matching_pairs_evaluated = 0;
    double dropped_freight_quantity = 0.0;
    double generation_ms = 0.0;
    double candidate_generation_ms = 0.0;
    double candidate_scoring_ms = 0.0;
    double normalization_ms = 0.0;
    double merging_ms = 0.0;
    double generation_ms_per_tick = 0.0;
    std::size_t passenger_memory_bytes = 0;
    std::size_t freight_memory_bytes = 0;
    std::size_t candidate_index_memory_bytes = 0;
    std::uint64_t state_hash = 0;
};

class AggregateMobilityDemand {
public:
    explicit AggregateMobilityDemand(MobilityConfig config = {}, std::uint32_t region_columns = 0);

    [[nodiscard]] const MobilityConfig& config() const noexcept { return config_; }
    [[nodiscard]] const PassengerOD& passenger_od() const noexcept { return passenger_; }
    [[nodiscard]] const FreightOD& freight_od() const noexcept { return freight_; }
    [[nodiscard]] const MobilityMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept { return metrics_.state_hash; }
    [[nodiscard]] bool validate_invariants() const noexcept;

    // Returns true when the flow-per-interval state was regenerated at this tick.
    bool generate(
        const world::ChunkWorld& world,
        const economy::AggregateEconomy& economy,
        std::uint64_t tick,
        const MobilityShock& shock = {});

private:
    [[nodiscard]] world::ChunkCoord region_coordinate(const world::ChunkWorld& world, ChunkIndex index) const noexcept;
    [[nodiscard]] bool shock_active(const MobilityShock& shock, std::uint64_t tick) const noexcept;
    [[nodiscard]] double shock_multiplier(
        const MobilityShock& shock,
        std::uint64_t tick,
        ChunkIndex chunk_index) const noexcept;
    [[nodiscard]] std::vector<ChunkIndex> build_candidates(
        const world::ChunkWorld& world,
        ChunkIndex origin,
        const std::vector<ChunkIndex>& major_centers) const;
    void generate_passenger(
        const world::ChunkWorld& world,
        const economy::AggregateEconomy& economy,
        std::uint64_t tick,
        const MobilityShock& shock);
    void generate_freight(
        const world::ChunkWorld& world,
        const economy::AggregateEconomy& economy,
        std::uint64_t tick,
        const MobilityShock& shock);
    void recompute_metrics(const world::ChunkWorld& world);

    MobilityConfig config_{};
    std::uint32_t region_columns_ = 0;
    PassengerOD passenger_{};
    FreightOD freight_{};
    MobilityMetrics metrics_{};
    bool generated_ = false;
};

} // namespace metroplex::transport

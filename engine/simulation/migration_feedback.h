#pragma once

#include "engine/economy/aggregate_economy.h"
#include "engine/world/chunk_world.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace metroplex::simulation {

struct MigrationAttractivenessConfig {
    bool enabled = false;
    std::uint32_t update_period = 32;
    std::uint32_t candidate_radius = 4;
    std::uint32_t maximum_destinations = 4;
    std::uint32_t global_candidates = 8;
    double employment_weight = 0.45;
    double income_weight = 0.30;
    double infrastructure_weight = 0.25;
    double smoothing_rate = 0.12;
    double recovery_rate = 0.08;
    double degradation_rate = 0.16;
    double hysteresis_threshold = 0.015;
    double migration_threshold = 0.08;
    double maximum_outbound_fraction = 0.01;
    double maximum_inbound_fraction = 0.04;
    double working_capacity_fraction = 0.10;
    double distance_decay = 0.20;
};

struct MigrationChunkState {
    double raw_attractiveness = 0.5;
    double smoothed_attractiveness = 0.5;
};

struct MigrationTickMetrics {
    bool updated = false;
    bool population_conserved = true;
    std::uint64_t chunks_scored = 0;
    std::uint64_t candidate_pairs_evaluated = 0;
    std::uint64_t flows_generated = 0;
    std::uint64_t desired_population = 0;
    std::uint64_t realized_population = 0;
    std::uint64_t housing_blocked_population = 0;
    std::uint64_t outbound_population = 0;
    std::uint64_t inbound_population = 0;
    std::uint64_t bidirectional_churn = 0;
    double generation_ms = 0.0;
    double application_ms = 0.0;
};

struct MigrationAttractivenessPersistentState {
    MigrationAttractivenessConfig config{};
    std::vector<MigrationChunkState> states;
    std::vector<world::PopulationMigrationFlow> last_flows;
    std::vector<std::uint64_t> last_destination_desired;
    std::vector<std::uint64_t> last_destination_realized;
    std::vector<std::uint64_t> last_destination_housing_blocked;
    MigrationTickMetrics last_metrics{};
};

class MigrationAttractivenessSystem {
public:
    explicit MigrationAttractivenessSystem(std::size_t chunk_count, MigrationAttractivenessConfig config = {});

    [[nodiscard]] const MigrationAttractivenessConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::span<const MigrationChunkState> states() const noexcept { return states_; }
    [[nodiscard]] std::span<const world::PopulationMigrationFlow> last_flows() const noexcept { return last_flows_; }
    [[nodiscard]] std::span<const std::uint64_t> last_destination_desired() const noexcept { return last_destination_desired_; }
    [[nodiscard]] std::span<const std::uint64_t> last_destination_realized() const noexcept { return last_destination_realized_; }
    [[nodiscard]] std::span<const std::uint64_t> last_destination_housing_blocked() const noexcept { return last_destination_housing_blocked_; }
    [[nodiscard]] const MigrationTickMetrics& last_metrics() const noexcept { return last_metrics_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept;
    [[nodiscard]] MigrationAttractivenessPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const MigrationAttractivenessPersistentState& state, std::string* error = nullptr);

    MigrationTickMetrics tick(
        std::uint64_t tick,
        world::ChunkWorld& world,
        const economy::AggregateEconomy& economy);

    MigrationTickMetrics tick(
        std::uint64_t tick,
        world::ChunkWorld& world,
        const economy::AggregateEconomy& economy,
        std::span<const std::uint64_t> housing_capacity_people);

private:
    [[nodiscard]] double score_chunk(
        std::size_t index,
        const world::ChunkWorld& world,
        const economy::AggregateEconomy& economy,
        double mean_income) const noexcept;

    MigrationAttractivenessConfig config_{};
    std::vector<MigrationChunkState> states_;
    std::vector<world::PopulationMigrationFlow> last_flows_;
    std::vector<std::uint64_t> last_destination_desired_;
    std::vector<std::uint64_t> last_destination_realized_;
    std::vector<std::uint64_t> last_destination_housing_blocked_;
    MigrationTickMetrics last_metrics_{};
};

} // namespace metroplex::simulation

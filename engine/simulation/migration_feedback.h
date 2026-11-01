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
    double external_in_migration_rate = 0.0;
    double external_out_migration_rate = 0.0;
    double external_attractiveness_threshold = 0.08;
    double relocation_rate = 0.10;
    double commute_burden_weight = 0.15;
    double housing_affordability_weight = 0.20;
    double housing_vacancy_weight = 0.20;
    double civic_outcome_weight = 0.10;
    double land_value_weight = 0.10;
};

// Ordinary Standard-mode migration policy shared by the product executable,
// acceptance probes, and integration regressions. External rates are fractions
// per decision interval, not per 20 Hz simulation tick. Twelve decisions per
// city month keep internal moves and both regional directions on one explicit
// city-time cadence while the empty-city bootstrap remains available.
[[nodiscard]] MigrationAttractivenessConfig
standard_city_migration_config() noexcept;

struct MigrationResidentialInput {
    world::ChunkCoord chunk{};
    double housing_affordability = 0.5;
    double housing_vacancy = 0.5;
    double residential_capacity = 0.0;
    double residential_land_value = 0.5;
    double employment_accessibility = 0.5;
    double commute_burden = 0.5;
    double civic_outcome = 0.5;
    double local_economic_condition = 0.5;
};

struct MigrationChunkState {
    double raw_attractiveness = 0.5;
    double smoothed_attractiveness = 0.5;
    double desired_in_migration = 0.0;
    double desired_out_migration = 0.0;
    double realized_in_migration = 0.0;
    double realized_out_migration = 0.0;
    double blocked_in_migration = 0.0;
    double net_migration = 0.0;
    double housing_constraint = 0.0;
    double employment_accessibility = 0.5;
    double jobs_to_housing_ratio = 0.0;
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
    std::uint64_t external_in_population = 0;
    std::uint64_t external_out_population = 0;
    std::uint64_t external_in_blocked_population = 0;
    double external_market_attractiveness = 0.0;
    double external_expected_arrivals = 0.0;
    std::uint64_t internal_same_region_population = 0;
    std::uint64_t internal_cross_region_population = 0;
    double total_distance_proxy = 0.0;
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
    std::vector<MigrationResidentialInput> residential_inputs;
    bool has_residential_inputs = false;
    MigrationTickMetrics last_metrics{};
    double external_in_carry = 0.0;
    std::vector<double> external_out_carries;
    std::uint64_t regional_population = 1'000'000U;
};

class MigrationAttractivenessSystem {
public:
    explicit MigrationAttractivenessSystem(std::size_t chunk_count, MigrationAttractivenessConfig config = {});

    [[nodiscard]] const MigrationAttractivenessConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::span<const MigrationChunkState> states() const noexcept { return states_; }
    [[nodiscard]] std::span<const world::PopulationMigrationFlow> last_flows() const noexcept { return last_flows_; }
    // Housing consumes the most recent completed decision on every simulation
    // tick. These destination vectors persist across cadence-idle ticks and are
    // replaced by the next decision; disabled or invalid updates clear them.
    [[nodiscard]] std::span<const std::uint64_t> last_destination_desired() const noexcept { return last_destination_desired_; }
    [[nodiscard]] std::span<const std::uint64_t> last_destination_realized() const noexcept { return last_destination_realized_; }
    [[nodiscard]] std::span<const std::uint64_t> last_destination_housing_blocked() const noexcept { return last_destination_housing_blocked_; }
    [[nodiscard]] std::span<const MigrationResidentialInput> residential_inputs() const noexcept { return residential_inputs_; }
    [[nodiscard]] const MigrationTickMetrics& last_metrics() const noexcept { return last_metrics_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept;
    [[nodiscard]] MigrationAttractivenessPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const MigrationAttractivenessPersistentState& state, std::string* error = nullptr);
    void set_residential_inputs(std::span<const MigrationResidentialInput> inputs);
    // Derived from the committed external transport network before each tick.
    void set_external_access(bool connected) noexcept { external_access_ = connected; }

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
    std::vector<MigrationResidentialInput> residential_inputs_;
    bool has_residential_inputs_ = false;
    bool external_access_ = true;
    MigrationTickMetrics last_metrics_{};
    double external_in_carry_ = 0.0;
    std::vector<double> external_out_carries_;
    std::uint64_t regional_population_ = 1'000'000U;
};

} // namespace metroplex::simulation

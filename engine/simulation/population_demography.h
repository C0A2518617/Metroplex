#pragma once

#include "engine/world/chunk_world.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace metroplex::simulation {

// These are bounded gameplay rates per city month, not real-world estimates.
// Mortality is age-specific and is scaled by the existing health outcome.
struct PopulationDemographyConfig {
    bool enabled = true;
    std::uint32_t ticks_per_month = 2400U;
    double births_per_working_age_resident = 0.0025;
    double child_death_rate = 0.00008;
    double working_age_death_rate = 0.00025;
    double senior_death_rate = 0.004;
};

struct PopulationDemographyCarry {
    // Births, child deaths, working-age deaths, senior deaths. Only fractional
    // remainders persist; housing-blocked births never become a future backlog.
    std::array<double, 4> fractions{};
    // Annual age cohorts, retained across saves. Existing aggregate-only saves
    // are initialized once with a uniform distribution within each age band.
    std::array<std::uint64_t, 101> ages{};
    bool ages_initialized = false;
};

struct PopulationMonthFlow {
    std::uint64_t month_index = 0U;
    std::uint64_t population_before = 0U;
    std::uint64_t population_after = 0U;
    std::uint64_t births = 0U;
    std::uint64_t deaths = 0U;
    std::uint64_t in_migration = 0U;
    std::uint64_t out_migration = 0U;
    std::uint64_t housing_blocked_births = 0U;
    bool reconciled = true;
    // False for the partial month when adopting an old save or a debug reset.
    bool fully_tracked = true;
};

[[nodiscard]] bool population_flow_reconciles(const PopulationMonthFlow& flow) noexcept;

// Convert completed dwelling units to an absolute people capacity. Migration's
// receiving-capacity vector is only spare room and must not be used here.
[[nodiscard]] std::vector<std::uint64_t> completed_housing_population_capacity(
    std::span<const std::uint64_t> completed_dwelling_units, double residents_per_unit);
[[nodiscard]] std::vector<std::uint64_t> completed_housing_population_capacity(
    std::span<const double> completed_dwelling_units, double residents_per_unit);

struct PopulationDemographyPersistentState {
    PopulationDemographyConfig config{};
    std::vector<PopulationDemographyCarry> carries;
    bool initialized = false;
    std::uint64_t last_tick = 0U;
    std::uint64_t last_demography_tick = 0U;
    PopulationMonthFlow current{};
    bool has_completed_month = false;
    PopulationMonthFlow completed{};
};

struct PopulationDemographyTickMetrics {
    bool valid = false;
    bool updated = false;
    bool month_completed = false;
    std::uint64_t births = 0U;
    std::uint64_t deaths = 0U;
    std::uint64_t housing_blocked_births = 0U;
};

// Owns natural changes and flow accounting only. Migration remains owned by
// MigrationAttractivenessSystem; its *applied* external counts are supplied once
// after that system ticks. Internal moves never enter the city flow ledger.
class PopulationDemographySystem {
public:
    explicit PopulationDemographySystem(std::size_t chunk_count,
        PopulationDemographyConfig config = {});

    void reset(std::uint64_t tick, std::uint64_t population) noexcept;
    // Call before any population-changing work in this simulation tick.
    bool begin_tick(std::uint64_t tick, std::uint64_t population_before) noexcept;
    // Call after migration. Receiving capacity is the absolute completed-home
    // people capacity, not the remaining vacancy. Empty health input is neutral.
    // other_deaths is only for separately applied, authoritative casualties.
    PopulationDemographyTickMetrics tick(std::uint64_t tick,
        world::ChunkWorld& world,
        std::span<const std::uint64_t> housing_capacity_people,
        std::span<const double> health_outcomes,
        std::uint64_t external_in_population = 0U,
        std::uint64_t external_out_population = 0U,
        std::uint64_t other_deaths = 0U);

    [[nodiscard]] const PopulationDemographyConfig& config() const noexcept { return state_.config; }
    [[nodiscard]] const PopulationMonthFlow& current_month() const noexcept { return state_.current; }
    [[nodiscard]] bool has_completed_month() const noexcept { return state_.has_completed_month; }
    [[nodiscard]] const PopulationMonthFlow& last_completed_month() const noexcept { return state_.completed; }
    [[nodiscard]] PopulationDemographyPersistentState capture_persistent_state() const { return state_; }
    bool restore_persistent_state(const PopulationDemographyPersistentState& state,
        std::size_t chunk_count, std::string* error = nullptr);
    [[nodiscard]] std::uint64_t state_hash() const noexcept;

private:
    PopulationDemographyPersistentState state_{};
    bool pending_ = false;
    std::uint64_t pending_tick_ = 0U;
};

} // namespace metroplex::simulation

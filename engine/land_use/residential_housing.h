#pragma once

#include "engine/economy/aggregate_economy.h"
#include "engine/simulation/migration_feedback.h"
#include "engine/world/chunk_world.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace metroplex::land_use {

// ResidentialHousingSystem and ParcelBuildingSystem both store dwelling
// units. Migration consumes people, so only the migration boundary converts
// completed dwellings to resident capacity. A shape mismatch returns one zero
// per world chunk: an empty vector means "unconstrained" to migration and
// would fail open when parcel publication is temporarily out of sync.
[[nodiscard]] std::vector<std::uint64_t> cap_receiving_capacity_to_completed_housing(
    std::span<const std::uint64_t> estimated_people,
    std::span<const std::uint64_t> completed_dwelling_units,
    const world::ChunkWorld& world,
    double residents_per_unit = 3.0);
// Kept as the explicit synchronization boundary: completed parcel capacity is
// already expressed in dwelling units and must not be divided a second time.
[[nodiscard]] std::vector<std::uint64_t> completed_housing_dwelling_units(
    std::span<const std::uint64_t> completed_dwelling_units,
    double residents_per_unit);

enum class DensityClass : std::uint8_t {
    Low,
    Medium,
    High,
};

struct HousingSuitabilityInput {
    double terrain_suitability = 1.0;
    double road_access = 1.0;
    double utility_service = 1.0;
};

struct ResidentialHousingConfig {
    bool enabled = true;
    std::uint32_t update_period = 32;
    double initial_capacity_per_household = 1.15;
    std::uint64_t base_capacity_per_chunk = 256;
    double maximum_capacity_per_household = 3.0;
    double density_capacity_multiplier_low = 0.75;
    double density_capacity_multiplier_medium = 1.50;
    double density_capacity_multiplier_high = 3.00;
    double residents_per_unit = 3.0;
    double development_pressure_smoothing = 0.20;
    double development_threshold = 0.60;
    double development_rate = 0.04;
    std::uint64_t maximum_development_units_per_update = 128;
    std::uint32_t construction_duration_ticks = 8;
    std::uint64_t maximum_construction_units_per_update = 64;
    double initial_price_index = 1.0;
    double initial_rent_index = 1.0;
    double price_smoothing = 0.12;
    double rent_smoothing = 0.10;
    double price_demand_sensitivity = 0.55;
    double price_land_value_sensitivity = 0.35;
    double price_accessibility_sensitivity = 0.20;
    double affordability_income_reference = 1.0;
    double demand_realization_floor = 0.25;
    double demand_realization_rate = 0.20;
    bool allow_overcrowding = true;
};

struct HousingMarketInput {
    double residential_land_value = 0.5;
    double accessibility = 0.5;
    double civic_outcome = 0.5;
    double property_tax_burden = 0.0;
    double water_service_reliability = 1.0;
    double sewage_service_reliability = 1.0;
};

struct HousingConstructionBatch {
    std::uint64_t units = 0;
    std::uint64_t completion_tick = 0;
};

struct HousingChunkState {
    std::uint64_t residential_capacity = 0;
    // Occupied physical units; excess household need remains in potential demand.
    std::uint64_t occupied_units = 0;
    std::uint64_t vacant_units = 0;
    std::uint64_t max_developable_capacity = 0;
    double residential_demand = 0.0;
    double potential_housing_demand = 0.0;
    double demand_realization = 0.0;
    double housing_price_index = 1.0;
    double rent_index = 1.0;
    double affordability = 1.0;
    double potential_development_pressure = 0.0;
    double realized_development_pressure = 0.0;
    double blocked_development_pressure = 0.0;
    double blocked_by_water = 0.0;
    double blocked_by_sewage = 0.0;
    double development_pressure = 0.0;
    std::uint64_t housing_under_construction = 0;
    std::uint64_t construction_started_units = 0;
    std::uint64_t construction_completed_units = 0;
    double developed_fraction = 0.0;
    double suitability = 1.0;
    DensityClass density_class = DensityClass::Low;
    std::uint64_t development_update_count = 0;
};

struct HousingDebugColor {
    double red = 0.0;
    double green = 0.0;
    double blue = 0.0;
};

struct HousingTickMetrics {
    bool updated = false;
    std::uint64_t chunks_processed = 0;
    std::uint64_t capacity_growth = 0;
    // Occupied physical units; excess household need remains in potential demand.
    std::uint64_t occupied_units = 0;
    std::uint64_t vacant_units = 0;
    std::uint64_t housing_blocked_population = 0;
    double maximum_development_pressure = 0.0;
};

struct ResidentialHousingPersistentState {
    ResidentialHousingConfig config{};
    std::vector<HousingChunkState> states;
    std::vector<HousingSuitabilityInput> suitability_inputs;
    std::vector<std::uint64_t> receiving_capacity_people;
    std::vector<std::uint64_t> last_desired_inbound;
    std::vector<std::uint64_t> last_housing_blocked_inbound;
    std::vector<HousingMarketInput> market_inputs;
    std::vector<std::vector<HousingConstructionBatch>> construction_batches;
    std::uint64_t last_update_tick = 0;
    bool has_update_tick = false;
};

class ResidentialHousingSystem {
public:
    explicit ResidentialHousingSystem(
        const world::ChunkWorld& world,
        ResidentialHousingConfig config = {});

    [[nodiscard]] const ResidentialHousingConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::span<const HousingChunkState> chunks() const noexcept { return states_; }
    [[nodiscard]] std::span<HousingChunkState> chunks() noexcept { return states_; }
    // Remaining resident places in published integer dwelling capacity. This
    // includes unused places inside a partially occupied household dwelling.
    [[nodiscard]] std::span<const std::uint64_t> receiving_capacity_people() const noexcept { return receiving_capacity_people_; }
    [[nodiscard]] std::span<const HousingMarketInput> market_inputs() const noexcept { return market_inputs_; }
    [[nodiscard]] std::size_t bytes_per_chunk() const noexcept { return sizeof(HousingChunkState) + sizeof(HousingMarketInput); }
    [[nodiscard]] std::size_t state_bytes() const noexcept {
        std::size_t bytes = states_.capacity() * sizeof(HousingChunkState) + market_inputs_.capacity() * sizeof(HousingMarketInput);
        for (const auto& batches : construction_batches_) bytes += batches.capacity() * sizeof(HousingConstructionBatch);
        return bytes;
    }
    [[nodiscard]] std::uint64_t state_hash() const noexcept;
    [[nodiscard]] bool validate_invariants() const noexcept;
    [[nodiscard]] ResidentialHousingPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const ResidentialHousingPersistentState& state, std::string* error = nullptr);

    void set_suitability_inputs(std::span<const HousingSuitabilityInput> inputs);
    void set_market_inputs(std::span<const HousingMarketInput> inputs);
    bool set_residential_capacity(std::size_t chunk_index, std::uint64_t capacity);
    // Equivalent to setting each chunk in order, with one receiving-capacity pass.
    bool set_residential_capacities(std::span<const std::uint64_t> capacities);
    bool set_density_class(std::size_t chunk_index, DensityClass density);

    HousingTickMetrics update(
        std::uint64_t tick,
        const economy::AggregateEconomy& economy,
        std::span<const simulation::MigrationChunkState> attractiveness = {},
        std::span<const std::uint64_t> desired_inbound = {},
        std::span<const std::uint64_t> housing_blocked_inbound = {});
    HousingTickMetrics update(
        std::uint64_t tick,
        const economy::AggregateEconomy& economy,
        std::span<const simulation::MigrationChunkState> attractiveness,
        std::span<const std::uint64_t> desired_inbound,
        std::span<const std::uint64_t> housing_blocked_inbound,
        std::span<const double> development_permissions);

    void sync_after_migration() noexcept;
    [[nodiscard]] HousingDebugColor debug_color(std::size_t chunk_index) const noexcept;

private:
    [[nodiscard]] double density_multiplier(DensityClass density) const noexcept;
    [[nodiscard]] std::uint64_t calculate_max_capacity(
        std::size_t chunk_index,
        std::uint64_t households,
        double suitability) const noexcept;
    void refresh_chunk(std::size_t chunk_index) noexcept;
    void assign_residential_capacity(std::size_t chunk_index, std::uint64_t capacity) noexcept;
    void refresh_receiving_capacity() noexcept;

    const world::ChunkWorld& world_;
    ResidentialHousingConfig config_{};
    std::vector<HousingChunkState> states_;
    std::vector<HousingSuitabilityInput> suitability_inputs_;
    std::vector<std::uint64_t> receiving_capacity_people_;
    std::vector<std::uint64_t> last_desired_inbound_;
    std::vector<std::uint64_t> last_housing_blocked_inbound_;
    std::vector<HousingMarketInput> market_inputs_;
    std::vector<std::vector<HousingConstructionBatch>> construction_batches_;
    std::uint64_t last_update_tick_ = 0;
    bool has_update_tick_ = false;
};

} // namespace metroplex::land_use

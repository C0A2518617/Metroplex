#pragma once

#include "engine/economy/aggregate_economy.h"
#include "engine/land_use/residential_housing.h"
#include "engine/world/chunk_world.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace metroplex::land_use {

class ZoningSystem;
struct ZoningChunkPolicy;
class LandValueSystem;

enum class LandUseComponent : std::uint8_t {
    Residential = 0,
    Commercial = 1,
    Industrial = 2,
    Civic = 3,
    Office = 4,
};

inline constexpr std::size_t LandUseComponentCount = 5;
using LandUseShares = std::array<double, LandUseComponentCount>;

struct LandUseComposition {
    LandUseShares shares{0.0, 0.0, 0.0, 0.0, 0.0};

    [[nodiscard]] double& operator[](LandUseComponent component) noexcept { return shares[static_cast<std::size_t>(component)]; }
    [[nodiscard]] double operator[](LandUseComponent component) const noexcept { return shares[static_cast<std::size_t>(component)]; }
    [[nodiscard]] double total() const noexcept;
    [[nodiscard]] double undeveloped() const noexcept;
    [[nodiscard]] bool is_mixed(double minimum_share = 0.10) const noexcept;
    void normalize(double maximum_total = 1.0) noexcept;
};

struct LandUseSuitabilityInput {
    double terrain_suitability = 1.0;
    double road_access = 1.0;
    double structural_exclusion = 0.0;
};

struct LandUseLogisticsInput {
    double industrial_logistics_accessibility = 1.0;
    double commercial_goods_accessibility = 1.0;
    double freight_cost_modifier = 1.0;
    double commercial_tax_burden = 0.0;
    double industrial_tax_burden = 0.0;
    double office_tax_burden = 0.0;
    double commercial_water_reliability = 1.0;
    double commercial_sewage_reliability = 1.0;
    double industrial_water_reliability = 1.0;
    double industrial_sewage_reliability = 1.0;
    double office_water_reliability = 1.0;
    double office_sewage_reliability = 1.0;
    double office_accessibility = 1.0;
};

struct GeneralizedLandUseConfig {
    bool enabled = true;
    std::uint32_t update_period = 32;
    std::uint64_t base_non_residential_capacity_per_chunk = 192;
    double max_developable_fraction = 0.90;
    double development_rate = 0.08;
    double conversion_rate = 0.025;
    double redevelopment_hysteresis = 0.04;
    double redevelopment_transition_cost = 0.35;
    double pressure_smoothing = 0.20;
    double pressure_threshold = 0.15;
    double civic_reserve_share = 0.05;
    double residential_weight = 1.0;
    double commercial_weight = 1.0;
    double industrial_weight = 1.0;
    double office_weight = 0.90;
    double civic_weight = 0.35;
    double land_value_density_rate = 0.05;
    double commercial_space_per_job = 1.0;
    double industrial_space_per_job = 1.25;
    double office_space_per_job = 1.40;
    double property_demand_employment_factor = 0.20;
    double property_rent_smoothing = 0.10;
    double property_rent_demand_sensitivity = 0.60;
    double property_rent_land_value_sensitivity = 0.25;
    double property_rent_accessibility_sensitivity = 0.15;
    double property_affordability_floor = 0.20;
    double property_development_threshold = 0.25;
    double property_development_rate = 0.08;
    double maximum_property_capacity_per_update = 128.0;
    std::uint32_t property_construction_duration_ticks = 8;
    double commercial_density_multiplier = 1.0;
    double industrial_density_multiplier = 1.0;
    double office_density_multiplier = 1.25;
    std::uint64_t seed = 0x4D4554524F504C58ULL;
};

struct PropertyMarketState {
    double floor_space = 0.0;
    double occupied_space = 0.0;
    double vacant_space = 0.0;
    double desired_employment = 0.0;
    double realized_employment = 0.0;
    double property_demand = 0.0;
    double unmet_property_demand = 0.0;
    double rent_index = 1.0;
    double occupancy_feasibility = 1.0;
    double potential_development_pressure = 0.0;
    double realized_development_pressure = 0.0;
    double blocked_development_pressure = 0.0;
    double blocked_by_water = 0.0;
    double blocked_by_sewage = 0.0;
    double under_construction = 0.0;
    double permitted_density = 1.0;
    std::uint64_t construction_started_units = 0;
    std::uint64_t construction_completed_units = 0;
};

struct PropertyConstructionBatch {
    std::uint32_t chunk_index = 0;
    LandUseComponent component = LandUseComponent::Commercial;
    double capacity = 0.0;
    std::uint64_t completion_tick = 0;
};

struct GeneralizedLandUseChunkState {
    LandUseComposition desired{};
    LandUseComposition existing{};
    std::array<double, LandUseComponentCount> capacity{};
    std::array<double, LandUseComponentCount> occupied{};
    std::array<double, LandUseComponentCount> development_pressure{};
    double developed_fraction = 0.0;
    double max_developable_fraction = 0.90;
    double suitability = 1.0;
    double zoned_fraction = 0.0;
    double no_development_fraction = 0.0;
    std::array<double, LandUseComponentCount> blocked_development_pressure{};
    double unused_zoned_fraction = 0.0;
    double zoning_saturation = 0.0;
    double land_value_density_feedback = 1.0;
    std::uint64_t development_update_count = 0;
    std::uint64_t conversion_update_count = 0;
    PropertyMarketState commercial{};
    PropertyMarketState industrial{};
    PropertyMarketState office{};
};

struct GeneralizedLandUseTickMetrics {
    bool updated = false;
    std::uint64_t chunks_processed = 0;
    std::uint64_t converted_chunks = 0;
    double maximum_residential_pressure = 0.0;
    double maximum_commercial_pressure = 0.0;
    double maximum_industrial_pressure = 0.0;
    double maximum_office_pressure = 0.0;
    std::array<double, LandUseComponentCount> blocked_development_pressure{};
    double unused_zoned_fraction = 0.0;
    double update_ms = 0.0;
};

struct GeneralizedLandUsePersistentState {
    GeneralizedLandUseConfig config{};
    std::vector<GeneralizedLandUseChunkState> states;
    std::vector<LandUseSuitabilityInput> suitability_inputs;
    std::vector<LandUseLogisticsInput> logistics_inputs;
    std::vector<PropertyConstructionBatch> construction_batches;
    std::uint64_t last_update_tick = 0;
    bool has_update_tick = false;
};

class GeneralizedLandUseSystem {
public:
    GeneralizedLandUseSystem(
        const world::ChunkWorld& world,
        const ResidentialHousingSystem& housing,
        const economy::AggregateEconomy& economy,
        GeneralizedLandUseConfig config = {});

    [[nodiscard]] const GeneralizedLandUseConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::span<const GeneralizedLandUseChunkState> chunks() const noexcept { return states_; }
    [[nodiscard]] std::span<GeneralizedLandUseChunkState> chunks() noexcept { return states_; }
    [[nodiscard]] std::size_t bytes_per_chunk() const noexcept { return sizeof(GeneralizedLandUseChunkState); }
    [[nodiscard]] std::size_t state_bytes() const noexcept { return states_.capacity() * sizeof(GeneralizedLandUseChunkState); }
    [[nodiscard]] std::uint64_t state_hash() const noexcept;
    [[nodiscard]] bool validate_invariants() const noexcept;
    [[nodiscard]] bool dirty(std::size_t chunk_index) const noexcept;
    [[nodiscard]] std::size_t dirty_chunk_count() const noexcept;

    void set_zoning_system(const ZoningSystem* zoning) noexcept;
    void set_land_value_system(const LandValueSystem* land_value) noexcept;
    [[nodiscard]] const LandValueSystem* land_value_system() const noexcept { return land_value_; }
    [[nodiscard]] const ZoningSystem* zoning_system() const noexcept { return zoning_; }
    [[nodiscard]] std::span<const PropertyConstructionBatch> construction_batches() const noexcept { return construction_batches_; }
    [[nodiscard]] std::span<const LandUseLogisticsInput> logistics_inputs() const noexcept { return logistics_inputs_; }
    [[nodiscard]] GeneralizedLandUsePersistentState capture_persistent_state() const;
    bool restore_persistent_state(const GeneralizedLandUsePersistentState& state, std::string* error = nullptr);

    void set_suitability_inputs(std::span<const LandUseSuitabilityInput> inputs);
    void set_logistics_inputs(std::span<const LandUseLogisticsInput> inputs);
    bool set_composition(std::size_t chunk_index, LandUseComposition composition);
    bool set_built_capacity(std::size_t chunk_index, LandUseComponent component, double capacity);
    GeneralizedLandUseTickMetrics update(std::uint64_t tick);
    void clear_dirty() noexcept;

private:
    [[nodiscard]] double density_multiplier(DensityClass density) const noexcept;
    [[nodiscard]] double pressure_signal(std::size_t chunk_index, LandUseComponent component) const noexcept;
    void refresh_capacity(std::size_t chunk_index) noexcept;
    void update_property_market(std::size_t chunk_index, std::uint64_t tick, const ZoningChunkPolicy& policy) noexcept;
    void start_property_construction(std::size_t chunk_index, LandUseComponent component, std::uint64_t tick) noexcept;
    void complete_property_construction(std::uint64_t tick, GeneralizedLandUseTickMetrics& metrics) noexcept;

    const world::ChunkWorld& world_;
    const ResidentialHousingSystem& housing_;
    const economy::AggregateEconomy& economy_;
    GeneralizedLandUseConfig config_{};
    std::vector<GeneralizedLandUseChunkState> states_;
    std::vector<LandUseSuitabilityInput> suitability_inputs_;
    std::vector<LandUseLogisticsInput> logistics_inputs_;
    std::vector<std::uint8_t> dirty_chunks_;
    std::vector<PropertyConstructionBatch> construction_batches_;
    std::uint64_t last_update_tick_ = 0;
    bool has_update_tick_ = false;
    const ZoningSystem* zoning_ = nullptr;
    const LandValueSystem* land_value_ = nullptr;
};

} // namespace metroplex::land_use

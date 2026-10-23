#pragma once

#include "engine/civic/civic_services.h"
#include "engine/economy/aggregate_economy.h"
#include "engine/land_use/generalized_land_use.h"
#include "engine/land_use/land_value.h"
#include "engine/land_use/residential_housing.h"
#include "engine/land_use/zoning.h"
#include "engine/power/power_utility.h"
#include "engine/transport/goods_flow.h"
#include "engine/transport/transport_demand.h"
#include "engine/water/water_utility.h"
#include "engine/world/chunk_world.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace metroplex::building {

class ParcelBuildingSystem;
struct ParcelDevelopmentInput;

using BuildingId = std::uint64_t;

enum class BuildingUse : std::uint8_t { Residential, Commercial, Industrial, Mixed, Office };
inline constexpr std::size_t BuildingUseCount = 5;
inline constexpr double MixedResidentialShare = 0.65;
inline constexpr double MixedCommercialShare = 0.35;

enum class DevelopmentState : std::uint8_t {
    Vacant,
    Developing,
    Occupied,
    Underutilized,
    Declining,
    Abandoned,
    Redeveloping,
};

enum class DevelopmentDensity : std::uint8_t { Low, Medium, High };

enum class DevelopmentBlockedReason : std::uint8_t {
    None,
    NoDemand,
    Zoning,
    Utility,
    Accessibility,
    Freight,
    ExcessVacancy,
    LandCost,
    Viability,
    RateLimited,
    RedevelopmentThreshold,
};

struct MixedUseComposition {
    double residential_share = 0.0;
    double commercial_share = 0.0;
};

struct BuildingRecord {
    BuildingId id = 0;
    std::uint32_t generation = 1;
    std::uint32_t chunk_index = 0;
    BuildingUse use = BuildingUse::Residential;
    DevelopmentDensity density = DevelopmentDensity::Low;
    DevelopmentState state = DevelopmentState::Vacant;
    std::array<double, BuildingUseCount> capacity{};
    std::array<double, BuildingUseCount> occupancy{};
    double planned_capacity = 0.0;
    double under_construction_capacity = 0.0;
    double construction_progress = 0.0;
    std::uint64_t creation_tick = 0;
    std::uint64_t last_transition_tick = 0;
    std::uint64_t completion_tick = 0;
    double condition = 1.0;
    double viability = 0.0;
    double development_pressure = 0.0;
    double redevelopment_pressure = 0.0;
    MixedUseComposition mixed{};
    DevelopmentBlockedReason blocked_reason = DevelopmentBlockedReason::None;
    std::uint32_t decline_ticks = 0;
    std::uint32_t recovery_ticks = 0;
    bool nonconforming_use = false;
};

struct DevelopmentUnitState {
    std::uint64_t stable_id = 0;
    std::uint32_t chunk_index = 0;
    std::array<double, BuildingUseCount> pressure{};
    std::array<double, BuildingUseCount> viability{};
    std::array<double, BuildingUseCount> redevelopment_pressure{};
    std::array<DevelopmentBlockedReason, BuildingUseCount> blocked_reason{};
    std::array<double, BuildingUseCount> capacity{};
    std::array<double, BuildingUseCount> occupancy{};
    std::array<double, BuildingUseCount> vacancy{};
    std::array<double, BuildingUseCount> use_shares{};
    DevelopmentDensity selected_density = DevelopmentDensity::Low;
    double average_land_value = 0.5;
    double average_condition = 1.0;
    std::uint64_t evaluation_count = 0;
    std::uint64_t last_evaluated_tick = 0;
};

struct BuildingDevelopmentConfig {
    bool enabled = true;
    std::uint32_t update_period = 32;
    std::uint64_t seed = 0x4255494C44494E47ULL;
    std::uint32_t max_evaluations_per_update = 256;
    std::uint32_t max_starts_per_update = 32;
    std::uint32_t max_redevelopments_per_update = 16;
    std::uint32_t construction_duration_low = 8;
    std::uint32_t construction_duration_medium = 16;
    std::uint32_t construction_duration_high = 24;
    double pressure_threshold = 0.28;
    double viability_threshold = 0.45;
    double redevelopment_threshold = 0.62;
    double redevelopment_hysteresis = 0.10;
    double decline_threshold = 0.30;
    double abandonment_threshold = 0.18;
    double vacancy_threshold = 0.72;
    std::uint32_t decline_persistence_ticks = 256;
    std::uint32_t abandonment_persistence_ticks = 512;
    std::uint32_t recovery_persistence_ticks = 64;
    double pressure_smoothing = 0.20;
    double viability_smoothing = 0.20;
    double condition_smoothing = 0.08;
    double rate_limit_capacity_per_update = 1024.0;
    double max_capacity_per_chunk = 8192.0;
    double medium_density_threshold = 0.48;
    double high_density_threshold = 0.72;
    double utility_hard_constraint = 0.35;
    double abandonment_capacity_factor = 0.25;
    double demolition_capacity_factor = 0.0;
};

struct BuildingDevelopmentMetrics {
    bool updated = false;
    bool stable = true;
    std::uint64_t tick = 0;
    std::uint64_t total_development_units = 0;
    std::uint64_t active_buildings = 0;
    std::uint64_t vacant = 0;
    std::uint64_t developing = 0;
    std::uint64_t occupied = 0;
    std::uint64_t underutilized = 0;
    std::uint64_t declining = 0;
    std::uint64_t abandoned = 0;
    std::array<double, BuildingUseCount> capacity{};
    std::array<double, BuildingUseCount> occupancy{};
    std::array<double, BuildingUseCount> vacancy{};
    std::array<std::uint64_t, 3> density_counts{};
    std::uint64_t construction_starts = 0;
    std::uint64_t construction_completions = 0;
    std::uint64_t redevelopments = 0;
    std::uint64_t abandonments = 0;
    std::uint64_t demolitions = 0;
    double average_land_value = 0.0;
    double average_development_pressure = 0.0;
    double average_redevelopment_pressure = 0.0;
    double average_density = 0.0;
    double average_building_age = 0.0;
    double average_condition = 0.0;
    std::uint64_t total_possible_candidates = 0;
    std::uint64_t actual_evaluated_candidates = 0;
    std::array<std::uint64_t, 11> blocked_reason_counts{};
    double pressure_update_ms = 0.0;
    double candidate_generation_ms = 0.0;
    double construction_update_ms = 0.0;
    double redevelopment_update_ms = 0.0;
    double full_update_ms = 0.0;
    std::uint64_t state_hash = 0;
};

struct BuildingDevelopmentPersistentState {
    BuildingDevelopmentConfig config{};
    std::vector<DevelopmentUnitState> units;
    std::vector<BuildingRecord> buildings;
    BuildingDevelopmentMetrics metrics{};
    std::vector<std::uint8_t> dirty_chunks;
    std::uint64_t background_cursor = 0;
    std::uint64_t last_update_tick = 0;
    bool has_update_tick = false;
};

class BuildingDevelopmentSystem {
public:
    explicit BuildingDevelopmentSystem(const world::ChunkWorld& world, BuildingDevelopmentConfig config = {});

    [[nodiscard]] const BuildingDevelopmentConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::span<const DevelopmentUnitState> units() const noexcept { return units_; }
    [[nodiscard]] std::span<const BuildingRecord> buildings() const noexcept { return buildings_; }
    [[nodiscard]] const BuildingDevelopmentMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept { return metrics_.state_hash; }
    [[nodiscard]] std::size_t state_bytes() const noexcept { return units_.capacity() * sizeof(DevelopmentUnitState) + buildings_.capacity() * sizeof(BuildingRecord) + dirty_chunks_.capacity() * sizeof(std::uint8_t); }
    [[nodiscard]] bool validate_invariants() const noexcept;
    [[nodiscard]] BuildingDevelopmentPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const BuildingDevelopmentPersistentState& state, std::string* error = nullptr);

    // Product mode: district planning follows real parcel buildings and feeds
    // their next permit evaluation. Never creates a second capacity ledger.
    BuildingDevelopmentMetrics plan_parcels(std::uint64_t tick,
        const ParcelBuildingSystem& parcels, std::span<ParcelDevelopmentInput> inputs);

    BuildingDevelopmentMetrics tick(
        std::uint64_t tick,
        const land_use::ZoningSystem& zoning,
        land_use::ResidentialHousingSystem& housing,
        land_use::GeneralizedLandUseSystem& land_use,
        const land_use::LandValueSystem& land_value,
        const economy::AggregateEconomy& economy,
        const transport::AggregateTransportDemand& transport,
        const transport::AggregateGoodsFlow& goods,
        std::span<const water::ChunkUtilityService> utilities,
        std::span<const power::ChunkPowerService> power_services,
        const civic::CivicServiceSystem& civic);

private:
    [[nodiscard]] static std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept;
    [[nodiscard]] static double clamp01(double value, double fallback = 0.0) noexcept;
    [[nodiscard]] static double density_multiplier(DevelopmentDensity density) noexcept;
    [[nodiscard]] static std::uint32_t construction_duration(const BuildingDevelopmentConfig& config, DevelopmentDensity density) noexcept;
    [[nodiscard]] BuildingRecord& record(std::size_t chunk_index, BuildingUse use) noexcept;
    [[nodiscard]] const BuildingRecord& record(std::size_t chunk_index, BuildingUse use) const noexcept;
    void mark_dirty_from_inputs(std::size_t index, const DevelopmentUnitState& next) noexcept;
    void refresh_metrics(std::uint64_t tick);
    void sync_record_from_capacity(std::size_t chunk_index, BuildingUse use, std::uint64_t tick);
    void complete_record(std::size_t chunk_index, BuildingUse use, std::uint64_t tick,
        land_use::ResidentialHousingSystem& housing, land_use::GeneralizedLandUseSystem& land_use);
    void apply_record_capacity(std::size_t chunk_index, BuildingUse use, double capacity,
        land_use::ResidentialHousingSystem& housing, land_use::GeneralizedLandUseSystem& land_use);

    const world::ChunkWorld& world_;
    BuildingDevelopmentConfig config_{};
    std::vector<DevelopmentUnitState> units_;
    std::vector<BuildingRecord> buildings_;
    std::vector<std::uint8_t> dirty_chunks_;
    BuildingDevelopmentMetrics metrics_{};
    std::uint64_t background_cursor_ = 0;
    std::uint64_t last_update_tick_ = 0;
    bool has_update_tick_ = false;
};

} // namespace metroplex::building

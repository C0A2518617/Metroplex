#pragma once

#include "engine/economy/aggregate_economy.h"
#include "engine/world/chunk_world.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace metroplex::finance { class MunicipalFinanceSystem; }

namespace metroplex::utilities {

enum class UtilityKind : std::uint8_t { Electricity, Water, Sewage, SolidWaste, Telecommunications };
inline constexpr std::size_t UtilityKindCount = 5;

enum class ElectricityDemandClass : std::uint8_t { Residential, Commercial, Industrial, Civic, RailTransit };
inline constexpr std::size_t ElectricityDemandClassCount = 5;

struct UtilityFacility {
    std::uint64_t id = 0;
    UtilityKind kind = UtilityKind::Electricity;
    std::uint32_t anchor_chunk = 0;
    std::uint32_t coverage_radius = 0;
    double capacity = 0.0;
    double secondary_capacity = 0.0; // collection for sewage/waste, treatment for water
    double construction_cost = 0.0;
    double operating_cost_per_tick = 0.0;
    double maintenance_cost_per_tick = 0.0;
    bool active = true;
};

struct UtilityConfig {
    std::uint32_t update_period = 8;
    double residential_power_per_person = 1.0;
    double commercial_power_per_activity = 0.30;
    double industrial_power_per_activity = 0.45;
    double office_power_per_activity = 0.36;
    double civic_power_per_person = 0.025;
    double rail_power_per_trip = 0.015;
    double water_per_person = 0.80;
    double commercial_water_per_activity = 0.12;
    double industrial_water_per_activity = 0.25;
    double office_water_per_activity = 0.18;
    double sewage_return_fraction = 0.82;
    double waste_per_person = 0.18;
    double waste_per_activity = 0.08;
    double telecom_per_person = 0.12;
    double telecom_per_commercial_activity = 0.35;
    double telecom_per_office_activity = 0.50;
    double shortage_penalty_floor = 0.40;
    double service_smoothing = 0.25;
};

struct UtilityServiceDiagnostic {
    double demand = 0.0;
    double supplied = 0.0;
    double capacity = 0.0;
    double utilization = 0.0;
    double shortage = 0.0;
    double coverage = 0.0;
    double operating_cost = 0.0;
    double reserve_margin = 0.0;
};

struct ChunkUtilityState {
    world::ChunkCoord chunk{};
    std::array<double, UtilityKindCount> demand{};
    std::array<double, UtilityKindCount> service_ratio{1.0, 1.0, 1.0, 1.0, 1.0};
    std::array<double, ElectricityDemandClassCount> electricity_demand{};
    double waste_backlog = 0.0;
    double economic_service_modifier = 1.0;
};

struct UtilityMetrics {
    bool updated = false;
    bool stable = true;
    std::uint64_t tick = 0;
    std::array<UtilityServiceDiagnostic, UtilityKindCount> services{};
    double total_construction_cost = 0.0;
    double total_operating_cost = 0.0;
    double average_economic_modifier = 1.0;
    std::size_t memory_bytes = 0;
    std::uint64_t state_hash = 0;
};

struct UtilityPersistentState {
    UtilityConfig config{};
    std::vector<UtilityFacility> facilities;
    std::vector<ChunkUtilityState> chunks;
    UtilityMetrics metrics{};
    std::uint64_t last_update_tick = 0;
    bool has_update_tick = false;
};

class UtilitySystem {
public:
    explicit UtilitySystem(std::size_t chunk_count, UtilityConfig config = {});

    bool add_facility(UtilityFacility facility);
    bool set_facility_active(std::uint64_t id, bool active) noexcept;
    bool set_facility_capacity(std::uint64_t id, double capacity, double secondary_capacity) noexcept;

    UtilityMetrics tick(std::uint64_t tick, const world::ChunkWorld& world,
        const economy::AggregateEconomy& economy, double rail_trips = 0.0,
        double water_source_availability = 1.0);
    void apply_economy_feedback(economy::AggregateEconomy& economy) const;
    void apply_finance_cost(finance::MunicipalFinanceSystem& finance) const noexcept;

    [[nodiscard]] const UtilityConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::span<const UtilityFacility> facilities() const noexcept { return facilities_; }
    [[nodiscard]] std::span<const ChunkUtilityState> chunks() const noexcept { return chunks_; }
    [[nodiscard]] const UtilityMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept { return metrics_.state_hash; }
    [[nodiscard]] bool validate_invariants() const noexcept;
    [[nodiscard]] UtilityPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const UtilityPersistentState& state, std::string* error = nullptr);

private:
    void recompute_hash() noexcept;
    UtilityConfig config_{};
    std::vector<UtilityFacility> facilities_;
    std::vector<ChunkUtilityState> chunks_;
    UtilityMetrics metrics_{};
    std::uint64_t last_update_tick_ = 0;
    bool has_update_tick_ = false;
};

} // namespace metroplex::utilities

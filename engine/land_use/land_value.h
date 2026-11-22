#pragma once

#include "engine/economy/aggregate_economy.h"
#include "engine/land_use/residential_housing.h"
#include "engine/world/chunk_world.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <vector>

namespace metroplex::land_use {

class GeneralizedLandUseSystem;

enum class LandValueUse : std::uint8_t {
    Residential = 0,
    Commercial = 1,
    Industrial = 2,
    Mixed = 3,
    Office = 4,
};

inline constexpr std::size_t LandValueUseCount = 5;

enum class LandMarketPhase : std::uint8_t {
    Stable = 0,
    Boom = 1,
    Bubble = 2,
    Correction = 3,
    Crash = 4,
    Depression = 5,
    Recovery = 6,
};

struct LandValueExternalInput {
    double passenger_accessibility = 0.50;
    double customer_accessibility = 0.50;
    double freight_accessibility = 0.50;
    double road_access = 0.50;
    double terrain_suitability = 1.0;
    double congestion = 0.0;
    double commercial_rent = 1.0;
    double industrial_rent = 1.0;
    double commercial_pressure = 0.0;
    double industrial_pressure = 0.0;
    double office_rent = 1.0;
    double office_pressure = 0.0;
    double office_accessibility = 0.50;
    double education_signal = 0.50;
    double water_service_reliability = 1.0;
    double sewage_service_reliability = 1.0;
    double civic_quality = 0.50;
};

struct LandValueContribution {
    double accessibility = 0.0;
    double employment = 0.0;
    double demand = 0.0;
    double income = 0.0;
    double infrastructure = 0.0;
    double housing_pressure = 0.0;
    double congestion = 0.0;
    double terrain = 0.0;
    double road = 0.0;
    double freight = 0.0;
    double civic = 0.0;
};

struct LandValueWeights {
    double accessibility = 0.0;
    double employment = 0.0;
    double demand = 0.0;
    double income = 0.0;
    double infrastructure = 0.0;
    double housing_pressure = 0.0;
    double congestion = 0.0;
    double terrain = 0.0;
    double road = 0.0;
    double freight = 0.0;
    double civic = 0.0;
};

struct LandValueConfig {
    bool enabled = true;
    std::uint32_t update_period = 32;
    double smoothing_rate = 0.20;
    double development_modifier_strength = 0.30;
    double minimum_development_modifier = 0.45;
    double maximum_development_modifier = 1.30;
    double density_modifier_strength = 0.20;
    double minimum_density_preference = 0.85;
    double maximum_density_preference = 1.25;
    std::uint64_t seed = 0x4D4554524F504C58ULL;
    std::array<LandValueWeights, LandValueUseCount> weights{
        LandValueWeights{0.16, 0.10, 0.16, 0.10, 0.10, 0.10, 0.06, 0.05, 0.05, 0.00, 0.12},
        LandValueWeights{0.23, 0.12, 0.21, 0.06, 0.10, 0.00, 0.08, 0.04, 0.08, 0.00, 0.08},
        LandValueWeights{0.12, 0.08, 0.25, 0.03, 0.14, 0.00, 0.05, 0.08, 0.06, 0.15, 0.04},
        LandValueWeights{0.24, 0.00, 0.50, 0.00, 0.10, 0.00, 0.00, 0.05, 0.05, 0.00, 0.06},
        LandValueWeights{0.25, 0.19, 0.20, 0.10, 0.08, 0.00, 0.04, 0.02, 0.02, 0.00, 0.10},
    };
    // The bounded quality score above answers "how good is this location?".
    // The market layer below answers "what are buyers currently paying?".
    // Keeping the two separate allows bubbles and crashes without corrupting
    // the underlying accessibility and service signals.
    // Ledger currency units per m² (1 unit = 300,000 JPY: ~22.5万..36万円/m²).
    std::array<double, LandValueUseCount> base_price_per_square_metre{0.75, 1.00, 0.48, 0.88, 1.20};
    double minimum_market_price_index = 0.10;
    double maximum_market_price_index = 12.0;
    double fundamental_smoothing = 0.08;
    double quality_price_elasticity = 1.10;
    double demand_price_elasticity = 0.45;
    double income_price_elasticity = 0.30;
    double rent_price_elasticity = 0.12;
    double fundamental_price_response = 0.10;
    double momentum_retention = 0.65;
    double credit_price_sensitivity = 0.025;
    double speculation_price_sensitivity = 0.055;
    double speculation_smoothing = 0.15;
    double bubble_threshold = 1.15;
    double fragility_threshold = 0.70;
    double fragility_recovery = 0.005;
    double distress_recovery = 0.025;
    double crash_price_drag = 0.18;
    double maximum_price_return = 0.20;
};

struct LandValueChunkState {
    std::array<double, LandValueUseCount> instantaneous_signal{};
    std::array<double, LandValueUseCount> value{0.5, 0.5, 0.5, 0.5, 0.5};
    std::array<LandValueContribution, LandValueUseCount> contributions{};
    double general_value = 0.5;
    LandValueUse dominant_use = LandValueUse::Residential;
    std::uint64_t update_count = 0;
    std::array<double, LandValueUseCount> fundamental_price_index{1.0, 1.0, 1.0, 1.0, 1.0};
    std::array<double, LandValueUseCount> market_price_index{1.0, 1.0, 1.0, 1.0, 1.0};
    std::array<double, LandValueUseCount> price_return{};
    std::array<double, LandValueUseCount> speculative_pressure{};
    std::array<double, LandValueUseCount> credit_stress{};
    std::array<std::uint8_t, LandValueUseCount> crash_active{};
    double general_market_price_index = 1.0;
    double general_market_stress = 0.0;
};

struct LandValueTickMetrics {
    bool updated = false;
    std::uint64_t chunks_processed = 0;
    double update_ms = 0.0;
    double minimum_value = 1.0;
    double maximum_value = 0.0;
    double mean_value = 0.0;
    double minimum_market_price_index = 1.0;
    double maximum_market_price_index = 1.0;
    double mean_market_price_index = 1.0;
    double maximum_market_stress = 0.0;
};

enum class InfrastructurePlanKind : std::uint8_t { Road = 0, Rail = 1 };
enum class InfrastructurePlanStatus : std::uint8_t {
    Announced = 0, Completed = 1, Cancelled = 2
};
struct InfrastructurePlan {
    std::uint64_t id = 0;
    InfrastructurePlanKind kind = InfrastructurePlanKind::Road;
    InfrastructurePlanStatus status = InfrastructurePlanStatus::Announced;
    double x = 0.0;
    double z = 0.0;
    double radius = 0.0;
    double impact = 0.0;
    std::uint64_t announced_tick = 0;
    std::uint64_t resolved_tick = 0;
};

struct LandValuePersistentState {
    LandValueConfig config{};
    std::vector<LandValueChunkState> states;
    std::vector<LandValueExternalInput> external_inputs;
    std::uint64_t last_update_tick = std::numeric_limits<std::uint64_t>::max();
    std::vector<InfrastructurePlan> plans;
    std::uint64_t next_plan_id = 1;
    double plan_chunk_world_size = 16.0;
};

class LandValueSystem {
public:
    LandValueSystem(
        const world::ChunkWorld& world,
        const economy::AggregateEconomy& economy,
        const ResidentialHousingSystem& housing,
        LandValueConfig config = {});

    [[nodiscard]] const LandValueConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::span<const LandValueChunkState> chunks() const noexcept { return states_; }
    [[nodiscard]] std::span<LandValueChunkState> chunks() noexcept { return states_; }
    [[nodiscard]] std::span<const LandValueExternalInput> external_inputs() const noexcept { return external_inputs_; }
    [[nodiscard]] std::size_t bytes_per_chunk() const noexcept { return sizeof(LandValueChunkState) + sizeof(LandValueExternalInput); }
    [[nodiscard]] std::size_t state_bytes() const noexcept { return states_.capacity() * sizeof(LandValueChunkState) + external_inputs_.capacity() * sizeof(LandValueExternalInput); }
    [[nodiscard]] std::uint64_t state_hash() const noexcept;
    [[nodiscard]] bool validate_invariants() const noexcept;
    [[nodiscard]] double value(std::size_t chunk_index, LandValueUse use) const noexcept;
    [[nodiscard]] double instantaneous_signal(std::size_t chunk_index, LandValueUse use) const noexcept;
    [[nodiscard]] double fundamental_price_index(std::size_t chunk_index, LandValueUse use) const noexcept;
    [[nodiscard]] double market_price_index(std::size_t chunk_index, LandValueUse use) const noexcept;
    [[nodiscard]] double market_price_per_square_metre(std::size_t chunk_index, LandValueUse use) const noexcept;
    [[nodiscard]] double market_stress(std::size_t chunk_index, LandValueUse use) const noexcept;
    [[nodiscard]] LandMarketPhase market_phase(std::size_t chunk_index, LandValueUse use) const noexcept;
    [[nodiscard]] double development_modifier(std::size_t chunk_index, LandValueUse use) const noexcept;
    [[nodiscard]] double density_preference(std::size_t chunk_index, LandValueUse use) const noexcept;
    void set_plan_chunk_world_size(double metres) noexcept;
    [[nodiscard]] std::uint64_t announce_plan(InfrastructurePlanKind kind,
        double x, double z, double radius, double impact,
        std::uint64_t tick);
    [[nodiscard]] bool cancel_plan(std::uint64_t id, std::uint64_t tick) noexcept;
    [[nodiscard]] std::size_t complete_near(InfrastructurePlanKind kind,
        double x, double z, std::uint64_t tick) noexcept;
    [[nodiscard]] std::size_t complete_segment(InfrastructurePlanKind kind,
        double x1, double z1, double x2, double z2,
        std::uint64_t tick) noexcept;
    [[nodiscard]] std::span<const InfrastructurePlan> plans() const noexcept {
        return plans_;
    }

    void set_external_inputs(std::span<const LandValueExternalInput> inputs);
    void set_property_market(const GeneralizedLandUseSystem* market) noexcept { property_market_ = market; }
    LandValueTickMetrics update(std::uint64_t tick);
    void apply_economy_feedback(economy::AggregateEconomy& economy) const;

    [[nodiscard]] LandValuePersistentState capture_persistent_state() const;
    bool restore_persistent_state(const LandValuePersistentState& state, std::string* error = nullptr);

private:
    [[nodiscard]] static double clamp01(double value, double fallback = 0.0) noexcept;
    [[nodiscard]] static double weighted_sum(const LandValueContribution& contribution) noexcept;
    [[nodiscard]] LandValueContribution contribution_for(
        std::size_t chunk_index, LandValueUse use, double income_signal, double employment_signal,
        double residential_demand_signal, double housing_pressure, double commercial_pressure,
        double industrial_pressure, double office_pressure) const noexcept;
    void update_market(
        LandValueChunkState& state, LandValueUse use, double demand, double vacancy,
        double income_signal, double rent_index, double plan_expectation) const noexcept;
    void refresh_diagnostics(LandValueChunkState& state) const noexcept;

    const world::ChunkWorld& world_;
    const economy::AggregateEconomy& economy_;
    const ResidentialHousingSystem& housing_;
    const GeneralizedLandUseSystem* property_market_ = nullptr;
    LandValueConfig config_{};
    std::vector<LandValueChunkState> states_;
    std::vector<LandValueExternalInput> external_inputs_;
    std::vector<InfrastructurePlan> plans_;
    std::uint64_t next_plan_id_ = 1;
    double plan_chunk_world_size_ = 16.0;
    std::uint64_t last_update_tick_ = std::numeric_limits<std::uint64_t>::max();
};

} // namespace metroplex::land_use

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

enum class LandValueUse : std::uint8_t {
    Residential = 0,
    Commercial = 1,
    Industrial = 2,
    Mixed = 3,
    Office = 4,
};

inline constexpr std::size_t LandValueUseCount = 5;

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
    double minimum_development_modifier = 0.70;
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
};

struct LandValueChunkState {
    std::array<double, LandValueUseCount> instantaneous_signal{};
    std::array<double, LandValueUseCount> value{0.5, 0.5, 0.5, 0.5, 0.5};
    std::array<LandValueContribution, LandValueUseCount> contributions{};
    double general_value = 0.5;
    LandValueUse dominant_use = LandValueUse::Residential;
    std::uint64_t update_count = 0;
};

struct LandValueTickMetrics {
    bool updated = false;
    std::uint64_t chunks_processed = 0;
    double update_ms = 0.0;
    double minimum_value = 1.0;
    double maximum_value = 0.0;
    double mean_value = 0.0;
};

struct LandValuePersistentState {
    LandValueConfig config{};
    std::vector<LandValueChunkState> states;
    std::vector<LandValueExternalInput> external_inputs;
    std::uint64_t last_update_tick = std::numeric_limits<std::uint64_t>::max();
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
    [[nodiscard]] double development_modifier(std::size_t chunk_index, LandValueUse use) const noexcept;
    [[nodiscard]] double density_preference(std::size_t chunk_index, LandValueUse use) const noexcept;

    void set_external_inputs(std::span<const LandValueExternalInput> inputs);
    LandValueTickMetrics update(std::uint64_t tick);

    [[nodiscard]] LandValuePersistentState capture_persistent_state() const;
    bool restore_persistent_state(const LandValuePersistentState& state, std::string* error = nullptr);

private:
    [[nodiscard]] static double clamp01(double value, double fallback = 0.0) noexcept;
    [[nodiscard]] static double weighted_sum(const LandValueContribution& contribution) noexcept;
    [[nodiscard]] LandValueContribution contribution_for(
        std::size_t chunk_index, LandValueUse use, double income_signal, double employment_signal,
        double residential_demand_signal, double housing_pressure, double commercial_pressure,
        double industrial_pressure, double office_pressure) const noexcept;
    void refresh_diagnostics(LandValueChunkState& state) const noexcept;

    const world::ChunkWorld& world_;
    const economy::AggregateEconomy& economy_;
    const ResidentialHousingSystem& housing_;
    LandValueConfig config_{};
    std::vector<LandValueChunkState> states_;
    std::vector<LandValueExternalInput> external_inputs_;
    std::uint64_t last_update_tick_ = std::numeric_limits<std::uint64_t>::max();
};

} // namespace metroplex::land_use

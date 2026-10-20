#pragma once

#include "engine/civic/civic_services.h"
#include "engine/economy/aggregate_economy.h"
#include "engine/world/chunk_world.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <vector>

namespace metroplex::civic {

struct CivicOutcomeConfig {
    bool enabled = true;
    bool economy_feedback_enabled = true;
    std::uint32_t update_period = 8;
    double initial_human_capital = 0.65;
    double initial_health = 0.78;
    double human_capital_floor = 0.20;
    double human_capital_ceiling = 0.95;
    double human_capital_target_floor = 0.25;
    double human_capital_service_gain = 0.40;
    double human_capital_accumulation_rate = 0.006;
    double human_capital_degradation_rate = 0.002;
    double child_population_reference_fraction = 0.20;
    double health_floor = 0.20;
    double health_ceiling = 0.98;
    double health_target_floor = 0.30;
    double health_service_gain = 0.48;
    double health_recovery_rate = 0.004;
    double health_degradation_rate = 0.003;
    double human_capital_neutral = 0.65;
    double health_neutral = 0.78;
    std::array<double, economy::SectorCount> human_capital_sector_sensitivity{0.04, 0.07, 0.10};
    double health_sensitivity = 0.08;
    double human_capital_modifier_min = 0.85;
    double human_capital_modifier_max = 1.10;
    double health_modifier_min = 0.90;
    double health_modifier_max = 1.06;
    double utility_health_stress_sensitivity = 0.30;
    double initial_public_safety = 0.78;
    double public_safety_floor = 0.20;
    double public_safety_ceiling = 0.98;
    double public_safety_target_floor = 0.28;
    double public_safety_service_gain = 0.62;
    double public_safety_improvement_rate = 0.004;
    double public_safety_degradation_rate = 0.003;
    double public_safety_neutral = 0.78;
    double public_safety_sensitivity = 0.08;
    double public_safety_modifier_min = 0.90;
    double public_safety_modifier_max = 1.06;
};

struct CivicOutcomeChunkState {
    double education_service_ratio = 1.0;
    double human_capital_target = 0.65;
    double human_capital = 0.65;
    std::array<double, economy::SectorCount> human_capital_modifier{1.0, 1.0, 1.0};
    double healthcare_service_ratio = 1.0;
    double health_target = 0.78;
    double health = 0.78;
    double health_modifier = 1.0;
    double fire_service_ratio = 1.0;
    double police_service_ratio = 1.0;
    double public_safety_target = 0.78;
    double public_safety = 0.78;
    double public_safety_modifier = 1.0;
    std::uint64_t update_count = 0;
};

struct CivicOutcomeSummary {
    double education_service_mean = 1.0;
    double human_capital_min = 1.0;
    double human_capital_mean = 1.0;
    double human_capital_max = 1.0;
    double healthcare_service_mean = 1.0;
    double health_min = 1.0;
    double health_mean = 1.0;
    double health_max = 1.0;
    std::array<double, economy::SectorCount> human_capital_modifier{1.0, 1.0, 1.0};
    double health_modifier = 1.0;
    double fire_service_mean = 1.0;
    double police_service_mean = 1.0;
    double public_safety_min = 1.0;
    double public_safety_mean = 1.0;
    double public_safety_max = 1.0;
    double public_safety_modifier = 1.0;
    std::uint64_t weighted_population = 0;
    std::uint64_t update_count = 0;
};

struct CivicOutcomeTickMetrics {
    bool updated = false;
    std::uint64_t chunks_processed = 0;
    std::uint64_t service_state_age = 0;
    std::uint64_t outcome_generation = 0;
    std::uint64_t modifier_generation = 0;
    double target_ms = 0.0;
    double update_ms = 0.0;
    double aggregation_ms = 0.0;
    double publish_ms = 0.0;
    double total_ms = 0.0;
    std::size_t memory_bytes = 0;
    CivicOutcomeSummary summary{};
    bool stable = true;
};

struct CivicOutcomePersistentState {
    CivicOutcomeConfig config{};
    std::vector<CivicOutcomeChunkState> chunks;
    std::vector<double> external_health_stress;
    CivicOutcomeSummary summary{};
    std::uint64_t outcome_generation = 0;
    std::uint64_t modifier_generation = 0;
    std::uint64_t last_service_fingerprint = 0;
    std::uint64_t last_update_tick = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t state_age = 0;
    bool dirty = true;
};

class CivicOutcomeSystem {
public:
    CivicOutcomeSystem(
        const world::ChunkWorld& world,
        const CivicServiceSystem& civic,
        economy::AggregateEconomy& economy,
        CivicOutcomeConfig config = {});

    [[nodiscard]] const CivicOutcomeConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::span<const CivicOutcomeChunkState> chunks() const noexcept { return chunks_; }
    [[nodiscard]] const CivicOutcomeSummary& summary() const noexcept { return summary_; }
    [[nodiscard]] const CivicOutcomeTickMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] std::size_t state_bytes() const noexcept { return chunks_.capacity() * sizeof(CivicOutcomeChunkState); }
    [[nodiscard]] std::size_t bytes_per_chunk() const noexcept { return sizeof(CivicOutcomeChunkState); }
    [[nodiscard]] std::uint64_t state_hash() const noexcept;
    [[nodiscard]] bool validate_invariants() const noexcept;

    CivicOutcomeTickMetrics update(std::uint64_t tick);
    void set_external_health_stress(std::span<const double> stress);

    [[nodiscard]] CivicOutcomePersistentState capture_persistent_state() const;
    // Normal city load restores economy inputs separately; avoid republishing
    // their saved generation/age when publish_economy_modifiers is false.
    bool restore_persistent_state(const CivicOutcomePersistentState& state, std::string* error = nullptr,
        bool publish_economy_modifiers = true);

private:
    [[nodiscard]] static double clamp01(double value) noexcept;
    [[nodiscard]] static std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept;
    [[nodiscard]] static std::uint64_t double_bits(double value) noexcept;
    [[nodiscard]] std::uint64_t service_fingerprint() const noexcept;
    [[nodiscard]] double human_capital_target(std::size_t index, double education_ratio) const noexcept;
    [[nodiscard]] double health_target(std::size_t index, double healthcare_ratio) const noexcept;
    [[nodiscard]] double public_safety_target(double fire_ratio, double police_ratio) const noexcept;
    [[nodiscard]] double human_capital_modifier(double value, std::size_t sector) const noexcept;
    [[nodiscard]] double health_modifier(double value) const noexcept;
    [[nodiscard]] double public_safety_modifier(double value) const noexcept;
    void derive_targets();
    void publish_modifiers();
    void rebuild_summary();

    const world::ChunkWorld& world_;
    const CivicServiceSystem& civic_;
    economy::AggregateEconomy& economy_;
    CivicOutcomeConfig config_{};
    std::vector<CivicOutcomeChunkState> chunks_;
    std::vector<double> external_health_stress_;
    CivicOutcomeSummary summary_{};
    CivicOutcomeTickMetrics metrics_{};
    std::uint64_t outcome_generation_ = 0;
    std::uint64_t modifier_generation_ = 0;
    std::uint64_t last_service_fingerprint_ = 0;
    std::uint64_t last_update_tick_ = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t state_age_ = 0;
    bool dirty_ = true;
};

} // namespace metroplex::civic

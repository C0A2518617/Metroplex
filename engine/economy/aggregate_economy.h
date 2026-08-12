#pragma once

#include "engine/world/chunk_world.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <vector>

namespace metroplex::economy {

enum class Sector : std::uint8_t {
    Food = 0,
    Manufacturing = 1,
    Services = 2,
};

inline constexpr std::size_t SectorCount = 3;

struct InfrastructureServiceInput {
    world::ChunkCoord chunk{};
    double power_service_ratio = 1.0;
    double water_service_ratio = 1.0;
    double sewage_service_ratio = 1.0;
};

struct OutcomeModifierInput {
    world::ChunkCoord chunk{};
    std::array<double, SectorCount> human_capital_modifier{1.0, 1.0, 1.0};
    double health_modifier = 1.0;
};

struct InfrastructureFeedbackConfig {
    bool enabled = false;
    double minimum_productivity = 0.40;
    double degradation_rate = 0.12;
    double recovery_rate = 0.05;
    double power_weight = 0.50;
    double water_weight = 0.30;
    double sewage_weight = 0.20;
    std::array<double, SectorCount> sector_sensitivity{0.55, 0.85, 0.50};
};

struct SectorState {
    double labor_supply = 0.0;
    double employment = 0.0;
    double productivity = 1.0;
    double effective_productivity = 1.0;
    double production = 0.0;
    double inventory = 0.0;
    double demand = 0.0;
    double price = 1.0;
    double sales = 0.0;
    double unmet_demand = 0.0;
    double exports = 0.0;
    double imports = 0.0;
    double pending_surplus = 0.0;
    double pending_deficit = 0.0;
    double cumulative_trade_volume = 0.0;
};

struct EconomyChunkState {
    std::array<SectorState, SectorCount> sectors{};
    double household_income = 0.0;
    double household_demand = 0.0;
    double infrastructure_condition = 1.0;
    std::array<double, SectorCount> infrastructure_target{1.0, 1.0, 1.0};
    std::array<double, SectorCount> infrastructure_modifier{1.0, 1.0, 1.0};
    std::uint64_t local_update_count = 0;
    std::uint64_t trade_update_count = 0;
};

struct EconomyTotals {
    std::uint64_t population = 0;
    std::uint64_t labor_supply = 0;
    std::uint64_t population_employed = 0;
    double employment = 0.0;
    double unemployment_rate = 0.0;
    std::array<double, SectorCount> production{};
    std::array<double, SectorCount> inventory{};
    std::array<double, SectorCount> demand{};
    std::array<double, SectorCount> sales{};
    std::array<double, SectorCount> unmet_demand{};
    std::array<double, SectorCount> price{};
    std::array<double, SectorCount> imports{};
    std::array<double, SectorCount> exports{};
    std::array<double, SectorCount> cumulative_trade{};
    double household_income = 0.0;
    double trade_volume = 0.0;
    double infrastructure_condition = 1.0;
    std::array<double, SectorCount> infrastructure_target{1.0, 1.0, 1.0};
    std::array<double, SectorCount> infrastructure_modifier{1.0, 1.0, 1.0};
    std::array<double, SectorCount> effective_productivity{1.0, 1.0, 1.0};
};

struct EconomyTickMetrics {
    double labor_ms = 0.0;
    double production_ms = 0.0;
    double demand_ms = 0.0;
    double market_ms = 0.0;
    double trade_ms = 0.0;
    double reconciliation_ms = 0.0;
    double infrastructure_feedback_ms = 0.0;
    double total_ms = 0.0;
    std::uint64_t local_chunks_processed = 0;
    std::uint64_t sectors_processed = 0;
    double trade_conservation_error = 0.0;
    std::uint64_t infrastructure_chunks_processed = 0;
    std::uint64_t infrastructure_input_generation = 0;
    std::uint64_t infrastructure_service_age = 0;
    bool stable = true;
};

struct EconomyConfig {
    std::uint32_t warm_period = 4;
    std::uint32_t cold_period = 16;
    std::uint32_t warm_substeps = 1;
    std::uint32_t cold_substeps = 1;
    bool enable_trade = true;
    bool enable_price_feedback = true;
    bool enable_inventory_feedback = true;
    bool enable_production_response = true;
    bool enable_macro_price_feedback = false;
    std::uint64_t diagnostic_tick = std::numeric_limits<std::uint64_t>::max();
    InfrastructureFeedbackConfig infrastructure_feedback{};
};

enum class EconomyStage : std::uint8_t {
    LaborAllocation = 0,
    ProductionTarget,
    Income,
    Demand,
    Sales,
    Inventory,
    Price,
    Trade,
};

inline constexpr std::size_t EconomyStageCount = 8;

struct EconomyClampStats {
    std::array<std::uint64_t, SectorCount> price_floor_hits{};
    std::array<std::uint64_t, SectorCount> price_ceiling_hits{};
    std::array<std::uint64_t, SectorCount> price_update_events{};
};

enum class EconomyMode : std::uint8_t {
    AllHotReference,
    Lod,
};

enum class ShockKind : std::uint8_t {
    None,
    Supply,
    Demand,
};

struct EconomyShock {
    ShockKind kind = ShockKind::None;
    std::uint32_t chunk_index = 0;
    Sector sector = Sector::Food;
    std::uint64_t first_tick = 0;
    std::uint64_t last_tick = 0;
    double multiplier = 1.0;
};

struct AggregateEconomyPersistentState {
    EconomyConfig config{};
    std::vector<EconomyChunkState> states;
    std::vector<std::uint64_t> last_local_tick;
    std::array<EconomyTotals, EconomyStageCount> stage_totals{};
    EconomyClampStats clamp_stats{};
    std::vector<InfrastructureServiceInput> infrastructure_services;
    std::uint64_t infrastructure_input_generation = 0;
    std::uint64_t infrastructure_service_age = 0;
    std::uint64_t last_infrastructure_update_tick = std::numeric_limits<std::uint64_t>::max();
    std::vector<OutcomeModifierInput> outcome_modifiers;
    std::uint64_t outcome_input_generation = 0;
    std::uint64_t outcome_state_age = 0;
    bool stage_totals_valid = false;
};

class AggregateEconomy {
public:
    explicit AggregateEconomy(const world::ChunkWorld& world, EconomyConfig config = {});

    [[nodiscard]] const EconomyConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::span<const EconomyChunkState> chunks() const noexcept { return states_; }
    [[nodiscard]] std::span<EconomyChunkState> chunks() noexcept { return states_; }
    [[nodiscard]] EconomyTotals totals() const noexcept;
    [[nodiscard]] const std::array<EconomyTotals, EconomyStageCount>& stage_totals() const noexcept { return stage_totals_; }
    [[nodiscard]] bool has_stage_totals() const noexcept { return stage_totals_valid_; }
    [[nodiscard]] const EconomyClampStats& clamp_stats() const noexcept { return clamp_stats_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept;
    [[nodiscard]] bool validate_invariants() const noexcept;
    [[nodiscard]] std::size_t bytes_per_chunk() const noexcept { return sizeof(EconomyChunkState); }
    [[nodiscard]] std::size_t bytes_per_chunk_sector() const noexcept { return sizeof(SectorState); }
    [[nodiscard]] std::size_t state_bytes() const noexcept { return states_.capacity() * sizeof(EconomyChunkState); }
    [[nodiscard]] AggregateEconomyPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const AggregateEconomyPersistentState& state, std::string* error = nullptr);

    void set_infrastructure_services(
        std::span<const InfrastructureServiceInput> services,
        std::uint64_t generation = 0,
        std::uint64_t service_age = 0);
    [[nodiscard]] std::span<const InfrastructureServiceInput> infrastructure_services() const noexcept { return infrastructure_services_; }
    [[nodiscard]] std::uint64_t infrastructure_input_generation() const noexcept { return infrastructure_input_generation_; }
    [[nodiscard]] std::uint64_t infrastructure_service_age() const noexcept { return infrastructure_service_age_; }

    void set_outcome_modifiers(
        std::span<const OutcomeModifierInput> modifiers,
        std::uint64_t generation = 0,
        std::uint64_t state_age = 0);
    [[nodiscard]] std::span<const OutcomeModifierInput> outcome_modifiers() const noexcept { return outcome_modifiers_; }
    [[nodiscard]] std::uint64_t outcome_input_generation() const noexcept { return outcome_input_generation_; }
    [[nodiscard]] std::uint64_t outcome_state_age() const noexcept { return outcome_state_age_; }

    EconomyTickMetrics tick(
        std::uint64_t tick,
        EconomyMode mode,
        const EconomyShock& shock = {});

private:
    [[nodiscard]] bool local_update_due(std::size_t chunk_index, std::uint64_t tick, EconomyMode mode) const noexcept;
    [[nodiscard]] double shock_multiplier(
        const EconomyShock& shock,
        std::size_t chunk_index,
        Sector sector,
        std::uint64_t tick) const noexcept;
    EconomyTickMetrics exchange_trade() noexcept;
    void apply_lod_market_signal(EconomyMode mode) noexcept;
    void capture_stage(EconomyStage stage) noexcept;
    void update_infrastructure_feedback(std::uint64_t tick_value, EconomyTickMetrics& metrics) noexcept;

    const world::ChunkWorld& world_;
    EconomyConfig config_{};
    std::vector<EconomyChunkState> states_;
    std::vector<std::uint64_t> last_local_tick_;
    std::array<EconomyTotals, EconomyStageCount> stage_totals_{};
    EconomyClampStats clamp_stats_{};
    std::vector<InfrastructureServiceInput> infrastructure_services_;
    std::uint64_t infrastructure_input_generation_ = 0;
    std::uint64_t infrastructure_service_age_ = 0;
    std::uint64_t last_infrastructure_update_tick_ = std::numeric_limits<std::uint64_t>::max();
    std::vector<OutcomeModifierInput> outcome_modifiers_;
    std::uint64_t outcome_input_generation_ = 0;
    std::uint64_t outcome_state_age_ = 0;
    bool stage_totals_valid_ = false;
};

} // namespace metroplex::economy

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

enum class HouseholdClass : std::uint8_t { Low = 0, Middle = 1, High = 2 };
inline constexpr std::size_t HouseholdClassCount = 3;

enum class EmploymentCategory : std::uint8_t { LowSkill = 0, MediumSkill = 1, HighSkill = 2 };
inline constexpr std::size_t EmploymentCategoryCount = 3;

enum class FirmIndustry : std::uint8_t {
    Office = 0, Logistics = 1, Finance = 2, Technology = 3, Tourism = 4,
    ResourceExtraction = 5, HeavyIndustry = 6,
};
inline constexpr std::size_t FirmIndustryCount = 7;

enum class FirmSector : std::uint8_t { Commercial = 0, Industrial = 1, Office = 2 };
inline constexpr std::size_t FirmSectorCount = 3;

enum class UnemploymentReason : std::uint8_t { None, InsufficientJobs, SkillMismatch, PoorAccessibility, WeakDemand };
enum class GrowthConstraint : std::uint8_t { None, Labor, Demand, Utility, LandCost, Taxation, Accessibility };

struct HouseholdCohortState {
    std::uint64_t population = 0;
    std::uint64_t working_age_population = 0;
    double labor_force = 0.0;
    double employed = 0.0;
    double unemployed = 0.0;
    double wage_income = 0.0;
    double disposable_income = 0.0;
    double consumption_capacity = 0.0;
    double housing_cost_burden = 0.0;
    double tax_burden = 0.0;
};

struct FirmAggregateState {
    FirmIndustry industry = FirmIndustry::Office;
    FirmSector sector = FirmSector::Commercial;
    double establishment_activity = 0.0;
    double jobs_available = 0.0;
    double jobs_filled = 0.0;
    double vacancies = 0.0;
    double wage_level = 0.0;
    double wage_expenditure = 0.0;
    double revenue = 0.0;
    double operating_cost = 0.0;
    double profitability = 0.0;
    double viability = 1.0;
    double closure_pressure = 0.0;
    double expansion_pressure = 0.0;
    double external_demand = 0.0;
    double exports = 0.0;
    double imports = 0.0;
};

struct FirmInput {
    world::ChunkCoord chunk{};
    std::array<double, FirmIndustryCount> capacity_multiplier{1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0};
    double accessibility = 1.0;
    double land_value = 1.0;
    double rent_pressure = 0.0;
    double utility_reliability = 1.0;
    // Legacy generic burden retained for v1/v2 saves and non-municipal
    // callers. Authoritative municipal policy publishes the use-specific
    // burdens below so one tax change does not penalize every firm sector.
    double tax_burden = 0.0;
    double office_tax_burden = 0.0;
    double residential_tax_burden = 0.0;
    double commercial_tax_burden = 0.0;
    double industrial_tax_burden = 0.0;
    // Derived municipal household policy, expressed per resident and period.
    // Positive support raises disposable income; fees lower it.
    std::array<double, HouseholdClassCount> household_support_per_resident{};
    std::array<double, HouseholdClassCount> healthcare_fee_per_resident{};
};

// Physical job slots supplied by completed growable buildings. These are
// derived runtime inputs rather than saved economy state.
struct JobCapacityInput {
    world::ChunkCoord chunk{};
    double commercial = 0.0;
    double industrial = 0.0;
    double office = 0.0;
};

struct ExternalEconomyState {
    double consumer_demand_index = 1.0;
    double industrial_demand_index = 1.0;
    double labor_supply_index = 1.0;
    double goods_supply_index = 1.0;
    double capital_availability = 1.0;
    double import_capacity = 1.0;
    double export_capacity = 1.0;
    double regional_wage_reference = 1.0;
    double regional_condition = 1.0;
    double interest_rate = 0.035;
    double currency_index = 1.0;
};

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
    double public_safety_modifier = 1.0;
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
    std::array<HouseholdCohortState, HouseholdClassCount> household_cohorts{};
    std::array<FirmAggregateState, FirmIndustryCount> firms{};
    double household_income = 0.0;
    double household_demand = 0.0;
    double disposable_income = 0.0;
    double consumption_capacity = 0.0;
    double housing_cost_burden = 0.0;
    double tax_burden = 0.0;
    double commercial_activity = 0.0;
    double industrial_activity = 0.0;
    double office_activity = 0.0;
    double office_demand = 0.0;
    double office_jobs_available = 0.0;
    double office_jobs_filled = 0.0;
    double office_vacancies = 0.0;
    double office_tax_base = 0.0;
    double jobs_available = 0.0;
    double jobs_filled = 0.0;
    double vacancies = 0.0;
    double average_wage = 0.0;
    double firm_revenue = 0.0;
    double firm_costs = 0.0;
    double economic_output = 0.0;
    double tax_base = 0.0;
    double external_demand = 1.0;
    double external_exports = 0.0;
    double external_imports = 0.0;
    UnemploymentReason unemployment_reason = UnemploymentReason::None;
    GrowthConstraint growth_constraint = GrowthConstraint::None;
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
    double labor_force = 0.0;
    double employed = 0.0;
    double unemployed = 0.0;
    double disposable_income = 0.0;
    double consumption = 0.0;
    double consumption_capacity = 0.0;
    double housing_cost_burden = 0.0;
    double tax_burden = 0.0;
    double jobs_available = 0.0;
    double jobs_filled = 0.0;
    double vacancies = 0.0;
    double average_wage = 0.0;
    double commercial_activity = 0.0;
    double industrial_activity = 0.0;
    double office_activity = 0.0;
    double office_demand = 0.0;
    double office_jobs_available = 0.0;
    double office_jobs_filled = 0.0;
    double office_vacancies = 0.0;
    double office_tax_base = 0.0;
    double firm_revenue = 0.0;
    double firm_costs = 0.0;
    double economic_output = 0.0;
    double tax_base = 0.0;
    double external_exports = 0.0;
    double external_imports = 0.0;
    std::array<double, HouseholdClassCount> household_class_population{};
    std::array<double, FirmIndustryCount> firm_revenue_by_industry{};
    std::array<double, FirmIndustryCount> firm_vacancies_by_industry{};
    double trade_volume = 0.0;
    double infrastructure_condition = 1.0;
    std::array<double, SectorCount> infrastructure_target{1.0, 1.0, 1.0};
    std::array<double, SectorCount> infrastructure_modifier{1.0, 1.0, 1.0};
    std::array<double, SectorCount> effective_productivity{1.0, 1.0, 1.0};
};

struct EconomyTickMetrics {
    double household_firm_ms = 0.0;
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
    bool enable_household_economy = true;
    bool enable_firm_activity = true;
    double commercial_job_share = 0.45;
    double industrial_job_share = 0.30;
    double office_job_share = 0.18;
    double office_high_skill_weight = 0.45;
    double office_land_value_penalty = 0.12;
    double office_congestion_penalty = 0.18;
    std::array<double, HouseholdClassCount> household_participation{0.55, 0.75, 0.85};
    std::array<double, HouseholdClassCount> consumption_propensity{0.92, 0.80, 0.65};
    std::array<double, HouseholdClassCount> housing_cost_burden{0.30, 0.24, 0.18};
    std::array<double, HouseholdClassCount> tax_burden{0.08, 0.07, 0.06};
    double external_demand_response = 0.30;
    double firm_closure_rate = 0.08;
    double firm_expansion_rate = 0.06;
    InfrastructureFeedbackConfig infrastructure_feedback{};
};

struct EconomyDiagnostics {
    EconomyTotals totals{};
    double wage_income = 0.0;
    double household_consumption = 0.0;
    double firm_revenue = 0.0;
    double firm_costs = 0.0;
    double economic_output = 0.0;
    double municipal_tax_base = 0.0;
    double imports = 0.0;
    double exports = 0.0;
    UnemploymentReason dominant_unemployment_reason = UnemploymentReason::None;
    GrowthConstraint dominant_growth_constraint = GrowthConstraint::None;
    bool finite = true;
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
    double external_demand_multiplier = 1.0;
    double employment_multiplier = 1.0;
    double export_capacity_multiplier = 1.0;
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
    std::vector<FirmInput> firm_inputs;
    ExternalEconomyState external_economy{};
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
    [[nodiscard]] std::size_t chunk_count() const noexcept { return states_.size(); }
    [[nodiscard]] const EconomyChunkState& chunk_at(std::size_t index) const noexcept { return states_[index]; }
    [[nodiscard]] EconomyChunkState& chunk_at(std::size_t index) noexcept { return states_[index]; }
    [[nodiscard]] EconomyTotals totals() const noexcept;
    [[nodiscard]] EconomyDiagnostics diagnostics() const noexcept;
    [[nodiscard]] ExternalEconomyState external_economy() const noexcept { return external_economy_; }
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
    void set_firm_inputs(std::span<const FirmInput> inputs);
    [[nodiscard]] std::span<const FirmInput> firm_inputs() const noexcept { return firm_inputs_; }
    void set_job_capacity_inputs(std::span<const JobCapacityInput> inputs);
    [[nodiscard]] std::span<const JobCapacityInput> job_capacity_inputs() const noexcept { return job_capacity_inputs_; }
    void set_external_economy(const ExternalEconomyState& state) noexcept;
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
    // Tick-local scratch, not persistent simulation state. Resized on each use
    // so restoring a differently sized world cannot leave stale scheduling data.
    std::vector<bool> tick_due_;
    std::vector<std::uint64_t> tick_deltas_;
    std::vector<std::uint32_t> tick_substeps_;
    std::array<EconomyTotals, EconomyStageCount> stage_totals_{};
    EconomyClampStats clamp_stats_{};
    std::vector<InfrastructureServiceInput> infrastructure_services_;
    std::uint64_t infrastructure_input_generation_ = 0;
    std::uint64_t infrastructure_service_age_ = 0;
    std::uint64_t last_infrastructure_update_tick_ = std::numeric_limits<std::uint64_t>::max();
    std::vector<OutcomeModifierInput> outcome_modifiers_;
    std::vector<FirmInput> firm_inputs_;
    std::vector<JobCapacityInput> job_capacity_inputs_;
    bool job_capacity_inputs_enabled_ = false;
    ExternalEconomyState external_economy_{};
    std::uint64_t outcome_input_generation_ = 0;
    std::uint64_t outcome_state_age_ = 0;
    bool stage_totals_valid_ = false;

    void update_household_and_firm_state(const EconomyShock& shock) noexcept;
};

} // namespace metroplex::economy

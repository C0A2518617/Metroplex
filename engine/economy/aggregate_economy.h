#pragma once

#include "engine/world/chunk_world.h"
#include "engine/economy/household_resilience.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>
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

struct SkillLaborMarketState {
    std::array<double, EmploymentCategoryCount> supply{};
    std::array<double, EmploymentCategoryCount> required{};
    // Qualified capacity before market-demand and accessibility reductions.
    std::array<double, EmploymentCategoryCount> filled{};
    std::array<double, EmploymentCategoryCount> shortage{};
};

// Monthly physical GPU supply chain, in GPU-equivalent units. Investment is
// paid from realized operating surplus and consumes manufacturing inventory.
struct GpuMarketState {
    double price = 1.0;
    double component_inventory = 0.0;
    double gpu_inventory = 0.0;
    double installed_capacity = 0.0;
    double pending_capacity = 0.0;
    double component_output = 0.0;
    double gpu_output = 0.0;
    double demand = 0.0;
    double sales = 0.0;
    double investment_spending = 0.0;
    double manufacturing_materials_used = 0.0;
    double operating_surplus = 0.0;
    double component_imports = 0.0;
    double component_exports = 0.0;
    bool initialized = false;
};

struct GpuMarketInput {
    double component_jobs = 0.0;
    double manufacturing_jobs = 0.0;
    double research_jobs = 0.0;
    double neighboring_research_jobs = 0.0;
    double component_imports = 0.0;
    double retail_jobs = 0.0;
    double data_center_jobs = 0.0;
    double office_jobs = 0.0;
    double power_ratio = 1.0;
    double water_ratio = 1.0;
    double high_skill_ratio = 1.0;
    double demand_index = 1.0;
    double capital_availability = 1.0;
    double interest_rate = 0.035;
    double manufacturing_materials_available = 0.0;
    double manufacturing_material_price = 1.0;
    double manufacturing_base_revenue = 0.0;
    double manufacturing_operating_cost = 0.0;
};

[[nodiscard]] GpuMarketState advance_gpu_market(const GpuMarketState& previous,
    const GpuMarketInput& input) noexcept;

enum class PrivateUtilityKind : std::uint8_t {
    Water = 0, Sanitation = 1, BusinessSolarStorage = 2
};
struct PrivateUtilityAssetState {
    std::uint64_t building_id = 0;
    std::uint32_t chunk_index = 0;
    PrivateUtilityKind kind = PrivateUtilityKind::Water;
    double installed_capacity = 0.0;
    double pending_capacity = 0.0;
    std::uint64_t pending_ready_tick = 0;
    double capital_debt = 0.0;
    double last_operating_capacity = 0.0;
    double last_capex = 0.0;
    double last_maintenance = 0.0;
    double last_materials_used = 0.0;
    double last_construction_labor = 0.0;
};
struct PrivateUtilityAssetInput {
    double floor_area = 0.0;
    double staffed_jobs = 0.0;
    double unmet_demand = 0.0;
    double power_reliability = 1.0;
    double firm_revenue = 0.0;
    double firm_operating_cost = 0.0;
    double external_capital_availability = 1.0;
    double interest_rate = 0.035;
    double manufacturing_inventory = 0.0;
    double manufacturing_price = 1.0;
    double unemployed_labor = 0.0;
    std::uint64_t tick = 0;
};
[[nodiscard]] PrivateUtilityAssetState advance_private_utility_asset(
    const PrivateUtilityAssetState& previous,
    const PrivateUtilityAssetInput& input) noexcept;

enum class FirmIndustry : std::uint8_t {
    Office = 0, Logistics = 1, Finance = 2, Technology = 3, Tourism = 4,
    ResourceExtraction = 5, HeavyIndustry = 6,
    GpuComponents = 7, GpuManufacturing = 8, GpuResearch = 9,
    GpuRetail = 10, DataCenter = 11, PrivateHealthcare = 12,
    PrivateSecurity = 13, PrivateWaste = 14, Retail = 15,
    FoodServices = 16, PrivateEducation = 17,
    PrivateWater = 18, PrivateSanitation = 19,
};
inline constexpr std::size_t FirmIndustryCount = 20;
[[nodiscard]] std::string_view firm_industry_name(FirmIndustry industry) noexcept;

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
    double water_demand = 0.0;
    double water_received = 0.0;
    double solid_waste_generated = 0.0;
    double solid_waste_handled = 0.0;
};

// Derived from this month's measured utility service; category order is
// residential, commercial (including office), industrial.
struct IndustryResourceInput {
    std::array<double, 3> water_demand_by_category{};
    std::array<double, 3> water_delivered_by_category{};
    double solid_waste_handling_capacity = 0.0;
};

struct FirmInput {
    world::ChunkCoord chunk{};
    std::array<double, FirmIndustryCount> capacity_multiplier = [] {
        std::array<double, FirmIndustryCount> values{};
        values.fill(1.0);
        return values;
    }();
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

// Exports are a destination of production, not additional production.
double nominal_value_added(const EconomyChunkState& state) noexcept;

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

// A balanced attribution of the existing city economy to active industries.
// Monetary flows (output, value added, income, revenue) use city-month units.
// GDP and firm tax base are allocated by realized firm revenue; employment is
// allocated by filled jobs. The arrays sum to the corresponding city totals.
struct IndustryDependencyStatistics {
    std::array<double, FirmIndustryCount> gross_product{};
    std::array<double, FirmIndustryCount> employment{};
    std::array<double, FirmIndustryCount> firm_tax_base{};
    std::array<double, FirmIndustryCount> business_tax_revenue{};
    std::array<double, FirmIndustryCount> exports{};
    double city_gross_product = 0.0;
    double city_employment = 0.0;
    double city_firm_tax_base = 0.0;
    double city_business_tax_revenue = 0.0;
    double city_exports = 0.0;
};

struct BuildingTenantInput {
    std::uint64_t building_id = 0U;
    std::uint32_t chunk_index = 0U;
    double floor_area = 0.0;
    // Residential, commercial, industrial, mixed, office.
    std::array<double, 5U> use_shares{};
};

struct BuildingTenantState {
    std::uint64_t building_id = 0U;
    std::uint32_t chunk_index = 0U;
    double residential_floor_area = 0.0;
    double vacant_business_floor_area = 0.0;
    std::array<double, FirmIndustryCount> floor_area{};
    std::array<double, FirmIndustryCount> employment{};
    std::array<double, FirmIndustryCount> revenue{};
};

[[nodiscard]] std::vector<BuildingTenantState> allocate_building_tenants(
    std::span<const BuildingTenantInput> buildings,
    std::span<const EconomyChunkState> chunks);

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

enum class BusinessCyclePhase : std::uint8_t {
    Expansion, Peak, Contraction, Trough, Recovery
};

enum class EssentialService : std::uint8_t {
    Power, PotableWater, Sanitation, Waste, Healthcare, Safety, Education
};
inline constexpr std::size_t EssentialServiceCount = 7;
inline constexpr std::size_t PollutionCohortCount = 5; // three incomes, newcomers, visitors

struct ResidualServiceInput {
    std::array<double, EssentialServiceCount> demand{};
    std::array<double, EssentialServiceCount> public_capacity{};
    std::array<double, EssentialServiceCount> private_capacity{};
    std::array<double, EssentialServiceCount> household_capacity{};
    double private_price = 1.0;
    double household_income = 1.0;
    // Prior-period disposable income and residents by income class. The
    // service market spends at most 15% of each class's own income.
    std::array<double, HouseholdClassCount> income_by_class{};
    std::array<double, HouseholdClassCount> population_by_class{};
    double water_source = 0.0;
    double treatment_capacity = 0.0;
    double nonpotable_water_demand = 0.0;
    double nonpotable_public_capacity = 0.0;
    // Externally bottled drinking water is a separate physical source.
    double bottled_water_available = 0.0;
    // Untapped groundwater that can actually be extracted locally this month.
    double groundwater_available = 0.0;
    // Fire-specific gap; sprinklers cannot substitute for police.
    double fire_shortage = 0.0;
    double business_power_demand = 0.0;
    double pollution_load = 0.0;
};

struct ResidualServiceState {
    std::array<double, EssentialServiceCount> public_delivered{};
    std::array<double, EssentialServiceCount> private_delivered{};
    std::array<double, EssentialServiceCount> household_delivered{};
    std::array<double, EssentialServiceCount> informal_delivered{};
    std::array<double, EssentialServiceCount> unmet{};
    double potable_water_produced = 0.0;
    double potable_water_consumed = 0.0;
    double private_water_consumed = 0.0;
    double household_water_consumed = 0.0;
    double untreated_water = 0.0;
    double private_operating_cost = 0.0;
    double nonpotable_water_delivered = 0.0;
    double nonpotable_water_unmet = 0.0;
    double bottled_water_consumed = 0.0;
    double bottled_water_imports = 0.0;
    double bottled_water_import_cost = 0.0;
    double well_water_consumed = 0.0;
    double sprinkler_fire_capacity = 0.0;
    double business_power_self_supplied = 0.0;
    double business_power_unmet = 0.0;
    double household_filtered_water = 0.0;
    std::array<double, HouseholdClassCount> private_spending_by_class{};
    std::array<double, HouseholdClassCount> service_access_by_class{};
    HouseholdResilienceState resilience{};
    std::array<double, PollutionCohortCount> cumulative_exposure{};
    std::array<double, PollutionCohortCount> adaptation{};
};

// All amounts are per accounting period. Inputs are proposals; realized
// construction is bounded by both workers and materials.
struct BusinessCycleState {
    std::uint64_t last_period_tick = 0;
    bool initialized = false;
    double previous_output = 0.0;
    double output = 0.0;
    double growth = 0.0;
    double demand_multiplier = 1.0;
    double local_income_impulse = 0.0;
    double public_investment = 0.0;
    double local_procurement_share = 0.5;
    double private_construction = 0.0;
    double construction_labor_capacity = 0.0;
    double construction_material_capacity = 0.0;
    double realized_public_construction = 0.0;
    double realized_private_construction = 0.0;
    double imported_materials = 0.0;
    double external_bootstrap_construction = 0.0;
    double realized_external_bootstrap = 0.0;
    BusinessCyclePhase phase = BusinessCyclePhase::Expansion;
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
    BusinessCycleState cycle{};
    std::vector<ResidualServiceState> residual_services;
    std::vector<BuildingTenantState> building_tenants;
    std::vector<GpuMarketState> gpu_markets;
    std::vector<PrivateUtilityAssetState> private_utility_assets;
};

class AggregateEconomy {
public:
    explicit AggregateEconomy(const world::ChunkWorld& world, EconomyConfig config = {});

    [[nodiscard]] const EconomyConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::span<const EconomyChunkState> chunks() const noexcept { return states_; }
    [[nodiscard]] std::span<const BuildingTenantState> building_tenants() const noexcept {
        return building_tenants_;
    }
    [[nodiscard]] const BuildingTenantState* find_building_tenants(
        std::uint64_t building_id) const noexcept;
    [[nodiscard]] std::span<const GpuMarketState> gpu_markets() const noexcept {
        return gpu_markets_;
    }
    [[nodiscard]] std::span<const PrivateUtilityAssetState>
        private_utility_assets() const noexcept { return private_utility_assets_; }
    void reconcile_building_tenants(std::span<const BuildingTenantInput> buildings);
    [[nodiscard]] std::span<EconomyChunkState> chunks() noexcept { return states_; }
    [[nodiscard]] std::size_t chunk_count() const noexcept { return states_.size(); }
    [[nodiscard]] const EconomyChunkState& chunk_at(std::size_t index) const noexcept { return states_[index]; }
    [[nodiscard]] EconomyChunkState& chunk_at(std::size_t index) noexcept { return states_[index]; }
    [[nodiscard]] EconomyTotals totals() const noexcept;
    // Revenue order: commercial property, industrial property, office property.
    [[nodiscard]] IndustryDependencyStatistics industry_dependency_statistics(
        std::array<double, 3> realized_business_tax_revenue = {}) const noexcept;
    [[nodiscard]] EconomyDiagnostics diagnostics() const noexcept;
    [[nodiscard]] ExternalEconomyState external_economy() const noexcept { return external_economy_; }
    [[nodiscard]] const BusinessCycleState& cycle_state() const noexcept { return cycle_; }
    // Lagged month signal for real public bids and private permit reservation.
    [[nodiscard]] double construction_cost_multiplier() const noexcept;
    [[nodiscard]] double private_construction_capacity() const noexcept;
    // Conservative monthly transferable surplus; NOT a cash debit/posting API.
    // IDs must be verified private buildings of the SAME ledger owner by caller.
    // Ledger persists the single accounting-period receipt and actual cash stock.
    [[nodiscard]] double private_development_operating_surplus(
        std::span<const std::uint64_t> owned_building_ids) const;
    // Monthly rent reaching a private owner: the housing cost households already
    // pay, in proportion to the owner's share of each chunk's completed dwellings.
    // Both spans are indexed by chunk. Like the surplus, this is not a cash debit.
    [[nodiscard]] double private_development_housing_rent(
        std::span<const double> owned_capacity, std::span<const std::uint64_t> total_capacity) const;
    [[nodiscard]] double gpu_land_value_pressure(std::size_t chunk_index) const noexcept;
    [[nodiscard]] double building_gpu_market_viability(
        std::uint64_t building_id) const noexcept;
    [[nodiscard]] const SkillLaborMarketState& skill_labor_market() const noexcept {
        return skill_labor_market_;
    }
    void set_public_investment(double spending, double local_procurement_share) noexcept;
    void set_construction_market(double private_pipeline, double labor_capacity,
        double material_capacity) noexcept;
    void set_external_bootstrap_construction(double cost) noexcept;
    void set_residual_service_inputs(std::span<const ResidualServiceInput> inputs);
    void set_industry_resource_inputs(std::span<const IndustryResourceInput> inputs);
    [[nodiscard]] std::span<const ResidualServiceState> residual_services() const noexcept {
        return residual_services_;
    }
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
        const EconomyShock& shock = {},
        std::span<const std::uint64_t> private_owner_ids = {},
        double* private_surplus = nullptr);

private:
    [[nodiscard]] bool validate_building_tenants() const noexcept;
    [[nodiscard]] bool validate_invariants_impl(bool tenant_snapshot_checked) const noexcept;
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
    std::array<double, EmploymentCategoryCount> cached_job_skill_required_{};
    bool job_skill_required_dirty_ = true;
    ExternalEconomyState external_economy_{};
    std::uint64_t outcome_input_generation_ = 0;
    std::uint64_t outcome_state_age_ = 0;
    bool stage_totals_valid_ = false;
    BusinessCycleState cycle_{};
    std::vector<ResidualServiceInput> residual_service_inputs_;
    std::vector<IndustryResourceInput> industry_resource_inputs_;
    bool industry_resource_inputs_enabled_ = false;
    std::vector<ResidualServiceState> residual_services_;
    std::vector<BuildingTenantState> building_tenants_;
    // The tenant snapshot is owned and exposed only through const views. These
    // value-only checks follow it on copy/move; chunk-count changes require a
    // new check. Neither field is simulation state or part of persistence.
    bool building_tenants_valid_ = true;
    std::size_t validated_tenant_chunk_count_ = 0U;
    std::vector<GpuMarketState> gpu_markets_;
    std::vector<PrivateUtilityAssetState> private_utility_assets_;
    std::vector<std::array<double, 3U>> private_utility_maintenance_by_chunk_;
    std::vector<double> business_solar_capacity_by_chunk_;
    SkillLaborMarketState skill_labor_market_{};

    void update_household_and_firm_state(const EconomyShock& shock) noexcept;
    void update_business_cycle(std::uint64_t tick) noexcept;
    void update_gpu_markets() noexcept;
    void update_private_utility_assets() noexcept;
    void update_residual_services() noexcept;
};

} // namespace metroplex::economy

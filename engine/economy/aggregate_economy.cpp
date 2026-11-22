#include "engine/economy/aggregate_economy.h"
#include "engine/economy/household_cohort_allocation.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>
#include <numeric>
#include <unordered_map>

namespace metroplex::economy {
double nominal_value_added(const EconomyChunkState& state) noexcept {
    double output = 0.0;
    for (const auto& sector : state.sectors)
        output += std::max(0.0, sector.production) * std::max(0.0, sector.price);
    return std::max(0.0, output - std::max(0.0, state.external_imports));
}

namespace {

constexpr std::array<double, SectorCount> kLaborShares{0.38, 0.32, 0.30};
constexpr std::array<double, SectorCount> kProductivity{1.15, 1.0, 0.85};
constexpr std::array<double, SectorCount> kDemandShares{1.0, 0.62, 0.78};
constexpr std::array<double, EmploymentCategoryCount> kFoodSkills{0.60, 0.30, 0.10};
constexpr std::array<double, EmploymentCategoryCount> kManufacturingSkills{0.20, 0.60, 0.20};
constexpr std::array<double, EmploymentCategoryCount> kCommercialSkills{0.55, 0.35, 0.10};
constexpr std::array<double, EmploymentCategoryCount> kOfficeSkills{0.10, 0.35, 0.55};
constexpr double kMinimumPrice = 0.25;
constexpr double kMaximumPrice = 4.0;
constexpr double kMinimumProductivity = 0.25;
constexpr double kMaximumProductivity = 2.5;
constexpr std::array<double, HouseholdClassCount> kHouseholdClassWageWeights{0.72, 1.0, 1.55};
constexpr std::array<double, HouseholdClassCount> kFallbackHouseholdShares{0.50, 0.35, 0.15};
double gpu_adoption(const GpuMarketState& market) noexcept {
    if (!market.initialized || market.demand <= 0.0) return 0.0;
    const auto availability = std::clamp(market.sales / market.demand, 0.0, 1.0);
    const auto affordability = std::clamp(1.25 -
        market.price * 0.25, 0.0, 1.0);
    return availability * affordability;
}
constexpr std::array<double, FirmIndustryCount> kIndustryWeights{
    0.16, 0.08, 0.06, 0.06, 0.06, 0.05, 0.05,
    0.04, 0.06, 0.05, 0.04, 0.03, 0.04, 0.04, 0.04,
    0.06, 0.04, 0.04, 0.035, 0.035};
constexpr std::array<double, FirmIndustryCount> kIndustryWageWeights{
    0.92, 1.00, 1.28, 1.35, 1.05, 1.08, 1.22,
    1.14, 1.26, 1.55, 1.08, 1.42, 1.30, 1.04, 0.98,
    0.94, 0.88, 1.24, 1.12, 1.10};
constexpr std::array<double, FirmIndustryCount> kIndustryWaterIntensity{
    0.18, 0.20, 0.12, 0.20, 0.35, 0.60, 0.90,
    0.45, 0.60, 0.18, 0.12, 0.75, 0.55, 0.15, 0.30,
    0.25, 0.45, 0.30, 0.80, 0.40};
constexpr std::array<double, FirmIndustryCount> kIndustryWasteIntensity{
    0.04, 0.12, 0.03, 0.05, 0.10, 0.30, 0.45,
    0.25, 0.30, 0.04, 0.10, 0.08, 0.12, 0.06, 0.18,
    0.16, 0.24, 0.08, 0.12, 0.20};
constexpr std::array<FirmSector, FirmIndustryCount> kIndustrySectors{
    FirmSector::Office, FirmSector::Commercial, FirmSector::Commercial,
    FirmSector::Commercial, FirmSector::Commercial, FirmSector::Industrial,
    FirmSector::Industrial, FirmSector::Industrial, FirmSector::Industrial,
    FirmSector::Office, FirmSector::Commercial, FirmSector::Office,
    FirmSector::Commercial, FirmSector::Commercial, FirmSector::Commercial,
    FirmSector::Commercial, FirmSector::Commercial, FirmSector::Commercial,
    FirmSector::Industrial, FirmSector::Industrial};
constexpr double industry_sector_weight(FirmSector sector) {
    double result = 0.0;
    for (std::size_t i = 0; i < FirmIndustryCount; ++i)
        if (kIndustrySectors[i] == sector) result += kIndustryWeights[i];
    return result;
}
constexpr double kOfficeIndustryWeight = industry_sector_weight(FirmSector::Office);
constexpr double kCommercialIndustryWeight = industry_sector_weight(FirmSector::Commercial);
constexpr double kIndustrialIndustryWeight = industry_sector_weight(FirmSector::Industrial);

double clamp_finite(double value, double minimum, double maximum, double fallback) noexcept {
    if (!std::isfinite(value)) return fallback;
    return std::clamp(value, minimum, maximum);
}

double safe_ratio(double numerator, double denominator, double fallback = 0.0) noexcept {
    if (!std::isfinite(numerator) || !std::isfinite(denominator) || denominator <= 0.0) return fallback;
    return numerator / denominator;
}

// Keep invariant validation on scalar fields. An initializer_list materializes
// every value in a temporary array before checking the first one, which is
// disproportionately expensive in the per-tick validation pass.
template <typename... Values>
bool all_finite(Values... values) noexcept {
    return (... && std::isfinite(values));
}

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash * 0x100000001B3ULL;
}

std::uint64_t double_bits(double value) noexcept {
    return std::bit_cast<std::uint64_t>(value);
}

double coordinate_factor(world::ChunkCoord coord) noexcept {
    const auto x = static_cast<std::uint32_t>(coord.x);
    const auto y = static_cast<std::uint32_t>(coord.y);
    const auto value = (static_cast<std::uint64_t>(x) * 0x9E3779B97F4A7C15ULL) ^
        (static_cast<std::uint64_t>(y) * 0xBF58476D1CE4E5B9ULL);
    return 0.65 + static_cast<double>(value % 81ULL) / 100.0;
}

double resident_labor_force(const world::PopulationAggregate& aggregate,
    const std::array<double, HouseholdClassCount>& participation,
    double external_labor_supply_index) noexcept {
    const auto counts=detail::household_cohort_counts(aggregate);
    double labor_force = 0.0;
    for (std::size_t class_index = 0; class_index < HouseholdClassCount; ++class_index) {
        const auto working_age=counts.working_age[class_index];
        labor_force += std::min(static_cast<double>(working_age), static_cast<double>(working_age) *
            participation[class_index] * external_labor_supply_index);
    }
    return std::clamp(labor_force, 0.0, static_cast<double>(aggregate.working_age_population));
}

} // namespace

std::string_view firm_industry_name(FirmIndustry industry) noexcept {
    constexpr std::array<std::string_view, FirmIndustryCount> names{
        "Office", "Logistics", "Finance", "Technology", "Tourism",
        "Resource extraction", "Heavy industry", "GPU components",
        "GPU manufacturing", "GPU research", "GPU retail", "Data center",
        "Private healthcare", "Private security", "Private waste",
        "Retail", "Food services", "Private education",
        "Private water", "Private sanitation"};
    const auto index = static_cast<std::size_t>(industry);
    return index < names.size() ? names[index] : "Unknown";
}

AggregateEconomy::AggregateEconomy(const world::ChunkWorld& world, EconomyConfig config)
    : world_(world), config_(config), states_(world.chunks().size()), last_local_tick_(world.chunks().size(), std::numeric_limits<std::uint64_t>::max()),
      infrastructure_services_(world.chunks().size()), outcome_modifiers_(world.chunks().size()), firm_inputs_(world.chunks().size()),
      job_capacity_inputs_(world.chunks().size()), residual_service_inputs_(world.chunks().size()),
      industry_resource_inputs_(world.chunks().size()),
      residual_services_(world.chunks().size()), gpu_markets_(world.chunks().size()),
      private_utility_maintenance_by_chunk_(world.chunks().size()),
      business_solar_capacity_by_chunk_(world.chunks().size()) {
    validated_tenant_chunk_count_ = states_.size();
    config_.warm_period = std::max<std::uint32_t>(1, config_.warm_period);
    config_.cold_period = std::max(config_.warm_period, std::max<std::uint32_t>(1, config_.cold_period));
    config_.warm_substeps = std::max<std::uint32_t>(1, config_.warm_substeps);
    config_.cold_substeps = std::max(config_.warm_substeps, std::max<std::uint32_t>(1, config_.cold_substeps));
    config_.infrastructure_feedback.minimum_productivity = std::clamp(
        clamp_finite(config_.infrastructure_feedback.minimum_productivity, 0.01, 1.0, 0.40), 0.01, 1.0);
    config_.infrastructure_feedback.degradation_rate = std::clamp(
        clamp_finite(config_.infrastructure_feedback.degradation_rate, 0.0, 1.0, 0.12), 0.0, 1.0);
    config_.infrastructure_feedback.recovery_rate = std::clamp(
        clamp_finite(config_.infrastructure_feedback.recovery_rate, 0.0, 1.0, 0.05), 0.0, 1.0);
    config_.infrastructure_feedback.power_weight = std::max(
        0.0, clamp_finite(config_.infrastructure_feedback.power_weight, 0.0, 1.0, 0.50));
    config_.infrastructure_feedback.water_weight = std::max(
        0.0, clamp_finite(config_.infrastructure_feedback.water_weight, 0.0, 1.0, 0.30));
    config_.infrastructure_feedback.sewage_weight = std::max(
        0.0, clamp_finite(config_.infrastructure_feedback.sewage_weight, 0.0, 1.0, 0.20));
    const auto weight_total = config_.infrastructure_feedback.power_weight +
        config_.infrastructure_feedback.water_weight + config_.infrastructure_feedback.sewage_weight;
    if (weight_total <= 0.0) {
        config_.infrastructure_feedback.power_weight = 0.50;
        config_.infrastructure_feedback.water_weight = 0.30;
        config_.infrastructure_feedback.sewage_weight = 0.20;
    } else {
        config_.infrastructure_feedback.power_weight /= weight_total;
        config_.infrastructure_feedback.water_weight /= weight_total;
        config_.infrastructure_feedback.sewage_weight /= weight_total;
    }
    for (auto& sensitivity : config_.infrastructure_feedback.sector_sensitivity) {
        sensitivity = std::clamp(clamp_finite(sensitivity, 0.0, 1.0, 0.5), 0.0, 1.0);
    }
    config_.commercial_job_share = std::clamp(clamp_finite(config_.commercial_job_share, 0.0, 1.0, 0.45), 0.0, 1.0);
    config_.industrial_job_share = std::clamp(clamp_finite(config_.industrial_job_share, 0.0, 1.0, 0.30), 0.0, 1.0);
    config_.office_job_share = std::clamp(clamp_finite(config_.office_job_share, 0.0, 1.0, 0.18), 0.0, 1.0);
    config_.office_high_skill_weight = std::clamp(clamp_finite(config_.office_high_skill_weight, 0.0, 1.0, 0.45), 0.0, 1.0);
    config_.office_land_value_penalty = std::clamp(clamp_finite(config_.office_land_value_penalty, 0.0, 1.0, 0.12), 0.0, 1.0);
    config_.office_congestion_penalty = std::clamp(clamp_finite(config_.office_congestion_penalty, 0.0, 1.0, 0.18), 0.0, 1.0);
    config_.external_demand_response = std::clamp(clamp_finite(config_.external_demand_response, 0.0, 1.0, 0.30), 0.0, 1.0);
    config_.firm_closure_rate = std::clamp(clamp_finite(config_.firm_closure_rate, 0.0, 1.0, 0.08), 0.0, 1.0);
    config_.firm_expansion_rate = std::clamp(clamp_finite(config_.firm_expansion_rate, 0.0, 1.0, 0.06), 0.0, 1.0);
    for (auto& value : config_.household_participation) value = std::clamp(clamp_finite(value, 0.0, 1.0, 0.75), 0.0, 1.0);
    for (auto& value : config_.consumption_propensity) value = std::clamp(clamp_finite(value, 0.0, 1.0, 0.80), 0.0, 1.0);
    for (auto& value : config_.housing_cost_burden) value = std::clamp(clamp_finite(value, 0.0, 1.0, 0.24), 0.0, 1.0);
    for (auto& value : config_.tax_burden) value = std::clamp(clamp_finite(value, 0.0, 1.0, 0.07), 0.0, 1.0);

    for (std::size_t chunk_index = 0; chunk_index < states_.size(); ++chunk_index) {
        const auto& aggregate = world_.chunks()[chunk_index].aggregate();
        infrastructure_services_[chunk_index].chunk = world_.chunks()[chunk_index].coord();
        outcome_modifiers_[chunk_index].chunk = world_.chunks()[chunk_index].coord();
        firm_inputs_[chunk_index].chunk = world_.chunks()[chunk_index].coord();
        job_capacity_inputs_[chunk_index].chunk = world_.chunks()[chunk_index].coord();
        const auto factor = coordinate_factor(world_.chunks()[chunk_index].coord());
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            auto& sector = states_[chunk_index].sectors[sector_index];
            sector.productivity = clamp_finite(factor * (0.95 + static_cast<double>(sector_index) * 0.025), kMinimumProductivity, kMaximumProductivity, 1.0);
            sector.effective_productivity = sector.productivity;
            sector.price = 1.0;
            sector.inventory = static_cast<double>(aggregate.households) * kDemandShares[sector_index] * 0.15 * factor;
        }
        for (std::size_t industry = 0; industry < FirmIndustryCount; ++industry) {
            states_[chunk_index].firms[industry].industry = static_cast<FirmIndustry>(industry);
            states_[chunk_index].firms[industry].sector = kIndustrySectors[industry];
        }
    }
}

void AggregateEconomy::set_job_capacity_inputs(std::span<const JobCapacityInput> inputs) {
    job_capacity_inputs_enabled_ = true;
    bool changed = false;
    if (inputs.size() == job_capacity_inputs_.size()) {
        for (std::size_t index = 0; index < inputs.size(); ++index) {
            JobCapacityInput sanitized = inputs[index];
            sanitized.commercial = clamp_finite(sanitized.commercial, 0.0, 1.0e12, 0.0);
            sanitized.industrial = clamp_finite(sanitized.industrial, 0.0, 1.0e12, 0.0);
            sanitized.office = clamp_finite(sanitized.office, 0.0, 1.0e12, 0.0);
            if (sanitized.chunk.x != job_capacity_inputs_[index].chunk.x ||
                sanitized.chunk.y != job_capacity_inputs_[index].chunk.y ||
                sanitized.commercial != job_capacity_inputs_[index].commercial ||
                sanitized.industrial != job_capacity_inputs_[index].industrial ||
                sanitized.office != job_capacity_inputs_[index].office) {
                job_capacity_inputs_[index] = sanitized;
                changed = true;
            }
        }
    } else {
        changed = true;
        std::fill(job_capacity_inputs_.begin(), job_capacity_inputs_.end(), JobCapacityInput{});
        for (std::size_t index = 0; index < job_capacity_inputs_.size(); ++index) {
            job_capacity_inputs_[index].chunk = world_.chunks()[index].coord();
        }
        for (const auto& input : inputs) {
            for (std::size_t index = 0; index < world_.chunks().size(); ++index) {
                if (world_.chunks()[index].coord() == input.chunk) {
                    job_capacity_inputs_[index] = input;
                    break;
                }
            }
        }
        for (auto& input : job_capacity_inputs_) {
            input.commercial = clamp_finite(input.commercial, 0.0, 1.0e12, 0.0);
            input.industrial = clamp_finite(input.industrial, 0.0, 1.0e12, 0.0);
            input.office = clamp_finite(input.office, 0.0, 1.0e12, 0.0);
        }
    }
    if (changed) job_skill_required_dirty_ = true;
}

void AggregateEconomy::set_firm_inputs(std::span<const FirmInput> inputs) {
    std::fill(firm_inputs_.begin(), firm_inputs_.end(), FirmInput{});
    for (std::size_t index = 0; index < firm_inputs_.size(); ++index) firm_inputs_[index].chunk = world_.chunks()[index].coord();
    if (inputs.size() == firm_inputs_.size()) {
        for (std::size_t index = 0; index < inputs.size(); ++index) firm_inputs_[index] = inputs[index];
    } else {
        for (const auto& input : inputs) {
            for (std::size_t index = 0; index < world_.chunks().size(); ++index) {
                if (world_.chunks()[index].coord() == input.chunk) { firm_inputs_[index] = input; break; }
            }
        }
    }
    for (std::size_t index = 0; index < firm_inputs_.size(); ++index) {
        auto& input = firm_inputs_[index];
        input.chunk = world_.chunks()[index].coord();
        input.accessibility = std::clamp(clamp_finite(input.accessibility, 0.0, 1.0, 1.0), 0.0, 1.0);
        input.land_value = std::clamp(clamp_finite(input.land_value, 0.0, 4.0, 1.0), 0.0, 4.0);
        input.rent_pressure = std::clamp(clamp_finite(input.rent_pressure, 0.0, 1.0, 0.0), 0.0, 1.0);
        input.utility_reliability = std::clamp(clamp_finite(input.utility_reliability, 0.0, 1.0, 1.0), 0.0, 1.0);
        input.tax_burden = std::clamp(clamp_finite(input.tax_burden, 0.0, 1.0, 0.0), 0.0, 1.0);
        input.office_tax_burden = std::clamp(clamp_finite(input.office_tax_burden, 0.0, 1.0, 0.0), 0.0, 1.0);
        input.residential_tax_burden = std::clamp(clamp_finite(input.residential_tax_burden, 0.0, 1.0, 0.0), 0.0, 1.0);
        input.commercial_tax_burden = std::clamp(clamp_finite(input.commercial_tax_burden, 0.0, 1.0, 0.0), 0.0, 1.0);
        input.industrial_tax_burden = std::clamp(clamp_finite(input.industrial_tax_burden, 0.0, 1.0, 0.0), 0.0, 1.0);
        for (auto& value : input.household_support_per_resident)
            value = clamp_finite(value, 0.0, 500.0, 0.0);
        for (auto& value : input.healthcare_fee_per_resident)
            value = clamp_finite(value, 0.0, 500.0, 0.0);
        for (auto& multiplier : input.capacity_multiplier) multiplier = std::clamp(clamp_finite(multiplier, 0.0, 4.0, 1.0), 0.0, 4.0);
    }
}

void AggregateEconomy::reconcile_building_tenants(
    std::span<const BuildingTenantInput> buildings) {
    building_tenants_valid_ = false;
    building_tenants_ = allocate_building_tenants(buildings, states_);
    building_tenants_valid_ = validate_building_tenants();
    validated_tenant_chunk_count_ = states_.size();
}

const BuildingTenantState* AggregateEconomy::find_building_tenants(
    std::uint64_t building_id) const noexcept {
    const auto found = std::lower_bound(building_tenants_.begin(),
        building_tenants_.end(), building_id,
        [](const BuildingTenantState& tenant, std::uint64_t id) {
            return tenant.building_id < id;
        });
    return found != building_tenants_.end() && found->building_id == building_id ?
        &*found : nullptr;
}

void AggregateEconomy::set_external_economy(const ExternalEconomyState& state) noexcept {
    external_economy_ = state;
    external_economy_.consumer_demand_index = std::clamp(clamp_finite(state.consumer_demand_index, 0.0, 4.0, 1.0), 0.0, 4.0);
    external_economy_.industrial_demand_index = std::clamp(clamp_finite(state.industrial_demand_index, 0.0, 4.0, 1.0), 0.0, 4.0);
    external_economy_.labor_supply_index = std::clamp(clamp_finite(state.labor_supply_index, 0.0, 4.0, 1.0), 0.0, 4.0);
    external_economy_.goods_supply_index = std::clamp(clamp_finite(state.goods_supply_index, 0.0, 4.0, 1.0), 0.0, 4.0);
    external_economy_.capital_availability = std::clamp(clamp_finite(state.capital_availability, 0.0, 4.0, 1.0), 0.0, 4.0);
    external_economy_.import_capacity = std::clamp(clamp_finite(state.import_capacity, 0.0, 4.0, 1.0), 0.0, 4.0);
    external_economy_.export_capacity = std::clamp(clamp_finite(state.export_capacity, 0.0, 4.0, 1.0), 0.0, 4.0);
    external_economy_.regional_wage_reference = std::clamp(clamp_finite(state.regional_wage_reference, 0.0, 4.0, 1.0), 0.0, 4.0);
    external_economy_.regional_condition = std::clamp(clamp_finite(state.regional_condition, 0.0, 1.0, 1.0), 0.0, 1.0);
    external_economy_.interest_rate = std::clamp(clamp_finite(state.interest_rate, 0.0, 1.0, 0.035), 0.0, 1.0);
    external_economy_.currency_index = std::clamp(clamp_finite(state.currency_index, 0.0, 4.0, 1.0), 0.0, 4.0);
}

void AggregateEconomy::set_outcome_modifiers(
    std::span<const OutcomeModifierInput> modifiers,
    std::uint64_t generation,
    std::uint64_t state_age) {
    const auto default_input = OutcomeModifierInput{};
    std::fill(outcome_modifiers_.begin(), outcome_modifiers_.end(), default_input);
    for (std::size_t index = 0; index < outcome_modifiers_.size(); ++index) {
        outcome_modifiers_[index].chunk = world_.chunks()[index].coord();
    }
    if (modifiers.size() == outcome_modifiers_.size()) {
        for (std::size_t index = 0; index < modifiers.size(); ++index) {
            outcome_modifiers_[index] = modifiers[index];
            outcome_modifiers_[index].chunk = world_.chunks()[index].coord();
        }
    } else {
        for (const auto& input : modifiers) {
            for (std::size_t index = 0; index < world_.chunks().size(); ++index) {
                if (world_.chunks()[index].coord() != input.chunk) continue;
                outcome_modifiers_[index] = input;
                outcome_modifiers_[index].chunk = world_.chunks()[index].coord();
                break;
            }
        }
    }
    for (auto& input : outcome_modifiers_) {
        for (auto& modifier : input.human_capital_modifier) modifier = std::clamp(clamp_finite(modifier, 0.50, 1.50, 1.0), 0.50, 1.50);
        input.health_modifier = std::clamp(clamp_finite(input.health_modifier, 0.50, 1.50, 1.0), 0.50, 1.50);
        input.public_safety_modifier = std::clamp(clamp_finite(input.public_safety_modifier, 0.50, 1.50, 1.0), 0.50, 1.50);
    }
    outcome_input_generation_ = generation;
    outcome_state_age_ = state_age;
}

void AggregateEconomy::set_infrastructure_services(
    std::span<const InfrastructureServiceInput> services,
    std::uint64_t generation,
    std::uint64_t service_age) {
    const auto default_input = InfrastructureServiceInput{};
    std::fill(infrastructure_services_.begin(), infrastructure_services_.end(), default_input);
    if (services.size() == infrastructure_services_.size()) {
        for (std::size_t index = 0; index < services.size(); ++index) {
            infrastructure_services_[index] = services[index];
            infrastructure_services_[index].chunk = world_.chunks()[index].coord();
        }
    } else {
        for (const auto& input : services) {
            for (std::size_t index = 0; index < world_.chunks().size(); ++index) {
                if (world_.chunks()[index].coord() != input.chunk) continue;
                infrastructure_services_[index] = input;
                break;
            }
        }
    }
    for (auto& input : infrastructure_services_) {
        input.power_service_ratio = std::clamp(clamp_finite(input.power_service_ratio, 0.0, 1.0, 1.0), 0.0, 1.0);
        input.water_service_ratio = std::clamp(clamp_finite(input.water_service_ratio, 0.0, 1.0, 1.0), 0.0, 1.0);
        input.sewage_service_ratio = std::clamp(clamp_finite(input.sewage_service_ratio, 0.0, 1.0, 1.0), 0.0, 1.0);
    }
    infrastructure_input_generation_ = generation;
    infrastructure_service_age_ = service_age;
}

void AggregateEconomy::update_infrastructure_feedback(std::uint64_t tick_value, EconomyTickMetrics& metrics) noexcept {
    if (last_infrastructure_update_tick_ == tick_value) return;
    const auto start = std::chrono::steady_clock::now();
    const auto& feedback = config_.infrastructure_feedback;
    for (std::size_t chunk_index = 0; chunk_index < states_.size(); ++chunk_index) {
        auto& chunk = states_[chunk_index];
        const auto& input = infrastructure_services_[chunk_index];
        const auto business_power_demand =
            residual_service_inputs_[chunk_index].business_power_demand;
        const auto effective_power = std::clamp(input.power_service_ratio +
            residual_services_[chunk_index].business_power_self_supplied /
                std::max(1.0, business_power_demand), 0.0, 1.0);
        if (!feedback.enabled) {
            chunk.infrastructure_condition = 1.0;
            chunk.infrastructure_target.fill(1.0);
            chunk.infrastructure_modifier.fill(1.0);
            ++metrics.infrastructure_chunks_processed;
            continue;
        }
        const auto weighted = feedback.power_weight * effective_power +
            feedback.water_weight * input.water_service_ratio + feedback.sewage_weight * input.sewage_service_ratio;
        const auto critical = std::min({effective_power, input.water_service_ratio, input.sewage_service_ratio});
        const auto condition = std::clamp(std::min(weighted, 0.35 + 0.65 * critical), 0.0, 1.0);
        chunk.infrastructure_condition = condition;
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            const auto target = std::clamp(
                1.0 - feedback.sector_sensitivity[sector_index] * (1.0 - condition),
                feedback.minimum_productivity, 1.0);
            const auto previous = std::clamp(chunk.infrastructure_modifier[sector_index], feedback.minimum_productivity, 1.0);
            const auto rate = target < previous ? feedback.degradation_rate : feedback.recovery_rate;
            chunk.infrastructure_target[sector_index] = target;
            chunk.infrastructure_modifier[sector_index] = std::clamp(previous + (target - previous) * rate,
                feedback.minimum_productivity, 1.0);
        }
        ++metrics.infrastructure_chunks_processed;
    }
    last_infrastructure_update_tick_ = tick_value;
    metrics.infrastructure_input_generation = infrastructure_input_generation_;
    metrics.infrastructure_service_age = infrastructure_service_age_;
    metrics.infrastructure_feedback_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

bool AggregateEconomy::local_update_due(std::size_t chunk_index, std::uint64_t tick, EconomyMode mode) const noexcept {
    // Building job capacity is a citywide labor market: stale chunks would
    // otherwise retain workers after capacity moves to another district.
    if (job_capacity_inputs_enabled_) return true;
    if (mode == EconomyMode::AllHotReference) return true;
    const auto state = world_.chunks()[chunk_index].state();
    if (state == world::ChunkState::Hot) return true;
    if (state == world::ChunkState::Warm) return tick % config_.warm_period == 0;
    return tick % config_.cold_period == 0;
}

double AggregateEconomy::shock_multiplier(
    const EconomyShock& shock,
    std::size_t chunk_index,
    Sector sector,
    std::uint64_t tick) const noexcept {
    if (shock.kind == ShockKind::None || shock.chunk_index != chunk_index || shock.sector != sector ||
        tick < shock.first_tick || tick > shock.last_tick) return 1.0;
    return clamp_finite(shock.multiplier, 0.0, 4.0, 1.0);
}

void AggregateEconomy::update_household_and_firm_state(const EconomyShock& shock) noexcept {
    const auto external_demand = std::clamp(
        external_economy_.industrial_demand_index * external_economy_.regional_condition *
            cycle_.demand_multiplier *
            clamp_finite(shock.external_demand_multiplier, 0.0, 4.0, 1.0), 0.0, 4.0);
    double city_labor_force = 0.0;
    double city_jobs_filled = 0.0;
    for (std::size_t chunk_index = 0; chunk_index < states_.size(); ++chunk_index) {
        city_labor_force += resident_labor_force(world_.chunks()[chunk_index].aggregate(),
            config_.household_participation, external_economy_.labor_supply_index);
        city_jobs_filled += std::accumulate(states_[chunk_index].sectors.begin(),
            states_[chunk_index].sectors.end(), 0.0,
            [](double total, const SectorState& sector) { return total + sector.employment; });
    }
    city_jobs_filled = std::min(city_jobs_filled, city_labor_force);
    for (std::size_t chunk_index = 0; chunk_index < states_.size(); ++chunk_index) {
        const auto& aggregate = world_.chunks()[chunk_index].aggregate();
        auto& chunk = states_[chunk_index];
        const auto& input = firm_inputs_[chunk_index];
        const auto residential_tax_burden = std::max(input.tax_burden, input.residential_tax_burden);
        const auto commercial_tax_burden = std::max(input.tax_burden, input.commercial_tax_burden);
        const auto industrial_tax_burden = std::max(input.tax_burden, input.industrial_tax_burden);
        const auto office_tax_burden = std::max(input.tax_burden, input.office_tax_burden);
        const auto counts=detail::household_cohort_counts(aggregate);
        chunk.disposable_income = 0.0;
        chunk.consumption_capacity = 0.0;
        chunk.housing_cost_burden = 0.0;
        chunk.tax_burden = 0.0;
        for (std::size_t class_index = 0; class_index < HouseholdClassCount; ++class_index) {
            auto& cohort = chunk.household_cohorts[class_index];
            cohort.population = counts.population[class_index];
            cohort.working_age_population = counts.working_age[class_index];
            cohort.labor_force = std::min(static_cast<double>(cohort.working_age_population),
                static_cast<double>(cohort.working_age_population) * config_.household_participation[class_index] *
                    external_economy_.labor_supply_index);
            cohort.employed = city_labor_force > 0.0 ? std::min(cohort.labor_force,
                city_jobs_filled * cohort.labor_force / city_labor_force) : 0.0;
            cohort.unemployed = std::max(0.0, cohort.labor_force - cohort.employed);
            cohort.tax_burden = std::clamp(config_.tax_burden[class_index] + residential_tax_burden * 0.25, 0.0, 1.0);
            cohort.housing_cost_burden = std::clamp(config_.housing_cost_burden[class_index] + input.rent_pressure * 0.20, 0.0, 1.0);
            chunk.housing_cost_burden += cohort.housing_cost_burden * static_cast<double>(cohort.population);
            chunk.tax_burden += cohort.tax_burden * static_cast<double>(cohort.population);
        }
        const auto total_employed = job_capacity_inputs_enabled_ ?
            std::accumulate(chunk.sectors.begin(), chunk.sectors.end(), 0.0,
                [](double total, const SectorState& sector) { return total + sector.employment; }) :
            std::max(0.0, static_cast<double>(aggregate.employed));
        double wage_weight_total = 0.0;
        for (std::size_t class_index = 0; class_index < HouseholdClassCount; ++class_index) {
            auto& cohort = chunk.household_cohorts[class_index];
            wage_weight_total += cohort.employed * kHouseholdClassWageWeights[class_index];
        }
        for (std::size_t class_index = 0; class_index < HouseholdClassCount; ++class_index) {
            auto& cohort = chunk.household_cohorts[class_index];
            cohort.wage_income = wage_weight_total > 0.0 ? chunk.household_income * cohort.employed * kHouseholdClassWageWeights[class_index] / wage_weight_total : 0.0;
            if (class_index == static_cast<std::size_t>(HouseholdClass::High)) {
                const auto& gpu = gpu_markets_[chunk_index];
                const auto premium = std::min(
                    std::max(0.0, gpu.operating_surplus) * 0.15,
                    cohort.employed * std::max(0.0, chunk.average_wage) * 0.25);
                cohort.wage_income += premium;
                chunk.household_income += premium;
            }
            const auto housing_cost = cohort.wage_income * cohort.housing_cost_burden;
            const auto tax = cohort.wage_income * cohort.tax_burden;
            const auto private_charge = residual_services_[chunk_index]
                .private_spending_by_class[class_index];
            const auto& residual_input = residual_service_inputs_[chunk_index];
            const auto& resilience = residual_services_[chunk_index].resilience;
            const auto class_income_sum = std::accumulate(
                residual_input.income_by_class.begin(),
                residual_input.income_by_class.end(), 0.0);
            const auto resilience_charge = (resilience.investment_cost +
                resilience.maintenance_cost) *
                (class_income_sum > 0.0 ?
                    residual_input.income_by_class[class_index] / class_income_sum :
                    kFallbackHouseholdShares[class_index]);
            const auto residents = static_cast<double>(cohort.population);
            const auto household_policy = residents *
                (input.household_support_per_resident[class_index] -
                    input.healthcare_fee_per_resident[class_index]);
            cohort.disposable_income = std::max(0.0,
                cohort.wage_income - housing_cost - tax - private_charge -
                    resilience_charge + household_policy +
                cycle_.local_income_impulse * residents /
                    std::max(1.0, static_cast<double>(aggregate.population)));
            cohort.consumption_capacity = cohort.disposable_income *
                config_.consumption_propensity[class_index] *
                (0.85 + 0.15 * residual_services_[chunk_index]
                    .service_access_by_class[class_index]);
            chunk.disposable_income += cohort.disposable_income;
            chunk.consumption_capacity += cohort.consumption_capacity;
        }
        const auto population = std::max(1.0, static_cast<double>(aggregate.population));
        chunk.housing_cost_burden = std::clamp(chunk.housing_cost_burden / population, 0.0, 1.0);
        chunk.tax_burden = std::clamp(chunk.tax_burden / population, 0.0, 1.0);
        if (!config_.enable_household_economy) {
            chunk.disposable_income = chunk.household_income;
            chunk.consumption_capacity = chunk.household_demand;
        }

        const auto working_age = static_cast<double>(aggregate.working_age_population);
        const auto service_demand = chunk.sectors[static_cast<std::size_t>(Sector::Services)].demand;
        const auto industrial_demand = chunk.sectors[static_cast<std::size_t>(Sector::Manufacturing)].demand +
            chunk.sectors[static_cast<std::size_t>(Sector::Food)].demand;
        const auto access_factor = std::clamp(input.accessibility * input.utility_reliability, 0.0, 1.0);
        const auto high_skill_population = static_cast<double>(aggregate.high_income);
        const auto high_skill_labor = chunk.household_cohorts[static_cast<std::size_t>(HouseholdClass::High)].labor_force;
        const auto high_skill_signal = std::clamp(0.5 * safe_ratio(high_skill_population, population, 0.0) +
            0.5 * safe_ratio(high_skill_labor, std::max(1.0, working_age), 0.0), 0.0, 1.0);
        // Office demand is deliberately independent from household consumption: it reflects
        // high-skill labor, access, utilities, land/rent pressure, congestion and tax burden.
        const auto office_raw_demand = std::clamp(0.34 + config_.office_high_skill_weight * high_skill_signal +
            0.10 * std::clamp(safe_ratio(static_cast<double>(aggregate.population), 1000.0, 0.0), 0.0, 1.0) +
            0.08 * std::clamp(safe_ratio(chunk.household_income, population * 1.5, 0.0), 0.0, 1.0) +
            0.10 * access_factor + 0.08 * std::clamp(safe_ratio(service_demand + industrial_demand, population, 0.0), 0.0, 1.0) +
            0.06 * chunk.office_activity - config_.office_land_value_penalty * std::max(0.0, input.land_value - 1.0) -
            config_.office_congestion_penalty * input.rent_pressure - 0.22 * office_tax_burden -
            0.04 * commercial_tax_burden + 0.08 * external_economy_.regional_condition +
            0.08 * gpu_adoption(gpu_markets_[chunk_index]), 0.0, 1.0);
        // Keep the demand index inertial so a single tax/access shock cannot
        // make the Office market oscillate every simulation tick.
        chunk.office_demand += (office_raw_demand - chunk.office_demand) * 0.20;
        auto commercial_capacity = working_age * config_.commercial_job_share *
            std::clamp(0.70 + safe_ratio(service_demand, population, 0.0) * 0.10, 0.40, 1.30) * access_factor *
            std::clamp(1.0 - input.rent_pressure * 0.30 - commercial_tax_burden * 0.25, 0.10, 1.0);
        auto industrial_capacity = working_age * config_.industrial_job_share *
            std::clamp(0.70 + external_demand * config_.external_demand_response + safe_ratio(industrial_demand, population, 0.0) * 0.05, 0.20, 2.0) * access_factor *
            std::clamp(1.0 - input.rent_pressure * 0.20 - industrial_tax_burden * 0.20, 0.10, 1.0);
        auto office_capacity = working_age * config_.office_job_share *
            std::clamp(0.60 + 0.80 * chunk.office_demand, 0.20, 1.60) * access_factor *
            std::clamp(1.0 - input.rent_pressure * 0.25 - office_tax_burden * 0.25, 0.10, 1.0);
        if (job_capacity_inputs_enabled_) {
            commercial_capacity = job_capacity_inputs_[chunk_index].commercial;
            industrial_capacity = job_capacity_inputs_[chunk_index].industrial;
            office_capacity = job_capacity_inputs_[chunk_index].office;
        }
        const auto services_employment = chunk.sectors[static_cast<std::size_t>(Sector::Services)].employment;
        const auto service_capacity = commercial_capacity + office_capacity;
        const auto office_share = job_capacity_inputs_enabled_ ?
            safe_ratio(office_capacity, service_capacity, 0.0) :
            std::clamp(0.20 + 0.45 * chunk.office_demand, 0.10, 0.70);
        const auto office_filled = services_employment * office_share;
        const auto commercial_filled = std::max(0.0, services_employment - office_filled);
        const auto industrial_filled = chunk.sectors[static_cast<std::size_t>(Sector::Food)].employment + chunk.sectors[static_cast<std::size_t>(Sector::Manufacturing)].employment;
        const auto commercial_jobs = job_capacity_inputs_enabled_ ? commercial_capacity : std::max(commercial_capacity, commercial_filled);
        const auto industrial_jobs = job_capacity_inputs_enabled_ ? industrial_capacity : std::max(industrial_capacity, industrial_filled);
        const auto office_jobs = job_capacity_inputs_enabled_ ? office_capacity : std::max(office_capacity, office_filled);
        chunk.office_jobs_available = office_jobs;
        chunk.office_jobs_filled = office_filled;
        chunk.office_vacancies = std::max(0.0, office_jobs - office_filled);
        chunk.office_activity = std::clamp(safe_ratio(office_filled, office_jobs, 0.0), 0.0, 1.0);
        chunk.jobs_available = commercial_jobs + industrial_jobs + office_jobs;
        chunk.jobs_filled = commercial_filled + industrial_filled + office_filled;
        chunk.vacancies = std::max(0.0, chunk.jobs_available - chunk.jobs_filled);
        double workplace_wage_bill = 0.0;
        for (const auto& sector : chunk.sectors) {
            workplace_wage_bill += sector.employment * (0.80 + 0.20 * sector.price);
        }
        chunk.average_wage = total_employed > 0.0 ?
            (job_capacity_inputs_enabled_ ? workplace_wage_bill / total_employed :
                chunk.household_income / total_employed) : 0.0;
        chunk.commercial_activity = std::clamp(safe_ratio(commercial_filled, commercial_jobs, 0.0), 0.0, 1.0);
        chunk.industrial_activity = std::clamp(safe_ratio(industrial_filled, industrial_jobs, 0.0), 0.0, 1.0) * std::clamp(external_demand, 0.0, 1.0);
        chunk.external_demand = external_demand;
        chunk.external_exports = 0.0;
        chunk.external_imports = std::max(0.0, residual_services_[chunk_index].bottled_water_import_cost);
        chunk.firm_revenue = 0.0;
        chunk.firm_costs = 0.0;
        chunk.office_tax_base = 0.0;
        for (std::size_t industry_index = 0; industry_index < FirmIndustryCount; ++industry_index) {
            auto& firm = chunk.firms[industry_index];
            firm.water_demand = 0.0;
            firm.water_received = 0.0;
            firm.solid_waste_generated = 0.0;
            firm.solid_waste_handled = 0.0;
            firm.industry = static_cast<FirmIndustry>(industry_index);
            firm.sector = kIndustrySectors[industry_index];
            const auto is_office = firm.sector == FirmSector::Office;
            const auto is_commercial = firm.sector == FirmSector::Commercial;
            const auto firm_tax_burden = is_office ? office_tax_burden :
                is_commercial ? commercial_tax_burden : industrial_tax_burden;
            const auto group_jobs = is_office ? office_jobs : is_commercial ? commercial_jobs : industrial_jobs;
            const auto group_filled = is_office ? office_filled : is_commercial ? commercial_filled : industrial_filled;
            const auto group_activity = is_office ? chunk.office_activity : is_commercial ? chunk.commercial_activity : chunk.industrial_activity;
            const auto office_revenue = office_filled * std::max(1.0, chunk.average_wage) * (1.25 + 0.65 * chunk.office_demand);
            const auto group_revenue = is_office ? office_revenue : is_commercial ?
                chunk.sectors[static_cast<std::size_t>(Sector::Services)].sales * chunk.sectors[static_cast<std::size_t>(Sector::Services)].price :
                (chunk.sectors[static_cast<std::size_t>(Sector::Food)].sales * chunk.sectors[static_cast<std::size_t>(Sector::Food)].price +
                 chunk.sectors[static_cast<std::size_t>(Sector::Manufacturing)].sales * chunk.sectors[static_cast<std::size_t>(Sector::Manufacturing)].price) *
                    (1.0 + config_.external_demand_response * external_demand);
            const auto group_total = is_office ? kOfficeIndustryWeight : is_commercial ? kCommercialIndustryWeight : kIndustrialIndustryWeight;
            const auto group_share = kIndustryWeights[industry_index] / std::max(1.0e-9, group_total);
            const auto capacity_multiplier = input.capacity_multiplier[industry_index];
            firm.jobs_available = std::max(0.0, group_jobs * group_share * capacity_multiplier);
            const auto gpu_supply_industry = firm.industry == FirmIndustry::GpuComponents ||
                firm.industry == FirmIndustry::GpuManufacturing ||
                firm.industry == FirmIndustry::GpuResearch ||
                firm.industry == FirmIndustry::GpuRetail;
            const auto& gpu_cycle = gpu_markets_[chunk_index];
            if (gpu_supply_industry && gpu_cycle.initialized)
                firm.jobs_available *= std::clamp(
                    gpu_cycle.sales / std::max(1.0, gpu_cycle.demand) *
                        gpu_cycle.price, 0.20, 1.20);
            firm.jobs_filled = std::min(firm.jobs_available, std::max(0.0, group_filled * group_share));
            firm.vacancies = std::max(0.0, firm.jobs_available - firm.jobs_filled);
            firm.wage_level = std::max(0.0, chunk.average_wage * kIndustryWageWeights[industry_index] * external_economy_.regional_wage_reference);
            if (gpu_supply_industry || firm.industry == FirmIndustry::Technology ||
                firm.industry == FirmIndustry::DataCenter)
                firm.wage_level *= std::clamp(1.0 +
                    (gpu_cycle.price - 1.0) * gpu_adoption(gpu_cycle) * 0.15,
                    0.90, 1.30);
            firm.wage_expenditure = firm.jobs_filled * firm.wage_level;
            firm.establishment_activity = std::max(0.0, group_activity * capacity_multiplier);
            firm.external_demand = is_office ? chunk.office_demand : is_commercial ? external_economy_.consumer_demand_index : external_demand;
            // GPU businesses remain in the same labor, land, tax and trade
            // economy. Upstream components and final buyers constrain the
            // downstream firms instead of granting an independent output.
            const auto gpu_components = chunk.firms[static_cast<std::size_t>(FirmIndustry::GpuComponents)].jobs_filled;
            const auto gpu_manufacturing = chunk.firms[static_cast<std::size_t>(FirmIndustry::GpuManufacturing)].jobs_filled;
            if (firm.industry == FirmIndustry::GpuManufacturing) {
                const auto components_available = gpu_components +
                    gpu_components * std::clamp(external_economy_.import_capacity - 1.0, 0.0, 1.0);
                const auto supply_ratio = std::clamp(components_available /
                    std::max(1.0, firm.jobs_filled), 0.0, 1.0);
                firm.establishment_activity *= supply_ratio;
                firm.external_demand *= supply_ratio;
            } else if (firm.industry == FirmIndustry::GpuResearch) {
                firm.establishment_activity *= high_skill_signal;
                firm.external_demand *= high_skill_signal;
            } else if (firm.industry == FirmIndustry::GpuRetail) {
                const auto product_ratio = std::clamp(gpu_manufacturing /
                    std::max(1.0, firm.jobs_filled), 0.0, 1.0);
                firm.external_demand *= product_ratio;
            } else if (firm.industry == FirmIndustry::DataCenter) {
                firm.establishment_activity *= input.utility_reliability;
                firm.external_demand *= input.utility_reliability;
            } else if (firm.industry == FirmIndustry::Tourism) {
                firm.external_demand *= 1.0 - 0.30 *
                    residual_services_[chunk_index].cumulative_exposure[4];
            }
            const auto staffed_share = group_filled > 0.0 ?
                std::clamp(firm.jobs_filled / std::max(1.0e-9,
                    group_filled * group_share), 0.0, 1.0) : 0.0;
            firm.revenue = std::max(0.0, group_revenue * group_share *
                firm.external_demand * staffed_share);
            const auto& gpu_market = gpu_markets_[chunk_index];
            if (gpu_market.initialized && gpu_market.demand > 0.0) {
                const auto served = std::clamp(gpu_market.sales /
                    gpu_market.demand, 0.0, 1.0);
                if (firm.industry == FirmIndustry::GpuManufacturing ||
                    firm.industry == FirmIndustry::GpuRetail)
                    firm.revenue *= gpu_market.price * served;
                else if (firm.industry == FirmIndustry::GpuComponents)
                    firm.revenue *= std::clamp(gpu_market.gpu_output /
                        std::max(1.0, gpu_market.component_output), 0.0, 1.0);
                else if (firm.industry == FirmIndustry::DataCenter)
                    firm.revenue *= served;
                else if (firm.industry == FirmIndustry::Technology ||
                    firm.industry == FirmIndustry::Office)
                    firm.revenue *= 1.0 + 0.12 * served;
            }
            const auto private_service = firm.industry == FirmIndustry::PrivateHealthcare ?
                EssentialService::Healthcare :
                firm.industry == FirmIndustry::PrivateSecurity ?
                    EssentialService::Safety :
                    firm.industry == FirmIndustry::PrivateWaste ?
                        EssentialService::Waste :
                    firm.industry == FirmIndustry::PrivateWater ?
                        EssentialService::PotableWater :
                    firm.industry == FirmIndustry::PrivateSanitation ?
                        EssentialService::Sanitation : EssentialService::Education;
            if (firm.industry == FirmIndustry::PrivateHealthcare ||
                firm.industry == FirmIndustry::PrivateSecurity ||
                firm.industry == FirmIndustry::PrivateWaste ||
                firm.industry == FirmIndustry::PrivateEducation ||
                firm.industry == FirmIndustry::PrivateWater ||
                firm.industry == FirmIndustry::PrivateSanitation) {
                firm.revenue = residual_services_[chunk_index].private_delivered[
                    static_cast<std::size_t>(private_service)] *
                    residual_service_inputs_[chunk_index].private_price;
                if (firm.industry == FirmIndustry::PrivateWater)
                    firm.revenue = std::max(0.0, firm.revenue -
                        residual_services_[chunk_index].bottled_water_consumed *
                        residual_service_inputs_[chunk_index].private_price);
            }
            if (firm.industry == FirmIndustry::Retail)
                firm.revenue += residual_services_[chunk_index].bottled_water_consumed *
                    residual_service_inputs_[chunk_index].private_price;
            firm.exports = (is_commercial || is_office) ? 0.0 : std::min(firm.revenue,
                firm.jobs_filled * 0.40 * external_economy_.export_capacity *
                    clamp_finite(shock.export_capacity_multiplier, 0.0, 4.0, 1.0) * firm.external_demand);
            firm.imports = (is_commercial || is_office) ? 0.0 : firm.jobs_filled * 0.12 * (1.0 / std::max(0.25, external_economy_.goods_supply_index)) * external_economy_.import_capacity;
            firm.operating_cost = firm.wage_expenditure * 1.10 + firm.jobs_available * (0.16 + input.rent_pressure * 0.30 + input.land_value * 0.02) + firm.revenue * firm_tax_burden;
            if (firm.industry == FirmIndustry::Retail)
                firm.operating_cost += residual_services_[chunk_index].bottled_water_import_cost;
            if (firm.industry == FirmIndustry::PrivateWater)
                firm.operating_cost += private_utility_maintenance_by_chunk_[
                    chunk_index][0];
            else if (firm.industry == FirmIndustry::PrivateSanitation)
                firm.operating_cost += private_utility_maintenance_by_chunk_[
                    chunk_index][1];
            firm.operating_cost += private_utility_maintenance_by_chunk_[
                chunk_index][2] * firm.jobs_filled /
                std::max(1.0, chunk.jobs_filled);
            chunk.firm_revenue += firm.revenue;
            chunk.firm_costs += firm.operating_cost;
            chunk.external_exports += firm.exports;
            chunk.external_imports += firm.imports;
            if (is_office) chunk.office_tax_base += firm.revenue;
        }
        if (industry_resource_inputs_enabled_) {
            const auto& resource = industry_resource_inputs_[chunk_index];
            std::array<double, 3> water_weights{};
            double waste_total = 0.0;
            for (std::size_t i = 0; i < FirmIndustryCount; ++i) {
                const auto& firm = chunk.firms[i];
                const auto category = firm.sector == FirmSector::Industrial ? 2U : 1U;
                water_weights[category] += firm.jobs_filled * kIndustryWaterIntensity[i];
                waste_total += firm.jobs_filled * kIndustryWasteIntensity[i];
            }
            const auto waste_handled = std::min(waste_total,
                resource.solid_waste_handling_capacity);
            chunk.firm_revenue = 0.0;
            chunk.firm_costs = 0.0;
            chunk.external_exports = 0.0;
            chunk.external_imports = std::max(0.0, residual_services_[chunk_index].bottled_water_import_cost);
            chunk.office_tax_base = 0.0;
            for (std::size_t i = 0; i < FirmIndustryCount; ++i) {
                auto& firm = chunk.firms[i];
                const auto category = firm.sector == FirmSector::Industrial ? 2U : 1U;
                const auto share = water_weights[category] > 0.0 ?
                    firm.jobs_filled * kIndustryWaterIntensity[i] /
                        water_weights[category] : 0.0;
                firm.water_demand = resource.water_demand_by_category[category] * share;
                firm.water_received = std::min(
                    resource.water_delivered_by_category[category],
                    resource.water_demand_by_category[category]) * share;
                firm.solid_waste_generated = firm.jobs_filled *
                    kIndustryWasteIntensity[i];
                firm.solid_waste_handled = waste_total > 0.0 ?
                    waste_handled * firm.solid_waste_generated / waste_total : 0.0;
                const auto water_ratio = firm.water_demand > 0.0 ?
                    std::clamp(firm.water_received / firm.water_demand, 0.0, 1.0) : 1.0;
                const auto sensitivity = firm.sector == FirmSector::Industrial ? 0.60 :
                    firm.sector == FirmSector::Commercial ? 0.30 : 0.15;
                firm.revenue *= 1.0 - sensitivity * (1.0 - water_ratio);
                firm.exports *= 1.0 - sensitivity * (1.0 - water_ratio);
                firm.operating_cost += std::max(0.0,
                    firm.solid_waste_generated - firm.solid_waste_handled) * 0.10;
                chunk.firm_revenue += firm.revenue;
                chunk.firm_costs += firm.operating_cost;
                chunk.external_exports += firm.exports;
                chunk.external_imports += firm.imports;
                if (firm.sector == FirmSector::Office)
                    chunk.office_tax_base += firm.revenue;
            }
        }
        // Assess the final measured accounts, including water-related sales
        // losses and unhandled-waste costs, before publishing business signals.
        for (auto& firm : chunk.firms) {
            const auto firm_tax_burden = firm.sector == FirmSector::Office ? office_tax_burden :
                firm.sector == FirmSector::Commercial ? commercial_tax_burden : industrial_tax_burden;
            firm.profitability = std::clamp((firm.revenue - firm.operating_cost) / std::max(1.0, firm.revenue), -1.0, 1.0);
            firm.viability = std::clamp(0.70 + firm.profitability * 0.30 - firm_tax_burden * 0.20 + input.utility_reliability * 0.10 +
                (outcome_modifiers_[chunk_index].public_safety_modifier - 1.0) * 0.20, 0.0, 1.0);
            firm.closure_pressure = std::clamp((-firm.profitability) * config_.firm_closure_rate + firm_tax_burden * 0.10, 0.0, 1.0);
            firm.expansion_pressure = std::clamp((firm.profitability + 0.20) * config_.firm_expansion_rate + firm.vacancies / std::max(1.0, firm.jobs_available) * 0.10, 0.0, 1.0);
        }
        // Nominal gross value added: price each department's output once.
        // Imported inputs do not constitute domestic value added; exports are
        // a destination of output and must never be added a second time.
        chunk.economic_output = nominal_value_added(chunk);
        chunk.tax_base = std::max(0.0, chunk.household_income + chunk.firm_revenue + chunk.household_demand);
        if (chunk.vacancies > 0.0 && chunk.jobs_available < std::accumulate(chunk.household_cohorts.begin(), chunk.household_cohorts.end(), 0.0,
            [](double total, const HouseholdCohortState& cohort) { return total + cohort.labor_force; })) chunk.unemployment_reason = UnemploymentReason::InsufficientJobs;
        else if (input.accessibility < 0.50) chunk.unemployment_reason = UnemploymentReason::PoorAccessibility;
        else if (external_demand < 0.70) chunk.unemployment_reason = UnemploymentReason::WeakDemand;
        else if (chunk.jobs_filled < chunk.jobs_available * 0.80) chunk.unemployment_reason = UnemploymentReason::SkillMismatch;
        else chunk.unemployment_reason = UnemploymentReason::None;
        const auto labor_gap = safe_ratio(chunk.vacancies, std::max(1.0, chunk.jobs_available), 0.0);
        if (input.utility_reliability < 0.70) chunk.growth_constraint = GrowthConstraint::Utility;
        else if (std::max({residential_tax_burden, commercial_tax_burden, industrial_tax_burden, office_tax_burden}) > 0.40) chunk.growth_constraint = GrowthConstraint::Taxation;
        else if (input.rent_pressure > 0.60 || input.land_value > 2.50) chunk.growth_constraint = GrowthConstraint::LandCost;
        else if (input.accessibility < 0.50) chunk.growth_constraint = GrowthConstraint::Accessibility;
        else if (external_demand < 0.70 || chunk.household_demand < chunk.sectors[0].production) chunk.growth_constraint = GrowthConstraint::Demand;
        else if (labor_gap < 0.05) chunk.growth_constraint = GrowthConstraint::Labor;
        else chunk.growth_constraint = GrowthConstraint::None;
    }
}

void AggregateEconomy::set_public_investment(double spending,
    double local_procurement_share) noexcept {
    cycle_.public_investment = clamp_finite(spending, 0.0, 1.0e12, 0.0);
    cycle_.local_procurement_share = clamp_finite(local_procurement_share, 0.0, 1.0, 0.5);
}

double AggregateEconomy::construction_cost_multiplier() const noexcept {
    if (!cycle_.initialized) return 1.0;
    const auto capacity = std::min(cycle_.construction_labor_capacity,
        cycle_.construction_material_capacity);
    const auto requested = cycle_.public_investment + std::max(0.0,
        cycle_.private_construction - cycle_.external_bootstrap_construction);
    if (requested <= 0.0) return 1.0;
    return std::clamp(1.0 + 0.35 *
        std::max(0.0, requested / std::max(1.0, capacity) - 1.0),
        1.0, 2.5);
}

double AggregateEconomy::private_construction_capacity() const noexcept {
    if (!cycle_.initialized) return 0.0;
    return std::max(0.0,
        std::min(cycle_.construction_labor_capacity,
            cycle_.construction_material_capacity) - cycle_.public_investment);
}

double AggregateEconomy::private_development_housing_rent(
    std::span<const double> owned_capacity, std::span<const std::uint64_t> total_capacity) const {
    double rent = 0.0;
    const auto chunks = std::min({states_.size(), owned_capacity.size(), total_capacity.size()});
    for (std::size_t chunk = 0; chunk < chunks; ++chunk) {
        if (owned_capacity[chunk] <= 0.0 || total_capacity[chunk] == 0U) continue;
        const auto share = std::clamp(owned_capacity[chunk] / static_cast<double>(total_capacity[chunk]), 0.0, 1.0);
        for (const auto& cohort : states_[chunk].household_cohorts)
            rent += cohort.wage_income * cohort.housing_cost_burden * share;
    }
    return std::isfinite(rent) ? std::max(0.0, rent) : 0.0;
}

double AggregateEconomy::private_development_operating_surplus(
    std::span<const std::uint64_t> owned_building_ids) const {
    if (owned_building_ids.empty()) return 0.0;
    std::vector<std::uint64_t> owners(owned_building_ids.begin(), owned_building_ids.end());
    std::sort(owners.begin(), owners.end());
    owners.erase(std::unique(owners.begin(), owners.end()), owners.end());
    std::vector<std::array<double, FirmIndustryCount>> total_staff(states_.size());
    std::vector<std::array<double, FirmIndustryCount>> owned_staff(states_.size());
    std::vector<bool> owned_chunks(states_.size(), false);
    for (const auto& tenant : building_tenants_) {
        const bool owned = std::binary_search(owners.begin(), owners.end(), tenant.building_id);
        if (tenant.chunk_index >= states_.size()) { if (owned) return 0.0; else continue; }
        for (std::size_t industry = 0; industry < FirmIndustryCount; ++industry) {
            const auto floor = tenant.floor_area[industry];
            const auto staff = tenant.employment[industry];
            if (!std::isfinite(floor) || !std::isfinite(staff) || floor < 0.0 || staff < 0.0)
                return 0.0;
            if (floor <= 0.0 || staff <= 0.0) continue;
            total_staff[tenant.chunk_index][industry] += staff;
            if (owned) {
                owned_staff[tenant.chunk_index][industry] += staff;
                owned_chunks[tenant.chunk_index] = true;
            }
        }
    }
    double surplus = 0.0;
    for (std::size_t chunk = 0; chunk < states_.size(); ++chunk) {
        if (!owned_chunks[chunk]) continue;
        for (std::size_t industry = 0; industry < FirmIndustryCount; ++industry) {
            const auto owned = owned_staff[chunk][industry];
            if (owned <= 0.0) continue;
            const auto& firm = states_[chunk].firms[industry];
            if (!std::isfinite(firm.jobs_filled) || !std::isfinite(firm.revenue) ||
                !std::isfinite(firm.operating_cost) || !std::isfinite(total_staff[chunk][industry]) ||
                firm.jobs_filled <= 0.0 || firm.revenue < 0.0 || firm.operating_cost < 0.0)
                return 0.0;
            // allocate_building_tenants gives floor and employment the same share.
            // Normalize against ALL tenants as well: stale snapshots must not let
            // different owners each claim the whole current industry surplus.
            const auto denominator = std::max(firm.jobs_filled, total_staff[chunk][industry]);
            const auto share = std::clamp(owned / denominator, 0.0, 1.0);
            surplus += (firm.revenue - firm.operating_cost) * share;
        }
        if (chunk < gpu_markets_.size()) {
            const auto investment = gpu_markets_[chunk].investment_spending;
            if (!std::isfinite(investment) || investment < 0.0) return 0.0;
            // GPU investment has no owner allocation. Withhold the whole chunk
            // amount as a conservative upper bound, rather than reuse its cash.
            surplus -= investment;
        }
    }
    for (const auto& asset : private_utility_assets_) {
        if (!std::binary_search(owners.begin(), owners.end(), asset.building_id)) continue;
        if (!std::isfinite(asset.last_capex) || !std::isfinite(asset.last_maintenance) ||
            !std::isfinite(asset.capital_debt) || asset.last_capex < 0.0 ||
            asset.last_maintenance < 0.0 || asset.capital_debt < 0.0) return 0.0;
        // Cash/borrowing shares are not recorded. Withhold the whole expense.
        // Existing utility repayment is <=5% of pre-repayment debt, followed by
        // nonnegative new borrowing, hence repayment <= end_debt / 19.
        surplus -= asset.last_capex + asset.last_maintenance + asset.capital_debt / 19.0;
    }
    return std::isfinite(surplus) ? std::max(0.0, surplus) : 0.0;
}

double AggregateEconomy::gpu_land_value_pressure(
    std::size_t chunk_index) const noexcept {
    if (chunk_index >= states_.size() ||
        !gpu_markets_[chunk_index].initialized) return 0.0;
    const auto& market = gpu_markets_[chunk_index];
    const auto& chunk = states_[chunk_index];
    double gpu_jobs = 0.0;
    for (const auto industry : {FirmIndustry::GpuComponents,
        FirmIndustry::GpuManufacturing, FirmIndustry::GpuResearch,
        FirmIndustry::GpuRetail, FirmIndustry::DataCenter})
        gpu_jobs += chunk.firms[static_cast<std::size_t>(industry)].jobs_filled;
    const auto exposure = std::clamp(gpu_jobs /
        std::max(1.0, chunk.jobs_filled), 0.0, 1.0);
    const auto price_signal = std::clamp(market.price - 1.0,
        -0.6, 1.5);
    const auto investment_signal = std::clamp(market.investment_spending /
        std::max(1.0, chunk.economic_output), 0.0, 0.5);
    return std::clamp(exposure *
        (0.30 * price_signal + 0.10 * investment_signal),
        -0.20, 0.35);
}

double AggregateEconomy::building_gpu_market_viability(
    std::uint64_t building_id) const noexcept {
    const auto* tenant = find_building_tenants(building_id);
    if (tenant == nullptr || tenant->chunk_index >= gpu_markets_.size())
        return 1.0;
    const auto& market = gpu_markets_[tenant->chunk_index];
    if (!market.initialized) return 1.0;
    const auto total_business = std::accumulate(tenant->floor_area.begin(),
        tenant->floor_area.end(), 0.0);
    if (total_business <= 0.0) return 1.0;
    double gpu_floor = 0.0;
    for (const auto industry : {FirmIndustry::GpuComponents,
        FirmIndustry::GpuManufacturing, FirmIndustry::GpuResearch,
        FirmIndustry::GpuRetail, FirmIndustry::DataCenter})
        gpu_floor += tenant->floor_area[
            static_cast<std::size_t>(industry)];
    const auto exposure = std::clamp(gpu_floor / total_business, 0.0, 1.0);
    const auto sales_ratio = market.demand > 0.0 ?
        std::clamp(market.sales / market.demand, 0.0, 1.0) : 0.0;
    const auto gpu_viability = std::clamp(
        0.20 + 0.80 * market.price * sales_ratio, 0.20, 1.0);
    return 1.0 - exposure * (1.0 - gpu_viability);
}

void AggregateEconomy::set_construction_market(double private_pipeline,
    double labor_capacity, double material_capacity) noexcept {
    cycle_.private_construction = clamp_finite(private_pipeline, 0.0, 1.0e12, 0.0);
    cycle_.construction_labor_capacity = clamp_finite(labor_capacity, 0.0, 1.0e12, 0.0);
    cycle_.construction_material_capacity = clamp_finite(material_capacity, 0.0, 1.0e12, 0.0);
}

void AggregateEconomy::set_external_bootstrap_construction(
    double cost) noexcept {
    cycle_.external_bootstrap_construction = clamp_finite(
        cost, 0.0, 1.0e12, 0.0);
}

void AggregateEconomy::set_residual_service_inputs(
    std::span<const ResidualServiceInput> inputs) {
    if (inputs.size() != residual_service_inputs_.size()) return;
    for (std::size_t chunk = 0; chunk < inputs.size(); ++chunk) {
        auto& target = residual_service_inputs_[chunk];
        target = inputs[chunk];
        for (auto& value : target.demand) value = clamp_finite(value, 0.0, 1.0e12, 0.0);
        for (auto& value : target.public_capacity) value = clamp_finite(value, 0.0, 1.0e12, 0.0);
        for (auto& value : target.private_capacity) value = clamp_finite(value, 0.0, 1.0e12, 0.0);
        for (auto& value : target.household_capacity) value = clamp_finite(value, 0.0, 1.0e12, 0.0);
        target.private_price = clamp_finite(target.private_price, 0.0, 1.0e6, 1.0);
        target.household_income = clamp_finite(target.household_income, 0.0, 1.0e12, 0.0);
        for (auto& value : target.income_by_class)
            value = clamp_finite(value, 0.0, 1.0e12, 0.0);
        for (auto& value : target.population_by_class)
            value = clamp_finite(value, 0.0, 1.0e12, 0.0);
        target.water_source = clamp_finite(target.water_source, 0.0, 1.0e12, 0.0);
        target.treatment_capacity = clamp_finite(target.treatment_capacity, 0.0, 1.0e12, 0.0);
        target.nonpotable_water_demand = clamp_finite(
            target.nonpotable_water_demand, 0.0, 1.0e12, 0.0);
        target.nonpotable_public_capacity = clamp_finite(
            target.nonpotable_public_capacity, 0.0, 1.0e12, 0.0);
        target.bottled_water_available = clamp_finite(
            target.bottled_water_available, 0.0, 1.0e12, 0.0);
        target.groundwater_available = clamp_finite(
            target.groundwater_available, 0.0, 1.0e12, 0.0);
        target.fire_shortage = clamp_finite(
            target.fire_shortage, 0.0, 1.0e12, 0.0);
        target.business_power_demand = clamp_finite(
            target.business_power_demand, 0.0,
            target.demand[static_cast<std::size_t>(EssentialService::Power)], 0.0);
        target.pollution_load = clamp_finite(target.pollution_load, 0.0, 1.0, 0.0);
    }
}

void AggregateEconomy::set_industry_resource_inputs(
    std::span<const IndustryResourceInput> inputs) {
    if (inputs.size() != states_.size()) return;
    industry_resource_inputs_.assign(inputs.begin(), inputs.end());
    industry_resource_inputs_enabled_ = true;
    for (auto& input : industry_resource_inputs_) {
        for (auto& value : input.water_demand_by_category)
            value = clamp_finite(value, 0.0, 1.0e12, 0.0);
        for (auto& value : input.water_delivered_by_category)
            value = clamp_finite(value, 0.0, 1.0e12, 0.0);
        input.solid_waste_handling_capacity = clamp_finite(
            input.solid_waste_handling_capacity, 0.0, 1.0e12, 0.0);
    }
}

void AggregateEconomy::update_residual_services() noexcept {
    constexpr auto water = static_cast<std::size_t>(EssentialService::PotableWater);
    constexpr auto power = static_cast<std::size_t>(EssentialService::Power);
    constexpr auto sewage = static_cast<std::size_t>(EssentialService::Sanitation);
    constexpr auto waste = static_cast<std::size_t>(EssentialService::Waste);
    constexpr auto safety = static_cast<std::size_t>(EssentialService::Safety);
    for (std::size_t chunk = 0; chunk < residual_services_.size(); ++chunk) {
        const auto& input = residual_service_inputs_[chunk];
        auto& state = residual_services_[chunk];
        HouseholdResilienceInput resilience_input{};
        constexpr std::array<std::size_t, HouseholdAdaptationCount> service_by_solution{
            power, water, sewage, waste, safety, water, safety};
        for (std::size_t kind = 0; kind < HouseholdAdaptationCount; ++kind) {
            const auto service = service_by_solution[kind];
            resilience_input.shortage[kind] = std::max(0.0, input.demand[service] -
                input.public_capacity[service] - input.private_capacity[service]);
        }
        resilience_input.shortage[static_cast<std::size_t>(HouseholdAdaptation::Well)] =
            std::min(resilience_input.shortage[static_cast<std::size_t>(
                HouseholdAdaptation::Well)], input.groundwater_available);
        resilience_input.shortage[static_cast<std::size_t>(HouseholdAdaptation::Sprinkler)] =
            std::min(resilience_input.shortage[static_cast<std::size_t>(
                HouseholdAdaptation::Sprinkler)], input.fire_shortage);
        auto& manufacturing = states_[chunk].sectors[
            static_cast<std::size_t>(Sector::Manufacturing)];
        resilience_input.disposable_income = input.household_income;
        resilience_input.manufacturing_inventory = manufacturing.inventory;
        resilience_input.manufacturing_price = manufacturing.price;
        for (const auto& cohort : states_[chunk].household_cohorts)
            resilience_input.unemployed_labor += cohort.unemployed;
        resilience_input.tick = cycle_.last_period_tick;
        advance_household_resilience(state.resilience, resilience_input);
        manufacturing.inventory = std::max(0.0,
            manufacturing.inventory - state.resilience.materials_consumed);
        state.informal_delivered.fill(0.0);
        state.nonpotable_water_delivered = std::min({
            input.nonpotable_water_demand,
            input.nonpotable_public_capacity, input.water_source});
        state.nonpotable_water_unmet = std::max(0.0,
            input.nonpotable_water_demand - state.nonpotable_water_delivered);
        double water_remaining = input.water_source - state.nonpotable_water_delivered;
        double treatment_remaining = input.treatment_capacity;
        // Each income class has one budget across all paid substitutes. A
        // class cannot buy another class's missing service with its income.
        std::array<double, HouseholdClassCount> budget{};
        std::array<double, HouseholdClassCount> class_demand{};
        std::array<double, HouseholdClassCount> class_delivered{};
        const auto class_population = std::accumulate(input.population_by_class.begin(),
            input.population_by_class.end(), 0.0);
        const auto class_income = std::accumulate(input.income_by_class.begin(),
            input.income_by_class.end(), 0.0);
        for (std::size_t group = 0; group < HouseholdClassCount; ++group)
            budget[group] = 0.15 * (class_income > 0.0 ?
                input.income_by_class[group] :
                input.household_income * kFallbackHouseholdShares[group]);
        state.private_spending_by_class.fill(0.0);
        state.service_access_by_class.fill(0.0);
        state.business_power_self_supplied = business_solar_capacity_by_chunk_[chunk];
        state.business_power_unmet = 0.0;
        for (std::size_t service = 0; service < EssentialServiceCount; ++service) {
            const auto demand = input.demand[service];
            auto remaining = demand;
            double household_power_grid = 0.0;
            auto public_capacity = input.public_capacity[service];
            auto private_capacity = input.private_capacity[service];
            auto household_capacity = input.household_capacity[service];
            if (service == power)
                household_capacity += state.resilience.available_capacity[0];
            else if (service == water)
                household_capacity = std::min(household_capacity, demand * 0.10) +
                    state.resilience.available_capacity[1];
            else if (service == sewage)
                household_capacity += state.resilience.available_capacity[2];
            else if (service == waste)
                household_capacity += state.resilience.available_capacity[3];
            else if (service == safety)
                household_capacity += state.resilience.available_capacity[4] +
                    std::min(state.resilience.available_capacity[
                        static_cast<std::size_t>(HouseholdAdaptation::Sprinkler)],
                        input.fire_shortage);
            if (service == water) {
                public_capacity = std::min({public_capacity, water_remaining,
                    treatment_remaining});
            }
            state.public_delivered[service] = std::min(remaining, public_capacity);
            remaining -= state.public_delivered[service];
            if (service == power && demand > 0.0) {
                const auto business_grid = state.public_delivered[service] *
                    input.business_power_demand / demand;
                household_power_grid = state.public_delivered[service] -
                    business_grid;
                const auto business_gap = std::max(0.0,
                    input.business_power_demand - business_grid);
                state.business_power_self_supplied = std::min(
                    state.business_power_self_supplied, business_gap);
                state.business_power_unmet = business_gap -
                    state.business_power_self_supplied;
                remaining = std::max(0.0,
                    demand - input.business_power_demand -
                    household_power_grid);
            }
            if (service == water) {
                water_remaining -= state.public_delivered[service];
                treatment_remaining -= state.public_delivered[service];
            }
            std::array<double, HouseholdClassCount> class_remaining{};
            for (std::size_t group = 0; group < HouseholdClassCount; ++group) {
                const auto share = class_population > 0.0 ?
                    input.population_by_class[group] / class_population :
                    kFallbackHouseholdShares[group];
                class_remaining[group] = remaining * share;
                class_demand[group] += (service == power ?
                    demand - input.business_power_demand : demand) * share;
                class_delivered[group] += (service == power ?
                    household_power_grid : state.public_delivered[service]) * share;
            }
            const auto allocate_paid = [&](double capacity) {
                std::array<double, HouseholdClassCount> affordable{};
                double total_affordable = 0.0;
                for (std::size_t group = 0; group < HouseholdClassCount; ++group) {
                    affordable[group] = std::min(class_remaining[group],
                        input.private_price > 0.0 ?
                            budget[group] / input.private_price :
                            class_remaining[group]);
                    total_affordable += affordable[group];
                }
                const auto purchased = std::min(capacity, total_affordable);
                for (std::size_t group = 0; group < HouseholdClassCount; ++group) {
                    const auto delivered = total_affordable > 0.0 ?
                        purchased * affordable[group] / total_affordable : 0.0;
                    class_remaining[group] = std::max(0.0,
                        class_remaining[group] - delivered);
                    const auto charge = delivered * input.private_price;
                    budget[group] = std::max(0.0, budget[group] - charge);
                    state.private_spending_by_class[group] += charge;
                    class_delivered[group] += delivered;
                }
                return purchased;
            };
            if (service == water) private_capacity = std::min({private_capacity,
                water_remaining, treatment_remaining});
            state.private_delivered[service] = allocate_paid(private_capacity);
            remaining -= state.private_delivered[service];
            if (service == water) {
                water_remaining -= state.private_delivered[service];
                treatment_remaining -= state.private_delivered[service];
                const auto retail_jobs = states_[chunk].firms[
                    static_cast<std::size_t>(FirmIndustry::Retail)].jobs_filled;
                const auto retail_import_capacity = retail_jobs * 4.0 *
                    demand / std::max(1.0, class_population) *
                    std::clamp(external_economy_.import_capacity, 0.0, 2.0) *
                    std::clamp(external_economy_.goods_supply_index, 0.0, 2.0);
                auto bottled_capacity = std::min(remaining,
                    input.bottled_water_available + retail_import_capacity);
                state.bottled_water_consumed = allocate_paid(bottled_capacity);
                state.bottled_water_imports = state.bottled_water_consumed;
                state.bottled_water_import_cost =
                    state.bottled_water_imports * input.private_price * 0.65;
                state.private_delivered[service] += state.bottled_water_consumed;
                remaining -= state.bottled_water_consumed;
            }
            // Household filters still draw from the same water source.
            if (service == water) household_capacity = std::min(household_capacity,
                water_remaining);
            const auto surface_household_capacity = household_capacity;
            if (service == water)
                household_capacity += std::min(input.groundwater_available,
                    state.resilience.available_capacity[
                        static_cast<std::size_t>(HouseholdAdaptation::Well)]);
            state.household_delivered[service] = std::min(remaining, household_capacity);
            remaining -= state.household_delivered[service];
            for (std::size_t group = 0; group < HouseholdClassCount; ++group) {
                const auto share = class_population > 0.0 ?
                    input.population_by_class[group] / class_population :
                    kFallbackHouseholdShares[group];
                class_delivered[group] += state.household_delivered[service] * share;
            }
            if (service == water) {
                state.well_water_consumed = std::max(0.0,
                    state.household_delivered[service] -
                    surface_household_capacity);
                water_remaining -= state.household_delivered[service] -
                    state.well_water_consumed;
            }
            if (service == safety)
                state.sprinkler_fire_capacity = std::min(
                    state.household_delivered[service],
                    std::min(input.fire_shortage,
                        state.resilience.available_capacity[
                            static_cast<std::size_t>(HouseholdAdaptation::Sprinkler)]));
            if (service == waste) {
                const auto residents = std::accumulate(
                    input.population_by_class.begin(),
                    input.population_by_class.end(), 0.0);
                state.informal_delivered[service] = std::min(remaining,
                    residents * 0.05);
                remaining -= state.informal_delivered[service];
                for (std::size_t group = 0; group < HouseholdClassCount; ++group) {
                    const auto share = class_population > 0.0 ?
                        input.population_by_class[group] / class_population :
                        kFallbackHouseholdShares[group];
                    class_delivered[group] += state.informal_delivered[service] * share;
                }
            }
            state.unmet[service] = remaining + (service == power ?
                state.business_power_unmet : 0.0);
        }
        state.household_filtered_water = std::min(
            state.household_delivered[water],
            state.resilience.available_capacity[1]);
        for (std::size_t group = 0; group < HouseholdClassCount; ++group)
            state.service_access_by_class[group] = class_demand[group] > 0.0 ?
                std::clamp(class_delivered[group] / class_demand[group], 0.0, 1.0) : 1.0;
        state.potable_water_consumed = state.public_delivered[water] +
            state.private_delivered[water] + state.household_filtered_water;
        state.potable_water_produced = state.potable_water_consumed -
            state.bottled_water_consumed;
        state.private_water_consumed = state.private_delivered[water];
        state.household_water_consumed = state.household_delivered[water];
        state.untreated_water = state.household_water_consumed -
            state.household_filtered_water;
        state.private_operating_cost = std::accumulate(
            state.private_delivered.begin(), state.private_delivered.end(), 0.0) *
            input.private_price * 0.25 + state.bottled_water_import_cost;
        constexpr std::array<double, PollutionCohortCount> vulnerability{
            1.30, 1.0, 0.75, 1.20, 1.45};
        for (std::size_t cohort = 0; cohort < PollutionCohortCount; ++cohort) {
            const auto load = input.pollution_load * vulnerability[cohort] +
                state.untreated_water / std::max(1.0, input.demand[water]) * 0.10 +
                state.informal_delivered[waste] /
                    std::max(1.0, input.demand[waste]) * 0.10;
            state.adaptation[cohort] = std::clamp(state.adaptation[cohort] * 0.98 +
                load * 0.02, 0.0, 0.60);
            state.cumulative_exposure[cohort] = std::clamp(
                state.cumulative_exposure[cohort] * 0.96 +
                load * (1.0 - state.adaptation[cohort]) * 0.04, 0.0, 1.0);
        }
    }
}

void AggregateEconomy::update_business_cycle(std::uint64_t tick) noexcept {
    constexpr std::uint64_t period_ticks = 2'400;
    if (cycle_.initialized && tick >= cycle_.last_period_tick &&
        tick - cycle_.last_period_tick < period_ticks) return;
    double output = 0.0, unmet = 0.0, demand = 0.0, unemployed = 0.0, labor = 0.0;
    for (const auto& chunk : states_) {
        output += chunk.economic_output;
        for (const auto& sector : chunk.sectors) {
            unmet += sector.unmet_demand;
            demand += sector.demand;
        }
        for (const auto& cohort : chunk.household_cohorts) {
            unemployed += cohort.unemployed;
            labor += cohort.labor_force;
        }
    }
    const auto external = std::min(cycle_.private_construction,
        cycle_.external_bootstrap_construction);
    const auto local_private = cycle_.private_construction - external;
    const auto requested = cycle_.public_investment + local_private;
    const auto fulfilled = std::min(requested,
        std::min(cycle_.construction_labor_capacity, cycle_.construction_material_capacity));
    const auto public_share = requested > 0.0 ? cycle_.public_investment / requested : 0.0;
    cycle_.realized_public_construction = fulfilled * public_share;
    cycle_.realized_external_bootstrap = external;
    cycle_.realized_private_construction =
        fulfilled * (1.0 - public_share) + external;
    cycle_.imported_materials = cycle_.realized_public_construction *
        (1.0 - cycle_.local_procurement_share) + external;
    const auto local_spending = cycle_.realized_public_construction *
        cycle_.local_procurement_share;
    cycle_.local_income_impulse = std::clamp(
        cycle_.local_income_impulse * 0.45 + local_spending * 0.12,
        0.0, std::max(1.0, output) * 0.20);
    cycle_.previous_output = cycle_.output;
    cycle_.output = output;
    cycle_.growth = cycle_.initialized ? std::clamp(
        (output - cycle_.previous_output) / std::max(1.0, cycle_.previous_output),
        -0.50, 0.50) : 0.0;
    const auto unmet_ratio = std::clamp(unmet / std::max(1.0, demand), 0.0, 1.0);
    const auto unemployment = std::clamp(unemployed / std::max(1.0, labor), 0.0, 1.0);
    const auto income_ratio = cycle_.local_income_impulse / std::max(1.0, output);
    const auto target = std::clamp(1.0 + 0.35 * cycle_.growth +
        0.18 * unmet_ratio - 0.20 * unemployment + 0.20 * income_ratio,
        0.75, 1.25);
    cycle_.demand_multiplier = std::clamp(
        cycle_.demand_multiplier * 0.65 + target * 0.35, 0.75, 1.25);
    const auto previous_phase = cycle_.phase;
    cycle_.phase = cycle_.growth > 0.015 &&
        cycle_.demand_multiplier < 1.0 &&
        (previous_phase == BusinessCyclePhase::Trough ||
            previous_phase == BusinessCyclePhase::Contraction ||
            previous_phase == BusinessCyclePhase::Recovery) ?
        BusinessCyclePhase::Recovery : cycle_.growth > 0.015 ?
        (cycle_.demand_multiplier > 1.08 ? BusinessCyclePhase::Peak : BusinessCyclePhase::Expansion) :
        cycle_.growth < -0.015 ?
        (cycle_.demand_multiplier < 0.92 ? BusinessCyclePhase::Trough : BusinessCyclePhase::Contraction) :
        (cycle_.demand_multiplier >= 1.0 ? BusinessCyclePhase::Expansion : BusinessCyclePhase::Contraction);
    cycle_.last_period_tick = tick;
    cycle_.initialized = true;
    update_private_utility_assets();
    update_residual_services();
    for (const auto& asset : private_utility_assets_)
        residual_services_[asset.chunk_index].private_operating_cost +=
            asset.last_maintenance;
    update_gpu_markets();
}

void AggregateEconomy::update_gpu_markets() noexcept {
    constexpr auto manufacturing = static_cast<std::size_t>(Sector::Manufacturing);
    const auto high = static_cast<std::size_t>(EmploymentCategory::HighSkill);
    const auto high_skill_ratio = skill_labor_market_.required[high] > 0.0 ?
        std::clamp(skill_labor_market_.filled[high] /
            skill_labor_market_.required[high], 0.0, 1.0) : 1.0;
    const auto key = [](world::ChunkCoord coord) noexcept {
        return (static_cast<std::uint64_t>(
            static_cast<std::uint32_t>(coord.x)) << 32U) |
            static_cast<std::uint32_t>(coord.y);
    };
    std::unordered_map<std::uint64_t, std::size_t> chunk_by_coord;
    chunk_by_coord.reserve(states_.size());
    for (std::size_t i = 0; i < states_.size(); ++i)
        chunk_by_coord.emplace(key(world_.chunks()[i].coord()), i);
    std::vector<double> component_stock(states_.size());
    std::vector<double> component_imports(states_.size());
    std::vector<double> component_exports(states_.size());
    std::vector<double> neighboring_research(states_.size());
    for (std::size_t i = 0; i < states_.size(); ++i)
        component_stock[i] = gpu_markets_[i].component_inventory;
    for (std::size_t destination = 0; destination < states_.size(); ++destination) {
        const auto coord = world_.chunks()[destination].coord();
        const std::array neighbors{
            world::ChunkCoord{coord.x - 1, coord.y},
            world::ChunkCoord{coord.x + 1, coord.y},
            world::ChunkCoord{coord.x, coord.y - 1},
            world::ChunkCoord{coord.x, coord.y + 1}};
        const auto& firms = states_[destination].firms;
        const auto manufacturer = firms[static_cast<std::size_t>(
            FirmIndustry::GpuManufacturing)].jobs_filled;
        const auto components = firms[static_cast<std::size_t>(
            FirmIndustry::GpuComponents)].jobs_filled;
        auto deficit = std::max(0.0,
            manufacturer * 0.50 - components * 0.50 -
            component_stock[destination]);
        for (const auto neighbor : neighbors) {
            const auto found = chunk_by_coord.find(key(neighbor));
            if (found == chunk_by_coord.end()) continue;
            const auto source = found->second;
            neighboring_research[destination] += states_[source].firms[
                static_cast<std::size_t>(FirmIndustry::GpuResearch)].jobs_filled;
            const auto& source_firms = states_[source].firms;
            const auto source_need = std::max(0.0,
                source_firms[static_cast<std::size_t>(
                    FirmIndustry::GpuManufacturing)].jobs_filled * 0.50 -
                source_firms[static_cast<std::size_t>(
                    FirmIndustry::GpuComponents)].jobs_filled * 0.50);
            const auto spare = std::max(0.0,
                component_stock[source] - source_need);
            const auto moved = std::min(deficit, spare);
            component_stock[source] -= moved;
            component_imports[destination] += moved;
            component_exports[source] += moved;
            deficit -= moved;
        }
    }
    for (std::size_t chunk_index = 0; chunk_index < states_.size(); ++chunk_index) {
        auto& chunk = states_[chunk_index];
        auto& materials = chunk.sectors[manufacturing];
        const auto& firms = chunk.firms;
        const auto jobs = [&](FirmIndustry industry) noexcept {
            return firms[static_cast<std::size_t>(industry)].jobs_filled;
        };
        const auto& service = infrastructure_services_[chunk_index];
        GpuMarketInput input{};
        input.component_jobs = jobs(FirmIndustry::GpuComponents);
        input.manufacturing_jobs = jobs(FirmIndustry::GpuManufacturing);
        input.research_jobs = jobs(FirmIndustry::GpuResearch);
        input.neighboring_research_jobs = neighboring_research[chunk_index];
        input.component_imports = component_imports[chunk_index];
        input.retail_jobs = jobs(FirmIndustry::GpuRetail);
        input.data_center_jobs = jobs(FirmIndustry::DataCenter);
        input.office_jobs = chunk.office_jobs_filled;
        input.power_ratio = service.power_service_ratio;
        const auto& gpu_manufacturer = firms[
            static_cast<std::size_t>(FirmIndustry::GpuManufacturing)];
        const auto received_water_ratio = gpu_manufacturer.water_demand > 0.0 ?
            std::clamp(gpu_manufacturer.water_received /
                gpu_manufacturer.water_demand, 0.0, 1.0) : 1.0;
        input.water_ratio = std::min(service.water_service_ratio,
            received_water_ratio);
        input.high_skill_ratio = high_skill_ratio;
        input.demand_index = external_economy_.industrial_demand_index;
        input.capital_availability = external_economy_.capital_availability;
        input.interest_rate = external_economy_.interest_rate;
        input.manufacturing_materials_available = materials.inventory;
        input.manufacturing_material_price = materials.price;
        input.manufacturing_base_revenue = gpu_manufacturer.revenue;
        input.manufacturing_operating_cost = gpu_manufacturer.operating_cost;
        auto prior_market = gpu_markets_[chunk_index];
        prior_market.component_inventory = component_stock[chunk_index];
        gpu_markets_[chunk_index] = advance_gpu_market(prior_market, input);
        gpu_markets_[chunk_index].component_exports = component_exports[chunk_index];
        materials.inventory = std::max(0.0, materials.inventory -
            gpu_markets_[chunk_index].manufacturing_materials_used);
    }
}

EconomyTickMetrics AggregateEconomy::tick(std::uint64_t tick_value, EconomyMode mode,
    const EconomyShock& shock, std::span<const std::uint64_t> private_owner_ids,
    double* private_surplus) {
    if (private_surplus != nullptr) *private_surplus = 0.0;
    EconomyTickMetrics metrics{};
    const auto total_start = std::chrono::steady_clock::now();
    const auto previous_period = cycle_.last_period_tick;
    const auto had_period = cycle_.initialized;
    update_business_cycle(tick_value);
    // Utility/solar and GPU commitments above spend the existing firms' monthly
    // flows using the existing tenant allocation. Settle their remainder before
    // this tick recomputes those flows or the caller refreshes tenant ownership.
    // Initializing a cycle and replaying a period do not earn another month.
    if (private_surplus != nullptr && had_period && cycle_.initialized &&
        cycle_.last_period_tick > previous_period)
        *private_surplus = private_development_operating_surplus(private_owner_ids);
    update_infrastructure_feedback(tick_value, metrics);
    const auto chunk_count = states_.size();
    auto& due = tick_due_;
    auto& deltas = tick_deltas_;
    auto& substeps = tick_substeps_;
    due.assign(chunk_count, false);
    deltas.assign(chunk_count, 1);
    substeps.assign(chunk_count, 1);
    std::uint32_t maximum_substeps = 1;
    skill_labor_market_ = {};
    if (job_capacity_inputs_enabled_ && job_skill_required_dirty_) {
        cached_job_skill_required_.fill(0.0);
        for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
            const auto& jobs = job_capacity_inputs_[chunk_index];
            const auto food_jobs = jobs.industrial * kLaborShares[0] /
                (kLaborShares[0] + kLaborShares[1]);
            const auto manufacturing_jobs = jobs.industrial - food_jobs;
            for (std::size_t skill = 0; skill < EmploymentCategoryCount; ++skill)
                cached_job_skill_required_[skill] +=
                    food_jobs * kFoodSkills[skill] +
                    manufacturing_jobs * kManufacturingSkills[skill] +
                    jobs.commercial * kCommercialSkills[skill] +
                    jobs.office * kOfficeSkills[skill];
        }
        job_skill_required_dirty_ = false;
    }
    if (job_capacity_inputs_enabled_) skill_labor_market_.required = cached_job_skill_required_;
    for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
        const auto& aggregate = world_.chunks()[chunk_index].aggregate();
        const auto counts = detail::household_cohort_counts(aggregate);
        std::array<double, EmploymentCategoryCount> skill_labor{};
        for (std::size_t skill = 0; skill < EmploymentCategoryCount; ++skill)
            skill_labor[skill] = std::min(static_cast<double>(counts.working_age[skill]),
                static_cast<double>(counts.working_age[skill]) *
                    config_.household_participation[skill] * external_economy_.labor_supply_index);
        const auto training = std::clamp(
            outcome_modifiers_[chunk_index].human_capital_modifier[2] - 1.0,
            0.0, 0.50);
        const auto promoted = skill_labor[1] * training * 0.30;
        skill_labor[1] -= promoted;
        skill_labor[2] += promoted;
        for (std::size_t skill = 0; skill < EmploymentCategoryCount; ++skill)
            skill_labor_market_.supply[skill] += std::max(0.0, skill_labor[skill]);
    }
    std::array<double, EmploymentCategoryCount> skill_fill{};
    for (std::size_t skill = 0; skill < EmploymentCategoryCount; ++skill) {
        const auto required = skill_labor_market_.required[skill];
        const auto filled = std::min(required, skill_labor_market_.supply[skill]);
        skill_labor_market_.filled[skill] = filled;
        skill_labor_market_.shortage[skill] = std::max(0.0, required - filled);
        skill_fill[skill] = required > 0.0 ? filled / required : 1.0;
    }
    for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
        due[chunk_index] = local_update_due(chunk_index, tick_value, mode);
        if (due[chunk_index]) {
            const auto previous = last_local_tick_[chunk_index];
            deltas[chunk_index] = previous == std::numeric_limits<std::uint64_t>::max() || tick_value <= previous ?
                1ULL : std::max<std::uint64_t>(1, tick_value - previous);
            if (mode == EconomyMode::AllHotReference) {
                substeps[chunk_index] = 1;
            } else {
                const auto state = world_.chunks()[chunk_index].state();
                const auto requested = state == world::ChunkState::Warm ? config_.warm_substeps : config_.cold_substeps;
                substeps[chunk_index] = std::min<std::uint32_t>(requested, static_cast<std::uint32_t>(std::min<std::uint64_t>(deltas[chunk_index], std::numeric_limits<std::uint32_t>::max())));
                substeps[chunk_index] = std::max<std::uint32_t>(1, substeps[chunk_index]);
            }
            maximum_substeps = std::max(maximum_substeps, substeps[chunk_index]);
        }
        if (due[chunk_index]) {
            ++metrics.local_chunks_processed;
            metrics.sectors_processed += SectorCount;
        }
    }

    for (std::uint32_t substep = 0; substep < maximum_substeps; ++substep) {
        auto phase_start = std::chrono::steady_clock::now();
        for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
            if (!due[chunk_index] || substep >= substeps[chunk_index]) continue;
            const auto& aggregate = world_.chunks()[chunk_index].aggregate();
            const auto labor = resident_labor_force(aggregate, config_.household_participation,
                external_economy_.labor_supply_index);
            const auto employed = labor;
            double signal_total = 0.0;
            for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
                const auto& sector = states_[chunk_index].sectors[sector_index];
                const auto inventory = config_.enable_inventory_feedback ? sector.inventory : sector.demand;
                signal_total += safe_ratio(sector.demand + 1.0, inventory + 1.0, 1.0);
            }
            const auto market_signal = std::clamp(signal_total / static_cast<double>(SectorCount), 0.25, 2.0);
            const auto market_fill = std::clamp(0.88 + market_signal * 0.06, 0.88, 1.0);
            const auto desired_employment = std::min(labor, employed * market_fill);
            for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
                auto& sector = states_[chunk_index].sectors[sector_index];
                const auto inventory = config_.enable_inventory_feedback ? sector.inventory : sector.demand;
                const auto sector_signal = std::clamp(safe_ratio(sector.demand + 1.0, inventory + 1.0, 1.0), 0.25, 2.0);
                if (job_capacity_inputs_enabled_) {
                    const auto& jobs = job_capacity_inputs_[chunk_index];
                    const auto sector_capacity = sector_index == static_cast<std::size_t>(Sector::Food) ?
                        jobs.industrial * kLaborShares[0] / (kLaborShares[0] + kLaborShares[1]) :
                        sector_index == static_cast<std::size_t>(Sector::Manufacturing) ?
                            jobs.industrial * kLaborShares[1] / (kLaborShares[0] + kLaborShares[1]) :
                            jobs.commercial + jobs.office;
                    const auto request = sector_capacity * market_fill *
                        std::clamp(0.80 + sector_signal * 0.10, 0.80, 1.0) *
                        clamp_finite(shock.employment_multiplier, 0.0, 4.0, 1.0);
                    double qualification = 0.0;
                    for (std::size_t skill = 0; skill < EmploymentCategoryCount; ++skill) {
                        const auto share = sector_index == static_cast<std::size_t>(Sector::Food) ?
                            kFoodSkills[skill] :
                            sector_index == static_cast<std::size_t>(Sector::Manufacturing) ?
                                kManufacturingSkills[skill] :
                                (jobs.commercial * kCommercialSkills[skill] +
                                    jobs.office * kOfficeSkills[skill]) /
                                    (jobs.commercial + jobs.office > 0.0 ?
                                        jobs.commercial + jobs.office : 1.0);
                        qualification += share * skill_fill[skill];
                    }
                    // Skill fill already rations the city's available workers
                    // against physical vacancies. Apply it to those vacancies,
                    // not to an employment count capped by labor a second time.
                    sector.labor_supply = sector_capacity * std::clamp(qualification, 0.0, 1.0);
                    sector.employment = std::min({sector_capacity, sector.labor_supply,
                        std::max(0.0, request)});
                } else {
                    sector.labor_supply = labor * kLaborShares[sector_index];
                    const auto request = desired_employment * kLaborShares[sector_index] *
                        std::clamp(0.80 + sector_signal * 0.10, 0.80, 1.0) *
                        clamp_finite(shock.employment_multiplier, 0.0, 4.0, 1.0);
                    sector.employment = std::min(sector.labor_supply, std::max(0.0, request));
                }
            }
        }
        metrics.labor_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_start).count();
        if (config_.diagnostic_tick == tick_value + 1U) { capture_stage(EconomyStage::LaborAllocation); }

        phase_start = std::chrono::steady_clock::now();
        for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
            if (!due[chunk_index] || substep >= substeps[chunk_index]) continue;
            const auto delta = static_cast<double>(deltas[chunk_index]) / static_cast<double>(substeps[chunk_index]);
            for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
                auto& sector = states_[chunk_index].sectors[sector_index];
                const auto pressure = config_.enable_inventory_feedback ?
                    std::clamp(safe_ratio(sector.demand - sector.inventory, sector.demand + sector.inventory + 1.0), -1.0, 1.0) : 0.0;
                if (config_.enable_production_response) {
                    const auto target_productivity = std::clamp(sector.productivity * (1.0 + pressure * 0.18), kMinimumProductivity, kMaximumProductivity);
                    const auto adjustment = 1.0 - std::exp(-0.08 * delta);
                    sector.productivity = clamp_finite(sector.productivity + (target_productivity - sector.productivity) * adjustment, kMinimumProductivity, kMaximumProductivity, 1.0);
                }
                const auto& firm_input = firm_inputs_[chunk_index];
                const auto sector_tax_burden = sector_index == static_cast<std::size_t>(Sector::Services) ?
                    0.55 * std::max(firm_input.tax_burden, firm_input.commercial_tax_burden) +
                        0.45 * std::max(firm_input.tax_burden, firm_input.office_tax_burden) :
                    std::max(firm_input.tax_burden, firm_input.industrial_tax_burden);
                const auto tax_productivity_modifier = std::clamp(1.0 - 0.25 * sector_tax_burden, 0.75, 1.0);
                double exposed_workers = 0.0;
                double workers = 0.0;
                for (std::size_t income = 0; income < HouseholdClassCount; ++income) {
                    const auto cohort_workers = states_[chunk_index].household_cohorts[income].labor_force;
                    workers += cohort_workers;
                    exposed_workers += cohort_workers *
                        residual_services_[chunk_index].cumulative_exposure[income];
                }
                const auto pollution_productivity_modifier = 1.0 - 0.20 *
                    std::clamp(exposed_workers / std::max(1.0, workers), 0.0, 1.0);
                sector.effective_productivity = clamp_finite(
                    sector.productivity * states_[chunk_index].infrastructure_modifier[sector_index] *
                        outcome_modifiers_[chunk_index].human_capital_modifier[sector_index] *
                        outcome_modifiers_[chunk_index].health_modifier *
                        outcome_modifiers_[chunk_index].public_safety_modifier *
                        tax_productivity_modifier * pollution_productivity_modifier *
                        (sector_index == static_cast<std::size_t>(Sector::Services) ?
                            1.0 + 0.20 * gpu_adoption(gpu_markets_[chunk_index]) *
                                std::clamp(states_[chunk_index].office_jobs_filled /
                                    std::max(1.0, sector.employment), 0.0, 1.0) : 1.0),
                    0.0, kMaximumProductivity, 1.0);
                const auto supply_multiplier = shock_multiplier(shock, chunk_index, static_cast<Sector>(sector_index), tick_value);
                const auto production_batch = sector.employment * sector.effective_productivity * kProductivity[sector_index] * delta * supply_multiplier;
                sector.production = clamp_finite(production_batch / std::max(1.0, delta), 0.0, 1.0e15, 0.0);
            }
        }
        metrics.production_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_start).count();
        if (config_.diagnostic_tick == tick_value + 1U) { capture_stage(EconomyStage::ProductionTarget); }

        phase_start = std::chrono::steady_clock::now();
        double city_wage_income = 0.0;
        double total_resident_employed = 0.0;
        double total_resident_labor = 0.0;
        for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
            if (substep != 0U) continue;
            const auto& aggregate = world_.chunks()[chunk_index].aggregate();
            auto& chunk = states_[chunk_index];
            chunk.household_income = 0.0;
            for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
                const auto& sector = chunk.sectors[sector_index];
                chunk.household_income += sector.employment * (0.80 + 0.20 * sector.price);
            }
            city_wage_income += chunk.household_income;
            total_resident_employed += std::max(0.0, static_cast<double>(aggregate.employed));
            total_resident_labor += resident_labor_force(aggregate, config_.household_participation,
                external_economy_.labor_supply_index);
        }
        const bool distribute_wages_to_homes = job_capacity_inputs_enabled_ &&
            (total_resident_employed > 0.0 || total_resident_labor > 0.0);
        for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
            if (substep != 0U) continue;
            const auto& aggregate = world_.chunks()[chunk_index].aggregate();
            const auto households = static_cast<double>(aggregate.households);
            auto& chunk = states_[chunk_index];
            if (distribute_wages_to_homes) {
                const double share = total_resident_employed > 0.0
                    ? std::max(0.0, static_cast<double>(aggregate.employed)) / total_resident_employed
                    : resident_labor_force(aggregate, config_.household_participation,
                          external_economy_.labor_supply_index) /
                        total_resident_labor;
                chunk.household_income = city_wage_income * share;
            }
            const auto income_per_household = safe_ratio(chunk.household_income, households, 1.0);
            chunk.household_demand = 0.0;
            for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
                auto& sector = chunk.sectors[sector_index];
                const auto demand_multiplier = shock.kind == ShockKind::Demand ?
                    shock_multiplier(shock, chunk_index, static_cast<Sector>(sector_index), tick_value) : 1.0;
                const auto income_factor = std::clamp(0.75 + income_per_household * 0.25, 0.50, 1.50);
                const auto price_factor = std::clamp(std::pow(std::max(kMinimumPrice, sector.price), -0.35), 0.65, 1.60);
                const auto delta = 1.0;
                const auto demand_batch = households * kDemandShares[sector_index] * income_factor * price_factor * delta * demand_multiplier;
                sector.demand = clamp_finite(demand_batch / std::max(1.0, delta), 0.0, 1.0e15, 0.0);
                chunk.household_demand += sector.demand;
            }
        }
        metrics.demand_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_start).count();
        if (config_.diagnostic_tick == tick_value + 1U) {
            capture_stage(EconomyStage::Income);
            capture_stage(EconomyStage::Demand);
        }

        phase_start = std::chrono::steady_clock::now();
        for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
            if (substep != 0U) continue;
            for (auto& sector : states_[chunk_index].sectors) {
                sector.exports = 0.0;
                sector.imports = 0.0;
                const auto delta = 1.0;
                const auto available = sector.inventory + sector.production * delta;
                const auto demand_batch = sector.demand * delta;
                const auto sales_batch = std::min(available, demand_batch);
                sector.sales = sales_batch / std::max(1.0, delta);
                sector.pending_surplus = std::max(0.0, available - sales_batch);
                sector.pending_deficit = std::max(0.0, demand_batch - sales_batch);
                sector.inventory = sector.pending_surplus;
            }
        }
        metrics.market_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_start).count();
        if (config_.diagnostic_tick == tick_value + 1U) { capture_stage(EconomyStage::Sales); }
        capture_stage(EconomyStage::Inventory);

        phase_start = std::chrono::steady_clock::now();
        if (config_.enable_price_feedback) {
            for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
                if (substep != 0U) continue;
                for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
                    auto& sector = states_[chunk_index].sectors[sector_index];
                    const auto delta = 1.0;
                    const auto available = sector.inventory + sector.sales * delta;
                    const auto pressure = std::clamp(safe_ratio(sector.demand - available, sector.demand + available + 1.0), -1.0, 1.0);
                    const auto response = 1.0 - std::exp(-0.06 * delta);
                    const auto raw_price = sector.price * std::exp(response * pressure);
                    if (raw_price < kMinimumPrice) ++clamp_stats_.price_floor_hits[sector_index];
                    if (raw_price > kMaximumPrice) ++clamp_stats_.price_ceiling_hits[sector_index];
                    ++clamp_stats_.price_update_events[sector_index];
                    sector.price = clamp_finite(raw_price, kMinimumPrice, kMaximumPrice, 1.0);
                }
            }
        }
        metrics.market_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_start).count();
        if (config_.diagnostic_tick == tick_value + 1U) { capture_stage(EconomyStage::Price); }

        phase_start = std::chrono::steady_clock::now();
        const auto trade_metrics = exchange_trade();
        metrics.trade_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_start).count();
        metrics.trade_conservation_error = std::max(metrics.trade_conservation_error, trade_metrics.trade_conservation_error);
        if (config_.diagnostic_tick == tick_value + 1U) { capture_stage(EconomyStage::Trade); }
    }
    const auto household_start = std::chrono::steady_clock::now();
    update_household_and_firm_state(shock);
    metrics.household_firm_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - household_start).count();
    for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
        if (!due[chunk_index]) continue;
        ++states_[chunk_index].local_update_count;
        last_local_tick_[chunk_index] = tick_value;
    }

    auto phase_start = std::chrono::steady_clock::now();
    apply_lod_market_signal(mode);
    metrics.market_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_start).count();
    if (config_.diagnostic_tick == tick_value + 1U) { capture_stage(EconomyStage::Price); }

    phase_start = std::chrono::steady_clock::now();
    metrics.stable = validate_invariants_impl(building_tenants_valid_ &&
        validated_tenant_chunk_count_ == states_.size());
    metrics.reconciliation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_start).count();
    metrics.total_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - total_start).count();
    return metrics;
}

EconomyTickMetrics AggregateEconomy::exchange_trade() noexcept {
    EconomyTickMetrics result{};
    if (!config_.enable_trade) {
        for (auto& chunk : states_) {
            for (auto& sector : chunk.sectors) {
                sector.exports = 0.0;
                sector.imports = 0.0;
                sector.unmet_demand = std::max(0.0, sector.pending_deficit);
                sector.pending_surplus = 0.0;
                sector.pending_deficit = 0.0;
            }
            ++chunk.trade_update_count;
        }
        return result;
    }
    std::array<double, SectorCount> total_surplus{};
    std::array<double, SectorCount> total_deficit{};
    for (const auto& chunk : states_) {
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            total_surplus[sector_index] += chunk.sectors[sector_index].pending_surplus;
            total_deficit[sector_index] += chunk.sectors[sector_index].pending_deficit;
        }
    }

    std::array<double, SectorCount> transfer{};
    for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
        transfer[sector_index] = std::min(total_surplus[sector_index], total_deficit[sector_index]);
    }

    std::array<double, SectorCount> exported{};
    std::array<double, SectorCount> imported{};
    for (std::size_t chunk_index = 0; chunk_index < states_.size(); ++chunk_index) {
        auto& chunk = states_[chunk_index];
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            auto& sector = chunk.sectors[sector_index];
            if (total_surplus[sector_index] > 0.0 && transfer[sector_index] > 0.0) {
                sector.exports = sector.pending_surplus * transfer[sector_index] / total_surplus[sector_index];
            }
            if (total_deficit[sector_index] > 0.0 && transfer[sector_index] > 0.0) {
                sector.imports = sector.pending_deficit * transfer[sector_index] / total_deficit[sector_index];
            }
            sector.exports = clamp_finite(sector.exports, 0.0, sector.pending_surplus, 0.0);
            sector.imports = clamp_finite(sector.imports, 0.0, sector.pending_deficit, 0.0);
            sector.inventory = std::max(0.0, sector.inventory - sector.exports + sector.imports);
            sector.unmet_demand = std::max(0.0, sector.pending_deficit - sector.imports);
            exported[sector_index] += sector.exports;
            imported[sector_index] += sector.imports;
            sector.cumulative_trade_volume += sector.exports + sector.imports;
            sector.pending_surplus = 0.0;
            sector.pending_deficit = 0.0;
            ++chunk.trade_update_count;
        }
    }
    for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
        result.trade_conservation_error += std::abs(exported[sector_index] - imported[sector_index]);
    }
    return result;
}

void AggregateEconomy::apply_lod_market_signal(EconomyMode mode) noexcept {
    if (mode == EconomyMode::AllHotReference || !config_.enable_macro_price_feedback || !config_.enable_price_feedback) return;
    std::array<double, SectorCount> demand{};
    std::array<double, SectorCount> supply{};
    for (const auto& chunk : states_) {
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            const auto& sector = chunk.sectors[sector_index];
            demand[sector_index] += sector.demand;
            supply[sector_index] += sector.production + sector.inventory;
        }
    }
    for (auto& chunk : states_) {
        if (world_.chunks()[static_cast<std::size_t>(&chunk - states_.data())].state() == world::ChunkState::Hot) continue;
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            auto& sector = chunk.sectors[sector_index];
            const auto pressure = std::clamp(safe_ratio(demand[sector_index] - supply[sector_index], demand[sector_index] + supply[sector_index] + 1.0), -1.0, 1.0);
            const auto raw_price = sector.price * std::exp(0.50 * pressure);
            if (raw_price < kMinimumPrice) ++clamp_stats_.price_floor_hits[sector_index];
            if (raw_price > kMaximumPrice) ++clamp_stats_.price_ceiling_hits[sector_index];
            ++clamp_stats_.price_update_events[sector_index];
            sector.price = clamp_finite(raw_price, kMinimumPrice, kMaximumPrice, 1.0);
        }
    }
}

EconomyTotals AggregateEconomy::totals() const noexcept {
    EconomyTotals result{};
    result.infrastructure_condition = 0.0;
    result.infrastructure_target.fill(0.0);
    result.infrastructure_modifier.fill(0.0);
    result.effective_productivity.fill(0.0);
    for (std::size_t chunk_index = 0; chunk_index < states_.size(); ++chunk_index) {
        const auto& aggregate = world_.chunks()[chunk_index].aggregate();
        result.population += aggregate.population;
        result.labor_supply += aggregate.working_age_population;
        result.population_employed += aggregate.employed;
        const auto& chunk = states_[chunk_index];
        result.household_income += chunk.household_income;
        result.disposable_income += chunk.disposable_income;
        result.consumption_capacity += chunk.consumption_capacity;
        result.consumption += std::min(chunk.consumption_capacity, chunk.household_demand);
        result.jobs_available += chunk.jobs_available;
        result.jobs_filled += chunk.jobs_filled;
        result.vacancies += chunk.vacancies;
        result.commercial_activity += chunk.commercial_activity;
        result.industrial_activity += chunk.industrial_activity;
        result.office_activity += chunk.office_activity;
        result.office_demand += chunk.office_demand;
        result.office_jobs_available += chunk.office_jobs_available;
        result.office_jobs_filled += chunk.office_jobs_filled;
        result.office_vacancies += chunk.office_vacancies;
        result.office_tax_base += chunk.office_tax_base;
        result.firm_revenue += chunk.firm_revenue;
        result.firm_costs += chunk.firm_costs;
        result.economic_output += chunk.economic_output;
        result.tax_base += chunk.tax_base;
        result.external_exports += chunk.external_exports;
        result.external_imports += chunk.external_imports;
        result.housing_cost_burden += chunk.housing_cost_burden * static_cast<double>(aggregate.population);
        result.tax_burden += chunk.tax_burden * static_cast<double>(aggregate.population);
        for (std::size_t class_index = 0; class_index < HouseholdClassCount; ++class_index) {
            result.household_class_population[class_index] += static_cast<double>(chunk.household_cohorts[class_index].population);
        }
        for (std::size_t industry_index = 0; industry_index < FirmIndustryCount; ++industry_index) {
            result.firm_revenue_by_industry[industry_index] += chunk.firms[industry_index].revenue;
            result.firm_vacancies_by_industry[industry_index] += chunk.firms[industry_index].vacancies;
        }
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            const auto& sector = chunk.sectors[sector_index];
            result.employment += sector.employment;
            result.production[sector_index] += sector.production;
            result.inventory[sector_index] += sector.inventory;
            result.demand[sector_index] += sector.demand;
            result.sales[sector_index] += sector.sales;
            result.unmet_demand[sector_index] += sector.unmet_demand;
            result.price[sector_index] += sector.price;
            result.imports[sector_index] += sector.imports;
            result.exports[sector_index] += sector.exports;
            result.cumulative_trade[sector_index] += sector.cumulative_trade_volume;
            result.trade_volume += sector.cumulative_trade_volume;
            const auto weight = sector.employment;
            result.infrastructure_condition += chunk.infrastructure_condition * weight;
            result.infrastructure_target[sector_index] += chunk.infrastructure_target[sector_index] * weight;
            result.infrastructure_modifier[sector_index] += chunk.infrastructure_modifier[sector_index] * weight;
            result.effective_productivity[sector_index] += sector.effective_productivity * weight;
        }
    }
    const auto labor = static_cast<double>(result.labor_supply);
    result.unemployment_rate = labor > 0.0 ? std::clamp((labor - result.employment) / labor, 0.0, 1.0) : 0.0;
    result.labor_force = 0.0;
    result.unemployed = 0.0;
    double wage_weight = 0.0;
    for (const auto& chunk : states_) {
        for (const auto& cohort : chunk.household_cohorts) {
            result.labor_force += cohort.labor_force;
            result.unemployed += cohort.unemployed;
        }
        wage_weight += chunk.jobs_filled;
        result.average_wage += chunk.average_wage * chunk.jobs_filled;
    }
    result.employed = result.labor_force - result.unemployed;
    result.unemployment_rate = result.labor_force > 0.0 ? std::clamp(result.unemployed / result.labor_force, 0.0, 1.0) : 0.0;
    result.average_wage = wage_weight > 0.0 ? result.average_wage / wage_weight : 0.0;
    const auto population_weight = static_cast<double>(result.population);
    result.housing_cost_burden = population_weight > 0.0 ? result.housing_cost_burden / population_weight : 0.0;
    result.tax_burden = population_weight > 0.0 ? result.tax_burden / population_weight : 0.0;
    if (!states_.empty()) {
        result.commercial_activity /= static_cast<double>(states_.size());
        result.industrial_activity /= static_cast<double>(states_.size());
        result.office_activity /= static_cast<double>(states_.size());
        result.office_demand /= static_cast<double>(states_.size());
    }
    for (auto& price : result.price) price /= states_.empty() ? 1.0 : static_cast<double>(states_.size());
    double condition_weight = 0.0;
    std::array<double, SectorCount> sector_weights{};
    for (const auto& chunk : states_) {
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            const auto weight = chunk.sectors[sector_index].employment;
            condition_weight += weight;
            sector_weights[sector_index] += weight;
        }
    }
    result.infrastructure_condition = condition_weight > 0.0 ? result.infrastructure_condition / condition_weight : 1.0;
    for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
        const auto weight = sector_weights[sector_index];
        result.infrastructure_target[sector_index] = weight > 0.0 ? result.infrastructure_target[sector_index] / weight : 1.0;
        result.infrastructure_modifier[sector_index] = weight > 0.0 ? result.infrastructure_modifier[sector_index] / weight : 1.0;
        result.effective_productivity[sector_index] = weight > 0.0 ? result.effective_productivity[sector_index] / weight : 1.0;
    }
    return result;
}

IndustryDependencyStatistics AggregateEconomy::industry_dependency_statistics(
    std::array<double, 3> realized_business_tax_revenue) const noexcept {
    IndustryDependencyStatistics result{};
    for (const auto& chunk : states_) {
        std::array<double, FirmIndustryCount> revenue_weights{};
        std::array<double, FirmIndustryCount> labor_weights{};
        std::array<double, FirmIndustryCount> export_weights{};
        double revenue_total = 0.0;
        double labor_total = 0.0;
        double export_total = 0.0;
        for (std::size_t i = 0; i < FirmIndustryCount; ++i) {
            revenue_total += revenue_weights[i] = std::max(0.0, chunk.firms[i].revenue);
            labor_total += labor_weights[i] = std::max(0.0, chunk.firms[i].jobs_filled);
            export_total += export_weights[i] = std::max(0.0, chunk.firms[i].exports);
        }
        if (revenue_total <= 0.0) {
            revenue_weights[static_cast<std::size_t>(FirmIndustry::ResourceExtraction)] =
                std::max(0.0, chunk.sectors[static_cast<std::size_t>(Sector::Food)].production);
            revenue_weights[static_cast<std::size_t>(FirmIndustry::HeavyIndustry)] =
                std::max(0.0, chunk.sectors[static_cast<std::size_t>(Sector::Manufacturing)].production);
            revenue_weights[static_cast<std::size_t>(FirmIndustry::Logistics)] =
                std::max(0.0, chunk.sectors[static_cast<std::size_t>(Sector::Services)].production);
            revenue_total = std::accumulate(revenue_weights.begin(),
                revenue_weights.end(), 0.0);
        }
        if (labor_total <= 0.0) {
            labor_weights[static_cast<std::size_t>(FirmIndustry::ResourceExtraction)] =
                std::max(0.0, chunk.sectors[static_cast<std::size_t>(Sector::Food)].employment);
            labor_weights[static_cast<std::size_t>(FirmIndustry::HeavyIndustry)] =
                std::max(0.0, chunk.sectors[static_cast<std::size_t>(Sector::Manufacturing)].employment);
            labor_weights[static_cast<std::size_t>(FirmIndustry::Logistics)] =
                std::max(0.0, chunk.sectors[static_cast<std::size_t>(Sector::Services)].employment);
            labor_total = std::accumulate(labor_weights.begin(), labor_weights.end(), 0.0);
        }
        if (export_total <= 0.0) {
            export_weights[static_cast<std::size_t>(FirmIndustry::HeavyIndustry)] = 1.0;
            export_total = 1.0;
        }
        const auto distribute = [](auto& target, const auto& weights,
            double weight_total, double amount) {
            if (amount <= 0.0) return;
            double allocated = 0.0;
            for (std::size_t i = 0; i + 1U < FirmIndustryCount; ++i) {
                const auto share = weight_total > 0.0 ? weights[i] / weight_total :
                    (i == 0U ? 1.0 : 0.0);
                const auto part = amount * share;
                target[i] += part;
                allocated += part;
            }
            target.back() += std::max(0.0, amount - allocated);
        };
        const auto product = std::max(0.0, chunk.economic_output);
        const auto jobs = std::max(0.0, chunk.jobs_filled);
        const auto tax_base = std::max(0.0, chunk.firm_revenue);
        const auto exports = std::max(0.0, chunk.external_exports);
        distribute(result.gross_product, revenue_weights, revenue_total, product);
        distribute(result.employment, labor_weights, labor_total, jobs);
        distribute(result.firm_tax_base, revenue_weights, revenue_total, tax_base);
        distribute(result.exports, export_weights, export_total, exports);
        result.city_gross_product += product;
        result.city_employment += jobs;
        result.city_firm_tax_base += tax_base;
        result.city_exports += exports;
    }
    constexpr std::array sectors{FirmSector::Commercial,
        FirmSector::Industrial, FirmSector::Office};
    for (std::size_t group = 0; group < sectors.size(); ++group) {
        const auto tax = std::max(0.0, std::isfinite(realized_business_tax_revenue[group]) ?
            realized_business_tax_revenue[group] : 0.0);
        double base = 0.0;
        std::size_t last = FirmIndustryCount;
        for (std::size_t i = 0; i < FirmIndustryCount; ++i) {
            if (kIndustrySectors[i] != sectors[group]) continue;
            base += result.firm_tax_base[i];
            last = i;
        }
        if (last == FirmIndustryCount) continue;
        if (base <= 0.0) {
            const auto fallback = group == 0U ? FirmIndustry::Logistics :
                group == 1U ? FirmIndustry::HeavyIndustry : FirmIndustry::Office;
            result.business_tax_revenue[static_cast<std::size_t>(fallback)] += tax;
            result.city_business_tax_revenue += tax;
            continue;
        }
        double allocated = 0.0;
        for (std::size_t i = 0; i < FirmIndustryCount; ++i) {
            if (kIndustrySectors[i] != sectors[group] || i == last) continue;
            const auto share = base > 0.0 ? result.firm_tax_base[i] / base : 0.0;
            result.business_tax_revenue[i] = tax * share;
            allocated += result.business_tax_revenue[i];
        }
        result.business_tax_revenue[last] = std::max(0.0, tax - allocated);
        result.city_business_tax_revenue += tax;
    }
    return result;
}

EconomyDiagnostics AggregateEconomy::diagnostics() const noexcept {
    EconomyDiagnostics result{};
    result.totals = totals();
    result.wage_income = result.totals.household_income;
    result.household_consumption = result.totals.consumption;
    result.firm_revenue = result.totals.firm_revenue;
    result.firm_costs = result.totals.firm_costs;
    result.economic_output = result.totals.economic_output;
    result.municipal_tax_base = result.totals.tax_base;
    result.imports = result.totals.external_imports;
    result.exports = result.totals.external_exports;
    std::array<std::uint64_t, 5> unemployment_reasons{};
    std::array<std::uint64_t, 7> growth_constraints{};
    for (const auto& chunk : states_) {
        ++unemployment_reasons[static_cast<std::size_t>(chunk.unemployment_reason)];
        ++growth_constraints[static_cast<std::size_t>(chunk.growth_constraint)];
    }
    result.dominant_unemployment_reason = static_cast<UnemploymentReason>(std::distance(
        unemployment_reasons.begin(), std::max_element(unemployment_reasons.begin(), unemployment_reasons.end())));
    result.dominant_growth_constraint = static_cast<GrowthConstraint>(std::distance(
        growth_constraints.begin(), std::max_element(growth_constraints.begin(), growth_constraints.end())));
    result.finite = validate_invariants();
    return result;
}

void AggregateEconomy::capture_stage(EconomyStage stage) noexcept {
    if (config_.diagnostic_tick == std::numeric_limits<std::uint64_t>::max()) return;
    const auto index = static_cast<std::size_t>(stage);
    if (index < stage_totals_.size()) {
        stage_totals_[index] = totals();
        stage_totals_valid_ = true;
    }
}

AggregateEconomyPersistentState AggregateEconomy::capture_persistent_state() const {
    auto result = AggregateEconomyPersistentState{config_, states_, last_local_tick_, stage_totals_, clamp_stats_, infrastructure_services_,
        infrastructure_input_generation_, infrastructure_service_age_, last_infrastructure_update_tick_, outcome_modifiers_,
        firm_inputs_, external_economy_, outcome_input_generation_, outcome_state_age_, stage_totals_valid_};
    result.cycle = cycle_;
    result.residual_services = residual_services_;
    result.building_tenants = building_tenants_;
    result.gpu_markets = gpu_markets_;
    result.private_utility_assets = private_utility_assets_;
    return result;
}

bool AggregateEconomy::restore_persistent_state(const AggregateEconomyPersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) {
        if (error != nullptr) *error = message;
        return false;
    };
    if (state.states.size() != world_.chunks().size() || state.last_local_tick.size() != state.states.size() ||
        (!state.residual_services.empty() && state.residual_services.size() != state.states.size()) ||
        (!state.gpu_markets.empty() && state.gpu_markets.size() != state.states.size()) ||
        (!state.infrastructure_services.empty() && state.infrastructure_services.size() != state.states.size()) ||
        (!state.firm_inputs.empty() && state.firm_inputs.size() != state.states.size()) ||
        (!state.outcome_modifiers.empty() && state.outcome_modifiers.size() != state.states.size())) return fail("economy state size mismatch");
    for (const auto& chunk : state.states) for (const auto& sector : chunk.sectors) {
        if (!std::isfinite(sector.inventory) || !std::isfinite(sector.price) || sector.inventory < 0.0 || sector.price <= 0.0) return fail("invalid economy state");
    }
    // Restore mutates in place and may fail later. Never reuse a tenant check
    // from the previous city after the chunk state starts changing.
    building_tenants_valid_ = false;
    config_ = state.config;
    states_ = state.states;
    last_local_tick_ = state.last_local_tick;
    // Job slots are derived from completed buildings, not serialized economy
    // state. A live load can replace the world with a different chunk count;
    // discard the previous city's inputs before validating the restored state.
    job_capacity_inputs_.assign(states_.size(), {});
    for (std::size_t index = 0; index < states_.size(); ++index)
        job_capacity_inputs_[index].chunk = world_.chunks()[index].coord();
    job_capacity_inputs_enabled_ = false;
    stage_totals_ = state.stage_totals;
    clamp_stats_ = state.clamp_stats;
    infrastructure_services_ = state.infrastructure_services;
    infrastructure_input_generation_ = state.infrastructure_input_generation;
    infrastructure_service_age_ = state.infrastructure_service_age;
    last_infrastructure_update_tick_ = state.last_infrastructure_update_tick;
    outcome_modifiers_ = state.outcome_modifiers;
    if (outcome_modifiers_.empty()) outcome_modifiers_.assign(world_.chunks().size(), {});
    for (std::size_t index = 0; index < outcome_modifiers_.size(); ++index) outcome_modifiers_[index].chunk = world_.chunks()[index].coord();
    outcome_input_generation_ = state.outcome_input_generation;
    outcome_state_age_ = state.outcome_state_age;
    firm_inputs_ = state.firm_inputs;
    if (firm_inputs_.empty()) firm_inputs_.assign(world_.chunks().size(), {});
    for (std::size_t index = 0; index < firm_inputs_.size(); ++index) firm_inputs_[index].chunk = world_.chunks()[index].coord();
    set_external_economy(state.external_economy);
    stage_totals_valid_ = state.stage_totals_valid;
    cycle_ = state.cycle;
    residual_services_ = state.residual_services.empty() ?
        std::vector<ResidualServiceState>(states_.size()) : state.residual_services;
    building_tenants_ = state.building_tenants;
    building_tenants_valid_ = validate_building_tenants();
    validated_tenant_chunk_count_ = states_.size();
    gpu_markets_ = state.gpu_markets.empty() ?
        std::vector<GpuMarketState>(states_.size()) : state.gpu_markets;
    private_utility_assets_ = state.private_utility_assets;
    private_utility_maintenance_by_chunk_.assign(states_.size(), {});
    business_solar_capacity_by_chunk_.assign(states_.size(), 0.0);
    for (const auto& asset : private_utility_assets_)
        if (asset.chunk_index < states_.size() &&
            asset.kind <= PrivateUtilityKind::BusinessSolarStorage) {
            private_utility_maintenance_by_chunk_[asset.chunk_index][
                static_cast<std::size_t>(asset.kind)] += asset.last_maintenance;
            if (asset.kind == PrivateUtilityKind::BusinessSolarStorage)
                business_solar_capacity_by_chunk_[asset.chunk_index] +=
                    asset.last_operating_capacity;
        }
    residual_service_inputs_.assign(states_.size(), {});
    industry_resource_inputs_.assign(states_.size(), {});
    industry_resource_inputs_enabled_ = false;
    skill_labor_market_ = {};
    return validate_invariants() ? true : fail("restored economy invariant failure");
}

std::uint64_t AggregateEconomy::state_hash() const noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const auto& chunk : states_) {
        for (const auto& sector : chunk.sectors) {
            hash = mix(hash, double_bits(sector.labor_supply));
            hash = mix(hash, double_bits(sector.employment));
            hash = mix(hash, double_bits(sector.productivity));
            hash = mix(hash, double_bits(sector.effective_productivity));
            hash = mix(hash, double_bits(sector.production));
            hash = mix(hash, double_bits(sector.inventory));
            hash = mix(hash, double_bits(sector.demand));
            hash = mix(hash, double_bits(sector.price));
            hash = mix(hash, double_bits(sector.sales));
            hash = mix(hash, double_bits(sector.unmet_demand));
            hash = mix(hash, double_bits(sector.exports));
            hash = mix(hash, double_bits(sector.imports));
            hash = mix(hash, double_bits(sector.cumulative_trade_volume));
        }
        hash = mix(hash, double_bits(chunk.household_income));
        hash = mix(hash, double_bits(chunk.household_demand));
        hash = mix(hash, double_bits(chunk.infrastructure_condition));
        for (const auto value : chunk.infrastructure_target) hash = mix(hash, double_bits(value));
        for (const auto value : chunk.infrastructure_modifier) hash = mix(hash, double_bits(value));
        hash = mix(hash, chunk.local_update_count);
        hash = mix(hash, chunk.trade_update_count);
        for (const auto& cohort : chunk.household_cohorts) {
            hash = mix(hash, cohort.population); hash = mix(hash, cohort.working_age_population);
            for (const auto value : {cohort.labor_force, cohort.employed, cohort.unemployed, cohort.wage_income,
                cohort.disposable_income, cohort.consumption_capacity, cohort.housing_cost_burden, cohort.tax_burden}) hash = mix(hash, double_bits(value));
        }
        for (const auto& firm : chunk.firms) {
            hash = mix(hash, static_cast<std::uint8_t>(firm.industry)); hash = mix(hash, static_cast<std::uint8_t>(firm.sector));
            for (const auto value : {firm.establishment_activity, firm.jobs_available, firm.jobs_filled, firm.vacancies,
                firm.wage_level, firm.wage_expenditure, firm.revenue, firm.operating_cost, firm.profitability,
                firm.viability, firm.closure_pressure, firm.expansion_pressure, firm.external_demand, firm.exports, firm.imports,
                firm.water_demand, firm.water_received, firm.solid_waste_generated,
                firm.solid_waste_handled}) hash = mix(hash, double_bits(value));
        }
        for (const auto value : {chunk.disposable_income, chunk.consumption_capacity, chunk.housing_cost_burden, chunk.tax_burden,
            chunk.commercial_activity, chunk.industrial_activity, chunk.office_activity, chunk.office_demand,
            chunk.office_jobs_available, chunk.office_jobs_filled, chunk.office_vacancies, chunk.office_tax_base,
            chunk.jobs_available, chunk.jobs_filled, chunk.vacancies,
            chunk.average_wage, chunk.firm_revenue, chunk.firm_costs, chunk.economic_output, chunk.tax_base,
            chunk.external_demand, chunk.external_exports, chunk.external_imports}) hash = mix(hash, double_bits(value));
        hash = mix(hash, static_cast<std::uint8_t>(chunk.unemployment_reason));
        hash = mix(hash, static_cast<std::uint8_t>(chunk.growth_constraint));
    }
    for (const auto& input : outcome_modifiers_) {
        hash = mix(hash, static_cast<std::uint32_t>(input.chunk.x)); hash = mix(hash, static_cast<std::uint32_t>(input.chunk.y));
        for (const auto value : input.human_capital_modifier) hash = mix(hash, double_bits(value));
        hash = mix(hash, double_bits(input.health_modifier));
        hash = mix(hash, double_bits(input.public_safety_modifier));
    }
    hash = mix(hash, outcome_input_generation_); hash = mix(hash, outcome_state_age_);
    for (const auto& input : firm_inputs_) {
        hash = mix(hash, static_cast<std::uint32_t>(input.chunk.x)); hash = mix(hash, static_cast<std::uint32_t>(input.chunk.y));
        for (const auto value : input.capacity_multiplier) hash = mix(hash, double_bits(value));
        for (const auto value : {input.accessibility, input.land_value, input.rent_pressure, input.utility_reliability,
            input.tax_burden, input.office_tax_burden, input.residential_tax_burden,
            input.commercial_tax_burden, input.industrial_tax_burden}) hash = mix(hash, double_bits(value));
        for (const auto value : input.household_support_per_resident) hash = mix(hash, double_bits(value));
        for (const auto value : input.healthcare_fee_per_resident) hash = mix(hash, double_bits(value));
    }
    for (const auto value : {external_economy_.consumer_demand_index, external_economy_.industrial_demand_index,
        external_economy_.labor_supply_index, external_economy_.goods_supply_index, external_economy_.capital_availability,
        external_economy_.import_capacity, external_economy_.export_capacity, external_economy_.regional_wage_reference,
        external_economy_.regional_condition, external_economy_.interest_rate, external_economy_.currency_index}) hash = mix(hash, double_bits(value));
    hash = mix(hash, cycle_.last_period_tick);
    hash = mix(hash, cycle_.initialized ? 1U : 0U);
    for (const auto value : {cycle_.previous_output, cycle_.output, cycle_.growth,
        cycle_.demand_multiplier, cycle_.local_income_impulse, cycle_.public_investment,
        cycle_.local_procurement_share, cycle_.private_construction,
        cycle_.construction_labor_capacity, cycle_.construction_material_capacity,
        cycle_.realized_public_construction, cycle_.realized_private_construction,
        cycle_.imported_materials, cycle_.external_bootstrap_construction,
        cycle_.realized_external_bootstrap})
        hash = mix(hash, double_bits(value));
    hash = mix(hash, static_cast<std::uint8_t>(cycle_.phase));
    for (const auto& service : residual_services_) {
        for (const auto& series : {service.public_delivered,
            service.private_delivered, service.household_delivered,
            service.informal_delivered, service.unmet})
            for (const auto value : series) hash = mix(hash, double_bits(value));
        for (const auto value : {service.potable_water_produced,
            service.potable_water_consumed, service.private_water_consumed,
            service.household_water_consumed, service.untreated_water,
            service.private_operating_cost, service.nonpotable_water_delivered,
            service.nonpotable_water_unmet, service.bottled_water_consumed,
            service.household_filtered_water, service.bottled_water_imports,
            service.bottled_water_import_cost, service.well_water_consumed,
            service.sprinkler_fire_capacity,
            service.business_power_self_supplied, service.business_power_unmet})
            hash = mix(hash, double_bits(value));
        for (const auto value : service.cumulative_exposure) hash = mix(hash, double_bits(value));
        for (const auto value : service.adaptation) hash = mix(hash, double_bits(value));
        for (const auto value : service.private_spending_by_class)
            hash = mix(hash, double_bits(value));
        for (const auto value : service.service_access_by_class)
            hash = mix(hash, double_bits(value));
        const auto& resilience = service.resilience;
        for (const auto value : resilience.installed) hash = mix(hash, double_bits(value));
        for (const auto value : resilience.pending) hash = mix(hash, double_bits(value));
        for (const auto value : resilience.ready_tick) hash = mix(hash, value);
        hash = mix(hash, resilience.last_update_tick);
        hash = mix(hash, resilience.initialized ? 1U : 0U);
        for (const auto value : {resilience.investment_cost,
            resilience.maintenance_cost, resilience.materials_consumed})
            hash = mix(hash, double_bits(value));
        for (const auto value : resilience.available_capacity)
            hash = mix(hash, double_bits(value));
    }
    for (const auto& tenant : building_tenants_) {
        hash = mix(hash, tenant.building_id);
        hash = mix(hash, tenant.chunk_index);
        hash = mix(hash, double_bits(tenant.residential_floor_area));
        hash = mix(hash, double_bits(tenant.vacant_business_floor_area));
        for (const auto& series : {tenant.floor_area,
            tenant.employment, tenant.revenue})
            for (const auto value : series) hash = mix(hash, double_bits(value));
    }
    for (const auto& market : gpu_markets_) {
        for (const auto value : {market.price, market.component_inventory,
            market.gpu_inventory, market.installed_capacity,
            market.pending_capacity, market.component_output, market.gpu_output,
            market.demand, market.sales, market.investment_spending,
            market.manufacturing_materials_used, market.operating_surplus,
            market.component_imports, market.component_exports})
            hash = mix(hash, double_bits(value));
        hash = mix(hash, market.initialized ? 1U : 0U);
    }
    for (const auto& asset : private_utility_assets_) {
        hash = mix(hash, asset.building_id);
        hash = mix(hash, asset.chunk_index);
        hash = mix(hash, static_cast<std::uint8_t>(asset.kind));
        for (const auto value : {asset.installed_capacity,
            asset.pending_capacity, asset.capital_debt,
            asset.last_operating_capacity, asset.last_capex,
            asset.last_maintenance, asset.last_materials_used,
            asset.last_construction_labor})
            hash = mix(hash, double_bits(value));
        hash = mix(hash, asset.pending_ready_tick);
    }
    return hash;
}

bool AggregateEconomy::validate_invariants() const noexcept {
    return validate_invariants_impl(false);
}

bool AggregateEconomy::validate_building_tenants() const noexcept {
    std::uint64_t previous_building_id = 0U;
    for (const auto& tenant : building_tenants_) {
        if (tenant.building_id <= previous_building_id ||
            tenant.chunk_index >= states_.size() ||
            !std::isfinite(tenant.residential_floor_area) ||
            tenant.residential_floor_area < 0.0 ||
            !std::isfinite(tenant.vacant_business_floor_area) ||
            tenant.vacant_business_floor_area < 0.0) return false;
        for (const auto& series : {tenant.floor_area,
            tenant.employment, tenant.revenue})
            for (const auto value : series)
                if (!std::isfinite(value) || value < 0.0) return false;
        previous_building_id = tenant.building_id;
    }
    return true;
}

bool AggregateEconomy::validate_invariants_impl(bool tenant_snapshot_checked) const noexcept {
    if (residual_services_.size() != states_.size() ||
        residual_service_inputs_.size() != states_.size() ||
        gpu_markets_.size() != states_.size()) return false;
    std::uint64_t previous_asset_building = 0U;
    PrivateUtilityKind previous_asset_kind = PrivateUtilityKind::Sanitation;
    for (const auto& asset : private_utility_assets_) {
        if (asset.building_id == 0U || asset.chunk_index >= states_.size() ||
            asset.kind > PrivateUtilityKind::BusinessSolarStorage ||
            asset.building_id < previous_asset_building ||
            (asset.building_id == previous_asset_building &&
                asset.kind <= previous_asset_kind)) return false;
        for (const auto value : {asset.installed_capacity,
            asset.pending_capacity, asset.capital_debt,
            asset.last_operating_capacity, asset.last_capex,
            asset.last_maintenance, asset.last_materials_used,
            asset.last_construction_labor})
            if (!std::isfinite(value) || value < 0.0) return false;
        previous_asset_building = asset.building_id;
        previous_asset_kind = asset.kind;
    }
    for (const auto& market : gpu_markets_) {
        if (!std::isfinite(market.price) || market.price < 0.4 || market.price > 5.0 ||
            !std::isfinite(market.operating_surplus)) return false;
        for (const auto value : {market.component_inventory, market.gpu_inventory,
            market.installed_capacity, market.pending_capacity,
            market.component_output, market.gpu_output, market.demand,
            market.sales, market.investment_spending,
            market.manufacturing_materials_used, market.component_imports,
            market.component_exports})
            if (!std::isfinite(value) || value < 0.0) return false;
        if (market.sales > market.demand + 1.0e-6) return false;
    }
    for (const auto& service : residual_services_) {
        for (const auto& series : {service.public_delivered,
            service.private_delivered, service.household_delivered,
            service.informal_delivered, service.unmet})
            for (const auto value : series)
                if (!std::isfinite(value) || value < 0.0) return false;
        for (const auto value : {service.potable_water_produced,
            service.potable_water_consumed, service.private_water_consumed,
            service.household_water_consumed, service.untreated_water,
            service.private_operating_cost, service.nonpotable_water_delivered,
            service.nonpotable_water_unmet, service.bottled_water_consumed,
            service.household_filtered_water, service.bottled_water_imports,
            service.bottled_water_import_cost, service.well_water_consumed,
            service.sprinkler_fire_capacity,
            service.business_power_self_supplied, service.business_power_unmet})
            if (!std::isfinite(value) || value < 0.0) return false;
        for (const auto value : service.cumulative_exposure)
            if (!std::isfinite(value) || value < 0.0 || value > 1.0) return false;
        for (const auto value : service.adaptation)
            if (!std::isfinite(value) || value < 0.0 || value > 0.60) return false;
        for (const auto value : service.private_spending_by_class)
            if (!std::isfinite(value) || value < 0.0) return false;
        for (const auto value : service.service_access_by_class)
            if (!std::isfinite(value) || value < 0.0 || value > 1.0) return false;
        const auto& resilience = service.resilience;
        for (const auto value : resilience.installed)
            if (!std::isfinite(value) || value < 0.0) return false;
        for (const auto value : resilience.pending)
            if (!std::isfinite(value) || value < 0.0) return false;
        for (const auto value : resilience.available_capacity)
            if (!std::isfinite(value) || value < 0.0) return false;
        for (const auto value : {resilience.investment_cost,
            resilience.maintenance_cost, resilience.materials_consumed})
            if (!std::isfinite(value) || value < 0.0) return false;
        if (std::abs(service.potable_water_produced +
            service.bottled_water_consumed -
            service.potable_water_consumed) > 1.0e-6 ||
            service.private_water_consumed > service.potable_water_consumed + 1.0e-6 ||
            service.household_filtered_water > service.household_water_consumed + 1.0e-6 ||
            service.well_water_consumed > service.household_water_consumed + 1.0e-6 ||
            service.sprinkler_fire_capacity > service.household_delivered[
                static_cast<std::size_t>(EssentialService::Safety)] + 1.0e-6)
            return false;
    }
    if (!tenant_snapshot_checked && !validate_building_tenants()) return false;
    for (const auto value : {cycle_.previous_output, cycle_.output, cycle_.growth,
        cycle_.demand_multiplier, cycle_.local_income_impulse, cycle_.public_investment,
        cycle_.local_procurement_share, cycle_.private_construction,
        cycle_.construction_labor_capacity, cycle_.construction_material_capacity,
        cycle_.realized_public_construction, cycle_.realized_private_construction,
        cycle_.imported_materials, cycle_.external_bootstrap_construction,
        cycle_.realized_external_bootstrap})
        if (!std::isfinite(value)) return false;
    if (cycle_.demand_multiplier < 0.75 || cycle_.demand_multiplier > 1.25 ||
        cycle_.local_procurement_share < 0.0 || cycle_.local_procurement_share > 1.0 ||
        cycle_.realized_public_construction < 0.0 || cycle_.realized_private_construction < 0.0 ||
        cycle_.external_bootstrap_construction < 0.0 ||
        cycle_.realized_external_bootstrap < 0.0 ||
        cycle_.realized_external_bootstrap >
            cycle_.external_bootstrap_construction + 1.0e-6 ||
        cycle_.imported_materials > cycle_.realized_public_construction +
            cycle_.realized_external_bootstrap + 1.0e-6) return false;
    if (outcome_modifiers_.size() != states_.size() || job_capacity_inputs_.size() != states_.size()) return false;
    double city_labor = 0.0;
    double city_allocated_labor = 0.0;
    double city_employment = 0.0;
    for (std::size_t chunk_index = 0; chunk_index < states_.size(); ++chunk_index) {
        city_labor += resident_labor_force(world_.chunks()[chunk_index].aggregate(),
            config_.household_participation, external_economy_.labor_supply_index);
        double total_employment = 0.0;
        for (const auto& sector : states_[chunk_index].sectors) {
            if (!std::isfinite(sector.labor_supply) || !std::isfinite(sector.employment) || !std::isfinite(sector.productivity) ||
                !std::isfinite(sector.effective_productivity) ||
                !std::isfinite(sector.production) || !std::isfinite(sector.inventory) || !std::isfinite(sector.demand) ||
                !std::isfinite(sector.price) || !std::isfinite(sector.sales) || !std::isfinite(sector.unmet_demand) ||
                !std::isfinite(sector.exports) || !std::isfinite(sector.imports)) return false;
            if (sector.labor_supply < 0.0 || sector.employment < 0.0 || sector.employment > sector.labor_supply ||
                sector.effective_productivity < 0.0 || sector.production < 0.0 || sector.inventory < 0.0 || sector.demand < 0.0 || sector.price <= 0.0 ||
                sector.unmet_demand < 0.0 || sector.exports < 0.0 || sector.imports < 0.0) return false;
            total_employment += sector.employment;
            city_allocated_labor += sector.labor_supply;
        }
        city_employment += total_employment;
        const auto& chunk = states_[chunk_index];
        for (const auto modifier : outcome_modifiers_[chunk_index].human_capital_modifier) {
            if (!std::isfinite(modifier) || modifier < 0.50 || modifier > 1.50) return false;
        }
        if (!std::isfinite(outcome_modifiers_[chunk_index].health_modifier) || outcome_modifiers_[chunk_index].health_modifier < 0.50 || outcome_modifiers_[chunk_index].health_modifier > 1.50 ||
            !std::isfinite(outcome_modifiers_[chunk_index].public_safety_modifier) || outcome_modifiers_[chunk_index].public_safety_modifier < 0.50 || outcome_modifiers_[chunk_index].public_safety_modifier > 1.50) return false;
        if (!std::isfinite(chunk.infrastructure_condition) || chunk.infrastructure_condition < 0.0 || chunk.infrastructure_condition > 1.0) return false;
        for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
            if (!std::isfinite(chunk.infrastructure_target[sector_index]) || !std::isfinite(chunk.infrastructure_modifier[sector_index]) ||
                chunk.infrastructure_target[sector_index] < config_.infrastructure_feedback.minimum_productivity ||
                chunk.infrastructure_target[sector_index] > 1.0 ||
                chunk.infrastructure_modifier[sector_index] < config_.infrastructure_feedback.minimum_productivity ||
                chunk.infrastructure_modifier[sector_index] > 1.0) return false;
        }
        if (!std::isfinite(chunk.household_income) || chunk.household_income < 0.0 ||
            !std::isfinite(chunk.household_demand) || chunk.household_demand < 0.0) return false;
        for (const auto& cohort : chunk.household_cohorts) {
            if (!all_finite(cohort.labor_force, cohort.employed, cohort.unemployed, cohort.wage_income,
                    cohort.disposable_income, cohort.consumption_capacity, cohort.housing_cost_burden, cohort.tax_burden) ||
                cohort.labor_force < 0.0 || cohort.employed < 0.0 || cohort.unemployed < 0.0 || cohort.wage_income < 0.0 ||
                cohort.disposable_income < 0.0 || cohort.consumption_capacity < 0.0 ||
                cohort.housing_cost_burden < 0.0 || cohort.tax_burden < 0.0) return false;
            if (cohort.employed > cohort.labor_force + 1.0e-6 || cohort.unemployed > cohort.labor_force + 1.0e-6 ||
                cohort.housing_cost_burden > 1.0 || cohort.tax_burden > 1.0) return false;
        }
        for (const auto& firm : chunk.firms) {
            if (!all_finite(firm.establishment_activity, firm.jobs_available, firm.jobs_filled, firm.vacancies,
                    firm.wage_level, firm.wage_expenditure, firm.revenue, firm.operating_cost, firm.profitability,
                    firm.viability, firm.closure_pressure, firm.expansion_pressure, firm.external_demand,
                    firm.exports, firm.imports, firm.water_demand,
                    firm.water_received, firm.solid_waste_generated,
                    firm.solid_waste_handled)) return false;
            if (firm.jobs_available < 0.0 || firm.jobs_filled < 0.0 || firm.jobs_filled > firm.jobs_available + 1.0e-6 ||
                firm.vacancies < 0.0 || firm.wage_level < 0.0 || firm.wage_expenditure < 0.0 || firm.revenue < 0.0 ||
                firm.operating_cost < 0.0 || firm.viability < 0.0 || firm.viability > 1.0 || firm.closure_pressure < 0.0 ||
                firm.closure_pressure > 1.0 || firm.expansion_pressure < 0.0 || firm.expansion_pressure > 1.0 || firm.exports < 0.0 || firm.imports < 0.0 ||
                firm.water_demand < 0.0 || firm.water_received < 0.0 ||
                firm.water_received > firm.water_demand + 1.0e-6 ||
                firm.solid_waste_generated < 0.0 || firm.solid_waste_handled < 0.0 ||
                firm.solid_waste_handled > firm.solid_waste_generated + 1.0e-6) return false;
        }
        if (!all_finite(chunk.disposable_income, chunk.consumption_capacity, chunk.housing_cost_burden, chunk.tax_burden,
                chunk.commercial_activity, chunk.industrial_activity, chunk.office_activity, chunk.office_demand,
                chunk.office_jobs_available, chunk.office_jobs_filled, chunk.office_vacancies, chunk.office_tax_base,
                chunk.jobs_available, chunk.jobs_filled, chunk.vacancies, chunk.average_wage, chunk.firm_revenue,
                chunk.firm_costs, chunk.economic_output, chunk.tax_base, chunk.external_demand, chunk.external_exports,
                chunk.external_imports) ||
            chunk.disposable_income < 0.0 || chunk.consumption_capacity < 0.0 || chunk.housing_cost_burden < 0.0 ||
            chunk.tax_burden < 0.0 || chunk.commercial_activity < 0.0 || chunk.industrial_activity < 0.0 ||
            chunk.office_activity < 0.0 || chunk.office_demand < 0.0 || chunk.office_jobs_available < 0.0 ||
            chunk.office_jobs_filled < 0.0 || chunk.office_vacancies < 0.0 || chunk.office_tax_base < 0.0 ||
            chunk.jobs_available < 0.0 || chunk.jobs_filled < 0.0 || chunk.vacancies < 0.0 || chunk.average_wage < 0.0 ||
            chunk.firm_revenue < 0.0 || chunk.firm_costs < 0.0 || chunk.economic_output < 0.0 || chunk.tax_base < 0.0 ||
            chunk.external_demand < 0.0 || chunk.external_exports < 0.0 || chunk.external_imports < 0.0) return false;
        if (chunk.housing_cost_burden > 1.0 || chunk.tax_burden > 1.0 || chunk.commercial_activity > 1.0 || chunk.industrial_activity > 1.0 ||
            chunk.office_activity > 1.0 || chunk.office_demand > 1.0 || chunk.office_jobs_filled > chunk.office_jobs_available + 1.0e-6) return false;
    }
    // LOD chunks intentionally retain their most recently allocated labor
    // until their cadence is due. After an external participation change,
    // compare employment against both the current city signal and that stored
    // allocation; each sector is still strictly bounded by its own supply.
    if (city_employment > std::max(city_labor, city_allocated_labor) + 1.0e-6) return false;
    if (firm_inputs_.size() != states_.size()) return false;
    for (const auto& input : job_capacity_inputs_) {
        if (!std::isfinite(input.commercial) || !std::isfinite(input.industrial) || !std::isfinite(input.office) ||
            input.commercial < 0.0 || input.industrial < 0.0 || input.office < 0.0) return false;
    }
    for (const auto& input : firm_inputs_) {
        if (!all_finite(input.tax_burden, input.office_tax_burden, input.residential_tax_burden,
                input.commercial_tax_burden, input.industrial_tax_burden) ||
            input.tax_burden < 0.0 || input.tax_burden > 1.0 ||
            input.office_tax_burden < 0.0 || input.office_tax_burden > 1.0 ||
            input.residential_tax_burden < 0.0 || input.residential_tax_burden > 1.0 ||
            input.commercial_tax_burden < 0.0 || input.commercial_tax_burden > 1.0 ||
            input.industrial_tax_burden < 0.0 || input.industrial_tax_burden > 1.0) return false;
        for (const auto value : input.household_support_per_resident)
            if (!std::isfinite(value) || value < 0.0 || value > 500.0) return false;
        for (const auto value : input.healthcare_fee_per_resident)
            if (!std::isfinite(value) || value < 0.0 || value > 500.0) return false;
    }
    const auto& external = external_economy_;
    if (!all_finite(external.consumer_demand_index, external.industrial_demand_index, external.labor_supply_index,
            external.goods_supply_index, external.capital_availability, external.import_capacity, external.export_capacity,
            external.regional_wage_reference, external.regional_condition, external.interest_rate, external.currency_index) ||
        external.consumer_demand_index < 0.0 || external.industrial_demand_index < 0.0 ||
        external.labor_supply_index < 0.0 || external.goods_supply_index < 0.0 ||
        external.capital_availability < 0.0 || external.import_capacity < 0.0 || external.export_capacity < 0.0 ||
        external.regional_wage_reference < 0.0 || external.regional_condition < 0.0 || external.interest_rate < 0.0 ||
        external.currency_index < 0.0) return false;
    if (external.regional_condition > 1.0 || external.interest_rate > 1.0) return false;
    return true;
}

} // namespace metroplex::economy

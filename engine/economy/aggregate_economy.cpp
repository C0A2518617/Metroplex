#include "engine/economy/aggregate_economy.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>
#include <numeric>

namespace metroplex::economy {
namespace {

constexpr std::array<double, SectorCount> kLaborShares{0.38, 0.32, 0.30};
constexpr std::array<double, SectorCount> kProductivity{1.15, 1.0, 0.85};
constexpr std::array<double, SectorCount> kDemandShares{1.0, 0.62, 0.78};
constexpr double kMinimumPrice = 0.25;
constexpr double kMaximumPrice = 4.0;
constexpr double kMinimumProductivity = 0.25;
constexpr double kMaximumProductivity = 2.5;
constexpr std::array<double, HouseholdClassCount> kHouseholdClassWageWeights{0.72, 1.0, 1.55};
constexpr std::array<double, HouseholdClassCount> kFallbackHouseholdShares{0.50, 0.35, 0.15};
constexpr std::array<double, FirmIndustryCount> kIndustryWeights{0.24, 0.18, 0.10, 0.16, 0.12, 0.08, 0.12};
constexpr std::array<double, FirmIndustryCount> kIndustryWageWeights{0.92, 1.00, 1.28, 1.35, 1.05, 1.08, 1.22};
constexpr std::array<FirmSector, FirmIndustryCount> kIndustrySectors{
    FirmSector::Office, FirmSector::Commercial, FirmSector::Commercial,
    FirmSector::Commercial, FirmSector::Commercial, FirmSector::Industrial, FirmSector::Industrial};
constexpr double kOfficeIndustryWeight = kIndustryWeights[static_cast<std::size_t>(FirmIndustry::Office)];
constexpr double kCommercialIndustryWeight = kIndustryWeights[1] + kIndustryWeights[2] + kIndustryWeights[3] + kIndustryWeights[4];
constexpr double kIndustrialIndustryWeight = kIndustryWeights[5] + kIndustryWeights[6];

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
    const std::array<std::uint64_t, HouseholdClassCount> class_population{
        aggregate.low_income, aggregate.middle_income, aggregate.high_income};
    const auto class_total = std::accumulate(class_population.begin(), class_population.end(), std::uint64_t{0});
    double labor_force = 0.0;
    for (std::size_t class_index = 0; class_index < HouseholdClassCount; ++class_index) {
        const auto share = class_total > 0U ?
            static_cast<double>(class_population[class_index]) / static_cast<double>(class_total) :
            kFallbackHouseholdShares[class_index];
        const auto working_age = static_cast<std::uint64_t>(
            static_cast<double>(aggregate.working_age_population) * share);
        labor_force += std::min(static_cast<double>(working_age), static_cast<double>(working_age) *
            participation[class_index] * external_labor_supply_index);
    }
    return std::clamp(labor_force, 0.0, static_cast<double>(aggregate.working_age_population));
}

} // namespace

AggregateEconomy::AggregateEconomy(const world::ChunkWorld& world, EconomyConfig config)
    : world_(world), config_(config), states_(world.chunks().size()), last_local_tick_(world.chunks().size(), std::numeric_limits<std::uint64_t>::max()),
      infrastructure_services_(world.chunks().size()), outcome_modifiers_(world.chunks().size()), firm_inputs_(world.chunks().size()),
      job_capacity_inputs_(world.chunks().size()) {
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
    if (inputs.size() == job_capacity_inputs_.size()) {
        for (std::size_t index = 0; index < inputs.size(); ++index) job_capacity_inputs_[index] = inputs[index];
    } else {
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
    }
    for (auto& input : job_capacity_inputs_) {
        input.commercial = clamp_finite(input.commercial, 0.0, 1.0e12, 0.0);
        input.industrial = clamp_finite(input.industrial, 0.0, 1.0e12, 0.0);
        input.office = clamp_finite(input.office, 0.0, 1.0e12, 0.0);
    }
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
        if (!feedback.enabled) {
            chunk.infrastructure_condition = 1.0;
            chunk.infrastructure_target.fill(1.0);
            chunk.infrastructure_modifier.fill(1.0);
            ++metrics.infrastructure_chunks_processed;
            continue;
        }
        const auto weighted = feedback.power_weight * input.power_service_ratio +
            feedback.water_weight * input.water_service_ratio + feedback.sewage_weight * input.sewage_service_ratio;
        const auto critical = std::min({input.power_service_ratio, input.water_service_ratio, input.sewage_service_ratio});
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
        const std::array<std::uint64_t, HouseholdClassCount> class_population{
            aggregate.low_income, aggregate.middle_income, aggregate.high_income};
        std::uint64_t class_total = class_population[0] + class_population[1] + class_population[2];
        if (class_total == 0) class_total = 1;
        chunk.disposable_income = 0.0;
        chunk.consumption_capacity = 0.0;
        chunk.housing_cost_burden = 0.0;
        chunk.tax_burden = 0.0;
        for (std::size_t class_index = 0; class_index < HouseholdClassCount; ++class_index) {
            auto& cohort = chunk.household_cohorts[class_index];
            const auto share = class_population[class_index] > 0 ?
                static_cast<double>(class_population[class_index]) / static_cast<double>(class_total) : kFallbackHouseholdShares[class_index];
            cohort.population = class_population[class_index] > 0 ? class_population[class_index] :
                static_cast<std::uint64_t>(static_cast<double>(aggregate.population) * share);
            cohort.working_age_population = static_cast<std::uint64_t>(static_cast<double>(aggregate.working_age_population) * share);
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
            const auto housing_cost = cohort.wage_income * cohort.housing_cost_burden;
            const auto tax = cohort.wage_income * cohort.tax_burden;
            const auto residents = static_cast<double>(cohort.population);
            const auto household_policy = residents *
                (input.household_support_per_resident[class_index] -
                    input.healthcare_fee_per_resident[class_index]);
            cohort.disposable_income = std::max(0.0,
                cohort.wage_income - housing_cost - tax + household_policy);
            cohort.consumption_capacity = cohort.disposable_income * config_.consumption_propensity[class_index];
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
            0.04 * commercial_tax_burden + 0.08 * external_economy_.regional_condition, 0.0, 1.0);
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
        chunk.average_wage = total_employed > 0.0 ? chunk.household_income / total_employed : 0.0;
        chunk.commercial_activity = std::clamp(safe_ratio(commercial_filled, commercial_jobs, 0.0), 0.0, 1.0);
        chunk.industrial_activity = std::clamp(safe_ratio(industrial_filled, industrial_jobs, 0.0), 0.0, 1.0) * std::clamp(external_demand, 0.0, 1.0);
        chunk.external_demand = external_demand;
        chunk.external_exports = 0.0;
        chunk.external_imports = 0.0;
        chunk.firm_revenue = 0.0;
        chunk.firm_costs = 0.0;
        chunk.office_tax_base = 0.0;
        for (std::size_t industry_index = 0; industry_index < FirmIndustryCount; ++industry_index) {
            auto& firm = chunk.firms[industry_index];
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
            firm.jobs_filled = std::min(firm.jobs_available, std::max(0.0, group_filled * group_share));
            firm.vacancies = std::max(0.0, firm.jobs_available - firm.jobs_filled);
            firm.wage_level = std::max(0.0, chunk.average_wage * kIndustryWageWeights[industry_index] * external_economy_.regional_wage_reference);
            firm.wage_expenditure = firm.jobs_filled * firm.wage_level;
            firm.establishment_activity = std::max(0.0, group_activity * capacity_multiplier);
            firm.external_demand = is_office ? chunk.office_demand : is_commercial ? external_economy_.consumer_demand_index : external_demand;
            firm.revenue = std::max(0.0, group_revenue * group_share * firm.external_demand);
            firm.exports = (is_commercial || is_office) ? 0.0 : std::min(firm.revenue,
                firm.jobs_filled * 0.40 * external_economy_.export_capacity *
                    clamp_finite(shock.export_capacity_multiplier, 0.0, 4.0, 1.0) * firm.external_demand);
            firm.imports = (is_commercial || is_office) ? 0.0 : firm.jobs_filled * 0.12 * (1.0 / std::max(0.25, external_economy_.goods_supply_index)) * external_economy_.import_capacity;
            firm.operating_cost = firm.wage_expenditure * 1.10 + firm.jobs_available * (0.16 + input.rent_pressure * 0.30 + input.land_value * 0.02) + firm.revenue * firm_tax_burden;
            firm.profitability = std::clamp((firm.revenue - firm.operating_cost) / std::max(1.0, firm.revenue), -1.0, 1.0);
            firm.viability = std::clamp(0.70 + firm.profitability * 0.30 - firm_tax_burden * 0.20 + input.utility_reliability * 0.10 +
                (outcome_modifiers_[chunk_index].public_safety_modifier - 1.0) * 0.20, 0.0, 1.0);
            firm.closure_pressure = std::clamp((-firm.profitability) * config_.firm_closure_rate + firm_tax_burden * 0.10, 0.0, 1.0);
            firm.expansion_pressure = std::clamp((firm.profitability + 0.20) * config_.firm_expansion_rate + firm.vacancies / std::max(1.0, firm.jobs_available) * 0.10, 0.0, 1.0);
            chunk.firm_revenue += firm.revenue;
            chunk.firm_costs += firm.operating_cost;
            chunk.external_exports += firm.exports;
            chunk.external_imports += firm.imports;
            if (is_office) chunk.office_tax_base += firm.revenue;
        }
        chunk.economic_output = chunk.sectors[0].production + chunk.sectors[1].production + chunk.sectors[2].production + chunk.external_exports;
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

EconomyTickMetrics AggregateEconomy::tick(std::uint64_t tick_value, EconomyMode mode, const EconomyShock& shock) {
    EconomyTickMetrics metrics{};
    const auto total_start = std::chrono::steady_clock::now();
    update_infrastructure_feedback(tick_value, metrics);
    const auto chunk_count = states_.size();
    auto& due = tick_due_;
    auto& deltas = tick_deltas_;
    auto& substeps = tick_substeps_;
    due.assign(chunk_count, false);
    deltas.assign(chunk_count, 1);
    substeps.assign(chunk_count, 1);
    std::uint32_t maximum_substeps = 1;
    double city_labor = 0.0;
    double city_job_capacity = 0.0;
    for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
        city_labor += resident_labor_force(world_.chunks()[chunk_index].aggregate(),
            config_.household_participation, external_economy_.labor_supply_index);
        if (job_capacity_inputs_enabled_) {
            const auto& jobs = job_capacity_inputs_[chunk_index];
            city_job_capacity += jobs.commercial + jobs.industrial + jobs.office;
        }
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
                    sector.labor_supply = city_job_capacity > 0.0 ?
                        city_labor * sector_capacity / city_job_capacity : 0.0;
                    const auto request = sector_capacity * market_fill *
                        std::clamp(0.80 + sector_signal * 0.10, 0.80, 1.0) *
                        clamp_finite(shock.employment_multiplier, 0.0, 4.0, 1.0);
                    sector.employment = std::min({sector_capacity, sector.labor_supply, std::max(0.0, request)});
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
                sector.effective_productivity = clamp_finite(
                    sector.productivity * states_[chunk_index].infrastructure_modifier[sector_index] *
                        outcome_modifiers_[chunk_index].human_capital_modifier[sector_index] *
                        outcome_modifiers_[chunk_index].health_modifier *
                        outcome_modifiers_[chunk_index].public_safety_modifier * tax_productivity_modifier,
                    0.0, kMaximumProductivity, 1.0);
                const auto supply_multiplier = shock_multiplier(shock, chunk_index, static_cast<Sector>(sector_index), tick_value);
                const auto production_batch = sector.employment * sector.effective_productivity * kProductivity[sector_index] * delta * supply_multiplier;
                sector.production = clamp_finite(production_batch / std::max(1.0, delta), 0.0, 1.0e15, 0.0);
            }
        }
        metrics.production_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_start).count();
        if (config_.diagnostic_tick == tick_value + 1U) { capture_stage(EconomyStage::ProductionTarget); }

        phase_start = std::chrono::steady_clock::now();
        for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
            if (substep != 0U) continue;
            const auto& aggregate = world_.chunks()[chunk_index].aggregate();
            const auto households = static_cast<double>(aggregate.households);
            auto& chunk = states_[chunk_index];
            chunk.household_income = 0.0;
            for (std::size_t sector_index = 0; sector_index < SectorCount; ++sector_index) {
                auto& sector = chunk.sectors[sector_index];
                chunk.household_income += sector.employment * (0.80 + 0.20 * sector.price);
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
    metrics.stable = validate_invariants();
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
    return {config_, states_, last_local_tick_, stage_totals_, clamp_stats_, infrastructure_services_,
        infrastructure_input_generation_, infrastructure_service_age_, last_infrastructure_update_tick_, outcome_modifiers_,
        firm_inputs_, external_economy_, outcome_input_generation_, outcome_state_age_, stage_totals_valid_};
}

bool AggregateEconomy::restore_persistent_state(const AggregateEconomyPersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) {
        if (error != nullptr) *error = message;
        return false;
    };
    if (state.states.size() != world_.chunks().size() || state.last_local_tick.size() != state.states.size() ||
        (!state.infrastructure_services.empty() && state.infrastructure_services.size() != state.states.size()) ||
        (!state.firm_inputs.empty() && state.firm_inputs.size() != state.states.size()) ||
        (!state.outcome_modifiers.empty() && state.outcome_modifiers.size() != state.states.size())) return fail("economy state size mismatch");
    for (const auto& chunk : state.states) for (const auto& sector : chunk.sectors) {
        if (!std::isfinite(sector.inventory) || !std::isfinite(sector.price) || sector.inventory < 0.0 || sector.price <= 0.0) return fail("invalid economy state");
    }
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
                firm.viability, firm.closure_pressure, firm.expansion_pressure, firm.external_demand, firm.exports, firm.imports}) hash = mix(hash, double_bits(value));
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
    return hash;
}

bool AggregateEconomy::validate_invariants() const noexcept {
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
                    firm.exports, firm.imports)) return false;
            if (firm.jobs_available < 0.0 || firm.jobs_filled < 0.0 || firm.jobs_filled > firm.jobs_available + 1.0e-6 ||
                firm.vacancies < 0.0 || firm.wage_level < 0.0 || firm.wage_expenditure < 0.0 || firm.revenue < 0.0 ||
                firm.operating_cost < 0.0 || firm.viability < 0.0 || firm.viability > 1.0 || firm.closure_pressure < 0.0 ||
                firm.closure_pressure > 1.0 || firm.expansion_pressure < 0.0 || firm.expansion_pressure > 1.0 || firm.exports < 0.0 || firm.imports < 0.0) return false;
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

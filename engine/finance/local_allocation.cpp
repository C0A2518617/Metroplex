#include "engine/finance/local_allocation.h"

#include <algorithm>
#include <cmath>

namespace metroplex::finance {
namespace {
bool valid(double value) noexcept { return std::isfinite(value) && value >= 0.0; }
double rate_factor(double rate) noexcept {
    return 0.94 * std::max(0.10, 1.0 - 0.55 * std::pow(rate / 0.20, 1.4));
}
} // namespace

LocalAllocationResult calculate_local_allocation(
    const LocalAllocationInput& input, const LocalAllocationConfig& config) noexcept {
    if (!valid(input.population) || input.population == 0.0 ||
        !valid(config.revenue_counting_rate) || !valid(config.property_tax_rate) ||
        !valid(config.income_tax_rate) || !valid(config.sales_tax_rate) ||
        (config.standard_need_mode != StandardNeedMode::Population &&
         config.standard_need_mode != StandardNeedMode::Holdings)) return {};
    if (config.standard_need_mode == StandardNeedMode::Holdings) {
        if (!valid(input.road_segment_count) || !valid(input.road_capacity) ||
            !valid(input.developed_chunk_count) || !valid(config.standard_capacity_per_resident) ||
            !valid(config.road_cap_per_resident) || !valid(config.utility_cap_per_resident)) return {};
        for (const auto capacity : input.civic_capacity) if (!valid(capacity)) return {};
    }

    double property = 0.0, income = 0.0, sales = 0.0;
    for (const auto& base : input.tax_bases) {
        if (!valid(base.residential) || !valid(base.commercial) || !valid(base.industrial) ||
            !valid(base.office) || !valid(base.income) || !valid(base.sales)) return {};
        property += base.residential + base.commercial + base.industrial + base.office;
        income += base.income;
        sales += base.sales;
    }
    LocalAllocationResult result{};
    result.mode = config.standard_need_mode;
    result.standard_tax_revenue = property * (config.property_tax_rate / 12.0) * rate_factor(config.property_tax_rate) +
        income * config.income_tax_rate * rate_factor(config.income_tax_rate) +
        sales * config.sales_tax_rate * rate_factor(config.sales_tax_rate);
    result.standard_revenue_counted = config.revenue_counting_rate * result.standard_tax_revenue;

    auto& expense = result.standard_expenditure;
    if (config.standard_need_mode == StandardNeedMode::Population) {
        // Provisional interpolation, not a fitted fiscal-need formula: MIC Local
        // Public Finance White Paper 2008 (FY2006), section 7, reports 706,000
        // yen/person for towns and villages under 10,000; 2025 (FY2023),
        // figure 71, reports 1,237,000. The baseline and interpolation need review.
        constexpr double base_per_capita_yen = 450000.0;
        constexpr double extra_per_capita_yen = 350000.0;
        constexpr double half_population = 5000.0;
        result.standard_expenditure_per_capita = (base_per_capita_yen +
            extra_per_capita_yen / (1.0 + input.population / half_population)) / 12.0 / 300000.0;
        expense.total = input.population * result.standard_expenditure_per_capita + 20.0;
    } else {
        // Use the existing default unit costs, never a city's policy configuration.
        const MunicipalFinanceConfig costs{};
        const auto capacity_cap = input.population * config.standard_capacity_per_resident;
        for (std::size_t i = 0; i < expense.civic.size(); ++i) {
            expense.civic[i] = std::min(input.civic_capacity[i], capacity_cap) * costs.civic_cost_per_capacity[i];
            expense.total += expense.civic[i];
        }
        const auto road_cost = input.road_segment_count * costs.road_maintenance_per_segment +
            input.road_capacity * costs.road_maintenance_per_capacity;
        const auto road_cap = input.population * config.road_cap_per_resident;
        expense.roads = std::min(road_cost, road_cap);
        const auto chunk_cost = input.developed_chunk_count * costs.utility_cost_per_chunk;
        const auto utility_cost = chunk_cost + input.population * costs.utility_cost_per_person;
        const auto utility_cap = chunk_cost + input.population * config.utility_cap_per_resident;
        expense.utilities = std::min(utility_cost, utility_cap);
        expense.administration = costs.other_operating_cost;
        expense.total += expense.roads + expense.utilities + expense.administration;
        if (!valid(property) || !valid(income) || !valid(sales) || !valid(capacity_cap) ||
            !valid(chunk_cost) || !valid(road_cost) || !valid(road_cap) ||
            !valid(utility_cost) || !valid(utility_cap) || !valid(result.standard_tax_revenue) ||
            !valid(result.standard_revenue_counted) || !valid(expense.roads) ||
            !valid(expense.utilities) || !valid(expense.total)) return {};
    }
    if (!valid(property) || !valid(income) || !valid(sales) ||
        !valid(result.standard_tax_revenue) || !valid(result.standard_revenue_counted) ||
        !valid(result.standard_expenditure_per_capita) || !valid(expense.total)) return {};
    result.allocation = std::max(0.0, expense.total - result.standard_revenue_counted);
    return result;
}
} // namespace metroplex::finance

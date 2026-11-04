#pragma once

#include "engine/finance/municipal_finance.h"

#include <array>
#include <span>

namespace metroplex::finance {

struct LocalAllocationConfig {
    StandardNeedMode standard_need_mode = StandardNeedMode::Population;
    // Policy standard: 75% of standard revenue is counted.
    double revenue_counting_rate = 0.75;
    // Fixed standard rates, independent of MunicipalFinanceConfig policy rates.
    double property_tax_rate = 0.014; // Annual; applied to all four property bases.
    double income_tax_rate = 0.06;   // Monthly income base.
    double sales_tax_rate = 0.01;    // Monthly sales base.
    // Civic demand uses different units and population factors per service;
    // no common conversion is established. Provisional one unit per resident.
    double standard_capacity_per_resident = 1.0;
    // Provisional: one segment and one capacity unit per resident at the
    // existing 0.2 and 0.001 maintenance rates. Density needs confirmation.
    double road_cap_per_resident = 0.201;
    // Existing basic utility operating cost per resident, excluding facilities.
    double utility_cap_per_resident = 0.015;
};

struct LocalAllocationInput {
    double population = 0.0;
    std::span<const FiscalTaxBaseState> tax_bases{};
    // Enabled facility capacities, before funding or travel adjustments, in
    // CivicServiceType order: Fire, Police, Healthcare, Education.
    std::array<double, civic::CivicServiceTypeCount> civic_capacity{};
    double road_segment_count = 0.0;
    double road_capacity = 0.0;
    double developed_chunk_count = 0.0;
};

struct LocalAllocationExpenditure {
    std::array<double, civic::CivicServiceTypeCount> civic{};
    double roads = 0.0;
    double utilities = 0.0;
    double administration = 0.0;
    double total = 0.0;
};

struct LocalAllocationResult {
    StandardNeedMode mode = StandardNeedMode::Population;
    double standard_expenditure_per_capita = 0.0;
    double standard_tax_revenue = 0.0;
    double standard_revenue_counted = 0.0;
    LocalAllocationExpenditure standard_expenditure{};
    double allocation = 0.0;
};

// Invalid, negative or non-finite inputs used by the selected mode (and
// overflow) return all zeros. FiscalTaxBaseState total and burden fields are
// not calculation inputs; holdings inputs are ignored in Population mode.
[[nodiscard]] LocalAllocationResult calculate_local_allocation(
    const LocalAllocationInput& input, const LocalAllocationConfig& config = {}) noexcept;

} // namespace metroplex::finance

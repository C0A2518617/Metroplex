#include "engine/finance/local_allocation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace metroplex::finance;
namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void near(double actual, double expected, const char* message) {
    require(std::isfinite(actual) && std::abs(actual - expected) < 1e-8 * std::max(1.0, std::abs(expected)), message);
}
double factor(double rate) { return 0.94 * (1.0 - 0.55 * std::pow(rate / 0.20, 1.4)); }
LocalAllocationConfig holdings() {
    LocalAllocationConfig config{};
    config.standard_need_mode = StandardNeedMode::Holdings;
    return config;
}
void examples() {
    std::array<FiscalTaxBaseState, 2> bases{};
    bases[0].residential = 12000; bases[0].commercial = 6000;
    bases[1].industrial = 3000; bases[1].office = 3000;
    bases[0].income = 100; bases[1].income = 100; bases[1].sales = 500;
    LocalAllocationInput in{};
    in.population = 100; in.tax_bases = bases; in.civic_capacity = {10, 20, 30, 40};
    in.road_segment_count = 10; in.road_capacity = 100; in.developed_chunk_count = 2;
    const auto check = [&](double scale) {
        const auto r = calculate_local_allocation(in, holdings());
        const double revenue = scale * (24000 * 0.014 / 12 * factor(0.014) +
            200 * 0.06 * factor(0.06) + 500 * 0.01 * factor(0.01));
        const double expense = scale * (10 * 0.14 + 20 * 0.17 + 30 * 0.11 + 40 * 0.12 + 2.1 + 4 + 1.5) + 20;
        near(r.standard_tax_revenue, revenue, "standard revenue example");
        near(r.standard_revenue_counted, revenue * 0.75, "counted revenue example");
        near(r.standard_expenditure.total, expense, "standard expenditure example");
        near(r.allocation, std::max(0.0, expense - 0.75 * revenue), "allocation example");
    };
    check(1);
    for (auto& b : bases) { b.residential *= 100; b.commercial *= 100; b.industrial *= 100;
        b.office *= 100; b.income *= 100; b.sales *= 100; }
    in.population *= 100; for (auto& c : in.civic_capacity) c *= 100;
    in.road_segment_count *= 100; in.road_capacity *= 100; in.developed_chunk_count *= 100;
    check(100);
}
void boundary_and_independence() {
    std::array<FiscalTaxBaseState, 1> bases{};
    LocalAllocationInput in{}; in.population = 1; in.tax_bases = bases;
    // Set the income base to put counted revenue exactly at administration + utilities.
    bases[0].income = 20.015 / (0.75 * 0.06 * factor(0.06));
    near(calculate_local_allocation(in, holdings()).allocation, 0, "boundary");
    bases[0].income *= 1.1; near(calculate_local_allocation(in, holdings()).allocation, 0, "above boundary");
    bases[0].income *= 0.5;
    const auto before = calculate_local_allocation(in, holdings());
    near(before.allocation, before.standard_expenditure.total - before.standard_revenue_counted, "below boundary");
    MunicipalFinanceConfig actual{};
    actual.tax_rates = {0.25, 0.25, 0.25, 0.25}; actual.income_tax_rate = 0.25;
    actual.sales_tax_rate = 0.25; actual.civic_funding = {0, 2, 0, 2};
    // Neither the actual policy rates nor funding are inputs to the pure calculation.
    (void)actual;
    near(calculate_local_allocation(in, holdings()).allocation, before.allocation, "policy independence");
}
void limits_and_population() {
    LocalAllocationInput in{}; in.population = 100; in.civic_capacity = {1000, 1000, 1000, 1000};
    in.road_segment_count = 10000; in.road_capacity = 10000; in.developed_chunk_count = 3;
    auto r = calculate_local_allocation(in, holdings());
    near(r.standard_expenditure.civic[0], 14, "fire cap");
    near(r.standard_expenditure.civic[1], 17, "police cap");
    near(r.standard_expenditure.civic[2], 11, "health cap");
    near(r.standard_expenditure.civic[3], 12, "education cap");
    near(r.standard_expenditure.roads, 20.1, "road cap");
    near(r.standard_expenditure.utilities, 7.5, "utility base cap");
    LocalAllocationConfig config = holdings(); config.utility_cap_per_resident = 0.005;
    near(calculate_local_allocation(in, config).standard_expenditure.utilities, 6.5, "utility adjustable cap");
    const auto original = r.allocation;
    for (auto& c : in.civic_capacity) c *= 10;
    in.road_segment_count *= 10; in.road_capacity *= 10;
    near(calculate_local_allocation(in, holdings()).allocation, original, "excess capacity cap");
    in.population = 200;
    require(calculate_local_allocation(in, holdings()).allocation > original, "population increases demand cap");
    std::array<FiscalTaxBaseState, 1> bases{}; in.tax_bases = bases;
    const auto without_tax = calculate_local_allocation(in, holdings()).allocation;
    bases[0].income = 100;
    require(calculate_local_allocation(in, holdings()).allocation < without_tax, "tax base reduces allocation");
}
void population_examples() {
    std::array<FiscalTaxBaseState, 1> bases{};
    bases[0].residential = 12000; bases[0].income = 200; bases[0].sales = 500;
    LocalAllocationInput in{}; in.population = 2000; in.tax_bases = bases;
    const auto r = calculate_local_allocation(in);
    const double revenue = 12000 * 0.014 / 12 * factor(0.014) +
        200 * 0.06 * factor(0.06) + 500 * 0.01 * factor(0.01);
    const double per_capita = (450000.0 + 350000.0 / (1.0 + 2000.0 / 5000.0)) / 12.0 / 300000.0; // 0.19444...
    near(r.standard_expenditure_per_capita, per_capita, "population per capita");
    near(r.standard_expenditure.total, 2000 * per_capita + 20.0, "population expense");
    near(r.standard_tax_revenue, revenue, "population tax revenue");
    near(r.standard_revenue_counted, 0.75 * revenue, "population counted revenue");
    near(r.allocation, 2000 * per_capita + 20.0 - 0.75 * revenue, "population grant without facilities");
    require(r.mode == StandardNeedMode::Population && r.allocation > 0, "population mode grant");
    for (const auto value : r.standard_expenditure.civic) near(value, 0, "no civic breakdown");
    near(r.standard_expenditure.roads, 0, "no road breakdown");
    near(r.standard_expenditure.utilities, 0, "no utilities breakdown");
    near(r.standard_expenditure.administration, 0, "no administration breakdown");
    in.population = 10000; const auto medium = calculate_local_allocation(in);
    in.population = 100000; const auto large = calculate_local_allocation(in);
    require(r.standard_expenditure_per_capita > medium.standard_expenditure_per_capita &&
        medium.standard_expenditure_per_capita > large.standard_expenditure_per_capita, "per capita decreases");
    in.population = 2000; bases[0].income *= 2;
    require(calculate_local_allocation(in).allocation < r.allocation, "tax revenue reduces population grant");
}
void invalid() {
    LocalAllocationInput in{}; in.population = 100;
    const auto check = [&] { const auto r = calculate_local_allocation(in); near(r.allocation, 0, "invalid allocation"); near(r.standard_expenditure.total, 0, "invalid result"); };
    in.population = 0; check(); in.population = -1; check();
    in.population = std::numeric_limits<double>::quiet_NaN(); check();
    in.population = std::numeric_limits<double>::infinity(); check();
    in.population = 100; in.road_capacity = -1;
    near(calculate_local_allocation(in, holdings()).allocation, 0, "invalid road");
    in.road_capacity = std::numeric_limits<double>::infinity();
    near(calculate_local_allocation(in, holdings()).allocation, 0, "infinite road");
    in.road_capacity = 0; in.civic_capacity[2] = std::numeric_limits<double>::quiet_NaN();
    near(calculate_local_allocation(in, holdings()).allocation, 0, "invalid civic");
    in.civic_capacity[2] = 0; std::array<FiscalTaxBaseState, 1> bases{}; in.tax_bases = bases;
    bases[0].sales = -1; check(); bases[0].sales = std::numeric_limits<double>::infinity(); check();
    bases[0].sales = 0; LocalAllocationConfig config = holdings(); config.road_cap_per_resident = -1;
    near(calculate_local_allocation(in, config).allocation, 0, "invalid config");
}
} // namespace
int main() {
    try { examples(); boundary_and_independence(); limits_and_population(); population_examples(); invalid(); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
    return 0;
}

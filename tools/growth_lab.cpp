// Headless lab for the New Game growth loop: runs the real AggregateEconomy for
// small city sizes in seconds and prints who earns what per month. It answers
// "does a small city's private sector produce money to repay and reinvest?"
// without a renderer. Roads, zoning, buildings and utilities are not simulated;
// use the --roads-zones-gate product run to confirm a change end to end.
//
//   metroplex_growth_lab [--jobs-per-worker 0.5] [--months 6] [--order-cost 106.5]
//                        [--residents-per-building 4.8] [--csv out.csv]
#include "engine/economy/aggregate_economy.h"
#include "engine/game/game_session.h"
#include "engine/world/chunk_world.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

using namespace metroplex;

namespace {

struct Options {
    double jobs_per_worker = 0.5;
    int months = 6;
    // G01 fixed R/C run: $532.40 paid for 5 private orders, 24 housing places in 5 buildings.
    double order_cost = 532.40 / 5.0;
    double residents_per_building = 24.0 / 5.0;
    std::string csv;
};

struct Row {
    std::uint64_t population = 0;
    double labor = 0, filled = 0, wage = 0, wage_income = 0, disposable = 0, consumption = 0;
    double housing_proxy = 0, revenue = 0, costs = 0;
    std::array<double, 3> sector_margin{};  // commercial, industrial, office
};

world::PopulationAggregate make_city(std::uint64_t population) {
    world::PopulationAggregate a{};
    a.population = population;
    a.working_age_population = population * 6 / 10;
    a.child_population = population * 2 / 10;
    a.senior_population = population - a.working_age_population - a.child_population;
    a.households = std::max<std::uint64_t>(1, population * 10 / 24);
    a.low_income = population * 4 / 10;
    a.middle_income = population * 4 / 10;
    a.high_income = population - a.low_income - a.middle_income;
    a.employed = a.working_age_population / 2;
    a.unemployed = a.working_age_population - a.employed;
    return a;
}

Row run_city(std::uint64_t population, const Options& options) {
    world::ChunkWorld world({population, 1U, 0x47524F5754484C42ULL});
    auto persistent = world.capture_persistent_state();
    persistent.chunks[0].aggregate = make_city(population);
    persistent.chunks[0].detail.clear();
    if (!world.restore_persistent_state(persistent)) {
        std::fprintf(stderr, "population %llu did not restore\n", static_cast<unsigned long long>(population));
        std::exit(1);
    }
    economy::AggregateEconomy system(world);
    const double jobs = options.jobs_per_worker * static_cast<double>(persistent.chunks[0].aggregate.working_age_population);
    const std::vector<economy::JobCapacityInput> capacity{{persistent.chunks[0].coord, jobs * 0.6, jobs * 0.25, jobs * 0.15}};
    system.set_job_capacity_inputs(capacity);

    const auto ticks = static_cast<std::uint64_t>(options.months) * game::realtime_ticks_per_city_month;
    const auto step = std::max<std::uint64_t>(1, game::realtime_ticks_per_city_month / 24);
    for (std::uint64_t tick = 0; tick < ticks; tick += step) {
        (void)system.tick(tick, economy::EconomyMode::AllHotReference);
    }

    const auto totals = system.totals();
    Row row;
    row.population = population;
    row.labor = totals.labor_force;
    row.disposable = totals.disposable_income;
    row.wage_income = totals.household_income;
    row.consumption = totals.consumption;
    for (std::size_t i = 0; i < system.chunk_count(); ++i) {
        const auto& chunk = system.chunk_at(i);
        row.filled += chunk.jobs_filled;
        row.wage = std::max(row.wage, chunk.average_wage);
        row.revenue += chunk.firm_revenue;
        row.costs += chunk.firm_costs;
        for (const auto& firm : chunk.firms) {
            const auto group = firm.sector == economy::FirmSector::Commercial ? 0 :
                firm.sector == economy::FirmSector::Office ? 2 : 1;
            row.sector_margin[group] += firm.revenue - firm.operating_cost;
        }
        for (const auto& cohort : chunk.household_cohorts)
            row.housing_proxy += cohort.wage_income * cohort.housing_cost_burden;
    }
    return row;
}

// Closed-loop projection: owners reinvest everything they receive into housing.
// Per-resident flows come from the real economy above; this assumes construction
// is the only limit, so results are a best case rather than a game prediction.
struct Scenario {
    const char* name;
    double rent_share;    // of the household housing proxy reaching owners
    double profit_share;  // of firm profit reaching owners
    double cost_scale;    // on the private order cost
};

double months_to_reach(double target, const Row& flows, const Scenario& scenario, const Options& options) {
    const double residents = static_cast<double>(flows.population);
    const double income_per_resident = (flows.housing_proxy * scenario.rent_share +
        std::max(0.0, flows.revenue - flows.costs) * scenario.profit_share) / residents;
    const double cost = options.order_cost * scenario.cost_scale;
    double population = 25.0, cash = 0.0, debt = 532.40 * scenario.cost_scale;
    for (int month = 1; month <= 12000; ++month) {
        cash += population * income_per_resident;
        const double interest = debt * 0.035 / 12.0;
        const double paid = std::min(cash, interest);
        cash -= paid;
        debt += interest - paid;
        const double repay = std::min(cash, debt);
        cash -= repay;
        debt -= repay;
        const double built = std::floor(cash / cost);
        cash -= built * cost;
        population += built * options.residents_per_building;
        if (population >= target) return month;
    }
    return std::numeric_limits<double>::infinity();
}

void print_projections(const Options& options) {
    const auto flows = run_city(1000, options);
    const Scenario scenarios[] = {
        {"current: nothing reaches owners", 0.0, 0.0, 1.0},
        {"rent only", 1.0, 0.0, 1.0},
        {"firm profit only", 0.0, 1.0, 1.0},
        {"rent + firm profit", 1.0, 1.0, 1.0},
        {"rent + half profit", 1.0, 0.5, 1.0},
        {"rent, cost 1/5", 1.0, 0.0, 0.2},
        {"rent + half profit, cost 1/2", 1.0, 0.5, 0.5},
        {"rent + half profit, cost 1/5", 1.0, 0.5, 0.2},
        {"rent + firm profit, cost 1/5", 1.0, 1.0, 0.2},
    };
    std::printf("\nmonths from 25 residents to 10,000 (best case: all income reinvested)\n");
    for (const auto& scenario : scenarios) {
        const auto months = months_to_reach(10000.0, flows, scenario, options);
        if (std::isfinite(months)) std::printf("%-34s %6.0f months (%.1f years)\n", scenario.name, months, months / 12.0);
        else std::printf("%-34s  never\n", scenario.name);
    }
}

double number_after(int& index, int argc, char** argv) {
    if (++index >= argc) {
        std::fprintf(stderr, "%s needs a value\n", argv[index - 1]);
        std::exit(2);
    }
    return std::atof(argv[index]);
}

}  // namespace

int main(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--jobs-per-worker") options.jobs_per_worker = number_after(i, argc, argv);
        else if (arg == "--months") options.months = static_cast<int>(number_after(i, argc, argv));
        else if (arg == "--order-cost") options.order_cost = number_after(i, argc, argv);
        else if (arg == "--residents-per-building") options.residents_per_building = number_after(i, argc, argv);
        else if (arg == "--csv" && i + 1 < argc) options.csv = argv[++i];
        else {
            std::fprintf(stderr, "unknown option %s\n", argv[i]);
            return 2;
        }
    }
    std::ofstream csv;
    if (!options.csv.empty()) {
        csv.open(options.csv);
        csv << "population,labor,jobs_filled,wage,wage_income,disposable,consumption,housing_proxy,firm_revenue,firm_costs,"
               "commercial_margin,industrial_margin,office_margin,rent_per_building,payback_months\n";
    }
    std::printf("jobs/worker=%.2f months=%d order=$%.1f residents/building=%.1f\n",
        options.jobs_per_worker, options.months, options.order_cost, options.residents_per_building);
    std::printf("%8s %8s %8s %6s %9s %9s %9s %9s %9s %9s %8s %8s\n", "pop", "labor", "filled", "wage",
        "wages", "consume", "housing", "revenue", "costs", "profit", "rent/bld", "payback");
    for (const std::uint64_t population : {25ULL, 50ULL, 100ULL, 250ULL, 500ULL, 1000ULL, 2500ULL, 5000ULL, 10000ULL}) {
        const auto row = run_city(population, options);
        const auto per_resident = row.housing_proxy / static_cast<double>(population);
        const auto rent_per_building = per_resident * options.residents_per_building;
        const auto interest = options.order_cost * 0.035 / 12.0;
        const auto net = rent_per_building - interest;
        const auto payback = net > 0 ? options.order_cost / net : std::numeric_limits<double>::infinity();
        std::printf("%8llu %8.1f %8.1f %6.2f %9.1f %9.1f %9.1f %9.1f %9.1f %9.1f %8.2f %8.0f\n",
            static_cast<unsigned long long>(population), row.labor, row.filled, row.wage, row.wage_income,
            row.consumption, row.housing_proxy, row.revenue, row.costs, row.revenue - row.costs,
            rent_per_building, payback);
        if (csv) {
            csv << population << ',' << row.labor << ',' << row.filled << ',' << row.wage << ',' << row.wage_income << ','
                << row.disposable << ',' << row.consumption << ',' << row.housing_proxy << ',' << row.revenue << ','
                << row.costs << ',' << row.sector_margin[0] << ',' << row.sector_margin[1] << ','
                << row.sector_margin[2] << ',' << rent_per_building << ',' << payback << '\n';
        }
    }
    print_projections(options);
    return 0;
}

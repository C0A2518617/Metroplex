#include "engine/economy/aggregate_economy.h"
#include "engine/land_use/generalized_land_use.h"
#include "engine/land_use/land_value.h"
#include "engine/land_use/residential_housing.h"
#include "engine/simulation/migration_feedback.h"
#include "engine/simulation/population_demography.h"
#include "engine/simulation/solid_waste.h"
#include "engine/ui/data_visualization.h"
#include "engine/ui/utility_history.h"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using namespace metroplex;
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void close(double actual, double expected, const char* message) { check(std::abs(actual - expected) < 1.e-7, message); }

void output_and_land_market() {
    economy::EconomyChunkState output;
    output.sectors[0].production = 100; output.sectors[0].price = 2;
    output.sectors[1].production = 50; output.sectors[1].price = 3;
    output.external_imports = 30;
    close(economy::nominal_value_added(output), 320, "output is valued once at current prices");
    output.external_exports = 200;
    close(economy::nominal_value_added(output), 320, "exporting output cannot create it again");
    output.sectors[1].price = 4;
    close(economy::nominal_value_added(output), 370, "nominal output responds to prices");
    const auto& definition = ui::data_view_definition(ui::DataMetric::LandValue);
    close(ui::normalize_data_value(definition, 100), .5, "base index matches the legend's central color");
    const auto legend = ui::build_data_legend(definition);
    for (std::size_t i = 0; i < legend.tick_count; ++i)
        close(ui::normalize_data_value(definition, legend.ticks[i].value), legend.ticks[i].normalized,
            "logarithmic legend labels invert the heatmap colors");
    check(ui::normalize_data_value(definition, 400) < ui::normalize_data_value(definition, 1200),
        "land map distinguishes high prices rather than clipping at 400");
    check(ui::normalize_data_value(definition, 10) < ui::normalize_data_value(definition, 25),
        "land map distinguishes distress below 25");
    std::array<double, ui::HistoryMetricCount> history{};
    simulation::SolidWasteState unmeasured;
    ui::record_utility_diagnostics(history, {}, {}, {}, {}, 200000, 300000, 0, &unmeasured);
    close(history[static_cast<std::size_t>(ui::HistoryMetric::WasteGenerated)], -1,
        "waste before its first solved interval is missing, not zero");
    unmeasured.initialized = true;
    unmeasured.generated_per_day = 200;
    ui::record_utility_diagnostics(history, {}, {}, {}, {}, 200000, 300000, 0, &unmeasured);
    close(history[static_cast<std::size_t>(ui::HistoryMetric::WasteGenerated)], 200000,
        "measured waste converts tonnes into the history's resident equivalents");

    world::ChunkWorld world({1000U, 2U, 17U});
    economy::AggregateEconomy economy(world);
    land_use::ResidentialHousingSystem housing(world);
    land_use::GeneralizedLandUseSystem properties(world, housing, economy);
    land_use::LandValueConfig config; config.update_period = 1;
    land_use::LandValueSystem occupied(world, economy, housing, config), vacant(world, economy, housing, config);
    occupied.set_property_market(&properties);
    for (auto& chunk : properties.chunks()) {
        chunk.industrial.floor_space = 100;
        chunk.industrial.occupied_space = 100;
        chunk.industrial.vacant_space = 0;
    }
    occupied.update(1);
    for (auto& chunk : properties.chunks()) {
        chunk.industrial.occupied_space = 0;
        chunk.industrial.vacant_space = 100;
    }
    vacant.set_property_market(&properties); vacant.update(1);
    check(vacant.market_price_index(0, land_use::LandValueUse::Industrial) <
        occupied.market_price_index(0, land_use::LandValueUse::Industrial),
        "real vacant floor space affects the property price");
}

simulation::MigrationAttractivenessConfig migration_config() {
    simulation::MigrationAttractivenessConfig config;
    config.enabled = true; config.update_period = 1;
    config.employment_weight = 1; config.income_weight = config.infrastructure_weight = 0;
    config.smoothing_rate = config.recovery_rate = config.degradation_rate = 1;
    config.hysteresis_threshold = 0;
    config.external_in_migration_rate = config.external_out_migration_rate = .001;
    return config;
}
void set_employment(economy::AggregateEconomy& economy, double employed) {
    for (std::size_t i = 0; i < economy.chunk_count(); ++i) {
        for (auto& cohort : economy.chunk_at(i).household_cohorts) { cohort.labor_force = 100; cohort.employed = employed; }
    }
}
void regional_migration() {
    world::ChunkWorld poor({1000U, 1U, 17U}); economy::AggregateEconomy poor_economy(poor);
    set_employment(poor_economy, 0);
    simulation::MigrationAttractivenessSystem migration(1, migration_config());
    std::uint64_t departed = 0;
    for (std::uint64_t tick = 1; tick <= 10; ++tick) {
        const auto result = migration.tick(tick, poor, poor_economy);
        check(result.external_in_population == 0, "uniform unemployment does not invite external workers");
        departed += result.external_out_population;
    }
    check(departed == 4 && poor.total_population() == 996, "small departures accumulate without forced one-person rounding");
    check(migration.capture_persistent_state().regional_population == 1000000U + departed,
        "departures enter the finite regional pool");
    world::ChunkWorld small({100U, 1U, 17U}), large({10000U, 1U, 17U});
    economy::AggregateEconomy small_economy(small), large_economy(large);
    set_employment(small_economy, 100); set_employment(large_economy, 100);
    simulation::MigrationAttractivenessSystem first(1, migration_config()), second(1, migration_config());
    const std::array<std::uint64_t, 1> room{10000U};
    const auto a = first.tick(1, small, small_economy, room), b = second.tick(1, large, large_economy, room);
    check(a.external_in_population == 420U && a.external_in_population == b.external_in_population,
        "regional arrival budget is independent of the city's current population");
    close(static_cast<double>(first.capture_persistent_state().regional_population + small.total_population()),
        1000100.0, "city plus regional population is conserved");
    simulation::MigrationAttractivenessSystem restored(1, migration_config());
    check(restored.restore_persistent_state(migration.capture_persistent_state()), "migration continuation restore");
    world::ChunkWorld copy({0U, 1U, 17U}); check(copy.restore_persistent_state(poor.capture_persistent_state()), "migration world restore");
    for (std::uint64_t tick = 11; tick < 30; ++tick) {
        migration.tick(tick, poor, poor_economy); restored.tick(tick, copy, poor_economy);
        check(migration.state_hash() == restored.state_hash() && poor.state_hash() == copy.state_hash(),
            "migration fractional decisions resume exactly");
    }
    world::ChunkWorld parity({100000U, 1U, 31U});
    economy::AggregateEconomy parity_economy(parity); set_employment(parity_economy, 50);
    auto parity_config = migration_config(); parity_config.external_attractiveness_threshold = .02;
    simulation::MigrationAttractivenessSystem parity_migration(1, parity_config);
    const auto turnover = parity_migration.tick(1, parity, parity_economy, room);
    check(turnover.external_in_population > 0U && turnover.external_in_population < 10U &&
        turnover.external_out_population > 0U, "regional parity permits modest gross turnover in both directions");

    world::ChunkWorld tiny({1U, 1U, 31U}); economy::AggregateEconomy tiny_economy(tiny);
    set_employment(tiny_economy, 0);
    simulation::MigrationAttractivenessSystem tiny_migration(1, migration_config());
    for (std::uint64_t tick = 1; tick <= 10; ++tick)
        check(tiny_migration.tick(tick, tiny, tiny_economy).external_out_population == 0U,
            "background turnover carries fractions rather than forcing a resident out every tick");
}

void ages_and_households() {
    world::ChunkWorld world({1000U, 1U, 17U});
    simulation::PopulationDemographyConfig config{true, 1U, 0, 0, 0, 0};
    simulation::PopulationDemographySystem system(1, config); system.reset(0, world.total_population());
    auto state = system.capture_persistent_state();
    const auto before = world.chunks()[0].aggregate();
    state.carries[0].ages_initialized = true;
    state.carries[0].ages[17] = before.child_population;
    state.carries[0].ages[64] = before.working_age_population;
    state.carries[0].ages[80] = before.senior_population;
    check(system.restore_persistent_state(state, 1), "age cohort restore");
    const std::array<std::uint64_t, 1> capacity{1000};
    for (std::uint64_t tick = 1; tick <= 12; ++tick) {
        check(system.begin_tick(tick, world.total_population()) && system.tick(tick, world, capacity, {}).valid, "aging tick");
    }
    const auto after = world.chunks()[0].aggregate();
    check(after.child_population == 0 && after.working_age_population == before.child_population &&
        after.senior_population == before.senior_population + before.working_age_population &&
        after.population == before.population && world.validate_invariants(), "annual cohorts actually enter adulthood and retirement");
    auto adults = before; adults.child_population = 0; adults.senior_population = 0; adults.working_age_population = 1000;
    auto seniors = adults; seniors.working_age_population = 0; seniors.senior_population = 1000;
    check(world::estimated_households(seniors) > world::estimated_households(adults), "household demand varies with population composition");
    auto invalid = system.capture_persistent_state(); invalid.carries[0].ages[0] = std::numeric_limits<std::uint64_t>::max();
    check(!system.restore_persistent_state(invalid, 1), "overflowing saved age cohorts rejected");
}

void waste_inventory() {
    simulation::SolidWasteState waste;
    const std::array disconnected{simulation::WasteFacility{1, 10, true, false}};
    simulation::advance_solid_waste(waste, 200, 10, 1, disconnected);
    close(waste.uncollected_tonnes, 25, "disconnected disposal cannot collect garbage");
    close(waste.disposed_per_day, 0, "nameplate capacity does not mean actual disposal");
    check(simulation::valid_solid_waste(waste), "uncollected mass balance");
    const std::array connected{simulation::WasteFacility{1, 10, true, true}};
    simulation::advance_solid_waste(waste, 400, 10, 1, connected);
    close(waste.landfilled_tonnes, 25, "landfill throughput is physically bounded");
    close(waste.uncollected_tonnes, 25, "backlog remains until extra collection is available");
    simulation::advance_solid_waste(waste, 10000000, 10, 1, connected);
    close(waste.landfills[0].used_tonnes, 73000, "landfill has finite storage");
    close(waste.landfill_remaining_tonnes, 0, "full landfill stays full");
    check(simulation::valid_solid_waste(waste), "full landfill mass balance");

    simulation::SolidWasteState ash;
    const std::array incinerator{simulation::WasteFacility{2, 10, false, true}};
    simulation::advance_solid_waste(ash, 200, 10, 1, incinerator);
    close(ash.destroyed_tonnes, 22.5, "incinerator volume reduction");
    close(ash.ash_tonnes, 2.5, "incinerator leaves ash for final disposal");
    simulation::advance_solid_waste(ash, 400, 0, 1, incinerator);
    close(ash.destroyed_tonnes, 22.5, "ash cannot be repeatedly incinerated into nothing");
    check(simulation::valid_solid_waste(ash), "incinerator mass balance");
    simulation::SolidWasteState recycling;
    const std::array recycler{simulation::WasteFacility{3, 5, false, true, .03}};
    simulation::advance_solid_waste(recycling, 200, 10, 1, recycler);
    close(recycling.collected_tonnes, 12.5, "recycling collection limited by capacity");
    close(recycling.ash_tonnes, .375, "recycling leaves three percent residual");
    check(simulation::valid_solid_waste(recycling), "recycling mass balance");
}
}
int main() {
    try {
        output_and_land_market(); regional_migration(); ages_and_households(); waste_inventory();
        std::cout << "Statistics consistency regressions passed\n"; return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}

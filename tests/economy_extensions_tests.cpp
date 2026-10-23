#include "engine/building/parcel_building.h"
#include "engine/economy/aggregate_economy.h"
#include "engine/economy/flow_units.h"
#include "engine/app/road_visual_fixture.h"
#include "engine/economy/household_resilience.h"
#include "engine/finance/municipal_finance.h"
#include "engine/land_use/zoning.h"
#include "engine/land_use/land_value.h"
#include "engine/persistence/building_save.h"
#include "engine/world/chunk_world.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <numeric>
#include <vector>

namespace {

int failures = 0;
void check(bool value, const char* expression, int line) {
    if (value) return;
    std::cerr << "line " << line << ": " << expression << '\n';
    ++failures;
}
#define CHECK(value) check((value), #value, __LINE__)

bool near(double a, double b, double tolerance = 1.0e-6) {
    return std::abs(a - b) <= tolerance;
}

void bounded_cycle_and_public_procurement() {
    using namespace metroplex;
    world::ChunkWorld world({2'000U, 2U, 0xC1C1EU});
    economy::AggregateEconomy system(world);
    system.set_construction_market(100.0, 300.0, 200.0);
    system.set_public_investment(300.0, 0.75);
    (void)system.tick(0U, economy::EconomyMode::AllHotReference);
    const auto initial = system.cycle_state();
    CHECK(initial.realized_public_construction <= 150.0 + 1.0e-6);
    CHECK(initial.realized_private_construction <= 50.0 + 1.0e-6);
    CHECK(near(initial.realized_public_construction +
        initial.realized_private_construction, 200.0));
    CHECK(near(initial.imported_materials,
        initial.realized_public_construction * 0.25));
    for (std::uint64_t month = 1U; month <= 24U; ++month) {
        system.set_public_investment(300.0, 0.75);
        system.set_construction_market(100.0, 300.0, 200.0);
        (void)system.tick(month * 2'400U, economy::EconomyMode::AllHotReference);
        CHECK(system.validate_invariants());
        CHECK(std::isfinite(system.cycle_state().output));
        CHECK(system.cycle_state().demand_multiplier >= 0.75);
        CHECK(system.cycle_state().demand_multiplier <= 1.25);
    }
    const auto impulse_with_investment = system.cycle_state().local_income_impulse;
    for (std::uint64_t month = 25U; month <= 72U; ++month) {
        system.set_public_investment(0.0, 0.75);
        system.set_construction_market(0.0, 300.0, 200.0);
        (void)system.tick(month * 2'400U, economy::EconomyMode::AllHotReference);
        CHECK(system.validate_invariants());
    }
    CHECK(system.cycle_state().realized_public_construction == 0.0);
    CHECK(system.cycle_state().local_income_impulse < impulse_with_investment);
    CHECK(system.cycle_state().demand_multiplier >= 0.75);
    CHECK(system.cycle_state().demand_multiplier <= 1.25);
}

void monthly_finance_units_and_bounded_credit() {
    using namespace metroplex;
    CHECK(economy::annualize(100.0) == 1200.0);
    CHECK(economy::monthly_from_annual(1200.0) == 100.0);
    CHECK(economy::monthly_from_hourly(10.0) == 7200.0);
    // Economic scale, tick speed and credit quality are independent dimensions.
    for (const unsigned ticks : {1U, 8U, 2400U}) {
        for (const double scale : {0.1, 1.0, 100.0}) {
            finance::MunicipalFinanceConfig config;
            config.accounting_period_ticks = ticks;
            config.annual_period_ticks = 96U; // deliberately stale legacy setting
            config.maximum_borrowing_per_period = 1e9;
            finance::MunicipalFinanceSystem city(1U, config);
            CHECK(city.config().annual_period_ticks == ticks * 12U);
            auto state = city.capture_persistent_state();
            state.metrics.annualized_revenue = economy::annualize(1000.0 * scale);
            CHECK(city.restore_persistent_state(state));
            city.set_macro_economy(1000.0 * scale, 0.02);
            // 54% of annual GDP at default credit; never 54% of monthly GDP.
            CHECK(near(city.debt_ceiling(), 6480.0 * scale));
            const auto capacity = city.borrowing_capacity(10U);
            CHECK(capacity > 0.0 && capacity <= city.debt_ceiling());
            const auto annual_service = capacity * (city.offered_bond_rate(10U) + 0.1);
            CHECK(annual_service <= 0.35 * state.metrics.annualized_revenue + 1e-6);
            CHECK(!city.issue_bond(capacity + 1.0, 10U));
            CHECK(city.issue_bond(capacity, 10U));
            CHECK(city.outstanding_debt() <= 2.5 * state.metrics.annualized_revenue + 1e-6);
            CHECK(near(city.credit_state().debt_to_product,
                city.outstanding_debt() / economy::annualize(1000.0 * scale)));
            CHECK(city.credit_state().debt_to_product <= 0.75);
            CHECK(city.borrowing_capacity(0U) == 0.0);
            CHECK(city.borrowing_capacity(51U) == 0.0);
            const auto saved = city.capture_persistent_state();
            finance::MunicipalFinanceSystem restored(1U);
            CHECK(restored.restore_persistent_state(saved));
            CHECK(restored.outstanding_debt() == city.outstanding_debt());
            CHECK(restored.cash_balance() == city.cash_balance());
            CHECK(near(restored.debt_ceiling(), city.debt_ceiling()));
            CHECK(restored.validate_invariants());
        }
    }
    // All screenshots are independent cells in a single valid source world.
    const auto roads = app::make_road_visual_fixture();
    CHECK(roads.validate());
    CHECK(roads.segments().size() == 22U);
    std::array<unsigned,6> degrees{};
    for (const auto& node : roads.nodes()) ++degrees[roads.node_degree(node.id)];
    CHECK(degrees[2] == 1U); // bend
    CHECK(degrees[3] == 3U); // T, acute T, Y
    CHECK(degrees[4] == 1U && degrees[5] == 1U);
}

void default_restructure_and_recovery() {
    using namespace metroplex;
    finance::MunicipalFinanceConfig config{};
    config.accounting_period_ticks = 1U;
    config.annual_period_ticks = 12U;
    config.maximum_borrowing_per_period = 10'000.0;
    finance::MunicipalFinanceSystem system(1U, config);
    auto initial = system.capture_persistent_state();
    initial.metrics.annualized_revenue = 10'000.0;
    CHECK(system.restore_persistent_state(initial));
    CHECK(system.issue_bond(500.0, 5U));
    const auto debt = system.outstanding_debt();
    const auto old_maturity = system.bonds().front().maturity_fiscal_period;
    const auto old_rate = system.bonds().front().annual_interest_rate;
    auto distressed = system.capture_persistent_state();
    distressed.credit.phase = finance::MunicipalCreditPhase::Default;
    CHECK(system.restore_persistent_state(distressed));
    CHECK(system.borrowing_capacity(5U) == 0.0);
    CHECK(!system.issue_bond(1.0, 5U));
    CHECK(system.begin_restructuring());
    CHECK(system.restructure_debt(0.20, 3U, 0.0));
    CHECK(system.credit_state().phase == finance::MunicipalCreditPhase::Recovery);
    CHECK(near(system.outstanding_debt(), debt * 0.80));
    CHECK(system.bonds().front().maturity_fiscal_period == old_maturity + 36U);
    CHECK(system.bonds().front().annual_interest_rate > old_rate);
    CHECK(system.credit_state().land_sale_proceeds == 0.0);
    CHECK(system.validate_invariants());
    finance::MunicipalFinanceSystem resumed(1U);
    CHECK(resumed.restore_persistent_state(system.capture_persistent_state()));
    CHECK(resumed.credit_state().phase == finance::MunicipalCreditPhase::Recovery);
    CHECK(resumed.bonds().front().maturity_fiscal_period ==
        system.bonds().front().maturity_fiscal_period);
}

void citizen_policy_preview_uses_current_people_and_real_costs() {
    using namespace metroplex;
    finance::MunicipalFinanceSystem system(1U);
    const std::array<std::uint64_t, finance::IncomeTierCount> population{
        100U, 200U, 300U};
    system.set_citizen_policy_preview_baseline(population, 120.0, 600.0);
    const std::array<double, finance::IncomeTierCount> fees{0.0, 1.0, 2.0};
    const std::array<double, finance::IncomeTierCount> support{1.0, 2.0, 3.0};
    const auto before = system.state_hash();
    const auto preview = system.preview_citizen_policy(fees, support);
    CHECK(preview.population == population);
    CHECK(near(preview.baseline_healthcare_visits, 120.0));
    CHECK(preview.healthcare_visits[0] > preview.healthcare_visits[1] * 0.5);
    CHECK(preview.healthcare_access[0] > preview.healthcare_access[1]);
    CHECK(near(preview.healthcare_access[1], std::exp(-0.25)));
    CHECK(near(preview.healthcare_access[2], std::exp(-0.20)));
    CHECK(near(preview.household_support_expense, 1'400.0));
    CHECK(near(preview.net_revenue,
        preview.healthcare_fee_revenue - preview.household_support_expense));
    CHECK(system.state_hash() == before);
    CHECK(system.citizen_policy().population[0] == 0U);
}

void frozen_construction_preserves_paid_repair_path() {
    using namespace metroplex;
    finance::MunicipalFinanceSystem system(1U);
    const auto initial_cash = system.cash_balance();
    system.set_construction_frozen(true);
    CHECK(system.construction_frozen());
    CHECK(near(system.available_construction_cash(), 0.0));
    CHECK(!system.record_capital_expenditure(10.0, "new road"));
    CHECK(near(system.cash_balance(), initial_cash));
    CHECK(system.record_capital_expenditure(10.0, "disaster repair", true));
    CHECK(near(system.cash_balance(), initial_cash - 10.0));
    finance::MunicipalFinanceSystem resumed(1U);
    CHECK(resumed.restore_persistent_state(system.capture_persistent_state()));
    CHECK(resumed.construction_frozen());
    CHECK(near(resumed.available_construction_cash(), 0.0));
    resumed.set_construction_frozen(false);
    CHECK(resumed.available_construction_cash() > 0.0);
}

void edit_replay_moves_only_the_edit_cash() {
    using namespace metroplex;
    finance::MunicipalFinanceSystem system(1U);
    const auto edit_cost = system.cash_balance() * 0.10;
    const auto later_spending = system.cash_balance() * 0.05;
    const auto before = system.capture_persistent_state();
    CHECK(system.record_capital_expenditure(edit_cost, "new road"));
    const auto after = system.capture_persistent_state();

    auto untouched = system;
    CHECK(untouched.replay_edit_cash(after, before, "undo"));
    CHECK(untouched.state_hash() == before.metrics.state_hash);
    CHECK(near(untouched.cash_balance(), before.cash_balance));

    CHECK(system.set_tax_rate(finance::RevenueCategory::ResidentialProperty, 0.15));
    CHECK(system.record_capital_expenditure(later_spending, "later spending"));
    const auto cash_after_later = system.cash_balance();
    CHECK(system.replay_edit_cash(after, before, "undo"));
    CHECK(near(system.tax_rates()[0], 0.15));
    CHECK(near(system.cash_balance(), cash_after_later + edit_cost));
    CHECK(near(system.pending_capital_expenditure(), later_spending));
    CHECK(near(system.current_cash_flow().capital_expenditure, later_spending));
    CHECK(system.validate_invariants());

    auto broke = system;
    CHECK(broke.record_capital_expenditure(broke.cash_balance() - edit_cost * 0.5, "spend down"));
    const auto broke_cash = broke.cash_balance();
    CHECK(!broke.replay_edit_cash(before, after, "redo"));
    CHECK(near(broke.cash_balance(), broke_cash));

    CHECK(system.replay_edit_cash(before, after, "redo"));
    CHECK(near(system.tax_rates()[0], 0.15));
    CHECK(near(system.cash_balance(), cash_after_later));
    CHECK(near(system.pending_capital_expenditure(), later_spending + edit_cost));
    CHECK(system.validate_invariants());
}

void edit_replay_preserves_tax_only_changes() {
    using namespace metroplex;
    for (const auto category : {finance::RevenueCategory::Income,
            finance::RevenueCategory::Sales}) {
        finance::MunicipalFinanceConfig config;
        config.initial_cash = 10'000.0;
        config.income_tax_rate = 0.10;
        config.sales_tax_rate = 0.05;
        finance::MunicipalFinanceSystem original(1U, config);
        const auto before = original.capture_persistent_state();
        CHECK(original.record_capital_expenditure(1'000.0, "new road"));
        const auto after = original.capture_persistent_state();
        const auto changed_rate = category == finance::RevenueCategory::Income ? 0.15 : 0.08;
        const auto check_policy = [&](const finance::MunicipalFinanceSystem& city) {
            CHECK(near(city.config().income_tax_rate,
                category == finance::RevenueCategory::Income ? changed_rate : config.income_tax_rate));
            CHECK(near(city.config().sales_tax_rate,
                category == finance::RevenueCategory::Sales ? changed_rate : config.sales_tax_rate));
        };

        // Paused play: no posting or unrelated spending may hide a policy-only
        // change from the exact-snapshot shortcut used by construction history.
        auto undo = original;
        CHECK(undo.set_tax_rate(category, changed_rate));
        CHECK(undo.state_hash() != after.metrics.state_hash);
        auto loaded = original;
        CHECK(loaded.restore_persistent_state(undo.capture_persistent_state()));
        CHECK(loaded.state_hash() == undo.state_hash());
        CHECK(undo.replay_edit_cash(after, before, "undo"));
        check_policy(undo);
        CHECK(near(undo.cash_balance(), 10'000.0));
        CHECK(near(undo.pending_capital_expenditure(), 0.0));
        CHECK(near(undo.current_cash_flow().capital_expenditure, 0.0));
        CHECK(undo.replay_edit_cash(before, after, "redo"));
        check_policy(undo);
        CHECK(near(undo.cash_balance(), 9'000.0));
        CHECK(near(undo.pending_capital_expenditure(), 1'000.0));
        CHECK(near(undo.current_cash_flow().capital_expenditure, 1'000.0));
        CHECK(undo.validate_invariants());

        // Exercise the inverse shortcut independently: undo while untouched,
        // then change only the tax policy before redoing the construction.
        auto redo = original;
        CHECK(redo.replay_edit_cash(after, before, "undo"));
        CHECK(redo.state_hash() == before.metrics.state_hash);
        CHECK(redo.set_tax_rate(category, changed_rate));
        CHECK(redo.replay_edit_cash(before, after, "redo"));
        check_policy(redo);
        CHECK(near(redo.cash_balance(), 9'000.0));
        CHECK(near(redo.pending_capital_expenditure(), 1'000.0));
        CHECK(near(redo.current_cash_flow().capital_expenditure, 1'000.0));
        CHECK(redo.validate_invariants());
    }
}

void residual_conservation_and_private_costs() {
    using namespace metroplex;
    world::ChunkWorld world({1'000U, 1U, 0x5E7C1CEU});
    economy::AggregateEconomy system(world);
    economy::AggregateEconomy no_private(world);
    std::vector<economy::ResidualServiceInput> inputs(world.chunks().size());
    auto& input = inputs.front();
    input.demand = {100.0, 100.0, 100.0, 100.0, 100.0, 100.0, 100.0};
    input.public_capacity = {50.0, 40.0, 40.0, 40.0, 40.0, 40.0, 40.0};
    input.private_capacity = {0.0, 40.0, 0.0, 30.0, 30.0, 30.0, 30.0};
    input.household_capacity[static_cast<std::size_t>(
        economy::EssentialService::PotableWater)] = 30.0;
    input.water_source = 100.0;
    input.treatment_capacity = 80.0;
    input.private_price = 1.0;
    input.household_income = 1'000.0;
    input.pollution_load = 0.8;
    system.set_residual_service_inputs(inputs);
    (void)system.tick(0U, economy::EconomyMode::AllHotReference);
    (void)no_private.tick(0U, economy::EconomyMode::AllHotReference);
    const auto& service = system.residual_services().front();
    double private_spending = 0.0;
    for (std::size_t i = 0; i < economy::EssentialServiceCount; ++i) {
        CHECK(near(service.public_delivered[i] + service.private_delivered[i] +
            service.household_delivered[i] + service.unmet[i], input.demand[i]));
        private_spending += service.private_delivered[i] * input.private_price;
    }
    CHECK(private_spending <= input.household_income * 0.15 + 1.0e-6);
    CHECK(service.potable_water_consumed + service.household_water_consumed <=
        input.water_source + 1.0e-6);
    CHECK(service.potable_water_consumed <= input.treatment_capacity + 1.0e-6);
    CHECK(service.household_water_consumed <= input.demand[1] * 0.10 + 1.0e-6);
    CHECK(service.cumulative_exposure[0] > 0.0);
    CHECK(system.chunk_at(0U).disposable_income < no_private.chunk_at(0U).disposable_income);
    const auto healthcare = static_cast<std::size_t>(economy::EssentialService::Healthcare);
    const auto private_healthcare = static_cast<std::size_t>(economy::FirmIndustry::PrivateHealthcare);
    CHECK(near(system.chunk_at(0U).firms[private_healthcare].revenue,
        service.private_delivered[healthcare] * input.private_price));
}

void bottled_water_cannot_replace_nonpotable_supply() {
    using namespace metroplex;
    world::ChunkWorld world({1'000U, 1U, 0xB0771EU});
    economy::AggregateEconomy system(world);
    std::vector<economy::ResidualServiceInput> inputs(world.chunks().size());
    auto& input = inputs.front();
    constexpr auto water = static_cast<std::size_t>(economy::EssentialService::PotableWater);
    input.demand[water] = 20.0;
    input.public_capacity[water] = 20.0;
    input.nonpotable_water_demand = 80.0;
    input.nonpotable_public_capacity = 80.0;
    input.water_source = 70.0;
    input.treatment_capacity = 20.0;
    input.bottled_water_available = 10.0;
    input.household_income = 1'000.0;
    input.private_price = 1.0;
    system.set_residual_service_inputs(inputs);
    (void)system.tick(0U, economy::EconomyMode::AllHotReference);
    const auto& state = system.residual_services().front();
    CHECK(near(state.nonpotable_water_delivered, 70.0));
    CHECK(near(state.nonpotable_water_unmet, 10.0));
    CHECK(near(state.bottled_water_consumed, 10.0));
    CHECK(near(state.potable_water_produced, 0.0));
    CHECK(near(state.potable_water_consumed, 10.0));
    CHECK(near(state.unmet[water], 10.0));
    CHECK(state.nonpotable_water_delivered + state.potable_water_produced +
        state.household_water_consumed <= input.water_source + 1.0e-6);
    CHECK(system.validate_invariants());
}

void private_services_follow_income_class_budgets() {
    using namespace metroplex;
    world::ChunkWorld world({1'000U, 1U, 0x1C0A0EU});
    economy::AggregateEconomy system(world);
    std::vector<economy::ResidualServiceInput> inputs(world.chunks().size());
    auto& input = inputs.front();
    const auto care = static_cast<std::size_t>(economy::EssentialService::Healthcare);
    input.demand[care] = 90.0;
    input.private_capacity[care] = 90.0;
    input.private_price = 1.0;
    input.household_income = 1'100.0;
    input.income_by_class = {0.0, 100.0, 1'000.0};
    input.population_by_class = {100.0, 100.0, 100.0};
    system.set_residual_service_inputs(inputs);
    (void)system.tick(0U, economy::EconomyMode::AllHotReference);
    const auto& state = system.residual_services().front();
    CHECK(near(state.private_delivered[care], 45.0));
    CHECK(near(state.unmet[care], 45.0));
    CHECK(near(state.private_spending_by_class[0], 0.0));
    CHECK(near(state.private_spending_by_class[1], 15.0));
    CHECK(near(state.private_spending_by_class[2], 30.0));
    CHECK(state.service_access_by_class[0] < state.service_access_by_class[1]);
    CHECK(state.service_access_by_class[1] < state.service_access_by_class[2]);
    CHECK(system.validate_invariants());
    economy::AggregateEconomy resumed(world);
    CHECK(resumed.restore_persistent_state(system.capture_persistent_state()));
    CHECK(resumed.state_hash() == system.state_hash());
}

void household_equipment_needs_cash_goods_labor_and_time() {
    using namespace metroplex;
    economy::HouseholdResilienceState state{};
    economy::HouseholdResilienceInput input{};
    input.shortage[static_cast<std::size_t>(
        economy::HouseholdAdaptation::SolarStorage)] = 100.0;
    input.disposable_income = 1'000.0;
    input.manufacturing_inventory = 100.0;
    input.unemployed_labor = 100.0;
    input.tick = 0U;
    economy::advance_household_resilience(state, input);
    CHECK(state.pending[0] > 0.0);
    CHECK(near(state.available_capacity[0], 0.0));
    CHECK(state.investment_cost <= input.disposable_income * 0.05 + 1.0e-6);
    CHECK(state.materials_consumed <= input.manufacturing_inventory + 1.0e-6);
    const auto funded_units = state.pending[0];
    input.shortage[0] = 0.0;
    input.tick = 2'400U;
    economy::advance_household_resilience(state, input);
    CHECK(near(state.pending[0], funded_units));
    CHECK(near(state.available_capacity[0], 0.0));
    input.tick = 7'200U;
    economy::advance_household_resilience(state, input);
    CHECK(near(state.pending[0], 0.0));
    CHECK(state.available_capacity[0] > 0.0);
    CHECK(state.maintenance_cost > 0.0);
    const auto active = state.available_capacity[0];
    input.disposable_income = 0.0;
    input.tick = 9'600U;
    economy::advance_household_resilience(state, input);
    CHECK(state.available_capacity[0] < active);
}

void installed_household_supply_reduces_final_unmet() {
    using namespace metroplex;
    world::ChunkWorld world({1'000U, 1U, 0x501A2U});
    economy::AggregateEconomy system(world);
    auto persisted = system.capture_persistent_state();
    persisted.residual_services.front().resilience.installed[0] = 20.0;
    CHECK(system.restore_persistent_state(persisted));
    std::vector<economy::ResidualServiceInput> inputs(world.chunks().size());
    const auto power = static_cast<std::size_t>(economy::EssentialService::Power);
    inputs.front().demand[power] = 30.0;
    inputs.front().public_capacity[power] = 10.0;
    inputs.front().household_income = 1'000.0;
    system.set_residual_service_inputs(inputs);
    (void)system.tick(0U, economy::EconomyMode::AllHotReference);
    const auto& state = system.residual_services().front();
    CHECK(state.household_delivered[power] > 0.0);
    CHECK(state.unmet[power] < 20.0);
    CHECK(state.resilience.maintenance_cost > 0.0);
    CHECK(near(state.public_delivered[power] + state.household_delivered[power] +
        state.unmet[power], inputs.front().demand[power]));
    CHECK(system.validate_invariants());
}

void informal_waste_disposal_has_pollution_cost() {
    using namespace metroplex;
    world::ChunkWorld world({1'000U, 1U, 0xD1570U});
    economy::AggregateEconomy system(world);
    std::vector<economy::ResidualServiceInput> inputs(world.chunks().size());
    const auto waste = static_cast<std::size_t>(economy::EssentialService::Waste);
    inputs.front().demand[waste] = 100.0;
    inputs.front().population_by_class = {400.0, 400.0, 200.0};
    system.set_residual_service_inputs(inputs);
    (void)system.tick(0U, economy::EconomyMode::AllHotReference);
    const auto& state = system.residual_services().front();
    CHECK(near(state.informal_delivered[waste], 50.0));
    CHECK(near(state.unmet[waste], 50.0));
    CHECK(state.cumulative_exposure[0] > 0.0);
    CHECK(system.validate_invariants());
}

void industries_supply_chain_and_statistics() {
    using namespace metroplex;
    world::ChunkWorld world({1'000U, 1U, 0x18D057U});
    economy::AggregateEconomy connected(world);
    economy::AggregateEconomy components_blocked(world);
    auto inputs = std::vector<economy::FirmInput>(
        components_blocked.firm_inputs().begin(), components_blocked.firm_inputs().end());
    inputs.front().capacity_multiplier[static_cast<std::size_t>(
        economy::FirmIndustry::GpuComponents)] = 0.0;
    components_blocked.set_firm_inputs(inputs);
    (void)connected.tick(0U, economy::EconomyMode::AllHotReference);
    (void)components_blocked.tick(0U, economy::EconomyMode::AllHotReference);
    CHECK(economy::FirmIndustryCount == 20U);
    CHECK(economy::firm_industry_name(economy::FirmIndustry::GpuManufacturing) ==
        "GPU manufacturing");
    const auto gpu = static_cast<std::size_t>(economy::FirmIndustry::GpuManufacturing);
    CHECK(components_blocked.chunks()[0].firms[gpu].revenue <=
        connected.chunks()[0].firms[gpu].revenue);
    const auto statistics = connected.industry_dependency_statistics({10.0, 20.0, 30.0});
    const auto sum = [](const auto& values) {
        return std::accumulate(values.begin(), values.end(), 0.0);
    };
    CHECK(near(sum(statistics.gross_product), statistics.city_gross_product));
    CHECK(near(sum(statistics.employment), statistics.city_employment));
    CHECK(near(sum(statistics.firm_tax_base), statistics.city_firm_tax_base));
    CHECK(near(sum(statistics.business_tax_revenue), 60.0));
    CHECK(near(sum(statistics.exports), statistics.city_exports));
}

void profitable_mixed_buildings_host_multiple_industries() {
    using namespace metroplex;
    world::ChunkWorld world({1'000U, 1U, 0x7EAA7U});
    economy::AggregateEconomy system(world);
    auto& firms = system.chunks()[0].firms;
    const auto retail = static_cast<std::size_t>(economy::FirmIndustry::Retail);
    const auto clinic = static_cast<std::size_t>(economy::FirmIndustry::PrivateHealthcare);
    const auto school = static_cast<std::size_t>(economy::FirmIndustry::PrivateEducation);
    const auto office = static_cast<std::size_t>(economy::FirmIndustry::Office);
    firms[retail].jobs_filled = 8.0;
    firms[retail].jobs_available = 8.0;
    firms[retail].revenue = 80.0;
    firms[clinic].jobs_filled = 4.0;
    firms[clinic].jobs_available = 4.0;
    firms[clinic].revenue = 60.0;
    firms[clinic].profitability = 0.25;
    firms[school].jobs_filled = 3.0;
    firms[school].jobs_available = 3.0;
    firms[school].revenue = 40.0;
    firms[school].profitability = 0.10;
    firms[office].jobs_filled = 5.0;
    firms[office].jobs_available = 5.0;
    firms[office].revenue = 100.0;
    const std::array<economy::BuildingTenantInput, 2> buildings{{
        {12U, 0U, 500.0, {0.0, 1.0, 0.0, 0.0, 0.0}},
        {11U, 0U, 1'000.0, {0.5, 0.3, 0.0, 0.0, 0.2}},
    }};
    system.reconcile_building_tenants(buildings);
    const auto tenants = system.building_tenants();
    CHECK(tenants.size() == 2U);
    if (tenants.size() != 2U) return;
    CHECK(tenants[0].building_id == 11U);
    CHECK(near(tenants[0].residential_floor_area, 500.0));
    CHECK(tenants[0].floor_area[retail] > 0.0);
    CHECK(tenants[0].floor_area[clinic] > 0.0);
    CHECK(tenants[0].floor_area[school] > 0.0);
    CHECK(tenants[0].floor_area[office] > 0.0);
    const auto occupied = std::accumulate(tenants[0].floor_area.begin(),
        tenants[0].floor_area.end(), 0.0);
    CHECK(occupied + tenants[0].vacant_business_floor_area <= 500.0 + 1.0e-6);
    CHECK(system.validate_invariants());
    economy::AggregateEconomy resumed(world);
    CHECK(resumed.restore_persistent_state(system.capture_persistent_state()));
    CHECK(resumed.state_hash() == system.state_hash());
    firms[clinic].profitability = -0.1;
    system.reconcile_building_tenants(buildings);
    CHECK(near(system.building_tenants()[0].floor_area[clinic], 0.0));
}

void skill_supply_changes_actual_hiring() {
    using namespace metroplex;
    world::ChunkWorld world({2'000U, 1U, 0x5C111U});
    economy::AggregateEconomy baseline(world);
    economy::AggregateEconomy educated(world);
    economy::JobCapacityInput office_jobs{};
    office_jobs.chunk = world.chunks()[0].coord();
    office_jobs.office = 800.0;
    const std::array jobs{office_jobs};
    baseline.set_job_capacity_inputs(jobs);
    educated.set_job_capacity_inputs(jobs);
    economy::OutcomeModifierInput trained{};
    trained.chunk = office_jobs.chunk;
    trained.human_capital_modifier[2] = 1.50;
    const std::array modifiers{trained};
    educated.set_outcome_modifiers(modifiers);
    (void)baseline.tick(0U, economy::EconomyMode::AllHotReference);
    (void)educated.tick(0U, economy::EconomyMode::AllHotReference);
    const auto high = static_cast<std::size_t>(economy::EmploymentCategory::HighSkill);
    CHECK(educated.skill_labor_market().supply[high] >
        baseline.skill_labor_market().supply[high]);
    CHECK(educated.skill_labor_market().shortage[high] <
        baseline.skill_labor_market().shortage[high]);
    CHECK(educated.totals().employment >= baseline.totals().employment);
    CHECK(educated.validate_invariants());
}

void mixed_tenants_convert_without_rebuilding() {
    using namespace metroplex;
    building::ParcelBuildingConfig config{};
    config.maximum_parcels_per_chunk = 1U;
    config.update_period = 1U;
    config.maximum_starts = 1U;
    config.maximum_building_evaluations = 1U;
    config.construction_duration_low = 1U;
    building::ParcelBuildingSystem system(1U, config);
    system.set_current_calendar_year(1950U);
    const building::ParcelFormationInput formation{1U, 1.0, 1U, 1.0, 0.0,
        building::BuildingUse::Mixed, 1.0};
    CHECK(system.rebuild_dirty(std::span{&formation, 1U}) == 1U);
    CHECK(system.parcels().size() == 1U);
    if (system.parcels().empty()) return;
    building::ParcelDevelopmentInput input{};
    input.demand[static_cast<std::size_t>(building::BuildingUse::Mixed)] = 1.0;
    input.demand[static_cast<std::size_t>(building::BuildingUse::Residential)] = 4.0;
    input.demand[static_cast<std::size_t>(building::BuildingUse::Commercial)] = 1.0;
    input.land_value = 0.60;
    input.accessibility = 0.80;
    input.rail_accessibility = 0.40;
    input.freight_accessibility = 0.60;
    input.utility_service = {1.0, 1.0, 1.0, 1.0, 1.0};
    const auto parcel = system.parcels().front();
    const auto reference = system.force_develop({parcel.id, parcel.generation}, input, 0U);
    CHECK(reference.id != 0U);
    if (reference.id == 0U) return;
    const std::array first_inputs{input};
    (void)system.tick(1U, first_inputs, true);
    const auto before = *system.find(reference);
    input.demand[static_cast<std::size_t>(building::BuildingUse::Residential)] = 0.1;
    input.demand[static_cast<std::size_t>(building::BuildingUse::Commercial)] = 20.0;
    const std::array new_inputs{input};
    (void)system.tick(28'801U, new_inputs, true);
    (void)system.tick(28'802U, new_inputs, true);
    const auto* after = system.find(reference);
    CHECK(after != nullptr);
    if (after == nullptr) return;
    CHECK(after->id == before.id);
    CHECK(after->floor_area == before.floor_area);
    CHECK(after->construction_started_tick == before.construction_started_tick);
    CHECK(after->use_shares[static_cast<std::size_t>(building::BuildingUse::Commercial)] >
        before.use_shares[static_cast<std::size_t>(building::BuildingUse::Commercial)]);
    CHECK(after->last_tenant_conversion_tick == 28'802U);
    CHECK(after->construction_year == 1950U);
    CHECK(system.validate_invariants());
    auto saved = system.capture_persistent_state();
    saved.asset_bindings.push_back({reference.id,
        {assets::AssetUuid{{1U, 2U, 3U, 4U}}, 1U}, 1.0F, 0.25F, 0.75F,
        building::ParcelSurfaceOverride::Grass});
    saved.metrics.state_hash = 0U;
    std::vector<std::uint8_t> bytes;
    CHECK(persistence::encode_building_state(saved, bytes));
    building::ParcelBuildingPersistentState loaded{};
    CHECK(persistence::decode_building_state(bytes, loaded));
    CHECK(!loaded.buildings.empty() &&
        loaded.buildings.front().last_tenant_conversion_tick == 28'802U &&
        loaded.buildings.front().construction_year == 1950U);
    CHECK(!loaded.asset_bindings.empty() &&
        loaded.asset_bindings.front().offset_x == 0.25F &&
        loaded.asset_bindings.front().offset_z == 0.75F &&
        loaded.asset_bindings.front().surface_override ==
            building::ParcelSurfaceOverride::Grass);
}

void auto_zoning_hysteresis_and_restore() {
    using namespace metroplex;
    world::ChunkWorld world({1'000U, 1U, 0xA070U});
    land_use::ZoningSystem zoning(world);
    const auto id = zoning.create_rectangle({0.0, 0.0, 100.0, 100.0},
        land_use::ZoningDesignationType::Auto);
    CHECK(id != 0U);
    CHECK(zoning.set_auto_allowed_mask(id, 0x03U));
    land_use::AutoZoningInput input{};
    input.designation_id = id;
    input.allowed_mask = 0x1fU;
    input.profit = {10.0, 100.0, 1000.0, 1000.0, 1000.0};
    for (std::uint64_t year = 0U; year <= 12U; ++year)
        (void)zoning.update_auto(year * 28'800U, std::span{&input, 1U});
    CHECK(zoning.designations().front().resolved_type ==
        land_use::ZoningDesignationType::Commercial);
    CHECK(zoning.designations().front().auto_allowed_mask == 0x03U);
    land_use::ZoningSystem resumed(world);
    CHECK(resumed.restore_persistent_state(zoning.capture_persistent_state()));
    CHECK(resumed.state_hash() == zoning.state_hash());
    input.profit = {100.0, 10.0, 1000.0, 1000.0, 1000.0};
    (void)resumed.update_auto(13U * 28'800U, std::span{&input, 1U});
    CHECK(resumed.designations().front().resolved_type ==
        land_use::ZoningDesignationType::Commercial);
    for (std::uint64_t year = 14U; year <= 30U; ++year)
        (void)resumed.update_auto(year * 28'800U, std::span{&input, 1U});
    CHECK(resumed.designations().front().resolved_type ==
        land_use::ZoningDesignationType::Residential);
    CHECK(resumed.validate_invariants());
}

void gpu_price_investment_and_glut_are_resource_bounded() {
    using namespace metroplex::economy;
    GpuMarketInput input{};
    input.component_jobs = 100.0;
    input.manufacturing_jobs = 100.0;
    input.research_jobs = 20.0;
    input.retail_jobs = 100.0;
    input.data_center_jobs = 100.0;
    input.office_jobs = 100.0;
    input.manufacturing_materials_available = 100.0;
    input.manufacturing_base_revenue = 100.0;
    input.manufacturing_operating_cost = 30.0;
    GpuMarketState market{};
    for (int month = 0; month < 20; ++month)
        market = advance_gpu_market(market, input);
    CHECK(market.price > 1.0);
    CHECK(market.gpu_output <= input.manufacturing_jobs * 0.25 * 1.3 + 1.0e-6);
    CHECK(market.sales <= market.demand);
    CHECK(market.investment_spending > 0.0);
    CHECK(market.manufacturing_materials_used <= input.manufacturing_materials_available);
    const auto invested = market.installed_capacity;
    const auto powerless = [&] {
        auto blocked = input;
        blocked.power_ratio = 0.0;
        return advance_gpu_market(market, blocked);
    }();
    CHECK(near(powerless.gpu_output, 0.0));
    auto waterless_input = input;
    waterless_input.water_ratio = 0.0;
    CHECK(near(advance_gpu_market(market, waterless_input).gpu_output, 0.0));
    CHECK(powerless.installed_capacity > 0.0 && invested > 0.0);
    input.retail_jobs = 0.0;
    input.data_center_jobs = 0.0;
    input.office_jobs = 0.0;
    const auto peak_price = market.price;
    for (int month = 0; month < 24; ++month)
        market = advance_gpu_market(market, input);
    CHECK(market.price < peak_price);
    CHECK(near(market.sales, 0.0));
    CHECK(near(market.investment_spending, 0.0));
}

void infrastructure_announcement_completion_and_cancellation_move_prices() {
    using namespace metroplex;
    world::ChunkWorld world({1'000U, 1U, 0xA175U});
    economy::AggregateEconomy economy(world);
    land_use::ResidentialHousingSystem housing(world);
    land_use::LandValueSystem baseline(world, economy, housing);
    land_use::LandValueSystem proposed(world, economy, housing);
    proposed.set_plan_chunk_world_size(16.0);
    const auto coord = world.chunks().front().coord();
    const auto x = (static_cast<double>(coord.x) + 0.5) * 16.0;
    const auto z = (static_cast<double>(coord.y) + 0.5) * 16.0;
    const auto id = proposed.announce_plan(
        land_use::InfrastructurePlanKind::Rail, x, z, 64.0, 0.9, 0U);
    CHECK(id != 0U);
    for (std::uint64_t tick = 0U; tick <= 960U; tick += 32U) {
        (void)baseline.update(tick);
        (void)proposed.update(tick);
    }
    const auto office = land_use::LandValueUse::Office;
    CHECK(proposed.market_price_index(0U, office) >
        baseline.market_price_index(0U, office));
    land_use::LandValueSystem resumed(world, economy, housing);
    CHECK(resumed.restore_persistent_state(proposed.capture_persistent_state()));
    CHECK(resumed.state_hash() == proposed.state_hash());
    CHECK(resumed.cancel_plan(id, 960U));
    CHECK(!resumed.cancel_plan(id, 992U));
    for (std::uint64_t tick = 992U; tick <= 3'200U; tick += 32U) {
        (void)baseline.update(tick);
        (void)resumed.update(tick);
    }
    CHECK(resumed.market_price_index(0U, office) <
        baseline.market_price_index(0U, office));
    const auto road_id = resumed.announce_plan(
        land_use::InfrastructurePlanKind::Road, x, z, 64.0, 0.5, 3'200U);
    CHECK(road_id > id);
    CHECK(resumed.complete_near(land_use::InfrastructurePlanKind::Rail,
        x, z, 3'201U) == 0U);
    CHECK(resumed.complete_near(land_use::InfrastructurePlanKind::Road,
        x, z, 3'201U) == 1U);
    CHECK(resumed.plans().back().status ==
        land_use::InfrastructurePlanStatus::Completed);
    const auto crossing_id = resumed.announce_plan(
        land_use::InfrastructurePlanKind::Rail, x + 200.0, z,
        20.0, 0.4, 3'202U);
    CHECK(crossing_id > road_id);
    CHECK(resumed.complete_near(land_use::InfrastructurePlanKind::Rail,
        x + 100.0, z, 3'203U) == 0U);
    CHECK(resumed.complete_segment(land_use::InfrastructurePlanKind::Rail,
        x + 100.0, z, x + 300.0, z, 3'203U) == 1U);
    CHECK(resumed.plans().back().status ==
        land_use::InfrastructurePlanStatus::Completed);
    CHECK(resumed.announce_plan(land_use::InfrastructurePlanKind::Road,
        x, z, 64.0, 0.5, 3'204U) != 0U);
    CHECK(resumed.announce_plan(land_use::InfrastructurePlanKind::Road,
        x + 1.0, z, 64.0, 0.5, 3'205U) == 0U);
    CHECK(resumed.validate_invariants());
}

void municipal_land_sale_requires_a_purchased_vacant_parcel() {
    using namespace metroplex;
    building::ParcelBuildingConfig config{};
    config.maximum_parcels_per_chunk = 1U;
    building::ParcelBuildingSystem parcels(1U, config);
    const building::ParcelFormationInput formation{1U, 1.0, 1U, 1.0,
        0.0, building::BuildingUse::Residential, 1.0};
    CHECK(parcels.rebuild_dirty(std::span{&formation, 1U}) == 1U);
    CHECK(!parcels.parcels().empty());
    if (parcels.parcels().empty()) return;
    const auto& parcel = parcels.parcels().front();
    const building::ParcelReference reference{parcel.id, parcel.generation};
    finance::MunicipalFinanceConfig finance_config{};
    finance_config.initial_cash = 1'000'000.0;
    finance::MunicipalFinanceSystem finance(1U, finance_config);
    const auto purchase_price = parcels.municipal_land_value(reference, 1.25);
    const auto opening_cash = finance.cash_balance();
    CHECK(!finance.sell_parcel(parcels, reference, 1.25));
    CHECK(finance.purchase_parcel(parcels, reference, 1.25, 100U));
    CHECK(near(finance.cash_balance(), opening_cash - purchase_price));
    CHECK(parcels.can_sell_municipal_land(reference));
    CHECK(!finance.purchase_parcel(parcels, reference, 1.25, 101U));
    const auto saved = parcels.capture_persistent_state();
    std::vector<std::uint8_t> bytes;
    CHECK(persistence::encode_building_state(saved, bytes));
    building::ParcelBuildingPersistentState loaded{};
    CHECK(persistence::decode_building_state(bytes, loaded));
    CHECK(loaded.municipal_land_holdings.size() == 1U &&
        loaded.municipal_land_holdings.front().parcel_id == reference.id);
    building::ParcelBuildingSystem restored(1U, config);
    CHECK(restored.restore_persistent_state(loaded));
    CHECK(restored.metrics().state_hash == parcels.metrics().state_hash);
    const auto sale_price = restored.municipal_land_value(reference, 2.0);
    CHECK(finance.sell_parcel(restored, reference, 2.0));
    CHECK(near(finance.cash_balance(), opening_cash - purchase_price +
        sale_price));
    CHECK(finance.credit_state().land_sale_proceeds == sale_price);
    CHECK(!finance.sell_parcel(restored, reference, 2.0));
    CHECK(restored.municipal_land_holdings().empty());
    CHECK(restored.validate_invariants());
    CHECK(finance.validate_invariants());
}

void private_utility_equipment_requires_tenant_credit_goods_labor_and_time() {
    using namespace metroplex::economy;
    PrivateUtilityAssetState asset{};
    asset.building_id = 77U;
    asset.kind = PrivateUtilityKind::Sanitation;
    PrivateUtilityAssetInput input{};
    input.floor_area = 100.0;
    input.staffed_jobs = 20.0;
    input.unmet_demand = 100.0;
    input.manufacturing_inventory = 100.0;
    input.manufacturing_price = 1.0;
    input.unemployed_labor = 10.0;
    asset = advance_private_utility_asset(asset, input);
    CHECK(near(asset.installed_capacity, 0.0));
    CHECK(asset.pending_capacity > 0.0);
    CHECK(asset.last_capex <= 100.0);
    CHECK(asset.last_materials_used <= input.manufacturing_inventory);
    CHECK(asset.last_construction_labor <= input.unemployed_labor);
    CHECK(asset.capital_debt > 0.0);
    input.manufacturing_inventory = 0.0;
    input.tick = 2'400U;
    asset = advance_private_utility_asset(asset, input);
    CHECK(asset.last_operating_capacity > 0.0);
    CHECK(near(asset.last_capex, 0.0));
    input.power_reliability = 0.0;
    asset = advance_private_utility_asset(asset, input);
    CHECK(near(asset.last_operating_capacity, 0.0));
    input.power_reliability = 1.0;
    input.staffed_jobs = 0.0;
    asset = advance_private_utility_asset(asset, input);
    CHECK(near(asset.last_operating_capacity, 0.0));
}

void wells_and_sprinklers_use_real_sources_and_fire_gap() {
    using namespace metroplex;
    world::ChunkWorld world({1'000U, 1U, 0xA774U});
    economy::AggregateEconomy system(world);
    auto saved = system.capture_persistent_state();
    saved.residual_services.front().resilience.installed[
        static_cast<std::size_t>(economy::HouseholdAdaptation::Well)] = 10.0;
    saved.residual_services.front().resilience.installed[
        static_cast<std::size_t>(economy::HouseholdAdaptation::Sprinkler)] = 10.0;
    CHECK(system.restore_persistent_state(saved));
    std::vector<economy::ResidualServiceInput> inputs(world.chunks().size());
    auto& input = inputs.front();
    const auto water = static_cast<std::size_t>(economy::EssentialService::PotableWater);
    const auto safety = static_cast<std::size_t>(economy::EssentialService::Safety);
    input.demand[water] = 20.0;
    input.demand[safety] = 20.0;
    input.groundwater_available = 6.0;
    input.fire_shortage = 4.0;
    input.household_income = 1'000.0;
    system.set_residual_service_inputs(inputs);
    (void)system.tick(0U, economy::EconomyMode::AllHotReference);
    const auto& state = system.residual_services().front();
    CHECK(state.well_water_consumed > 0.0 &&
        state.well_water_consumed <= input.groundwater_available);
    CHECK(state.sprinkler_fire_capacity > 0.0 &&
        state.sprinkler_fire_capacity <= input.fire_shortage);
    CHECK(state.unmet[water] < 20.0 && state.unmet[safety] < 20.0);
    CHECK(state.untreated_water >= state.well_water_consumed - 1.0e-6);
    CHECK(system.validate_invariants());
}

void industry_water_and_waste_are_allocated_from_measured_capacity() {
    using namespace metroplex;
    world::ChunkWorld world({1'000U, 1U, 0x187U});
    economy::AggregateEconomy system(world);
    std::vector<economy::IndustryResourceInput> resources(world.chunks().size());
    resources.front().water_demand_by_category = {0.0, 100.0, 80.0};
    resources.front().water_delivered_by_category = {0.0, 60.0, 20.0};
    resources.front().solid_waste_handling_capacity = 5.0;
    system.set_industry_resource_inputs(resources);
    (void)system.tick(0U, economy::EconomyMode::AllHotReference);
    double water_demand = 0.0, water_received = 0.0;
    double waste_generated = 0.0, waste_handled = 0.0;
    for (const auto& firm : system.chunk_at(0U).firms) {
        water_demand += firm.water_demand;
        water_received += firm.water_received;
        waste_generated += firm.solid_waste_generated;
        waste_handled += firm.solid_waste_handled;
        CHECK(firm.water_received <= firm.water_demand + 1.0e-6);
        CHECK(firm.solid_waste_handled <= firm.solid_waste_generated + 1.0e-6);
    }
    CHECK(water_demand <= 180.0 + 1.0e-6);
    CHECK(water_received <= 80.0 + 1.0e-6);
    CHECK(waste_handled <= 5.0 + 1.0e-6);
    CHECK(waste_generated >= waste_handled);
    CHECK(system.validate_invariants());
}

void adjacent_gpu_clusters_trade_existing_component_inventory() {
    using namespace metroplex;
    const std::array coords{world::ChunkCoord{0, 0},
        world::ChunkCoord{1, 0}};
    world::ChunkWorld world({2'000U, 2U, 0x217U}, coords);
    economy::AggregateEconomy system(world);
    auto saved = system.capture_persistent_state();
    saved.gpu_markets[0].component_inventory = 100.0;
    saved.gpu_markets[0].initialized = true;
    auto& manufacturer = saved.states[1].firms[
        static_cast<std::size_t>(economy::FirmIndustry::GpuManufacturing)];
    manufacturer.jobs_available = 100.0;
    manufacturer.jobs_filled = 100.0;
    saved.states[1].jobs_filled = 100.0;
    CHECK(system.restore_persistent_state(saved));
    (void)system.tick(0U, economy::EconomyMode::AllHotReference);
    const auto markets = system.gpu_markets();
    CHECK(markets[0].component_exports > 0.0);
    CHECK(near(markets[0].component_exports,
        markets[1].component_imports));
    CHECK(markets[1].gpu_output > 0.0);
    CHECK(system.validate_invariants());
}

void business_rooftop_storage_serves_only_business_outage() {
    using namespace metroplex;
    world::ChunkWorld world({1'000U, 1U, 0x193U});
    economy::AggregateEconomy system(world);
    auto saved = system.capture_persistent_state();
    economy::BuildingTenantState tenant{};
    tenant.building_id = 77U;
    tenant.floor_area[static_cast<std::size_t>(
        economy::FirmIndustry::Retail)] = 100.0;
    tenant.employment[static_cast<std::size_t>(
        economy::FirmIndustry::Retail)] = 10.0;
    tenant.revenue[static_cast<std::size_t>(
        economy::FirmIndustry::Retail)] = 1'000.0;
    saved.building_tenants.push_back(tenant);
    economy::PrivateUtilityAssetState asset{};
    asset.building_id = 77U;
    asset.kind = economy::PrivateUtilityKind::BusinessSolarStorage;
    asset.installed_capacity = 10.0;
    saved.private_utility_assets.push_back(asset);
    CHECK(system.restore_persistent_state(saved));
    std::vector<economy::ResidualServiceInput> inputs(world.chunks().size());
    const auto power = static_cast<std::size_t>(economy::EssentialService::Power);
    inputs.front().demand[power] = 20.0;
    inputs.front().business_power_demand = 10.0;
    inputs.front().household_income = 1'000.0;
    system.set_residual_service_inputs(inputs);
    std::vector<economy::InfrastructureServiceInput> infrastructure(1);
    infrastructure.front().power_service_ratio = 0.0;
    system.set_infrastructure_services(infrastructure);
    (void)system.tick(0U, economy::EconomyMode::AllHotReference);
    const auto& state = system.residual_services().front();
    CHECK(state.business_power_self_supplied > 0.0);
    CHECK(state.business_power_self_supplied <= 10.0);
    CHECK(near(state.business_power_self_supplied +
        state.business_power_unmet, 10.0));
    CHECK(state.unmet[power] >= 10.0);
    CHECK(system.validate_invariants());
}

void private_permits_reserve_finite_monthly_capacity() {
    using namespace metroplex;
    building::ParcelBuildingConfig config{};
    config.maximum_parcels_per_chunk = 2U;
    building::ParcelBuildingSystem parcels(1U, config);
    const building::ParcelFormationInput formation{1U, 1.0, 1U, 1.0,
        0.0, building::BuildingUse::Residential, 1.0};
    CHECK(parcels.rebuild_dirty(std::span{&formation, 1U}) == 1U);
    if (parcels.parcels().empty()) return;
    const auto parcel = parcels.parcels().front();
    const building::ParcelReference ref{parcel.id, parcel.generation};
    building::ParcelDevelopmentInput input{};
    parcels.set_private_construction_budget(2'400U, 0.0);
    CHECK(parcels.force_develop(ref, input, 2'401U).id == 0U);
    parcels.set_private_construction_budget(2'400U, 1'000'000.0);
    CHECK(parcels.force_develop(ref, input, 2'402U).id == 0U);
    parcels.set_private_construction_budget(4'800U, 1'000'000.0);
    const auto building = parcels.force_develop(ref, input, 4'801U);
    CHECK(building.id != 0U);
    CHECK(parcels.remaining_private_construction_budget() < 1'000'000.0);
}

void first_home_uses_one_bounded_external_contractor() {
    using namespace metroplex;
    building::ParcelBuildingConfig config{};
    config.maximum_parcels_per_chunk = 2U;
    building::ParcelBuildingSystem parcels(1U, config);
    const building::ParcelFormationInput formation{1U, 1.0, 1U, 1.0,
        0.0, building::BuildingUse::Residential, 1.0};
    CHECK(parcels.rebuild_dirty(std::span{&formation, 1U}) == 1U);
    CHECK(parcels.parcels().size() >= 2U);
    if (parcels.parcels().size() < 2U) return;
    const auto first = parcels.parcels()[0];
    const auto second = parcels.parcels()[1];
    building::ParcelDevelopmentInput input{};
    input.starter_bootstrap = true;
    input.external_bootstrap_capital_index = 1.0;
    input.external_bootstrap_import_index = 1.0;
    parcels.set_private_construction_budget(0U, 0.0);
    const auto built = parcels.force_develop(
        {first.id, first.generation}, input, 20U);
    CHECK(built.id == 1U);
    if (built.id == 0U) return;
    const auto* entity = parcels.find(built);
    CHECK(entity != nullptr && entity->external_bootstrap_financed);
    const auto cost = entity != nullptr ? entity->construction_cost : 0.0;
    CHECK(cost > 0.0);
    CHECK(cost <= config.maximum_frontage * config.usable_depth *
        0.55 * 2.0 * 1.25 + 1.0e-6);
    input.vacancy[0] = 1.0;
    for (std::uint64_t tick = 40U; tick <= 10'000U; tick += 20U)
        (void)parcels.tick(tick, std::span{&input, 1U}, true);
    CHECK(parcels.find(built) != nullptr &&
        parcels.find(built)->age_ticks == 499U);
    CHECK(parcels.find(built) != nullptr &&
        parcels.find(built)->lifecycle ==
            building::BuildingLifecycleState::Active);
    CHECK(parcels.find(built) != nullptr &&
        parcels.find(built)->condition > 0.95);
    CHECK(parcels.force_develop({second.id, second.generation},
        input, 10'020U).id == 0U);
    std::vector<std::uint8_t> encoded;
    CHECK(persistence::encode_building_state(
        parcels.capture_persistent_state(), encoded));
    building::ParcelBuildingPersistentState decoded{};
    CHECK(persistence::decode_building_state(encoded, decoded));
    building::ParcelBuildingSystem loaded(1U, config);
    CHECK(loaded.restore_persistent_state(decoded));
    CHECK(loaded.find(built) != nullptr &&
        loaded.find(built)->external_bootstrap_financed);
    CHECK(loaded.force_develop({second.id, second.generation},
        input, 10'040U).id == 0U);
    loaded.set_private_construction_budget(12'000U, 100.0);
    CHECK(near(loaded.remaining_private_construction_budget(), 100.0));
    encoded.clear();
    CHECK(persistence::encode_building_state(
        loaded.capture_persistent_state(), encoded));
    CHECK(persistence::decode_building_state(encoded, decoded));
    building::ParcelBuildingSystem resumed(1U, config);
    CHECK(resumed.restore_persistent_state(decoded));
    resumed.set_private_construction_budget(12'000U, 100.0);
    CHECK(near(resumed.remaining_private_construction_budget(), 100.0));
    input.starter_bootstrap = false;
    building::BuildingReference second_building{};
    for (std::uint64_t month = 6U; month <= 30U; ++month) {
        resumed.set_private_construction_budget(month * 2'400U, 100.0);
        second_building = resumed.force_develop(
            {second.id, second.generation}, input, month * 2'400U + 20U);
        if (second_building.id != 0U) break;
    }
    CHECK(second_building.id != 0U);
    if (second_building.id != 0U)
        CHECK(!resumed.find(second_building)->external_bootstrap_financed);

    world::ChunkWorld world({0U, 1U, 0xB0057U});
    economy::AggregateEconomy economy(world);
    economy.set_construction_market(cost, 0.0, 0.0);
    economy.set_external_bootstrap_construction(cost);
    (void)economy.tick(0U, economy::EconomyMode::AllHotReference);
    CHECK(near(economy.cycle_state().realized_external_bootstrap, cost));
    CHECK(near(economy.cycle_state().realized_private_construction, cost));
    CHECK(near(economy.cycle_state().imported_materials, cost));
    CHECK(near(economy.cycle_state().local_income_impulse, 0.0));
    economy.set_construction_market(cost, 0.0, 0.0);
    economy.set_external_bootstrap_construction(0.0);
    (void)economy.tick(2'400U, economy::EconomyMode::AllHotReference);
    CHECK(near(economy.cycle_state().realized_private_construction, 0.0));
    CHECK(economy.validate_invariants());
}


// Hiring must use scarce workers once, independent of excess vacancy count.
void physical_jobs_match_available_skills_once() {
    using namespace metroplex;
    world::ChunkWorld world({2'000U, 2U, 0x4C41424F52ULL});
    const auto hire = [&](double vacancies, double multiplier) {
        economy::AggregateEconomy system(world);
        std::array<economy::JobCapacityInput, 2> jobs{};
        for (std::size_t i=0; i<jobs.size(); ++i) {
            jobs[i].chunk=world.chunks()[i].coord();
            jobs[i].commercial=vacancies;
        }
        system.set_job_capacity_inputs(jobs);
        economy::EconomyShock shock{}; shock.employment_multiplier=multiplier;
        (void)system.tick(0U,economy::EconomyMode::AllHotReference,shock);
        CHECK(system.validate_invariants());
        double employed=0.0;
        for (const auto& chunk:system.chunks())
            for (const auto& sector:chunk.sectors) {
                CHECK(sector.employment<=sector.labor_supply+1e-9);
                employed+=sector.employment;
            }
        const auto& skill=system.skill_labor_market();
        const double supply=std::accumulate(skill.supply.begin(),skill.supply.end(),0.0);
        const double matched=std::accumulate(skill.filled.begin(),skill.filled.end(),0.0);
        CHECK(employed<=supply+1e-6);
        if (vacancies>=10'000.0 && multiplier==1.0) {
            CHECK(near(matched,supply));
            CHECK(near(employed,matched));
        }
        if (multiplier==0.0) CHECK(near(employed,0.0));
        economy::AggregateEconomy restored(world);
        CHECK(restored.restore_persistent_state(system.capture_persistent_state()));
        CHECK(restored.state_hash()==system.state_hash());
        return employed;
    };
    const double scarce=hire(10'000.0,1.0);
    const double more=hire(20'000.0,1.0);
    CHECK(scarce>0.0);
    CHECK(near(more,scarce));
    // A fractional physical job is fractional once, not capacity squared.
    const double one=hire(1.0,1.0);
    const double half=hire(0.5,1.0);
    CHECK(near(half,one*0.5));
    CHECK(near(hire(1.0,0.1),one*0.1));
    CHECK(near(hire(1.0,0.0),0.0));
    CHECK(near(hire(0.0,1.0),0.0));

    // Different sectors/chunks compete for the same finite skill supplies.
    economy::AggregateEconomy mixed(world);
    std::array<economy::JobCapacityInput,2> jobs{};
    jobs[0].chunk=world.chunks()[0].coord(); jobs[0].industrial=20'000.0;
    jobs[1].chunk=world.chunks()[1].coord(); jobs[1].office=20'000.0;
    mixed.set_job_capacity_inputs(jobs);
    (void)mixed.tick(0U,economy::EconomyMode::AllHotReference);
    const auto& skills=mixed.skill_labor_market();
    for (std::size_t i=0;i<skills.supply.size();++i) {
        CHECK(skills.filled[i]<=skills.supply[i]+1e-9);
        CHECK(near(skills.required[i],skills.filled[i]+skills.shortage[i]));
    }
    double hired=0.0;
    for(const auto& chunk:mixed.chunks())for(const auto& sector:chunk.sectors)hired+=sector.employment;
    CHECK(near(hired,std::accumulate(skills.filled.begin(),skills.filled.end(),0.0)));
    CHECK(mixed.validate_invariants());

    // A tiny population cannot fill an office with skills it does not have.
    world::ChunkWorld sparse({3U,1U,0x4C41424F52ULL});
    economy::AggregateEconomy limited(sparse);
    const std::array<economy::JobCapacityInput,1> office{{{sparse.chunks()[0].coord(),0.0,0.0,100.0}}};
    limited.set_job_capacity_inputs(office);
    (void)limited.tick(0U,economy::EconomyMode::AllHotReference);
    const auto& small=limited.skill_labor_market();
    CHECK(std::any_of(small.supply.begin(),small.supply.end(),[](double n){return n==0.0;}));
    CHECK(limited.totals().employment<100.0);
    CHECK(limited.totals().employment<=std::accumulate(small.supply.begin(),small.supply.end(),0.0)+1e-9);
    CHECK(limited.validate_invariants());
}

} // namespace

int main() {
    physical_jobs_match_available_skills_once();
    bounded_cycle_and_public_procurement();
    monthly_finance_units_and_bounded_credit();
    default_restructure_and_recovery();
    citizen_policy_preview_uses_current_people_and_real_costs();
    frozen_construction_preserves_paid_repair_path();
    edit_replay_moves_only_the_edit_cash();
    edit_replay_preserves_tax_only_changes();
    residual_conservation_and_private_costs();
    bottled_water_cannot_replace_nonpotable_supply();
    private_services_follow_income_class_budgets();
    household_equipment_needs_cash_goods_labor_and_time();
    installed_household_supply_reduces_final_unmet();
    informal_waste_disposal_has_pollution_cost();
    industries_supply_chain_and_statistics();
    profitable_mixed_buildings_host_multiple_industries();
    skill_supply_changes_actual_hiring();
    mixed_tenants_convert_without_rebuilding();
    auto_zoning_hysteresis_and_restore();
    gpu_price_investment_and_glut_are_resource_bounded();
    infrastructure_announcement_completion_and_cancellation_move_prices();
    municipal_land_sale_requires_a_purchased_vacant_parcel();
    private_utility_equipment_requires_tenant_credit_goods_labor_and_time();
    wells_and_sprinklers_use_real_sources_and_fire_gap();
    industry_water_and_waste_are_allocated_from_measured_capacity();
    adjacent_gpu_clusters_trade_existing_component_inventory();
    business_rooftop_storage_serves_only_business_outage();
    private_permits_reserve_finite_monthly_capacity();
    first_home_uses_one_bounded_external_contractor();
    if (failures != 0) std::cerr << failures << " economy extension checks failed\n";
    return failures == 0 ? 0 : 1;
}

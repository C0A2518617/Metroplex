#include "engine/finance/municipal_finance.h"
#include "engine/finance/local_allocation.h"
#include "engine/ui/player_ui.h"
#include "engine/economy/flow_units.h"
#include "finance_save_codec.inc"
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

using namespace metroplex;
namespace {
void require(bool condition,const char* message) { if(!condition) throw std::runtime_error(message); }
void near(double actual,double expected,const char* message) {
    if(std::abs(actual-expected)>=1e-6)throw std::runtime_error(std::string(message)+
        ": actual="+std::to_string(actual)+" expected="+std::to_string(expected));
}
struct Fixture {
    world::ChunkWorld world;
    economy::AggregateEconomy economy;
    land_use::ResidentialHousingSystem housing;
    land_use::GeneralizedLandUseSystem land;
    civic::CivicServiceSystem civic;
    transport::RoadNetworkSource roads;
    explicit Fixture(std::uint64_t population=0U):world({population,1U,0xF15CA1U}),economy(world),housing(world),
        land(world,housing,economy),civic(world,economy,housing,land) {}
    void post(finance::MunicipalFinanceSystem& city,std::uint64_t tick) {
        require(city.tick(tick,world,economy,housing,land,civic,roads).updated,"posting failed");
        require(city.validate_invariants(),"finance invariants");
        const auto& flow=city.previous_cash_flow();
        double transactions=0.0;for(const auto& t:flow.transactions)transactions+=t.amount;
        near(flow.closing_cash,flow.opening_cash+flow.recurring_revenue-flow.operating_expenditure-flow.debt_service+transactions,"cash ledger must reconcile");
    }
};
finance::MunicipalFinanceConfig config(double cash=50.0,double debt=100.0,double other=20.0) {
    finance::MunicipalFinanceConfig c{};
    // Isolate arrears from grant revenue in these legacy fixtures.
    c.local_allocation_enabled=false;
    c.accounting_period_ticks=1U;c.policy_period_ticks=1U;c.initial_cash=cash;c.initial_debt=debt;c.initial_reserve=0.0;
    c.reserve_target=0.0;c.maximum_borrowing_per_period=0.0;c.base_interest_rate=0.12;
    c.tax_rates={0.0,0.0,0.0,0.0};c.income_tax_rate=0.0;c.sales_tax_rate=0.0;
    c.utility_cost_per_chunk=0.0;c.utility_cost_per_person=0.0;c.other_operating_cost=other;
    return c;
}
void mature_next(finance::MunicipalFinanceSystem& city) {
    auto s=city.capture_persistent_state();s.bonds.front().maturity_fiscal_period=1U;
    require(city.restore_persistent_state(s),"prepare maturity");
}
std::unique_ptr<finance::MunicipalFinanceSystem> roundtrip(const finance::MunicipalFinanceSystem& city) {
    // Real, unchanged finance section codec, extracted byte-for-byte; not a full city-file replay.
    finance_test_codec::Writer writer;finance_test_codec::write_municipal_finance(writer,city.capture_persistent_state());
    finance_test_codec::Reader reader(writer.bytes);finance::MunicipalFinancePersistentState state;
    require(finance_test_codec::read_municipal_finance(reader,state,11U)&&reader.remaining()==0U,"finance save codec");
    auto resumed=std::make_unique<finance::MunicipalFinanceSystem>(1U);
    require(resumed->restore_persistent_state(state),"restore decoded finance");
    near(resumed->outstanding_debt(),city.outstanding_debt(),"saved principal");
    near(resumed->metrics().unfunded_expenditure,city.metrics().unfunded_expenditure,"saved arrears");
    require(resumed->tax_rates()==city.tax_rates(),"saved rates must not be overwritten");
    require(resumed->household_support_per_resident()==city.household_support_per_resident(),"saved support target");
    require(resumed->effective_household_support_per_resident()==city.effective_household_support_per_resident(),"saved effective support");
    return resumed;
}
void partial_and_continuation() {
    Fixture f;finance::MunicipalFinanceSystem city(1U,config());mature_next(city);f.post(city,0U);
    near(city.outstanding_debt(),71.0,"unpaid principal must remain on bond");
    near(city.metrics().unfunded_expenditure,71.0,"first unpaid total");
    near(city.expenditure().interest,1.0,"first interest");
    near(city.previous_cash_flow().debt_service,30.0,"actual coupon and principal paid");
    auto resumed=roundtrip(city);f.post(city,1U);f.post(*resumed,1U);
    near(city.expenditure().operating_total,20.0,"overdue principal must not be Other");
    near(city.expenditure().interest,0.71,"interest continues on unpaid principal");
    near(city.metrics().unfunded_expenditure,91.71,"second total arrears");
    near(resumed->metrics().unfunded_expenditure,city.metrics().unfunded_expenditure,"same result after load");
    city.set_rail_cash_flow(120.0,0.0);resumed->set_rail_cash_flow(120.0,0.0);
    f.post(city,2U);f.post(*resumed,2U);
    near(city.outstanding_debt(),0.0,"funded maturity redeemed");
    near(city.cash_balance(),7.58,"all old and current obligations paid exactly once");
    near(city.cash_balance(),resumed->cash_balance(),"continuation cash after save/load");
    near(city.metrics().unfunded_expenditure,0.0,"arrears cleared");
}
void no_cash_and_manual_settlement() {
    Fixture f;finance::MunicipalFinanceSystem city(1U,config(0.0));mature_next(city);f.post(city,0U);
    near(city.outstanding_debt(),100.0,"no-cash maturity must retain whole bond");
    near(city.metrics().unfunded_expenditure,121.0,"principal plus interest plus operations");
    auto original=city.capture_persistent_state();
    for(const bool specific:{false,true}) {
        auto s=original;s.cash_balance=50.0;s.current_cash_flow.opening_cash=50.0;s.current_cash_flow.closing_cash=50.0;
        finance::MunicipalFinanceSystem manual(1U);require(manual.restore_persistent_state(s),"manual funding fixture");
        require(specific?manual.redeem_bond(1U,20.0):manual.repay(20.0),"manual overdue repayment");
        near(manual.metrics().unfunded_expenditure,101.0,"manual principal clears arrears once");
        auto loaded=roundtrip(manual);f.post(*loaded,1U);
        near(loaded->expenditure().operating_total,41.0,"only non-principal arrears carried after manual payment");
    }
    finance::MunicipalFinanceSystem refi(1U);require(refi.restore_persistent_state(original),"refi restore");
    require(refi.refinance_bond(1U,20U),"existing refinance policy");
    near(refi.metrics().unfunded_expenditure,21.0,"rescheduled principal stays solely on bond");
    f.post(refi,1U);near(refi.expenditure().operating_total,41.0,"refinance cannot duplicate principal into Other");
    finance::MunicipalFinanceSystem restructured(1U);require(restructured.restore_persistent_state(original),"restructure restore");
    require(restructured.restructure_debt(0.2,5U,0.0),"restructure overdue loan");
    near(restructured.metrics().unfunded_expenditure,21.0,"restructured principal leaves current arrears");
    near(restructured.outstanding_debt(),80.0,"haircut applies once");
}
void no_phantom_credit_room() {
    Fixture f;auto c=config(0.0,100.0,0.0);c.maximum_borrowing_per_period=1e6;c.debt_ceiling_revenue_ratio=0.5;
    finance::MunicipalFinanceSystem city(1U,c);mature_next(city);city.set_rail_cash_flow(10.0,0.0);f.post(city,0U);
    near(city.metrics().new_borrowing,0.0,"unpaid redemption must not create credit room");
    near(city.outstanding_debt(),91.0,"only nine funded principal paid");
}
void funded_reserve_and_borrowing() {
    Fixture f;
    auto reserve_config=config();reserve_config.initial_reserve=100.0;
    finance::MunicipalFinanceSystem reserve_city(1U,reserve_config);mature_next(reserve_city);f.post(reserve_city,0U);
    near(reserve_city.outstanding_debt(),0.0,"reserve-funded maturity retired");
    near(reserve_city.reserve_balance(),29.0,"reserve supplies only the actual funding gap");
    near(reserve_city.metrics().unfunded_expenditure,0.0,"reserve funded all obligations");
    auto debt_config=config(0.0,100.0,0.0);debt_config.maximum_borrowing_per_period=1000.0;
    debt_config.debt_service_revenue_ratio=1.0;
    finance::MunicipalFinanceSystem debt_city(1U,debt_config);mature_next(debt_city);
    debt_city.set_rail_cash_flow(10.0,0.0);f.post(debt_city,0U);
    near(debt_city.metrics().new_borrowing,91.0,"automatic borrowing covers actual funding gap");
    near(debt_city.outstanding_debt(),91.0,"funded original maturity replaced by actual new debt");
    near(debt_city.metrics().unfunded_expenditure,0.0,"borrowed funds pay obligations once");
    auto interest_config=config(0.0,100.0,0.0);
    finance::MunicipalFinanceSystem interest_city(1U,interest_config);
    interest_city.set_rail_cash_flow(0.5,0.0);f.post(interest_city,0U);
    near(interest_city.expenditure().principal_repayment,0.0,"voluntary amortization requires surplus after coupon");
    near(interest_city.outstanding_debt(),100.0,"coupon shortfall cannot retire nonmature principal");
    near(interest_city.metrics().unfunded_expenditure,0.5,"unpaid coupon remains an obligation");
}
void support_transition_and_saved_rates() {
    Fixture f(1000U);finance::MunicipalFinanceSystem city(1U,config(1e6,0.0,0.0));f.post(city,0U);
    require(city.set_tax_rate(finance::RevenueCategory::ResidentialProperty,0.037),"saved nondefault rate");
    for(unsigned tier=0;tier<3;++tier)require(city.set_household_support(static_cast<finance::IncomeTier>(tier),100.0),"support target");
    near(city.preview_citizen_policy({0,0,0},{100,100,100}).household_support_expense,100000.0,"full target preview");
    f.post(city,1U);near(city.citizen_policy().household_support_expense,50000.0,"first support half");
    auto resumed=roundtrip(city);f.post(city,2U);f.post(*resumed,2U);
    near(city.citizen_policy().household_support_expense,75000.0,"second support half");
    near(city.cash_balance(),resumed->cash_balance(),"support continuation after codec load");
    for(unsigned tier=0;tier<3;++tier)require(city.set_household_support(static_cast<finance::IncomeTier>(tier),0.0),"support cancellation target");
    f.post(city,3U);near(city.citizen_policy().household_support_expense,37500.0,"zero target still follows existing lag policy");
    near(economy::monthly_from_hourly(10.0),7200.0,"rail monthly unit");
}
}
void infinite_funds_never_decline() {
    // Unaffordable by any ordinary city: cost and upkeep far exceed starting cash.
    Fixture fixture(1000U);
    auto cfg=config(10.0,0.0,5'000.0);
    finance::MunicipalFinanceSystem normal(1U,cfg);
    require(!normal.record_capital_expenditure(1'000.0,"too expensive"),"ordinary city cannot overspend");
    cfg.initial_cash=finance::MunicipalFinanceSystem::infinite_cash_level;
    finance::MunicipalFinanceSystem city(1U,cfg);
    city.set_infinite_funds(true);
    const auto level=finance::MunicipalFinanceSystem::infinite_cash_level;
    require(city.record_capital_expenditure(level/2.0,"huge build"),"infinite funds pay any construction");
    near(city.cash_balance(),level,"construction does not reduce cash");
    // Posting tops cash back up outside the ledger, so skip Fixture::post's reconciliation here.
    for(std::uint64_t tick=1U;tick<=24U;++tick) {
        require(city.tick(tick,fixture.world,fixture.economy,fixture.housing,fixture.land,fixture.civic,fixture.roads).updated,"posting failed");
        require(city.validate_invariants(),"finance invariants");
    }
    require(city.cash_balance()>=level-1e-6,"upkeep and deficits do not reduce cash");
    require(city.outstanding_debt()<=1e-9,"no borrowing is needed");
    // A restored runtime keeps the high balance; the switch itself is runtime-only.
    auto state=city.capture_persistent_state();
    finance::MunicipalFinanceSystem resumed(1U);
    require(resumed.restore_persistent_state(state),"restore");
    resumed.set_infinite_funds(true);
    require(resumed.record_capital_expenditure(level/4.0,"after load")&&resumed.cash_balance()>=level-1e-6,"still infinite after load");
}
void local_allocation_monthly_posting() {
    finance::MunicipalFinanceSystem defaults(1U);
    require(defaults.local_allocation_enabled() && defaults.capital_subsidy_enabled(), "new game defaults on");
    Fixture off_fixture(1U), on_fixture(1U);
    auto cfg = config(1000.0, 0.0, 100.0);
    finance::MunicipalFinanceSystem off(1U, cfg), on(1U, cfg);
    require(!off.local_allocation_enabled(), "grant fixture defaults off");
    on.set_local_allocation_enabled(true);
    off_fixture.post(off, 0U); on_fixture.post(on, 0U);
    finance::LocalAllocationInput input{};
    input.population = static_cast<double>(on_fixture.world.total_population());
    input.tax_bases = on.tax_bases();
    const auto expected = finance::calculate_local_allocation(input);
    require(expected.allocation > 0.0, "fixture needs a positive grant");
    const auto& measured = on.local_allocation_metrics();
    near(measured.local_allocation_amount, expected.allocation, "grant amount");
    near(measured.local_allocation_standard_expenditure, expected.standard_expenditure.total, "standard expenditure");
    near(measured.local_allocation_standard_revenue_counted, expected.standard_revenue_counted, "counted standard revenue");
    near(off.local_allocation_metrics().local_allocation_amount, 0.0, "disabled grant");
    const auto other = static_cast<std::size_t>(finance::RevenueCategory::Other);
    const auto grant = static_cast<std::size_t>(finance::RevenueCategory::LocalAllocationTax);
    near(off.revenue().categories[grant], 0.0, "disabled grant category");
    near(on.revenue().categories[grant], expected.allocation, "grant category receives grant once");
    near(on.revenue().categories[other], off.revenue().categories[other], "other excludes grant");
    near(on.revenue().total - off.revenue().total, expected.allocation, "total revenue receives grant once");
    near(on.metrics().operating_balance - off.metrics().operating_balance, expected.allocation, "operating balance");
    near(on.metrics().total_balance - off.metrics().total_balance, expected.allocation, "total balance");
    near(on.cash_balance() - off.cash_balance(), expected.allocation, "cash receives grant once");
    require(on.capture_persistent_state().credit.score > off.capture_persistent_state().credit.score, "grant flows into credit");
    Fixture holdings_fixture(1U);
    require(holdings_fixture.civic.create_facility(civic::CivicServiceType::Fire, {0, 0}, 1.0) != 0U, "holdings facility");
    finance::MunicipalFinanceSystem holdings_city(1U, cfg);
    holdings_city.set_local_allocation_enabled(true);
    holdings_city.set_local_allocation_mode(finance::StandardNeedMode::Holdings);
    holdings_fixture.post(holdings_city, 0U);
    finance::LocalAllocationInput holdings_input{};
    holdings_input.population = static_cast<double>(holdings_fixture.world.total_population());
    holdings_input.tax_bases = holdings_city.tax_bases();
    holdings_input.civic_capacity[static_cast<std::size_t>(civic::CivicServiceType::Fire)] = 1.0;
    holdings_input.developed_chunk_count = 1.0;
    finance::LocalAllocationConfig holdings_config{};
    holdings_config.standard_need_mode = finance::StandardNeedMode::Holdings;
    const auto holdings_expected = finance::calculate_local_allocation(holdings_input, holdings_config);
    near(holdings_city.local_allocation_metrics().local_allocation_amount, holdings_expected.allocation, "holdings monthly grant");
    near(holdings_city.local_allocation_metrics().local_allocation_standard_expenditure,
        holdings_expected.standard_expenditure.total, "holdings monthly expenditure");
    require(holdings_city.restore_persistent_state(holdings_city.capture_persistent_state()), "restore holdings");
    require(holdings_city.local_allocation_mode() == finance::StandardNeedMode::Population, "restore resets grant mode");
    auto off_resumed = roundtrip(off);
    require(!off_resumed->local_allocation_enabled(), "decoded disabled grant persists");
    auto resumed = roundtrip(on);
    require(resumed->local_allocation_enabled(), "decoded grant switch persists");
    near(resumed->revenue().categories[grant], expected.allocation, "decoded grant category persists");
    near(resumed->local_allocation_metrics().local_allocation_amount, 0.0, "decoded grant metrics reset");
    require(on.restore_persistent_state(on.capture_persistent_state()), "restore runtime state");
    require(on.local_allocation_enabled(), "restore keeps grant switch");
    on.set_local_allocation_enabled(false);
    on_fixture.post(on, 1U); off_fixture.post(off, 1U);
    near(on.local_allocation_metrics().local_allocation_amount, 0.0, "disabled next month");
    near(on.revenue().categories[other], off.revenue().categories[other], "no grant after disabling");
}
void facility_capital_subsidy_accounting() {
    using ui::UtilityFacilityKind;
    constexpr UtilityFacilityKind kinds[]{UtilityFacilityKind::SewagePlant,
        UtilityFacilityKind::WaterPlant, UtilityFacilityKind::OilPowerPlant};
    constexpr double rates[]{0.5, 1.0 / 3.0, 0.0};
    constexpr double actual_cost = 6000.0; // Already includes construction multipliers.
    for (std::size_t i = 0; i < 3; ++i) {
        near(ui::facility_capital_subsidy_rate(kinds[i]), rates[i], "facility subsidy rate");
        for (bool enabled : {false, true}) {
            finance::MunicipalFinanceSystem city(1U, config(10000.0, 0.0, 0.0));
            require(city.capital_subsidy_enabled(), "capital subsidy defaults on");
            city.set_capital_subsidy_enabled(enabled);
            const double subsidy = enabled ? actual_cost * ui::facility_capital_subsidy_rate(kinds[i]) : 0.0;
            const double city_cost = actual_cost - subsidy;
            require(city.record_capital_expenditure(city_cost, "facility"), "facility expense");
            city.record_facility_subsidy(subsidy);
            near(city.cash_balance(), 10000.0 - city_cost, "facility cash");
            near(city.pending_capital_expenditure(), city_cost, "facility capital expense");
            near(city.current_cash_flow().capital_expenditure, city_cost, "facility cash ledger");
            near(city.facility_subsidy_metrics().facility_subsidy, subsidy, "latest subsidy");
            near(city.facility_subsidy_metrics().facility_subsidy_total, subsidy, "total subsidy");
            auto saved = city.capture_persistent_state();
            require(city.restore_persistent_state_preserving_capital_subsidy(saved), "history restore");
            require(city.capital_subsidy_enabled() == enabled, "history keeps switch");
            near(city.facility_subsidy_metrics().facility_subsidy_total, subsidy, "history keeps subsidy");
            require(city.restore_persistent_state(saved), "save restore");
            require(city.capital_subsidy_enabled() == enabled, "save restore keeps switch");
            auto decoded = roundtrip(city);
            require(decoded->capital_subsidy_enabled() == enabled, "codec keeps subsidy switch");
            near(city.facility_subsidy_metrics().facility_subsidy_total, 0.0, "save restore resets subsidy");
        }
    }
    finance::MunicipalFinanceSystem limited(1U, config(4000.0, 0.0, 0.0));
    limited.set_capital_subsidy_enabled(true);
    require(!limited.record_capital_expenditure(actual_cost, "full expense"), "full cost unaffordable");
    near(limited.facility_subsidy_metrics().facility_subsidy_total, 0.0, "failed expense has no subsidy");
    const double subsidy = actual_cost * ui::facility_capital_subsidy_rate(UtilityFacilityKind::SewagePlant);
    require(limited.record_capital_expenditure(actual_cost - subsidy, "facility"), "city share affordable");
    limited.record_facility_subsidy(subsidy);
    near(limited.cash_balance(), 1000.0, "limited cash after facility");
    near(limited.facility_subsidy_metrics().facility_subsidy_total, subsidy, "successful subsidy");
}
int main() {
    try {facility_capital_subsidy_accounting();local_allocation_monthly_posting();infinite_funds_never_decline();partial_and_continuation();no_cash_and_manual_settlement();no_phantom_credit_room();funded_reserve_and_borrowing();support_transition_and_saved_rates();
        std::cout<<"Finance arrears, maturity, manual settlement, finance-section save/load, support lag and cash conservation PASS\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}

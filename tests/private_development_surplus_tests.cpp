#include "engine/economy/aggregate_economy.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace metroplex;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
bool close(double actual, double expected) { return std::abs(actual - expected) < 1.0e-9; }
constexpr auto retail = static_cast<std::size_t>(economy::FirmIndustry::Retail);
constexpr std::array<std::uint64_t, 1> a{11U}, b{22U};
constexpr std::array<std::uint64_t, 2> both{11U,22U};

void install_tenants(economy::AggregateEconomy& system) {
    auto& chunk = system.chunks()[0];
    chunk.firms[retail].industry = economy::FirmIndustry::Retail;
    chunk.firms[retail].sector = economy::FirmSector::Commercial;
    chunk.firms[retail].jobs_available = chunk.firms[retail].jobs_filled = 10.0;
    chunk.firms[retail].revenue = 100.0;
    chunk.firms[retail].operating_cost = 20.0;
    const std::array inputs{
        economy::BuildingTenantInput{11U,0U,160.0,{0,1,0,0,0}},
        economy::BuildingTenantInput{22U,0U,160.0,{0,1,0,0,0}},
        economy::BuildingTenantInput{33U,0U,96.0,{1,0,0,0,0}}
    };
    system.reconcile_building_tenants(inputs);
}
void expect_restore(economy::AggregateEconomy& system,
    const economy::AggregateEconomyPersistentState& state) {
    std::string error;
    require(system.restore_persistent_state(state, &error), error.c_str());
}
void housing_rent() {
    world::ChunkWorld world({1U,1U,0x52454E5453484152ULL});
    economy::AggregateEconomy system(world);
    auto& cohorts = system.chunks()[0].household_cohorts;
    for (auto& cohort : cohorts) cohort.wage_income = cohort.housing_cost_burden = 0.0;
    cohorts[0].wage_income = 100.0; cohorts[0].housing_cost_burden = 0.30;
    cohorts[1].wage_income = 200.0; cohorts[1].housing_cost_burden = 0.10;
    const std::array<std::uint64_t,1> homes{10U};
    const std::array<double,1> half{5.0}, none{0.0}, stale{50.0};
    require(close(system.private_development_housing_rent(half,homes),25.0), "owner of half the homes receives half the rent");
    require(system.private_development_housing_rent(none,homes)==0.0, "no owned homes, no rent");
    require(close(system.private_development_housing_rent(stale,homes),50.0), "rent cannot exceed what households pay");
    require(system.private_development_housing_rent(half,std::array<std::uint64_t,1>{0U})==0.0, "no completed homes, no rent");
}
void tests() {
    housing_rent();
    world::ChunkWorld world({1U,1U,0x5052495643415348ULL});
    economy::AggregateEconomy system(world);
    install_tenants(system);
    require(close(system.private_development_operating_surplus(a),40.0), "one owner receives half of net80, not gross100");
    require(close(system.private_development_operating_surplus(b),40.0), "other owner cannot receive first owner's share");
    require(close(system.private_development_operating_surplus(both),80.0), "combined same-owner portfolio limited to source net80");
    const std::array<std::uint64_t,4> duplicates{22U,11U,11U,22U};
    require(close(system.private_development_operating_surplus(duplicates),80.0), "duplicate/order IDs cannot multiply receipts");
    const std::array<std::uint64_t,3> unowned{0U,33U,999U};
    require(system.private_development_operating_surplus(unowned)==0.0, "residential/missing/unregistered owner has no business cash");
    require(system.private_development_operating_surplus({})==0.0, "empty ownership cannot spend city surplus");
    auto& firm = system.chunks()[0].firms[retail];
    firm.jobs_filled = 5.0; // Two stale tenant snapshots still each hold five jobs.
    require(close(system.private_development_operating_surplus(a)+system.private_development_operating_surplus(b),80.0), "all-owner share<=1 across separate stale queries");
    firm.jobs_filled = 20.0;
    require(close(system.private_development_operating_surplus(both),40.0), "new unassigned industry jobs cannot enrich old tenants");
    firm.jobs_filled = 10.0;
    firm.operating_cost = 130.0;
    require(system.private_development_operating_surplus(both)==0.0, "operating loss cannot service construction debt");
    firm.operating_cost = 20.0;
    // Net losses of another industry owned by the same portfolio must offset
    // its gains, rather than independently clamping each industry to a profit.
    auto& loss = system.chunks()[0].firms[static_cast<std::size_t>(economy::FirmIndustry::Office)];
    loss.sector=economy::FirmSector::Office;
    loss.jobs_available=loss.jobs_filled=4.0; loss.revenue=10.0; loss.operating_cost=30.0;
    const std::array mixed{
        economy::BuildingTenantInput{11U,0U,236.0,{0,160.0/236.0,0,0,76.0/236.0}},
        economy::BuildingTenantInput{22U,0U,236.0,{0,160.0/236.0,0,0,76.0/236.0}}
    };
    system.reconcile_building_tenants(mixed);
    require(close(system.private_development_operating_surplus(both),60.0), "same-owner industry loss20 offsets profitable80");
    loss.jobs_available=loss.jobs_filled=loss.revenue=loss.operating_cost=0.0;
    install_tenants(system);
    const auto baseline = system.capture_persistent_state();
    const auto before = system.state_hash();
    require(close(system.private_development_operating_surplus(a),40.0), "pure read yields same result");
    require(system.state_hash()==before, "calculator never debits or mutates authoritative state");

    auto utility = baseline;
    economy::PrivateUtilityAssetState asset{};
    asset.building_id=11U; asset.chunk_index=0U;
    asset.last_capex=20.0; asset.last_maintenance=5.0; asset.capital_debt=190.0;
    utility.private_utility_assets.push_back(asset);
    expect_restore(system, utility);
    require(close(system.private_development_operating_surplus(a),5.0), "capex20+maintenance5+repayment upper10 cannot be reused from owner40");
    require(close(system.private_development_operating_surplus(b),40.0), "other building's utility spending not charged to owner B");
    require(close(system.private_development_operating_surplus(both),45.0), "portfolio source80 minus existing same-owner spending upper35");
    auto clone = system.capture_persistent_state();
    economy::AggregateEconomy restored(world); expect_restore(restored, clone);
    require(close(restored.private_development_operating_surplus(both),45.0), "existing state restore does not reset outstanding utility deductions");

    auto gpu = baseline;
    gpu.gpu_markets[0].investment_spending=30.0;
    expect_restore(system,gpu);
    require(close(system.private_development_operating_surplus(a),10.0), "unattributed GPU investment conservatively withheld, not reusable");
    require(close(system.private_development_operating_surplus(both),50.0), "GPU chunk expenditure counted once for combined portfolio");
    expect_restore(system,baseline);
    system.chunks()[0].firms[retail].revenue = std::numeric_limits<double>::quiet_NaN();
    require(system.private_development_operating_surplus(a)==0.0, "nonfinite source cannot mint cash");

    // A closing month's equipment spends OLD firm flows before tick recalculates
    // new flows. A zero-employment shock makes these two sources deliberately
    // different; reading the calculator after tick would lose the old receipt.
    auto monthly = baseline;
    monthly.cycle.initialized = true;
    monthly.cycle.last_period_tick = 0U;
    economy::PrivateUtilityAssetState solar{};
    solar.building_id = 11U; solar.chunk_index = 0U;
    solar.kind = economy::PrivateUtilityKind::BusinessSolarStorage;
    solar.installed_capacity = 10.0; solar.capital_debt = 190.0;
    monthly.private_utility_assets.push_back(solar);
    expect_restore(system, monthly);
    economy::EconomyShock stop_work{};
    stop_work.employment_multiplier = 0.0;
    double closing_surplus = -1.0;
    (void)system.tick(2'400U, economy::EconomyMode::AllHotReference,
        stop_work, a, &closing_surplus);
    const auto closed = system.capture_persistent_state();
    double committed = 0.0;
    for (const auto& item : closed.private_utility_assets)
        if (item.building_id == 11U)
            committed += item.last_capex + item.last_maintenance + item.capital_debt / 19.0;
    committed += closed.gpu_markets[0].investment_spending;
    require(committed > 0.0 && committed < 40.0,
        "closing fixture incurs actual bounded equipment maintenance and repayment");
    require(close(closing_surplus, 40.0 - committed),
        "old owner net40 is settled after actual same-period equipment commitments");
    require(!close(system.private_development_operating_surplus(a), closing_surplus),
        "new post-tick firm flows must differ: moving settlement after tick is a negative case");
    double repeated = -1.0;
    (void)system.tick(2'400U, economy::EconomyMode::AllHotReference,
        stop_work, a, &repeated);
    require(repeated == 0.0, "replayed completed month resets output and never earns twice");
    repeated = -1.0;
    (void)system.tick(2'401U, economy::EconomyMode::AllHotReference,
        stop_work, a, &repeated);
    require(repeated == 0.0, "ordinary nonclosing tick resets stale output");
    // A restored closed period must not become a fresh cash source either.
    expect_restore(system, closed);
    repeated = -1.0;
    (void)system.tick(2'400U, economy::EconomyMode::AllHotReference,
        stop_work, a, &repeated);
    require(repeated == 0.0, "save/load preserves completed cycle receipt boundary");
    expect_restore(system, baseline);
    repeated = -1.0;
    (void)system.tick(0U, economy::EconomyMode::AllHotReference,
        stop_work, a, &repeated);
    require(repeated == 0.0, "initial cycle establishes baseline without a free closing-month receipt");

    // Independent bound from the existing 5%-repayment then new-borrowing rule.
    for (double debt : {0.0,20.0,100.0,1000.0})
    for (double cash : {0.0,1.0,30.0,1000.0})
    for (double new_borrowing : {0.0,5.0,200.0}) {
        const double repaid = std::min(cash,debt*0.05);
        const double ending = debt-repaid+new_borrowing;
        require(repaid<=ending/19.0+1.0e-9,"end-debt/19 bounds every existing utility cash repayment");
    }
}
}
int main() {
    try { tests(); std::cout << "Private owner operating surplus conservation and expense exclusion PASS\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}

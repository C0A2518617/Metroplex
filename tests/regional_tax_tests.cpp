#include "engine/finance/municipal_finance.h"
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace metroplex;
namespace {
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
bool near(double a,double b) { return std::abs(a-b) < 1.e-8; }
finance::MunicipalFinanceConfig config() {
    finance::MunicipalFinanceConfig value;
    value.accounting_period_ticks=1; value.policy_period_ticks=1; value.policy_response_rate=1;
    value.burden_smoothing=1; value.initial_cash=1000000; value.initial_reserve=0;
    value.reserve_target=0; value.maximum_borrowing_per_period=0;
    return value;
}
struct Fixture {
    world::ChunkWorld world{{2000,2,0x123456}};
    economy::AggregateEconomy economy{world};
    land_use::ResidentialHousingSystem housing{world};
    land_use::GeneralizedLandUseSystem land{world,housing,economy};
    civic::CivicServiceSystem civic{world,economy,housing,land};
    transport::RoadNetworkSource roads;
    finance::MunicipalFinanceSystem city{2,config()};
    Fixture() {
        for (std::size_t i=0; i<2; ++i) {
            housing.chunks()[i].occupied_units=100; housing.chunks()[i].housing_price_index=1; housing.chunks()[i].rent_index=1;
            auto& state=land.chunks()[i];
            for (auto* use : {&state.commercial,&state.industrial,&state.office}) {
                use->occupied_space=100; use->rent_index=1; use->realized_employment=50;
            }
            economy.chunks()[i].household_income=10000; economy.chunks()[i].household_demand=5000;
            economy.chunks()[i].sectors[static_cast<std::size_t>(economy::Sector::Services)].sales=3000;
        }
    }
    void post(std::uint64_t tick) {
        require(city.tick(tick,world,economy,housing,land,civic,roads).updated,"regional finance posting skipped");
        require(city.validate_invariants(),"regional finance broke invariants");
    }
};
}
int main() try {
    Fixture baseline,zero,local;
    const std::array<std::array<double,3>,2> offsets{{{0,0,0},{.01,.006,.004}}};
    const std::array<std::array<double,3>,2> zeros{};
    require(zero.city.set_regional_tax_deltas(zeros),"zero offset rejected");
    require(local.city.set_regional_tax_deltas(offsets),"regional tax offsets rejected");
    baseline.post(0); zero.post(0); local.post(0);
    require(baseline.city.revenue().categories == zero.city.revenue().categories &&
        baseline.city.state_hash() == zero.city.state_hash(),"default municipality changed existing finance");
    for (const auto category : {0,1,2,3,4,6}) require(local.city.revenue().categories[category] > baseline.city.revenue().categories[category],
        "regional rate failed to change actual city tax collections");
    const auto normal=baseline.city.tax_bases(),changed=local.city.tax_bases();
    require(changed[0].residential_burden == normal[0].residential_burden && changed[0].commercial_burden == normal[0].commercial_burden,
        "regional policy leaked into another municipality");
    require(changed[1].residential_burden > normal[1].residential_burden && changed[1].commercial_burden > normal[1].commercial_burden &&
        changed[1].industrial_burden > normal[1].industrial_burden && changed[1].office_burden > normal[1].office_burden,
        "regional property taxes missing from per-use economic feedback");
    require(local.city.expenditure().operating_total == baseline.city.expenditure().operating_total,
        "regional tax collection invented duplicate expenses");
    require(local.city.set_tax_rate(finance::RevenueCategory::ResidentialProperty,.03),"global control rejected");
    local.post(1);
    const auto rate_factor = [&](double rate) { return local.city.config().collection_efficiency * std::max(.10,
        1-local.city.config().high_rate_base_decay*std::pow(rate/.20,1.4)); };
    const auto bases=local.city.tax_bases();
    const double expected=(.03*bases[0].residential*rate_factor(.03)+.04*bases[1].residential*rate_factor(.04))/12.;
    require(near(local.city.revenue().categories[0],expected),"global policy did not combine with regional offset");
    const auto saved=local.city.capture_persistent_state();
    Fixture restored,without;
    require(restored.city.restore_persistent_state(saved) && without.city.restore_persistent_state(saved),"finance save restore failed");
    require(restored.city.set_regional_tax_deltas(offsets),"derived regional rates not reapplied");
    auto invalid=offsets; invalid[1][0]=std::numeric_limits<double>::quiet_NaN();
    require(!restored.city.set_regional_tax_deltas(invalid),"nonfinite regional policy accepted");
    require(!restored.city.set_regional_tax_deltas(std::span(offsets).first(1)),"wrong region count accepted");
    restored.post(2); without.post(2);
    require(restored.city.revenue().categories[0] > without.city.revenue().categories[0],"invalid update erased policy or restore retained stale derived territory");
    require(restored.city.set_regional_tax_deltas({}),"regional rates could not be cleared");
    restored.post(3); without.post(3);
    require(restored.city.revenue().categories == without.city.revenue().categories,"cleared regional rates still collected");
    Fixture income,sales;
    auto income_offsets=zeros,sales_offsets=zeros; income_offsets[1][1]=.01; sales_offsets[1][2]=.01;
    require(income.city.set_regional_tax_deltas(income_offsets) && sales.city.set_regional_tax_deltas(sales_offsets),"local income/sales rejected");
    income.post(0); sales.post(0);
    require(income.city.tax_bases()[1].residential_burden > normal[1].residential_burden,"regional income tax had no household response");
    require(sales.city.tax_bases()[1].commercial_burden > normal[1].commercial_burden,"regional sales tax had no business response");
    std::cout << "Regional tax tests passed\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }

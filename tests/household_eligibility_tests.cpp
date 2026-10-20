#include "engine/economy/household_resilience.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace metroplex::economy;
void require(bool value,const char* message) {if(!value)throw std::runtime_error(message);}
bool near(double a,double b) {return std::abs(a-b)<1.e-10;}
bool equal(const HouseholdResilienceState& a,const HouseholdResilienceState& b) {
    return a.installed==b.installed && a.pending==b.pending && a.ready_tick==b.ready_tick &&
        a.available_capacity==b.available_capacity && a.last_update_tick==b.last_update_tick &&
        a.initialized==b.initialized && a.investment_cost==b.investment_cost &&
        a.maintenance_cost==b.maintenance_cost && a.materials_consumed==b.materials_consumed;
}
int main() try {
    constexpr auto solar=static_cast<std::size_t>(HouseholdAdaptation::SolarStorage);
    constexpr auto water=static_cast<std::size_t>(HouseholdAdaptation::WaterFilter);
    HouseholdResilienceState initial{};
    initial.installed[solar]=100.0;
    HouseholdResilienceInput input{};
    input.disposable_income=1000.0;
    input.manufacturing_inventory=100.0;
    input.unemployed_labor=100.0;
    auto maintained=initial;
    advance_household_resilience(maintained,input);
    const auto threshold=maintained.available_capacity[solar]*1.10+1.0;
    // Solar already covers nearly all of its small shortfall. Water has no
    // capacity. Ineligible early-array solar must not steal water's sole budget.
    for(const auto solar_shortage:{105.0,threshold}) {
        auto state=initial;
        input.shortage[solar]=solar_shortage;
        input.shortage[water]=100.0;
        advance_household_resilience(state,input);
        require(state.pending[solar]==0.0,"ineligible solar consumed eligible water budget");
        require(state.pending[water]>0.0,"eligible water adaptation was starved");
        require(state.available_capacity[water]==0.0 && state.ready_tick[water]==2400U,
            "investment bypassed installation lead time");
        require(state.investment_cost+state.maintenance_cost<=input.disposable_income*.05+1.e-10,
            "household cash budget exceeded");
        require(state.materials_consumed<=input.manufacturing_inventory &&
            state.pending[water]*.5<=input.unemployed_labor,"physical investment resource overspend");
        const auto once=state;
        advance_household_resilience(state,input);
        require(equal(state,once),"same tick charged investment twice");
        auto resumed=once; // Plain persistent state: no new field or schema.
        auto next=input;
        next.tick=2400U;
        next.shortage.fill(0.0);
        advance_household_resilience(state,next);
        advance_household_resilience(resumed,next);
        require(equal(state,resumed),"copied state next-month continuation diverged");
        require(state.pending[water]==0.0 && state.available_capacity[water]>0.0,
            "funded water equipment failed to become usable");
    }
    // A legitimately eligible solar solution still shares finite funds with water.
    input.shortage[solar]=threshold+1.0;
    input.shortage[water]=100.0;
    auto both=initial;
    advance_household_resilience(both,input);
    require(both.pending[solar]>0.0 && both.pending[water]>0.0,
        "eligible solar or water was suppressed");
    require(both.investment_cost+both.maintenance_cost<=input.disposable_income*.05+1.e-10,
        "two eligible solutions exceeded cash budget");
    for(unsigned gate=0U;gate<3U;++gate) {
        auto unavailable=input;
        if(gate==0U)unavailable.disposable_income=0.0;
        if(gate==1U)unavailable.manufacturing_inventory=0.0;
        if(gate==2U)unavailable.unemployed_labor=0.0;
        auto state=initial;
        advance_household_resilience(state,unavailable);
        require(std::all_of(state.pending.begin(),state.pending.end(),[](double x){return x==0.0;}),
            "equipment appeared without cash, materials or labor");
    }
    std::cout<<"Household eligibility, competing needs, resources and continuation PASS\n";
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}

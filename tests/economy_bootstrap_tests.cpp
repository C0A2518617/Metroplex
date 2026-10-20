#include "engine/economy/aggregate_economy.h"
#include "engine/economy/household_cohort_allocation.h"
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <numeric>
#include <stdexcept>
using namespace metroplex;
namespace {
unsigned checks=0;
void require(bool ok,const char* message) { ++checks;if(!ok)throw std::runtime_error(message); }
std::uint64_t sum(const economy::detail::HouseholdCounts& a) {
 return std::accumulate(a.begin(),a.end(),std::uint64_t{0});
}
void allocation_conservation() {
 for(std::uint64_t low=0;low<=3;++low)
 for(std::uint64_t middle=0;middle<=3;++middle)
 for(std::uint64_t high=0;high<=3;++high) {
  const economy::detail::HouseholdCounts classes{low,middle,high};
  const auto population=sum(classes);
  for(std::uint64_t workers=0;workers<=population;++workers) {
   world::PopulationAggregate a{};a.population=population;a.working_age_population=workers;
   a.low_income=low;a.middle_income=middle;a.high_income=high;
   const auto counts=economy::detail::household_cohort_counts(a);
   require(counts.population==classes,"nonempty income distribution remains exact; no phantom empty class");
   require(sum(counts.working_age)==workers,"working-age allocation conserves every person");
   for(std::size_t i=0;i<3;++i)require(counts.working_age[i]<=classes[i],"class workers cannot exceed its population");
   require(counts.working_age==economy::detail::household_cohort_counts(a).working_age,"allocation deterministic");
  }
 }
 world::PopulationAggregate starter{};starter.population=3;starter.working_age_population=2;
 starter.low_income=starter.middle_income=starter.high_income=1;
 require((economy::detail::household_cohort_counts(starter).working_age==
   economy::detail::HouseholdCounts{1,1,0}),"stable largest-remainder tie uses class order");
 world::PopulationAggregate larger{};larger.population=100;larger.working_age_population=20;
 larger.low_income=50;larger.middle_income=35;larger.high_income=15;
 require((economy::detail::household_cohort_counts(larger).working_age==
   economy::detail::HouseholdCounts{10,7,3}),"previously integral larger allocation unchanged");
 for(const auto population: {std::uint64_t{0},std::uint64_t{1},std::uint64_t{2},std::uint64_t{3},std::uint64_t{100},std::numeric_limits<std::uint64_t>::max()}) {
  world::PopulationAggregate fallback{};fallback.population=population;fallback.working_age_population=population;
  const auto counts=economy::detail::household_cohort_counts(fallback);
  require(sum(counts.population)==population,"whole-distribution fallback conserves population");
  require(counts.working_age==counts.population,"all-adult fallback preserves all workers");
 }
 const auto maximum=std::numeric_limits<std::uint64_t>::max();
 require((economy::detail::apportion_household_count(maximum,{maximum-2,1,1})==
   economy::detail::HouseholdCounts{maximum-2,1,1}),"overflow-safe exact full allocation");
 require((economy::detail::apportion_household_count(maximum-1,{maximum-2,1,1})==
   economy::detail::HouseholdCounts{maximum-3,1,1}),"overflow-safe exact remainders");
}
void ordinary_economy_starter() {
 world::ChunkWorld world({3U,1U,0x54454E4B4E4F524DULL});
 auto persistent=world.capture_persistent_state();
 auto& a=persistent.chunks[0].aggregate;
 a.population=3;a.child_population=0;a.working_age_population=2;a.senior_population=1;
 a.employed=1;a.unemployed=1;a.households=2;a.low_income=a.middle_income=a.high_income=1;
 persistent.chunks[0].detail.clear();
 require(world.restore_persistent_state(persistent),"ordinary saved population fixture restores");
 economy::AggregateEconomy system(world);
 require(system.tick(0U,economy::EconomyMode::AllHotReference).stable,"normal economy tick stable");
 const auto state=system.capture_persistent_state();
 std::uint64_t workers=0;double labor=0;
 for(const auto& cohort:state.states[0].household_cohorts) {
  workers+=cohort.working_age_population;labor+=cohort.labor_force;
  require(cohort.working_age_population<=cohort.population,"runtime cohort cap");
 }
 require(workers==2U,"normal three-person economy retains both working-age residents");
 require(labor>0.0,"normal three-person economy has positive labor without injection or coefficient changes");
 const auto supplied=std::accumulate(system.skill_labor_market().supply.begin(),
   system.skill_labor_market().supply.end(),0.0);
 require(std::abs(supplied-labor)<1e-10,"skill supply and cohort labor agree, training conserves total");
 require(std::abs(system.totals().labor_force-labor)<1e-10,"reported city labor agrees with conserved cohorts");
 require(system.validate_invariants(),"ordinary economy invariants unchanged");
}
}
int main() try {
 allocation_conservation();ordinary_economy_starter();
 std::cout<<"economy bootstrap conservation PASS: "<<checks<<" checks\n";return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}

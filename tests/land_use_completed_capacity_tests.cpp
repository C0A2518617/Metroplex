#include "engine/land_use/generalized_land_use.h"
#include "engine/land_use/residential_housing.h"
#include "engine/economy/aggregate_economy.h"
#include "engine/world/chunk_world.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <string>
using namespace metroplex;
namespace {
unsigned failures=0,checks=0;
void check(bool value,const char* message) { ++checks; if(!value){++failures;std::cerr<<message<<'\n';} }
const land_use::PropertyMarketState& property(const land_use::GeneralizedLandUseChunkState& s,land_use::LandUseComponent c) {
 return c==land_use::LandUseComponent::Commercial?s.commercial:c==land_use::LandUseComponent::Industrial?s.industrial:s.office;
}
land_use::PropertyMarketState& property(land_use::GeneralizedLandUseChunkState& s,land_use::LandUseComponent c) {
 return c==land_use::LandUseComponent::Commercial?s.commercial:c==land_use::LandUseComponent::Industrial?s.industrial:s.office;
}
bool near(double a,double b) { return std::abs(a-b)<=1e-12*std::max({1.0,std::abs(a),std::abs(b)}); }
template<class System,class State>
void restore_valid(System& system,const State& state,const char* message) {
 std::string error;
 const bool ok=system.restore_persistent_state(state,&error);
 check(ok,message);
 if(!ok)std::cerr<<"restore diagnostic: "<<error<<'\n';
}
void run() {
 // Ordinary production API unit fixture, not NewGame or population-growth acceptance.
 world::ChunkWorld world({3U,1U,0x54454E4B4E4F524DULL});
 economy::AggregateEconomy economy(world);
 land_use::ResidentialHousingSystem housing(world);
 land_use::GeneralizedLandUseConfig config;config.update_period=1;config.property_development_rate=0.0; // exact app orchestration setting
 land_use::GeneralizedLandUseSystem system(world,housing,economy,config);
 const std::array components{land_use::LandUseComponent::Commercial,land_use::LandUseComponent::Industrial,land_use::LandUseComponent::Office};
 const std::array multipliers{config.commercial_density_multiplier,0.85*config.industrial_density_multiplier,0.90*config.office_density_multiplier};
 const auto density=housing.chunks()[0].density_class;
 const auto density_scale=density==land_use::DensityClass::Low?0.75:density==land_use::DensityClass::Medium?1.50:3.00;
 for(std::size_t i=0;i<components.size();++i) {
  const auto& state=system.chunks()[0];
  const double expected=static_cast<double>(config.base_non_residential_capacity_per_chunk)*state.existing[components[i]]*density_scale*state.suitability*state.land_value_density_feedback*multipliers[i];
  check(expected>0.0 && near(property(state,components[i]).floor_space,expected),"constructor synthetic floor formula unchanged");
 }
 std::uint64_t tick=0;
 for(const auto component:components) {
  check(system.set_built_capacity(0,component,200.0),"set positive capacity");
  auto prepared=system.capture_persistent_state();
  auto& p=property(prepared.states[0],component);
  p.realized_employment=80.0;p.desired_employment=90.0;p.occupied_space=100.0;p.vacant_space=100.0;
  prepared.states[0].occupied[static_cast<std::size_t>(component)]=100.0;
  restore_valid(system,prepared,"positive valid stock restore");
  const auto per_job=component==land_use::LandUseComponent::Commercial?config.commercial_space_per_job:component==land_use::LandUseComponent::Industrial?config.industrial_space_per_job:config.office_space_per_job;
  check(system.set_built_capacity(0,component,50.0),"shrink positive capacity");
  check(near(property(system.chunks()[0],component).realized_employment,std::min(80.0,50.0/per_job)),"positive shrink immediately bounds realized jobs");
  check(property(system.chunks()[0],component).desired_employment==90.0,"latent desired jobs retained after shrink");
  check(system.set_built_capacity(0,component,0.0),"positive to explicit zero");
  check(property(system.chunks()[0],component).floor_space==0.0,"zero floor is authoritative immediately");
  check(property(system.chunks()[0],component).realized_employment==0.0,"zero immediately clears realized jobs");
  check(property(system.chunks()[0],component).desired_employment==90.0,"zero does not erase latent demand");
  check(system.set_composition(0,system.chunks()[0].existing),"refresh via composition");
  check(property(system.chunks()[0],component).floor_space==0.0,"composition refresh cannot regenerate synthetic stock");
  (void)system.update(++tick);
  check(property(system.chunks()[0],component).floor_space==0.0 && property(system.chunks()[0],component).realized_employment==0.0,"normal update preserves zero physical floor/jobs");
  const auto saved=system.capture_persistent_state();const auto hash=system.state_hash();
  land_use::GeneralizedLandUseSystem restored(world,housing,economy,config);
  restore_valid(restored,saved,"zero stock restore valid");
  check(restored.state_hash()==hash,"restore exact state hash");
  (void)restored.update(tick+1);
  check(property(restored.chunks()[0],component).floor_space==0.0 && property(restored.chunks()[0],component).realized_employment==0.0,"restored zero survives next market refresh");
  check(restored.validate_invariants(),"zero restored invariants");
 }
 // Compatibility: genuine abstract construction completion may add physical stock.
 // The fix must not suppress supported GeneralizedLandUse construction batches.
 land_use::GeneralizedLandUseConfig construction_config;construction_config.property_development_rate=0.08;
 land_use::GeneralizedLandUseSystem construction(world,housing,economy,construction_config);
 auto saved=construction.capture_persistent_state();
 saved.states[0].industrial.floor_space=0.0;saved.states[0].industrial.occupied_space=0.0;saved.states[0].industrial.vacant_space=0.0;saved.states[0].industrial.realized_employment=0.0;
 saved.states[0].capacity[static_cast<std::size_t>(land_use::LandUseComponent::Industrial)]=0.0;
 saved.states[0].occupied[static_cast<std::size_t>(land_use::LandUseComponent::Industrial)]=0.0;
 saved.states[0].industrial.under_construction=17.0;
 saved.construction_batches.push_back({0U,land_use::LandUseComponent::Industrial,17.0,4U});
 restore_valid(construction,saved,"legacy/current stored zero and pending construction restore");
 (void)construction.update(4U);
 check(construction.chunks()[0].industrial.floor_space==17.0,"genuine construction completion adds exact17 stock");
 check(construction.chunks()[0].industrial.construction_completed_units==17U,"completion units preserved");
 check(construction.validate_invariants(),"completion invariants");
}
}
int main(){run();std::cout<<"land use completed capacity: "<<checks<<" checks, "<<failures<<" failures\n";return failures?3:0;}

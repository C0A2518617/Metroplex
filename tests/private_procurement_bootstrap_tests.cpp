#include "engine/building/parcel_building.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace metroplex;
namespace {
unsigned checks=0;
void check(bool ok,const char* what){++checks;if(!ok)throw std::runtime_error(what);}
void run(building::BuildingUse business_use){
 // Component fixture with ordinary production APIs. External input is an
 // explicit bounded market fixture, never a NewGame population/cash injection.
 building::ParcelBuildingConfig config{};config.maximum_parcels_per_chunk=2;
 building::ParcelBuildingSystem system(2,config);
 std::array<building::ParcelFormationInput,2> formation{{
  {1U,1.0,1U,1.0,0.0,building::BuildingUse::Residential,1.0},
  {1U,1.0,1U,1.0,0.0,business_use,1.0}}};
 check(system.rebuild_dirty(formation)==2,"two legal component parcel chunks");
 auto r=system.parcels_for_chunk(0),c=system.parcels_for_chunk(1);
 check(!r.empty()&&!c.empty(),"both zoned parcel uses exist");
 const building::ParcelReference residential{r[0].id,r[0].generation},commercial{c[0].id,c[0].generation};
 std::array<building::ParcelDevelopmentInput,2> input{};
 input[0].starter_bootstrap=true;input[0].external_bootstrap_capital_index=1;input[0].external_bootstrap_import_index=1;
 input[1].demand[static_cast<std::size_t>(business_use)]=1;input[1].freight_accessibility=1;
 system.set_private_construction_budget(0,0);
#if defined(PRIVATE_PROCUREMENT_AVAILABLE)
 building::PrivateDevelopmentMarketInput market{};market.enabled=true;market.goods_update_tick=0;
 market.external_capital_index=1;market.external_import_index=1;market.package_price_index=1;market.annual_interest_rate=.035;market.reachable_chunks={0,1};
 check(system.set_private_development_market(market,5000),"bounded paid outside market published");
#endif
 check(system.force_develop(residential,input[0],20).id==1,"existing bounded starter home retained");
 const auto business=system.force_develop(commercial,input[1],21);
 check(business.id!=0,"viable small nonresidential permit can reserve finite paid outside procurement");
#if defined(PRIVATE_PROCUREMENT_AVAILABLE)
 check(system.construction_is_externally_procured(business.id),"private owner holds the business order");
 const auto initial=system.private_development_ledger().capture_persistent_state();
 check(initial.reserved>0&&initial.principal==0&&initial.supplier_paid==0,"reservation is neither delivery nor spent cash");
 input[0].development_enabled=input[1].development_enabled=false;
 (void)system.tick(1000,input,true);
 check(system.find(business)->lifecycle==building::BuildingLifecycleState::UnderConstruction,"elapsed time cannot complete undelivered construction");
 market.goods_update_tick=1008;check(system.set_private_development_market(market,5000),"real later delivery update");
 const auto delivered=system.private_development_ledger().capture_persistent_state();
 check(delivered.principal>0&&delivered.principal==delivered.supplier_paid&&delivered.reserved==0,"delivery pays supplier and draws debt once");
 check(delivered.inventory_units==0&&delivered.orders.back().consumed_units==delivered.orders.back().requested_units,"arrived package consumed once into construction");
 check(system.find(business)->construction_started_tick==1008,"work clock starts at completed delivery");
 const auto h=system.private_development_ledger().state_hash();check(!system.set_private_development_market(market,5000),"same goods update cannot replenish shipping allowance");
 check(system.private_development_ledger().state_hash()==h,"no duplicate delivery or cash");
 const auto saved=system.capture_persistent_state();building::ParcelBuildingSystem restored(2,config);
 check(restored.restore_persistent_state(saved),"private order and market snapshot restore");
 check(restored.metrics().state_hash==system.metrics().state_hash,"all authoritative procurement state survives restore");
 check(!restored.set_private_development_market(market,5000),"restored dispatch epoch cannot be reused");
 (void)restored.tick(1009,input,true);check(restored.find(business)->lifecycle==building::BuildingLifecycleState::UnderConstruction,"paid delivery still requires normal construction time");
 (void)restored.tick(1008+config.construction_duration_low,input,true);
 check(restored.find(business)->lifecycle==building::BuildingLifecycleState::Active,"paid construction finishes with ordinary lead time");
 const auto debt=restored.private_development_ledger().state().principal;
 const auto undo_record=restored.demolition_record(business);check(undo_record.has_value(),"record ordinary completed-building undo");
 check(restored.demolish(business),"cancel/demolish private project");
 check(restored.private_development_ledger().state().principal==debt,"demolition does not erase executed private debt");
 const auto demolished_ledger=restored.private_development_ledger().state_hash();
 check(restored.restore_demolished(*undo_record),"completed paid construction retains ordinary demolition undo");
 check(restored.private_development_ledger().state_hash()==demolished_ledger,"undo never resets debt or repeats delivery/consumption");
 check(restored.validate_invariants(),"procurement and parcel invariants");
#endif
}

#if defined(PRIVATE_PROCUREMENT_AVAILABLE)
void delivery_period_boundaries(){
 building::ParcelBuildingConfig config{};config.maximum_parcels_per_chunk=2;
 building::ParcelBuildingSystem system(1,config);
 std::array<building::ParcelFormationInput,1> formation{{
  {1U,1.0,1U,1.0,0.0,building::BuildingUse::Commercial,1.0}}};
 check(system.rebuild_dirty(formation)==1,"boundary fixture legal parcel chunk");
 const auto parcels=system.parcels_for_chunk(0);check(!parcels.empty(),"boundary fixture parcel exists");
 building::ParcelDevelopmentInput input{};input.demand[1]=1;input.freight_accessibility=1;
 system.set_private_construction_budget(0,0);
 building::PrivateDevelopmentMarketInput market{};market.enabled=true;market.reachable_chunks={0};
 market.external_capital_index=1;market.external_import_index=1;
 check(system.set_private_development_market(market,5000),"boundary fixture market");
 const auto business=system.force_develop({parcels[0].id,parcels[0].generation},input,21);
 check(business.id!=0,"boundary fixture reserves ordinary paid project");
 const auto order=*system.private_development_ledger().find_order(business.id);
 const auto first_units=order.requested_units/2.0;
 const auto first_amount=first_units*order.unit_price;
 const auto total_amount=order.requested_units*order.unit_price;
 const auto close=[](double a,double b){return std::abs(a-b)<=1e-8*std::max(1.0,std::abs(b));};
 check(system.private_development_supplier_paid_for_period(0,2400)==0,"billing before boundary delivery sees no future payment");
 market.goods_update_tick=2400;
 check(system.set_private_development_market(market,first_units),"paid partial delivery exactly at month boundary");
 check(system.private_development_supplier_paid_for_period(0,2400)==0,"boundary delivery excluded from already closed month");
 check(close(system.private_development_supplier_paid_for_period(2400,4800),first_amount),"boundary delivery included in following half-open month");
 market.goods_update_tick=2408;
 check(system.set_private_development_market(market,order.requested_units),"second paid delivery at ordinary nonboundary goods tick");
 check(close(system.private_development_supplier_paid_for_period(2400,2408),first_amount),"split interval contains boundary delivery exactly once");
 check(close(system.private_development_supplier_paid_for_period(2408,4800),total_amount-first_amount),"split interval contains nonboundary delivery exactly once");
 check(close(system.private_development_supplier_paid_for_period(2400,4800),total_amount),"monthly interval contains both paid receipts once");
 check(system.private_development_supplier_paid_for_period(4800,7200)==0,"following month cannot repeat either payment");
 const auto saved=system.capture_persistent_state();building::ParcelBuildingSystem restored(1,config);
 check(restored.restore_persistent_state(saved),"boundary receipts restore with full authoritative hash");
 check(restored.metrics().state_hash==system.metrics().state_hash,"boundary save and restore state hash identical");
 check(!restored.set_private_development_market(market,5000),"restored nonboundary dispatch cannot replay");
 check(restored.private_development_supplier_paid_for_period(0,2400)==0&&
  close(restored.private_development_supplier_paid_for_period(2400,4800),total_amount)&&
  restored.private_development_supplier_paid_for_period(4800,7200)==0,
  "restored adjacent months neither lose nor double count boundary delivery");
 check(close(restored.private_development_supplier_paid_for_period(2400,2408)+
  restored.private_development_supplier_paid_for_period(2408,4800),total_amount),
  "restored adjacent tick intervals reconcile exactly once to supplier total");
}
#endif

}
int main()try{run(building::BuildingUse::Commercial);run(building::BuildingUse::Industrial);
#if defined(PRIVATE_PROCUREMENT_AVAILABLE)
 delivery_period_boundaries();
#endif
std::cout<<"private procurement bootstrap: "<<checks<<" checks PASS\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}

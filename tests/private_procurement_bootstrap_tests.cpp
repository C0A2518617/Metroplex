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
void regional_local_contractor_access() {
 building::ParcelBuildingConfig cfg{};cfg.maximum_frontage=14;cfg.usable_depth=10;
 cfg.maximum_parcels_per_chunk=2;
 building::ParcelBuildingSystem city(1,cfg);
 const std::array<building::ParcelFormationInput,1> formation{{
  {1U,1.0,1U,1.0,0.0,building::BuildingUse::Residential,1.0}}};
 check(city.rebuild_dirty(formation)==1,"local-contractor parcels formed");
 const auto lots=city.parcels_for_chunk(0);check(lots.size()==2,"local contractor has two lots in one chunk");
 const std::array<building::ParcelReference,2> refs{{
  {lots[0].id,lots[0].generation},{lots[1].id,lots[1].generation}}};
 city.set_private_construction_budget(0,500000);
 building::PrivateDevelopmentMarketInput market{};market.enabled=true;market.reachable_chunks={0};
 market.external_capital_index=1;market.external_import_index=1;
 city.set_private_development_parcel_access(true,std::span(refs).first(1));
 check(city.set_private_development_market(market,5000),"local-contractor market published");
 building::ParcelDevelopmentInput input{};input.starter_bootstrap=true;input.demand[0]=1;
 const auto budget_before=city.remaining_private_construction_budget();
 check(budget_before>0 && city.force_develop(refs[1],input,1).id==0,
  "citywide funds do not deliver imported material to an isolated lot");
 check(city.remaining_private_construction_budget()==budget_before,"rejected lot does not spend the shared budget");
 const auto home=city.force_develop(refs[0],input,1);
 check(home.id!=0 && !city.construction_is_externally_procured(home.id) &&
  city.remaining_private_construction_budget()<budget_before,
  "connected lot can build from the existing local-contractor budget");
 city.set_private_development_parcel_access(true,{});
 std::array<building::ParcelDevelopmentInput,1> inputs{{input}};
 inputs[0].development_enabled=false;
 (void)city.tick(1+cfg.construction_duration_low,inputs,true);
 check(city.find(home)->lifecycle==building::BuildingLifecycleState::Active,
  "disconnecting does not interrupt an already funded and started project");
 auto* candidate=city.find(home);candidate->lifecycle=building::BuildingLifecycleState::RedevelopmentCandidate;
 candidate->age_ticks=300;inputs[0].development_enabled=true;
 inputs[0].land_value=inputs[0].accessibility=inputs[0].rail_accessibility=0;
 const auto before_redevelopment=city.remaining_private_construction_budget();
 (void)city.tick(1+cfg.construction_duration_low+20,inputs,true);
 check(city.metrics().redevelopment_count==0 &&
  city.remaining_private_construction_budget()==before_redevelopment,
  "isolated building cannot begin a new redevelopment from the shared budget");
 candidate=city.find(home);candidate->lifecycle=building::BuildingLifecycleState::RedevelopmentCandidate;
 city.set_private_development_parcel_access(true,std::span(refs).first(1));
 (void)city.tick(1+cfg.construction_duration_low+40,inputs,true);
 check(city.metrics().redevelopment_count==1 &&
  city.find(home)->lifecycle==building::BuildingLifecycleState::UnderConstruction,
  "restoring the route allows the ordinary funded redevelopment");
}

void regional_parcel_delivery_access() {
 building::ParcelBuildingConfig cfg{};cfg.maximum_frontage=14;cfg.usable_depth=10;
 cfg.maximum_parcels_per_chunk=2;
 building::ParcelBuildingSystem city(1,cfg);
 const std::array<building::ParcelFormationInput,1> formation{{
  {1U,1.0,1U,1.0,0.0,building::BuildingUse::Residential,1.0}}};
 check(city.rebuild_dirty(formation)==1,"regional frontage parcels formed");
 const auto lots=city.parcels_for_chunk(0);check(lots.size()==2,"same chunk has two independently addressable lots");
 const std::array<building::ParcelReference,2> refs{{
  {lots[0].id,lots[0].generation},{lots[1].id,lots[1].generation}}};
 building::ParcelDevelopmentInput input{};input.starter_bootstrap=true;
 input.mortgage_available=true;input.external_bootstrap_capital_index=1;
 input.external_bootstrap_import_index=1;input.demand[0]=1;
 city.set_private_construction_budget(0,0);
 building::PrivateDevelopmentMarketInput market{};market.enabled=true;market.reachable_chunks={0};
 market.external_capital_index=1;market.external_import_index=1;
 city.set_private_development_parcel_access(true,std::span(refs).first(1));
 check(city.set_private_development_market(market,5000),"regional market published");
 input.starter_bootstrap=false;
 check(city.force_develop(refs[1],input,1).id==0,
  "isolated mortgage-funded home cannot import without a route");
 input.starter_bootstrap=true;
 check(city.force_develop(refs[1],input,1).id==0,
  "isolated lot cannot use starter or mortgage shortcut to invent an external delivery");
 const auto home=city.force_develop(refs[0],input,1);
 check(home.id!=0 && city.construction_is_externally_procured(home.id),
  "connected lot reserves a real outside material order");
 const auto* order=city.private_development_ledger().find_order(home.id);
 check(order && order->requested_units>0 && order->delivered_units==0,
  "reservation does not create materials before delivery");
 const auto units=order->requested_units;
 const auto saved=city.capture_persistent_state();
 building::ParcelBuildingSystem restored(1,cfg);
 check(restored.restore_persistent_state(saved),"regional procurement save remains compatible");
 check(restored.metrics().state_hash==city.metrics().state_hash,"derived access is absent from the saved state");
 // The application marks a loaded regional world as requiring a new graph
 // publication before dispatching any saved orders.
 restored.set_private_development_parcel_access(true,{});
 market.goods_update_tick=8;
 check(restored.set_private_development_market(market,5000),"post-load market epoch");
 check(restored.private_development_ledger().find_order(home.id)->delivered_units==0,
  "no saved parcel is supplied before its live road route is republished");
 restored.set_private_development_parcel_access(true,std::span(refs).first(1));
 auto* changed=restored.find(refs[0]);check(changed!=nullptr,"loaded lot exists");
 const auto original_road=changed->road_id;changed->road_id=original_road+1;
 market.goods_update_tick=16;
 check(restored.set_private_development_market(market,5000),"changed frontage market epoch");
 check(restored.private_development_ledger().find_order(home.id)->delivered_units==0,
  "an access result cannot follow a parcel onto a different road");
 changed=restored.find(refs[0]);changed->road_id=original_road;
 restored.set_private_development_parcel_access(true,std::span(refs).first(1));
 market.goods_update_tick=24;
 check(restored.set_private_development_market(market,units/2),"reconnected partial delivery");
 check(std::abs(restored.private_development_ledger().find_order(home.id)->delivered_units-units/2)<1e-8,
  "reconnection supplies only the one shared capacity allowance");
 restored.set_private_development_parcel_access(true,{});
 market.goods_update_tick=32;
 check(restored.set_private_development_market(market,5000),"disconnected market epoch");
 check(std::abs(restored.private_development_ledger().find_order(home.id)->delivered_units-units/2)<1e-8,
  "cutting the connection stops an existing delivery");
 restored.set_private_development_parcel_access(true,std::span(refs).first(1));
 market.goods_update_tick=40;
 check(restored.set_private_development_market(market,5000),"restored connection market epoch");
 check(std::abs(restored.private_development_ledger().find_order(home.id)->delivered_units-units)<1e-8,
  "remaining materials arrive after the road is restored");

 building::ParcelBuildingSystem shops(1,cfg);
 const std::array<building::ParcelFormationInput,1> commercial_formation{{
  {1U,1.0,1U,1.0,0.0,building::BuildingUse::Commercial,1.0}}};
 check(shops.rebuild_dirty(commercial_formation)==1,"regional business parcels formed");
 const auto shop_lots=shops.parcels_for_chunk(0);check(shop_lots.size()==2,"two business lots exist");
 const std::array<building::ParcelReference,2> shop_refs{{
  {shop_lots[0].id,shop_lots[0].generation},{shop_lots[1].id,shop_lots[1].generation}}};
 shops.set_private_construction_budget(0,0);
 shops.set_private_development_parcel_access(true,std::span(shop_refs).first(1));
 market.goods_update_tick=0;check(shops.set_private_development_market(market,5000),"business market published");
 building::ParcelDevelopmentInput business{};business.business_loan_available=true;
 business.external_bootstrap_capital_index=1;business.external_bootstrap_import_index=1;business.demand[1]=1;
 check(shops.force_develop(shop_refs[1],business,1).id==0,
  "isolated business loan cannot invent imported materials");
 const auto shop=shops.force_develop(shop_refs[0],business,1);
 check(shop.id!=0 && shops.construction_is_externally_procured(shop.id),
  "connected business uses the same bounded material market");
}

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


template<class Input> void housing_policy(Input& in,bool priority,bool wait) {
 if constexpr(requires {in.residential_credit_priority;in.private_investment_wait_for_residents;}) {
  in.residential_credit_priority=priority;in.private_investment_wait_for_residents=wait;
 }
}
void housing_investment_priority(bool wait_only=false,bool invalid_housing=false,unsigned business_market=0) {
 building::ParcelBuildingConfig cfg{};cfg.maximum_frontage=14;cfg.usable_depth=10;
 cfg.maximum_parcels_per_chunk=2;cfg.pressure_smoothing=1;cfg.update_period=1;cfg.maximum_starts=8;
 building::ParcelBuildingSystem system(2,cfg);
 const std::array<building::ParcelFormationInput,2> form{{
  {1U,1.0,1U,1.0,0.0,building::BuildingUse::Commercial,1.0},
  {1U,1.0,1U,1.0,0.0,building::BuildingUse::Residential,1.0}}};
 check(system.rebuild_dirty(form)==2,"priority component parcels built");
 const auto homes=system.parcels_for_chunk(1);check(homes.size()==2,"starter and additional housing lots");
 const building::ParcelReference seed{homes[0].id,homes[0].generation};
 std::array<building::ParcelDevelopmentInput,2> in{};
 for(auto& i:in){i.land_value=.2;i.accessibility=.2;i.freight_accessibility=1;i.demand={1,1,1,1,1};}
 in[0].demand={0,1,0,0,0};in[1].demand={1,0,0,0,0};
 in[1].starter_bootstrap=true;in[1].external_bootstrap_capital_index=1;in[1].external_bootstrap_import_index=1;
 system.set_private_construction_budget(0,0);
 building::PrivateDevelopmentMarketInput m{};m.enabled=true;m.goods_update_tick=0;m.external_capital_index=1;m.external_import_index=1;m.package_price_index=1;m.reachable_chunks={0,1};
 check(system.set_private_development_market(m,5000),"priority finite market");
 if(business_market==4){in[1].external_bootstrap_capital_index=0;housing_policy(in[1],false,true);}
 check(system.force_develop(seed,in[1],0).id==1,business_market==4?"existing bounded paid starter fallback must remain available":"priority keeps original starter contract");
 if(business_market==4){
  check(system.construction_is_externally_procured(1),"paid starter fallback is an actual reservation, not free initial capital");
  const auto before=system.private_development_ledger().state();check(before.reserved>0&&before.principal==0&&before.cash==0,"starter fallback reserves the same finite line");
  m.goods_update_tick=1;check(system.set_private_development_market(m,5000),"starter fallback delivery");
  const auto after=system.private_development_ledger().state();check(after.principal>0&&after.supplier_paid==after.principal&&after.reserved==0,"starter fallback debt requires actual paid supply");return;
 }
 in[1].starter_bootstrap=false;in[1].committed_capacity[0]=2;in[1].committed_vacancy[0]=0;
 housing_policy(in[0],false,wait_only);housing_policy(in[1],true,false);
 if(wait_only)in[1].development_enabled=false;
 if(invalid_housing)in[1].utility_service={0,0,0,0,0};
 if(business_market==1||business_market==2){in[1].development_enabled=false;in[1].committed_capacity[1]=10;in[1].committed_vacancy[1]=business_market==1?.9:.1;}
 if(business_market==3){in[0].development_enabled=false;in[0].committed_capacity[0]=2;in[0].committed_vacancy[0]=1;}
 for(std::uint64_t tick=1;tick<=4;++tick)(void)system.tick(tick,in,true);
 const auto ledger=system.private_development_ledger().capture_persistent_state();
 const auto housing=std::count_if(system.buildings().begin(),system.buildings().end(),[](const auto& b){return b.land_use==building::BuildingUse::Residential;});
 if(business_market==3)check(ledger.orders.empty(),"pending housing elsewhere cannot consume another housing loan before its demand buffer clears");
 else if(business_market==1)check(ledger.orders.empty(),"unused same-use business capacity cannot exhaust housing finance while housing permit is pending");
 else if(business_market==2)check(!ledger.orders.empty(),"healthy occupied business capacity does not impose an unconditional credit freeze");
 else if(wait_only)check(ledger.orders.empty(),"no outside business debt before real residents");
 else if(invalid_housing)check(!ledger.orders.empty()&&housing==1,"illegal housing cannot immobilize a valid business quote");
 else {
  if(housing!=2){
   std::cerr<<"housing="<<housing<<" orders="<<ledger.orders.size()<<" reserved="<<ledger.reserved<<" cap="<<ledger.terms.principal_limit<<'\n';
   for(const auto& p:system.parcels()){
    const auto e=system.evaluate_development({p.id,p.generation},in[p.chunk_index]);
    std::cerr<<"parcel="<<p.id<<" chunk="<<p.chunk_index<<" area="<<p.area<<" building="<<p.building.id<<" rejection="<<static_cast<unsigned>(e.rejection)<<" pressure="<<e.pressure<<'\n';
   }
  }
  check(housing==2,"unused finite credit reaches additional housing before business parcels");
 }
 check(ledger.principal==0&&ledger.supplier_paid==0&&ledger.cash==0,"allocation is no cash, debt, or delivery");
 if(ledger.initialized)check(ledger.principal+ledger.reserved<=ledger.terms.principal_limit,"one existing credit line cannot be reused");
 const auto captured=system.capture_persistent_state();building::ParcelBuildingSystem restored(2,cfg);
 check(restored.restore_persistent_state(captured),"priority save restoration");
 check(restored.metrics().state_hash==system.metrics().state_hash,"derived priority creates no extra persistent account");
 if(!wait_only&&!invalid_housing&&!business_market){
  m.goods_update_tick=8;check(restored.set_private_development_market(m,5000),"reserved housing physically delivered");
  const auto paid=restored.private_development_ledger().state();
  check(paid.principal>0&&paid.reserved==0&&paid.supplier_paid==paid.principal,"real delivery books one actual debt and supplier payment");
  (void)restored.tick(2400,in,true);const auto after=restored.private_development_ledger().state();
  check(after.principal==paid.principal&&after.unpaid_interest>0,"existing principal and interest are not waived by priority");
 }
}
}
int main()try{run(building::BuildingUse::Commercial);run(building::BuildingUse::Industrial);
#if defined(PRIVATE_PROCUREMENT_AVAILABLE)
 regional_local_contractor_access();regional_parcel_delivery_access();delivery_period_boundaries();
 housing_investment_priority();housing_investment_priority(true);housing_investment_priority(false,true);housing_investment_priority(false,false,1);housing_investment_priority(false,false,2);housing_investment_priority(false,false,3);housing_investment_priority(false,false,4);
#endif
std::cout<<"private procurement bootstrap: "<<checks<<" checks PASS\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}

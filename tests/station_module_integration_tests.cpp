// Independent station-module integration: occupancy, identity, atomic failure,
// and real world-save round trips. The optional argument is a genuine Rail15
// save made with the frozen pre-module executable (not a relabelled v16 save).
#include "engine/rail/rail_network.h"
#include "engine/app/station_module_preview.h"
#include "engine/placement/placement_solver.h"
#include "engine/persistence/world_save.h"
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
using namespace metroplex;
namespace {
void require(bool x,const std::string&m){if(!x)throw std::runtime_error(m);}
std::array<double,2> at(const rail::RailStation&s,double u,double v){return{s.x+std::cos(s.heading_radians)*u-std::sin(s.heading_radians)*v,s.z+std::sin(s.heading_radians)*u+std::cos(s.heading_radians)*v};}
std::vector<placement::PlacementObstacle> obstacles(const rail::RailStation&s){
 const auto site=rail::rail_station_site_layout(s,s.heading_radians);std::vector<placement::PlacementObstacle> r;for(const auto&f:site.protected_footprints())r.push_back({f.center_x,f.center_z,f.width,f.depth,f.rotation});return r;
}
placement::PlacementResult place(const rail::RailStation&s,double u,double v,bool reject=true){
 auto p=at(s,u,v);placement::PlacementRequest r{};r.x=p[0];r.z=p[1];r.width=r.depth=.3;r.rotation=s.heading_radians;r.align_to_road=r.require_road_connection=false;
 return placement::solve(r,{},obstacles(s),{false,reject});
}
void occupancy_and_identity(){
 terrain::TerrainConfig c{};c.fixture=terrain::TerrainFixture::Flat;c.water_level=-100;c.amplitude=0;terrain::TerrainHeightfield t(c);(void)t.update_residency(24,16,12U);
 for(double angle:{0.,.63,1.5707963267948966})for(unsigned parity:{1U,2U}){
  rail::RailNetwork n;auto state=n.capture_persistent_state();state.next_station_id=parity;require(n.restore_persistent_state(state),"fixture state failed");
  auto id=n.add_station(24,16,"Optional accessories",t,2,rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar,angle,65);require(id==parity,"fixture station failed");const double side=parity&1U?1.:-1.;
  const auto base=n.stations().front();require(rail::rail_station_module_slots(base).size()==2,"expected 2 author slots");
  require(place(base,-9.9,side*8.9).valid,"unused shop slot reserved land");
  require(place(base,9.75,side*12.1).valid,"unused entrance lift slot reserved land");
  require(place(base,-16.5,side*8.35).valid,"unused platform lift slot reserved land");
  require(place(base,25,side*9).valid,"empty long railway-side strip reserved land");
  for(auto [kind,slot]:{std::pair{rail::RailStationModuleKind::Shop,rail::rail_station_shop_slot},std::pair{rail::RailStationModuleKind::ElevatorSet,rail::rail_station_elevator_slot}}){
   const auto h=n.state_hash();const auto preview=n.preview_station_module_add(id,kind,slot);require(preview.success()&&preview.candidate.has_value(),"valid preview failed");require(h==n.state_hash(),"preview changed state");
   require(n.add_station_module(id,kind,slot).success(),"valid install failed");
  }
  const auto installed=n.stations().front();
  require(place(installed,22,side*14).valid,"relocated shop retained detached annex reservation");
  for(auto p:{std::pair{-9.9,side*8.9},std::pair{9.75,side*12.1},std::pair{-16.5,side*8.35},std::pair{-16.5,-side*8.35}}){
   auto regular=place(installed,p.first,p.second);require(!regular.valid&&regular.failure==placement::PlacementFailure::Collision,"normal placement allowed installed module collision");
   require(place(installed,p.first,p.second,false).valid,"explicit spatial bypass did not allow overlap");
  }
  require(place(installed,25,side*9).valid,"module install reserved a blanket long-side rectangle");
  const auto h=n.state_hash();
  require(!n.add_station_module(id,rail::RailStationModuleKind::Shop,rail::rail_station_shop_slot).success(),"duplicate slot accepted");
  require(!n.add_station_module(id,rail::RailStationModuleKind::ElevatorSet,99).success(),"invalid slot accepted");
  require(!n.add_station_module(id,static_cast<rail::RailStationModuleKind>(255),rail::rail_station_shop_slot).success(),"unknown definition accepted");
  require(!n.remove_station_module(id,999).success(),"unknown module ID accepted");
  require(!n.extend_station(id,66).success(),"invalid length extension accepted");
  require(n.state_hash()==h,"rejected operation changed graph/module IDs");
  require(n.extend_station(id,305).success(),"3-to15 extension rejected");
  const auto extended=n.stations().front();require(extended.modules==installed.modules&&extended.next_module_id==installed.next_module_id,"extension changed installed module IDs");
  for(const auto&m:installed.modules){const auto before=rail::rail_station_module_layout(installed,angle,m),after=rail::rail_station_module_layout(extended,angle,m);require(before.component_count==after.component_count,"extension changed parts");for(std::size_t i=0;i<before.component_count;++i){const auto&a=before.components[i].footprint,&b=after.components[i].footprint;require(a.center_x==b.center_x&&a.center_z==b.center_z&&a.width==b.width&&a.depth==b.depth&&a.rotation==b.rotation,"extension moved physical module anchor");}}
  const auto shop=extended.modules.front().id;require(n.remove_station_module(id,shop).success(),"shop removal failed");require(place(n.stations().front(),-9.9,side*8.9).valid,"removed shop retained reservation");
  const auto reinstall=n.add_station_module(id,rail::RailStationModuleKind::Shop,rail::rail_station_shop_slot);require(reinstall.success()&&reinstall.module_id>=extended.next_module_id&&reinstall.module_id!=shop,"removed module ID reused");
  auto world=std::make_unique<persistence::WorldSaveState>();world->rail=n.capture_persistent_state();
  const auto path=std::filesystem::temp_directory_path()/("metroplex-modules-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".save");
  struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove(p,e);}}cleanup{path};
  persistence::SaveError error;persistence::SaveReport report;require(persistence::save_world(path,*world,&report,&error),"new-save failed: "+error.message);
  bool v16=false;for(const auto&s:report.sections)if(s.id==persistence::SaveSectionId::Rail)v16=s.version==16;require(v16,"new save not Rail16");
  auto loaded=std::make_unique<persistence::WorldSaveState>();require(persistence::load_world(path,*loaded,nullptr,&error),"new-save load failed: "+error.message);
  require(persistence::authoritative_state_hash(*loaded)==persistence::authoritative_state_hash(*world),"world hash changed on module roundtrip");
  rail::RailNetwork restored;require(restored.restore_persistent_state(loaded->rail),"restored network rejected");require(restored.state_hash()==n.state_hash(),"restored graph/modules changed");
 }
}

void authority_transaction(){
 terrain::TerrainConfig c{};c.fixture=terrain::TerrainFixture::Flat;c.water_level=-100;c.amplitude=0;terrain::TerrainHeightfield t(c);(void)t.update_residency(24,16,12U);
 rail::RailNetwork n;const auto id=n.add_station(24,16,"Authority",t,2,rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar,0.,65);require(id!=0,"authority fixture");
 app::StationModuleRequest request{id,app::StationModuleOperation::Place,rail::RailStationModuleKind::Shop,rail::rail_station_shop_slot,0};
 double cash=500;bool anarchy=false;std::vector<placement::PlacementObstacle> blocked{{14.1,24.9,1,1,0}};
 const auto validate=[&](const auto&r){return app::preview_station_module(n,r,t,{},blocked,100,cash,anarchy);};
 const auto h=n.state_hash();auto p=validate(request);require(!p.valid&&p.reason_code=="Collision","normal authority failed to reject overlap");require(n.state_hash()==h,"invalid authority preview mutated state");
 anarchy=true;p=validate(request);require(p.valid&&p.overlap_waived&&p.reason_code=="AnarchyOverlap","Anarchy not explicit spatial waiver");
 cash=99;require(!validate(request).valid&&validate(request).reason_code=="InsufficientFunds","Anarchy bypassed finance");cash=500;
 auto invalid=request;invalid.station_id=999;require(!validate(invalid).valid,"Anarchy bypassed missing station");invalid=request;invalid.slot_id=999;require(!validate(invalid).valid,"Anarchy bypassed invalid slot");
 unsigned charges=0;std::string error;
 bool charge_threw=false;try{(void)app::commit_station_module(n,p,validate,[&](double)->bool{++charges;throw std::runtime_error("synthetic finance failure");});}catch(const std::runtime_error&e){charge_threw=std::string(e.what())=="synthetic finance failure";}
 require(charge_threw&&charges==1&&n.state_hash()==h&&n.stations().front().modules.empty()&&n.stations().front().next_module_id==1,"finance exception did not restore graph/module IDs before rethrow");charges=0;
 require(!app::commit_station_module(n,p,validate,[&](double){++charges;return false;},&error),"refused finance committed module");
 require(charges==1&&n.state_hash()==h&&n.stations().front().modules.empty()&&n.stations().front().next_module_id==1,"charge refusal changed graph or consumed IDs");
 cash=99;charges=0;require(!app::commit_station_module(n,p,validate,[&](double){++charges;return true;}),"funds changed after preview but commit passed");require(charges==0&&n.state_hash()==h,"funds recheck charged/mutated");cash=500;
 p=validate(request);require(n.extend_station(id,165).success(),"concurrent station extension fixture failed");const auto changed=n.state_hash();
 require(!app::commit_station_module(n,p,validate,[&](double){++charges;return true;}),"stale rail signature committed");require(charges==0&&n.state_hash()==changed,"stale commit changed graph/finance");
 p=validate(request);n.tick(20U);require(app::station_module_transaction_signature(n)==p.source_signature,"normal simulation tick expired module preview");require(app::commit_station_module(n,p,validate,[&](double amount){++charges;cash-=amount;return true;}),"approved Anarchy placement failed");require(charges==1&&cash==400&&n.stations().front().modules.size()==1,"successful placement charge/ownership mismatch");
 auto duplicate=validate(request);require(!duplicate.valid&&duplicate.reason_code=="SlotOccupied","Anarchy bypassed unique slot after successful install");
 // Current world is validated again. A newly occupied slot must fail normal
 // placement rather than trusting an old green browser preview.
 request={id,app::StationModuleOperation::Place,rail::RailStationModuleKind::ElevatorSet,rail::rail_station_elevator_slot,0};anarchy=false;blocked.clear();p=validate(request);require(p.valid,"lift clean preview failed");
 blocked.push_back({33.75,28.1,1,1,0});const auto before=n.state_hash();charges=0;
 require(!app::commit_station_module(n,p,validate,[&](double){++charges;return true;}),"new world collision not rechecked");require(charges==0&&n.state_hash()==before,"new collision rejection charged or mutated");
 std::cout<<"Headless authority passed: normal collision rejection, explicit Anarchy, funds/IDs/graph enforcement, current-world recheck, stale rejection and finance rollback\n";
}


void shop_sidewalk_authority(){
 terrain::TerrainConfig c{};c.fixture=terrain::TerrainFixture::Flat;c.water_level=-100;c.amplitude=0;
 terrain::TerrainHeightfield t(c);(void)t.update_residency(0,0,12U);
 for(double heading:{0.,.63})for(unsigned parity:{1U,2U}){
  rail::RailNetwork n;auto initial=n.capture_persistent_state();initial.next_station_id=parity;
  require(n.restore_persistent_state(initial),"sidewalk fixture parity");
  const auto id=n.add_station(0,0,"Attached shop",t,2,rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar,heading,65);
  require(id==parity,"sidewalk station fixture");const double side=parity&1U?1.:-1.;
  const auto road_at=[&](double lateral){
   transport::RoadNetworkSource roads;const auto& s=n.stations().front();const auto a=at(s,-40,side*lateral),b=at(s,50,side*lateral);
   require(roads.add_node({1,{a[0],a[1]},{}})&&roads.add_node({2,{b[0],b[1]}, {}}),"sidewalk road nodes");
   transport::RoadSourceSegment segment;segment.id=1;segment.from_node=1;segment.to_node=2;segment.profile=transport::RoadProfile::Local;
   require(roads.add_segment(segment),"sidewalk road segment");return roads;
  };
  const app::StationModuleRequest request{id,app::StationModuleOperation::Place,rail::RailStationModuleKind::Shop,rail::rail_station_shop_slot,0};
  const auto check=[&](const auto& roads){return app::preview_station_module(n,request,t,roads,{},100,500,false);};
  require(check(road_at(14.05)).valid,"shop cannot connect to an ordinary station sidewalk without Anarchy");
  const auto lane=check(road_at(14.03));require(!lane.valid&&lane.reason_code=="RoadOccupied","public paving was allowed to intrude into a vehicle lane");
 }
}

void extension_anarchy(){
 terrain::TerrainConfig c{};c.fixture=terrain::TerrainFixture::Flat;c.water_level=-100;c.amplitude=0;terrain::TerrainHeightfield t(c);(void)t.update_residency(0,0,16U);
 rail::RailNetwork n;const auto id=n.add_station(0,0,"Extension authority",t,2,rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar,0.,65);require(id!=0,"extension authority fixture");
 const std::array<placement::PlacementObstacle,1> obstacle{{{70,0,2,2,0}}};
 const auto preview=[&](bool anarchy,double cash=500.){return app::preview_station_extension(n,id,8,t,{},obstacle,{},{},100,cash,nullptr,anarchy);};
 const auto h=n.state_hash();require(!preview(false).placement.valid&&preview(false).placement.reason=="Collision","normal extension collision allowed");
 const auto allowed=preview(true);require(allowed.placement.valid&&allowed.anarchy&&allowed.overlap_waived,"extension Anarchy did not waive spatial overlap");
 require(!preview(true,99).placement.valid&&preview(true,99).placement.reason=="InsufficientFunds","extension Anarchy bypassed funds");
 terrain::TerrainBrush brush{};brush.operation=terrain::TerrainEditOperation::Raise;brush.center_x=70;brush.center_z=0;brush.radius=5;brush.strength=10;brush.falloff=terrain::TerrainBrushFalloff::Constant;
 const auto edit=terrain::apply_terrain_brush(t,brush);require(edit.success,"grade obstacle fixture failed");
 require(!preview(true).placement.valid&&preview(true).placement.reason=="RailGradeMismatch","extension Anarchy bypassed physical rail grade");
 require(n.state_hash()==h,"extension preview changed network");
 std::cout<<"Extension Anarchy passed: spatial collision waived, funds and rail grade still enforced\n";
}

void real_legacy_save(const char*path){
 auto loaded=std::make_unique<persistence::WorldSaveState>();persistence::SaveError error;persistence::SaveReport report;
 require(persistence::load_world(path,*loaded,&report,&error),"genuine pre-module save failed: "+error.message);
 bool v15=false;for(const auto&s:report.sections)if(s.id==persistence::SaveSectionId::Rail)v15=s.version==15;require(v15,"old fixture was not Rail15");
 require(loaded->rail.stations.size()==4,"old station count changed");for(const auto&s:loaded->rail.stations)require(s.modules.empty()&&s.next_module_id==1,"legacy station acquired a module/invalid next ID");
 rail::RailNetwork n;require(n.restore_persistent_state(loaded->rail),"legacy graph cannot restore");std::cout<<"Genuine3513012 Rail15 disk fixture migrated without installed accessories\n";
}
}
int main(int argc,char**argv){try{occupancy_and_identity();authority_transaction();shop_sidewalk_authority();extension_anarchy();if(argc>1)real_legacy_save(argv[1]);std::cout<<"Module integration passed: installed-only occupancy, spatial bypass, structural rejection, ID continuity and Rail16 roundtrip. Headless module authority covered; Windows UI dispatch remains separate.\n";return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}

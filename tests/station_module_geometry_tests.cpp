// Independent actual-triangle inspection for installed station accessories.
// This checks physical horizontal routes/landings only. Elevator transport,
// pedestrian pathfinding, fare collection, and wheelchair agents are not simulated.
#include "engine/graphics/rail_render.h"
#include "station_geometry_probe.h"
#include <iostream>
#include <numbers>
#include <tuple>
using namespace metroplex;
namespace {
using namespace station_geometry_test;
constexpr double deck=graphics::rail_station_boarding_height,bridge=6.12;
rail::RailNetwork fixture(terrain::TerrainHeightfield&terrain,double angle,unsigned parity){
 rail::RailNetwork n;auto state=n.capture_persistent_state();state.next_station_id=parity;
 require(n.restore_persistent_state(state),"initial state failed");
 require(n.add_station(24,16,"Modules",terrain,2,rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar,angle,65)==parity,"fixture failed");
 return n;
}
void install(rail::RailNetwork&n,rail::RailStationModuleKind kind,rail::RailStationModuleSlotId slot){
 const auto id=n.stations().front().id,hash=n.state_hash();auto p=n.preview_station_module_add(id,kind,slot);
 require(p.success()&&p.candidate.has_value(),"module preview failed: "+p.error);
 require(hash==n.state_hash(),"preview mutated network");
 auto r=n.add_station_module(id,kind,slot);require(r.success(),"install failed: "+r.error);
}
void protected_mesh(const graphics::RoadRenderMesh&mesh,const rail::RailStation&s,double angle){
 const auto site=rail::rail_station_site_layout(s,angle);
 for(std::size_t i=0;i<mesh.vertices.size();++i)if(mesh.structural_values[i]==graphics::rail_station_visual_code){
  const auto&v=mesh.vertices[i];require(rail::rail_station_site_contains_point(site,v.position[0],v.position[2],.004),"rendered structure outside installed protected union");
 }
}
void train_clear(const MeshProbe&p,const rail::RailStation&s){
 for(const auto&t:p.triangles)if(t.code==graphics::rail_station_visual_code)
  for(unsigned track=0;track<2;++track){const double v=rail::rail_station_track_offset(s.layout,track);
   require(!t.intersects({{-rail::rail_station_spec(s).platform_length*.5,.23,v-1.499},{rail::rail_station_spec(s).platform_length*.5,5.30,v+1.499}}),"installed module enters train/pantograph envelope");
  }
}
void paid_boundary(const MeshProbe&p,double side){
 // Both gate passages are full 1.20m clear; barriers elsewhere cannot become
 // unpaid back entrances as accessory doors are cut into the station shell.
 for(double lane:{8.25,9.55})p.path({5.1,deck,side*lane},{-.5,deck,side*lane},"IC gate route",.26,.60);
 p.path({-.5,deck,side*8.15},{-2.5,deck,side*8.15},"paid hall");
 p.path({-2.5,deck,side*8.15},{-2.5,deck,side*5.87},"paid platform link");
 for(double ps:{-1.,1.})for(double u=4.85;u<7.5;u+=.15)
  require(p.obstructed({{u-.06,deck+1.745,ps*6.59-.08},{u+.06,deck+1.835,ps*6.59+.08}},graphics::rail_station_boundary_marker),"old unpaid platform entry reopened");
 require(p.floor(9.825,-side*8.35,.60)<.3,"opposite unpaid stair exists");
 // The platform lift must not open at grade, bypassing the hall and gate.
 for(double ps:{-1.,1.})require(p.obstructed({{-16.95,.25,ps*7.15-.06},{-16.05,1.15,ps*7.15+.06}}),"platform lift has an unpaid ground-level opening");
}
void shop_route(const MeshProbe&p,double side){
 p.path({8.10,.16,side*10.6},{8.10,.16,side*11.17},"shop connection to public station apron",.36,.36);
 p.path({8.10,.16,side*11.17},{-9.9,.16,side*11.17},"attached shop street frontage",.36,.36);
 p.path({-9.9,.16,side*11.17},{-9.9,.16,side*9.2},"shop 1.6m street-facing entrance",.60,.26);
 p.path({-9.9,.16,side*9.2},{-12.9,.16,side*9.2},"shop interior",.26,.60);
 require(p.obstructed({{-4.78,.30,side*8.9-.20},{-4.72,2.8,side*8.9+.20}}),
     "ground shop wing has an exposed gap at the station hall seam");
}
void lift_routes(const MeshProbe&p,double side){
 // Lower stops have parked cabins; upper stops have closed safety doors.
 // Upper paths reach landings only, never phantom cabins or a simulated ride.
 p.path({11.3,.16,side*10.2},{11.3,.16,side*10.9},"station apron to entrance lift paving",.36,.36);
 p.path({11.3,.16,side*10.9},{11.65,.16,side*10.9},"entrance lift paving turn",.36,.36);
 p.path({11.65,.16,side*10.9},{11.65,.16,side*12.1},"entrance ground approach",.60,.26);
 p.path({11.65,.16,side*12.1},{9.75,.16,side*12.1},"entrance lift lower door",.26,.60);
 p.path({9.75,deck,side*10.70},{9.75,deck,side*9.8},"entrance lift upper landing to public landing",.60,.10);
 require(p.obstructed({{9.30,deck+.50,side*10.90-.06},{10.20,deck+1.80,side*10.90+.06}}),"entrance upper stop lacks closed safety door");
 p.path({9.75,deck,side*9.8},{5.1,deck,side*9.8},"entrance lift to IC route",.26,.26);
 paid_boundary(p,side);
 // Reach both paid lower lobbies from their actual platform aisle. At bridge
 // level this additionally proves one continuous crossover between cabins.
 for(double ps:{-1.,1.}){
  p.path({-2.5,deck,ps*4.55},{-16.5,deck,ps*4.55},"platform passing aisle",.26,.40);
  p.path({-16.5,deck,ps*4.55},{-16.5,deck,ps*8.35},"platform lift lower lobby and door",.60,.26);
  p.path({-16.5,bridge,ps*6.95},{-16.5,bridge,ps*5.87},"platform lift upper landing to bridge",.60,.10);
  require(p.obstructed({{-16.95,bridge+.50,ps*7.15-.06},{-16.05,bridge+1.80,ps*7.15+.06}}),"platform upper stop lacks closed safety door");
 }
 p.path({-16.5,bridge,-6.80},{-16.5,bridge,6.80},"step-free bridge horizontal route",.60,.10);
}
using VertexSnapshot=std::vector<std::tuple<long long,long long,long long,std::uint32_t>>;
VertexSnapshot access_snapshot(const graphics::RoadRenderMesh&m){
 VertexSnapshot r;for(std::size_t i=0;i<m.vertices.size();++i){const auto&v=m.vertices[i];
  if(m.structural_values[i]==graphics::rail_station_visual_code&&(v.asset_material&graphics::rail_station_access_marker))
   r.emplace_back(std::llround(v.position[0]*1000),std::llround(v.position[1]*1000),std::llround(v.position[2]*1000),v.asset_material);
 }std::sort(r.begin(),r.end());return r;
}
void run(bool quick){
 terrain::TerrainConfig c{};c.fixture=terrain::TerrainFixture::Flat;c.water_level=-100;c.amplitude=0;
 terrain::TerrainHeightfield terrain(c);(void)terrain.update_residency(24,16,12U);unsigned cases=0;
 for(double angle:{0.,.63,std::numbers::pi*.5})for(unsigned parity:{1U,2U})for(unsigned modules:{1U,2U,3U}){
  if(quick&&(angle!=0.||parity!=1||modules!=3))continue;
  auto n=fixture(terrain,angle,parity);
  if(modules&1U)install(n,rail::RailStationModuleKind::Shop,rail::rail_station_shop_slot);
  if(modules&2U)install(n,rail::RailStationModuleKind::ElevatorSet,rail::rail_station_elevator_slot);
  const auto original=n.stations().front();const auto ports=n.station_ports(original.id);
  std::array<VertexSnapshot,3> original_geometry;
  for(double length:{65.,165.,205.,245.,305.}){
   if(quick&&length!=65.)continue;
   if(length!=65.)require(n.extend_station(original.id,length).success(),"installed extension rejected");
   const auto&s=n.stations().front();require(s.id==original.id&&s.modules==original.modules&&s.next_module_id==original.next_module_id,"extension moved module identity");
   auto current=n.station_ports(s.id);require(current.size()==ports.size(),"extension altered ports");
   for(std::size_t i=0;i<ports.size();++i)require(current[i].node_id==ports[i].node_id,"extension replaced port identity");
   for(auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Medium,graphics::CorridorRenderLod::Far}){
    context="modules="+std::to_string(modules)+" length="+std::to_string(length)+" angle="+std::to_string(angle)+" parity="+std::to_string(parity)+" LOD="+std::to_string(int(lod));
    const auto hash=n.state_hash();const auto mesh=graphics::build_rail_mesh(n,0,&terrain,nullptr,nullptr,lod);require(n.state_hash()==hash,"render mutated network");
    const MeshProbe p(mesh,s,angle);protected_mesh(mesh,s,angle);train_clear(p,s);
    if(modules&1U)shop_route(p,(parity&1U)?1.:-1.);
    if(modules&2U)lift_routes(p,(parity&1U)?1.:-1.);
    const auto snapshot=access_snapshot(mesh);if(length==65.)original_geometry[unsigned(lod)]=snapshot;
    else require(snapshot==original_geometry[unsigned(lod)],"extension changed installed access/module geometry");
    ++cases;
   }
  }
 }
 std::cout<<"Module geometry passed "<<cases<<" rotation/parity/module/length/LOD cases; actual triangles, 2.10m headroom, 1.20m door/lobby routes. Elevator vertical transport remains static/unsimulated.\n";
}
}
int main(int argc,char**argv){try{run(argc>1&&std::string(argv[1])=="--quick");return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}

// Isolated CPU diagnostic; not a gameplay or GPU visibility acceptance test.
#include "engine/graphics/parcel_life_dressing.h"
#include "engine/assets/growable_buildings.h"
#include "engine/graphics/townhouse_lot.h"
#include "engine/graphics/piloti_lot.h"
#include "engine/graphics/photo_detached_lot.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace metroplex;
namespace {
using Mesh=graphics::RoadRenderMesh;
using Metrics=graphics::ParcelLifeDressingMetrics;
using Family=graphics::ParcelLifePropFamily;
using Use=building::BuildingUse;
constexpr std::array<std::string_view,graphics::ParcelLifePropFamilyCount> names{{
 "BlockWall","MeshFence","Carport","Bicycle","Scooter","Mailbox","GarbageNet",
 "VendingMachine","BannerFlag","SandwichBoard","TrafficCone","BikeParking","SmallBin",
 "Pallet","Container","Drum","YardFence","Bollard","Planter","BikeRack","ParkedKei",
 "ParkedSedan","ParkedVan","ParkedTruck","Pedestrian","Cyclist","ResidentialGravel",
 "ResidentialDriveway","PavedForecourt","IndustrialYard","Tree","Shrub","AirConditioner","SideCycleCourt"}};
constexpr std::array<Use,graphics::ParcelLifePropFamilyCount> uses{{
 Use::Residential,Use::Residential,Use::Residential,Use::Residential,Use::Residential,
 Use::Residential,Use::Residential,Use::Commercial,Use::Commercial,Use::Commercial,
 Use::Commercial,Use::Commercial,Use::Commercial,Use::Industrial,Use::Industrial,
 Use::Industrial,Use::Industrial,Use::Office,Use::Office,Use::Office,Use::Residential,
 Use::Office,Use::Commercial,Use::Industrial,Use::Commercial,Use::Commercial,
 Use::Residential,Use::Residential,Use::Commercial,Use::Industrial,Use::Residential,
 Use::Residential,Use::Residential,Use::Commercial}};
void require(bool b,const char* message){if(!b)throw std::runtime_error(message);}
void quote(std::string_view s){
 std::cout<<'"';for(unsigned char c:s){if(c=='"'||c=='\\')std::cout<<'\\'<<static_cast<char>(c);
 else if(c<32)std::cout<<'?';else std::cout<<static_cast<char>(c);}std::cout<<'"';
}
bool equal(const Mesh& a,const Mesh& b){
 if(a.indices!=b.indices||a.structural_values!=b.structural_values||a.vertices.size()!=b.vertices.size())return false;
 for(std::size_t i=0;i<a.vertices.size();++i){const auto& x=a.vertices[i];const auto& y=b.vertices[i];
  for(unsigned k=0;k<3;++k)if(x.position[k]!=y.position[k])return false;
  for(unsigned k=0;k<4;++k)if(x.color[k]!=y.color[k])return false;
  for(unsigned k=0;k<2;++k)if(x.road_coordinates[k]!=y.road_coordinates[k])return false;
  if(x.road_profile!=y.road_profile||x.road_flags!=y.road_flags||x.asset_material!=y.asset_material)return false;
 }return true;
}
bool equal(const Metrics& a,const Metrics& b){
 return a.props==b.props&&a.vertices==b.vertices&&a.indices==b.indices&&
  a.budget_rejected==b.budget_rejected&&a.family_counts==b.family_counts&&
  a.family_vertices==b.family_vertices&&a.family_indices==b.family_indices;
}
std::uint64_t hash(const Mesh& mesh){
 std::uint64_t h=1469598103934665603ULL;
 auto mix=[&](std::uint64_t x){h=(h^x)*1099511628211ULL;};
 for(const auto& v:mesh.vertices){for(float x:v.position)mix(std::bit_cast<std::uint32_t>(x));
  for(float x:v.color)mix(std::bit_cast<std::uint32_t>(x));
  for(float x:v.road_coordinates)mix(std::bit_cast<std::uint32_t>(x));
  mix(v.road_profile);mix(v.road_flags);mix(v.asset_material);}
 for(auto i:mesh.indices)mix(i);for(auto i:mesh.structural_values)mix(i);return h;
}
void validate(const Mesh& mesh){
 require(mesh.indices.size()%3==0,"bad triangle count");
 require(mesh.structural_values.size()==mesh.vertices.size(),"metadata cardinality");
 for(auto i:mesh.indices)require(i<mesh.vertices.size(),"index outside vertices");
 for(const auto& v:mesh.vertices)for(float p:v.position)require(std::isfinite(p),"nonfinite position");
}
void metrics(const Metrics& m,const Mesh& mesh){
 std::cout<<"\"props\":"<<m.props<<",\"vertices\":"<<mesh.vertices.size()
 <<",\"indices\":"<<mesh.indices.size()<<",\"budgetRejected\":"<<m.budget_rejected
 <<",\"meshHash\":";quote(std::to_string(hash(mesh)));
 std::cout<<",\"families\":[";
 for(std::size_t i=0;i<names.size();++i){if(i)std::cout<<',';
  std::cout<<"{\"id\":"<<i<<",\"name\":";quote(names[i]);
  std::cout<<",\"count\":"<<m.family_counts[i]<<",\"vertices\":"<<m.family_vertices[i]
   <<",\"indices\":"<<m.family_indices[i]<<'}';}std::cout<<']';
}
building::BuildingEntity entity(Use use){
 building::BuildingEntity b{};b.id=22;b.land_use=use;
 b.development_level=building::DevelopmentDensity::Medium;b.floor_count=3;
 b.lifecycle=building::BuildingLifecycleState::Active;
 b.residential_capacity=b.residential_occupancy=80;
 b.commercial_capacity=b.commercial_occupancy=80;
 b.industrial_capacity=b.industrial_occupancy=80;
 b.office_capacity=b.office_occupancy=80;return b;
}
building::ParcelRecord parcel(Use use){
 building::ParcelRecord p{};p.id=18;p.area=720;p.road_access=.85;p.land_use=use;
 p.footprint={0,0,18,22,0};return p;
}
void variants(std::string_view label,const building::ParcelRecord& p,const building::BuildingEntity& b,
 graphics::ParcelLifeDressingContext context,const assets::PublishedBuildingAsset* asset=nullptr){
 std::cout<<"{\"kind\":\"site\",\"label\":";quote(label);
 std::cout<<",\"selectionMethod\":";quote(asset?"explicit current catalog document; not market selection":"synthetic public API fixture; no authored binding");
 std::cout<<",\"asset\":";
 if(!asset)std::cout<<"null";else{
  std::cout<<"{\"name\":";quote(asset->document.name);std::cout<<",\"uuidWords\":[";
  for(std::size_t i=0;i<asset->revision.id.words.size();++i){if(i)std::cout<<',';std::cout<<asset->revision.id.words[i];}
  std::cout<<"],\"revision\":"<<asset->revision.revision<<'}';}
 std::cout<<",\"photoIndex\":"<<context.photo_detached_index<<",\"townhouse\":"<<(context.townhouse_frontage?"true":"false")
  <<",\"piloti\":"<<(context.piloti_frontage?"true":"false")<<",\"variants\":[";
 for(int variant=0;variant<6;++variant){
  if(variant)std::cout<<',';auto ctx=context;graphics::ParcelLifeDressingBudget budget;
  if(variant==1)ctx.surface_only=true;
  if(variant==2)ctx.detail_density=0;
  if(variant==3)budget={0,0,0};
  if(variant==4)ctx.building_mesh_present=false;
  if(variant==5)ctx.building_clearance=10000.F;
  Mesh direct;const auto m=graphics::append_parcel_life_dressing(direct,p,b,1234,budget,0,ctx);validate(direct);
  graphics::ParcelLifeDressingCache cache;cache.begin_update();
  const auto& first=cache.get(p,b,1234,budget,0,ctx,0);
  require(equal(direct,first.mesh)&&equal(m,first.metrics),"cache/direct mismatch");
  (void)cache.get(p,b,1234,budget,0,ctx,0);
  require(cache.rebuilt()==1&&cache.reused()==1,"cache accounting mismatch");cache.end_update();
  std::cout<<"{\"variant\":";quote(std::array<std::string_view,6>{"near","surface-only","density-zero","zero-budget","no-building","clearance-10000"}[static_cast<std::size_t>(variant)]);
  std::cout<<",\"cacheOracleEqual\":true,\"rebuilt\":1,\"reused\":1,";metrics(m,direct);std::cout<<'}';
 }std::cout<<"]}\n";
}
}
int main()try{
 // JSON Lines avoids losing completed diagnostics if a later assertion fails.
 std::cout<<std::boolalpha;
 std::cout<<"{\"kind\":\"scope\",\"families\":"<<names.size()<<",\"cpuOnly\":true,\"gpuTransferredOrDrawnProven\":false}\n";
 for(std::size_t i=0;i<names.size();++i){
  const auto family=static_cast<Family>(i);auto p=parcel(uses[i]);auto b=entity(uses[i]);
  // Match public specimen's exact per-use activity fixture.
  b.residential_capacity=b.residential_occupancy=0;b.commercial_capacity=b.commercial_occupancy=0;
  b.industrial_capacity=b.industrial_occupancy=0;b.office_capacity=b.office_occupancy=0;
  if(uses[i]==Use::Residential)b.residential_capacity=b.residential_occupancy=80;
  else if(uses[i]==Use::Commercial)b.commercial_capacity=b.commercial_occupancy=80;
  else if(uses[i]==Use::Industrial)b.industrial_capacity=b.industrial_occupancy=80;
  else b.office_capacity=b.office_occupancy=80;
  if(family==Family::ParkedSedan||family==Family::ParkedVan||family==Family::ParkedTruck)b.floor_area=18.*22.*.40*b.floor_count;
  graphics::ParcelLifeDressingBudget budget;budget.family_filter=family;
  Mesh first;Metrics observed;std::uint64_t found=0;
  for(std::uint64_t seed=1;seed<=8192;++seed){Mesh current;
   auto m=graphics::append_parcel_life_dressing(current,p,b,seed,budget);
   if(m.family_count(family)){first=std::move(current);observed=m;found=seed;break;}}
  const auto specimen=graphics::build_parcel_life_prop_specimen(family);validate(first);validate(specimen);
  require(found!=0,"declared family unreachable in documented specimen fixture");
  require(equal(first,specimen),"family-filter specimen oracle differs");
  for(std::size_t j=0;j<names.size();++j)if(i!=j)require(observed.family_counts[j]==0,"family filter leaked");
  std::cout<<"{\"kind\":\"family\",\"id\":"<<i<<",\"name\":";quote(names[i]);
  std::cout<<",\"firstSeed\":"<<found<<",\"specimenOracleEqual\":true,";metrics(observed,first);std::cout<<"}\n";
 }
 for(const auto use:{Use::Residential,Use::Commercial,Use::Industrial,Use::Office,Use::Mixed}){
  auto p=parcel(use);auto b=entity(use);graphics::ParcelLifeDressingContext ctx;
  ctx.sample_ground_height=[](double,double){return 0.F;};
  ctx.ground_boundary=graphics::parcel_ground::corners(p.footprint);
  variants(std::array<std::string_view,5>{"generic-residential","generic-commercial","generic-industrial","generic-mixed","generic-office"}[static_cast<std::size_t>(use)],p,b,ctx);
 }
 assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins();
 std::array<bool,3> seen{};
 for(const auto& asset:catalog.assets()){
  graphics::ParcelLifeDressingContext ctx;
  ctx.photo_detached_index=assets::photo_building_sites::index(asset.document);
  ctx.townhouse_frontage=graphics::owns_townhouse_lot(asset.document);
  ctx.piloti_frontage=assets::piloti_house::owns_lot(asset.document);
  const int category=ctx.photo_detached_index>=0?0:ctx.townhouse_frontage?1:ctx.piloti_frontage?2:-1;
  if(category<0||seen[static_cast<std::size_t>(category)])continue;
  auto p=parcel(Use::Residential);auto b=entity(Use::Residential);
  p.footprint.width=std::max(18.,static_cast<double>(asset.document.growable.footprint_width)+10.);
  p.footprint.depth=std::max(22.,static_cast<double>(asset.document.growable.footprint_depth)+10.);
  p.area=p.footprint.width*p.footprint.depth;
  ctx.building_occupancy=building::ParcelFootprint{0,0,asset.document.growable.footprint_width,asset.document.growable.footprint_depth,0};
  ctx.ground_boundary=graphics::parcel_ground::corners(p.footprint);
  ctx.sample_ground_height=[](double,double){return 0.F;};
  ctx.photo_detached_house_height=0.F;ctx.townhouse_house_height=0.F;ctx.piloti_house_height=0.F;
  variants(std::array<std::string_view,3>{"photo-owned","townhouse-owned","piloti-owned"}[static_cast<std::size_t>(category)],p,b,ctx,&asset);
  seen[static_cast<std::size_t>(category)]=true;
 }
 require(std::all_of(seen.begin(),seen.end(),[](bool v){return v;}),"owned route missing from current catalog");
 std::cout<<"{\"kind\":\"result\",\"status\":\"PASS_CPU_DIAGNOSTICS_ONLY\"}\n";return 0;
}catch(const std::exception& e){std::cout<<"{\"kind\":\"error\",\"message\":";quote(e.what());std::cout<<"}\n";return 1;}

#include "engine/graphics/asset_preview.h"
#include "engine/graphics/authored_surface_tags.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/residential_buildings.h"
#include "engine/terrain/terrain_heightfield.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
using namespace metroplex;
namespace {
void require(bool ok,const std::string& message){if(!ok)throw std::runtime_error(message);}
using Point=std::array<double,2>;
struct Contract {const char* name;std::array<float,3> position,dimensions;unsigned material;const char* material_name;};
const std::array<Contract,6> loggia{{
 {"Loggia complete site support",{0,.04F,0},{5.76F,.08F,9.36F},2,"Pale cast concrete"},
 {"Loggia entry stepping stone",{1.01F,.11F,4.38F},{1.46F,.06F,.35F},2,"Pale cast concrete"},
 {"Loggia entry stepping stone",{1.01F,.11F,3.95F},{1.46F,.06F,.35F},2,"Pale cast concrete"},
 {"Loggia entry stepping stone",{1.01F,.11F,3.52F},{1.46F,.06F,.35F},2,"Pale cast concrete"},
 {"Loggia entry stepping stone",{1.01F,.11F,3.09F},{1.46F,.06F,.35F},2,"Pale cast concrete"},
 {"Loggia porch first step",{1,.155F,2.83F},{1.66F,.15F,.38F},2,"Pale cast concrete"}
}};
const std::array<Contract,3> workshop{{
 {"Site swept concrete apron",{0,.04F,0},{10.36F,.08F,8.56F},7,"Worn swept concrete"},
 {"Site ground floor slab",{0,.10F,-.30F},{9,.04F,6.2F},7,"Worn swept concrete"},
 {"Site low threshold",{1.56F,.115F,2.77F},{1.11F,.03F,.28F},7,"Worn swept concrete"}
}};
bool near(float a,float b){return std::abs(a-b)<.00002F;}
bool matches(const assets::AssetObject& o,const Contract& c){
 if(o.name!=c.name || o.kind!=assets::AssetObjectKind::Box)return false;
 for(unsigned k=0;k<3;++k)if(!near(o.position[k],c.position[k]) || !near(o.dimensions[k],c.dimensions[k]) || o.rotation_degrees[k]!=0 || o.array_count[k]!=1)return false;
 return std::all_of(o.face_materials.begin(),o.face_materials.end(),[&](auto m){return m==c.material;});
}
void document_contract(const assets::AssetDocument& doc,const Contract& c){
 require(std::count_if(doc.objects.begin(),doc.objects.end(),[&](const auto& o){return matches(o,c);})==1,std::string("authored ground object contract: ")+c.name);
 require(c.material<doc.materials.size(),"ground material absent");
 const auto& m=doc.materials[c.material];
 require(m.name==c.material_name && m.texture=="wall_mortar_light_01" && m.emission==0 && m.base_color[3]==1,"ground material must remain opaque concrete");
}
std::vector<Point> clip(std::vector<Point> p,unsigned axis,double bound,bool greater){
 std::vector<Point> result;if(p.empty())return result;
 for(std::size_t i=0;i<p.size();++i){const auto a=p[i],b=p[(i+1)%p.size()];const double da=greater?a[axis]-bound:bound-a[axis],db=greater?b[axis]-bound:bound-b[axis];
  if(da>=0)result.push_back(a);
  if((da<0)!=(db<0)){const double t=da/(da-db);result.push_back({a[0]+(b[0]-a[0])*t,a[1]+(b[1]-a[1])*t});}
 }return result;
}
double area(const graphics::RoadRenderMesh& mesh,const Contract& c){
 const auto tags=graphics::authored_surface_tags(mesh);
 const double top=double(c.position[1])+double(c.dimensions[1])*.5;
 const double x0=double(c.position[0])-double(c.dimensions[0])*.5,x1=x0+c.dimensions[0];
 const double z0=double(c.position[2])-double(c.dimensions[2])*.5,z1=z0+c.dimensions[2];
 double sum=0;
 for(std::size_t i=0;i<mesh.indices.size();i+=3){
  const auto& a=mesh.vertices.at(mesh.indices[i]).position;const auto& b=mesh.vertices.at(mesh.indices[i+1]).position;const auto& d=mesh.vertices.at(mesh.indices[i+2]).position;
  if(std::abs(a[1]-top)>.0002 || std::abs(b[1]-top)>.0002 || std::abs(d[1]-top)>.0002)continue;
  const double upward=(double(b[2])-a[2])*(double(d[0])-a[0])-(double(b[0])-a[0])*(double(d[2])-a[2]);
  if(upward<=0)continue; // A step's underside cannot satisfy the support-top contract.
  std::vector<Point> poly{{a[0],a[2]},{b[0],b[2]},{d[0],d[2]}};
  poly=clip(std::move(poly),0,x0,true);poly=clip(std::move(poly),0,x1,false);poly=clip(std::move(poly),1,z0,true);poly=clip(std::move(poly),1,z1,false);
  if(poly.size()<3)continue;double twice=0;for(std::size_t k=0;k<poly.size();++k){const auto p=poly[k],q=poly[(k+1)%poly.size()];twice+=p[0]*q[1]-q[0]*p[1];}
  const auto clipped=std::abs(twice)*.5;if(clipped>1.e-9)for(unsigned k=0;k<3;++k)require(tags.at(mesh.indices[i+k])==254U,"ground triangle acquired actor/traffic tag");sum+=clipped;
 }return sum;
}
bool covered(const graphics::RoadRenderMesh& mesh,const Contract& c){
 const double expected=double(c.dimensions[0])*c.dimensions[2];return std::abs(area(mesh,c)-expected)<.001;
}
void to_local(graphics::RoadRenderMesh& mesh,const building::ParcelFootprint& f,double ground){
 const double cosine=std::cos(f.rotation),sine=std::sin(f.rotation);
 for(auto& v:mesh.vertices){const double x=v.position[0]-f.center_x,z=v.position[2]-f.center_z;v.position[0]=float(x*cosine+z*sine);v.position[2]=float(-x*sine+z*cosine);v.position[1]-=float(ground);}
}
template<std::size_t N> void inspect(const std::filesystem::path& root,const assets::AssetDocument& doc,
 const std::array<Contract,N>& contracts,const graphics::RoadRenderMesh& body){
 require(body.indices.size()%3==0 && !body.indices.empty(),"actual placed authored body missing");
 require(body.structural_values.size()==body.vertices.size(),"actual body structural tags missing");
 for(const auto& c:contracts){
  document_contract(doc,c);
  const double got=area(body,c),expected=double(c.dimensions[0])*c.dimensions[2];
  std::cout<<"GROUND_CONTRACT "<<c.name<<" area="<<got<<" expected="<<expected<<" top="<<c.position[1]+c.dimensions[1]*.5F<<'\n';
  require(covered(body,c),std::string("actual placed ground top area/height missing: ")+c.name);
  auto damaged=doc;std::erase_if(damaged.objects,[&](const auto& o){return matches(o,c);});
  graphics::RoadRenderMesh negative;std::string error;
  require(graphics::build_asset_preview_mesh(root,damaged,negative,&error),error);
  require(!covered(negative,c),std::string("negative failed to detect removed paving: ")+c.name);
 }
}
}
int main(int argc,char** argv){try{
 require(argc>=2,"usage: authored_ground_contract_tests ASSET_ROOT [loggia_revision=5] [workshop_revision=2]");
 const std::filesystem::path root=argv[1];
 const std::uint64_t loggia_revision=argc>2?std::stoull(argv[2]):5U,workshop_revision=argc>3?std::stoull(argv[3]):2U;
 assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins();
 building::ParcelBuildingConfig config;config.chunk_world_size=16;config.minimum_area=20;config.minimum_frontage=4;config.maximum_frontage=16;config.usable_depth=10;config.update_period=1;config.maximum_parcel_evaluations=8;config.maximum_building_evaluations=8;config.construction_duration_low=32;
 building::ParcelBuildingSystem system(3,config);system.set_growable_asset_catalog(&catalog);
 std::vector<building::ParcelFormationInput> formation(3,{1U,1.0,1U,.95,0.0,building::BuildingUse::Residential,1.0});(void)system.rebuild_dirty(formation);
 std::vector<building::ParcelDevelopmentInput> inputs(3);for(auto& item:inputs){item.demand[0]=1;item.land_value=.2;item.accessibility=.2;item.civic_quality=.5;item.freight_accessibility=.5;item.municipality_condition=.5;}
 for(std::uint64_t tick=0;tick<720;++tick)(void)system.tick(tick,inputs,true);
 auto state=system.capture_persistent_state();require(state.buildings.size()==3 && state.parcels.size()==3,"original worker fixture size");
 for(std::size_t i=0;i<3;++i){state.parcels[i].footprint.center_x=std::array{120.,140.,800.}[i];state.parcels[i].footprint.center_z=0;}
 std::string error;state.metrics.state_hash=0;require(system.restore_persistent_state(state,&error),error);system.set_growable_asset_catalog(&catalog);
 terrain::TerrainConfig tc;tc.fixture=terrain::TerrainFixture::Flat;tc.water_level=-10;terrain::TerrainHeightfield terrain(tc);
 std::size_t ordinal=0;
 for(const auto& entity:system.buildings()){
  const auto* parcel=system.find(entity.parcel);const auto* binding=system.asset_binding(entity.id);require(parcel && binding,"selected binding missing");
  const auto* doc=catalog.resolve(binding->revision);require(doc,"selected document missing");
  const bool is_loggia=ordinal++==0;const assets::AssetUuid expected{is_loggia?std::array<std::uint32_t,4>{0x41424c6bU,0x47524f57U,0xf404cc53U,0x820e0504U}:std::array<std::uint32_t,4>{0x41424c98U,0x47524f57U,0xc3c531d8U,0x820e0504U}};
  require(binding->revision.id==expected && binding->revision.revision==(is_loggia?loggia_revision:workshop_revision),"selected UUID/revision changed; recapture intentional fixture contract");
  require(binding->scale==1 && binding->offset_x==0 && std::abs(binding->offset_z-(is_loggia?.05F:.45F))<.0001F,"selected fitting changed");
  const auto f=building::fitted_building_occupancy_footprint(parcel->footprint,doc->growable.footprint_width,doc->growable.footprint_depth,binding->scale,binding->offset_x,binding->offset_z);
  const auto grounding=graphics::sample_building_grounding(&terrain,f.center_x,f.center_z,f.rotation,f.width,f.depth);require(grounding.valid,"flat fixture grounding failed");
  graphics::RoadRenderMesh body;require(graphics::capture_growable_building_body_mesh(system,catalog,root,&terrain,720,entity.id,body,&error),error);to_local(body,f,grounding.placement_height);
  std::cout<<"SELECTED building="<<entity.id<<" revision="<<binding->revision.revision<<" document_hash="<<assets::deterministic_hash(*doc)<<'\n';
  if(is_loggia)inspect(root,*doc,loggia,body);else inspect(root,*doc,workshop,body);
 }
 std::cout<<"authored ground contract PASS: 3 exact bindings; 12 slab/entry top-area+height checks; each paving-removal negative rejected\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}

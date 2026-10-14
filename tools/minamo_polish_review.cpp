#include "engine/assets/high_commercial.h"
#include "engine/assets/growable_buildings.h"
#include "engine/building/direct_construction.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/storefront_pedestrians.h"
#include "engine/persistence/building_save.h"
#include <bit>
#include <chrono>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>

using namespace metroplex;
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
std::multiset<std::array<std::uint64_t,3>> triangles(const graphics::RoadRenderMesh& mesh){
 std::vector<std::uint64_t> hashes;
 for(const auto& v:mesh.vertices){std::uint64_t h=14695981039346656037ULL;
  auto add=[&](std::uint32_t x){h=(h^x)*1099511628211ULL;};
  for(float x:v.position)add(std::bit_cast<std::uint32_t>(x));
  for(float x:v.color)add(std::bit_cast<std::uint32_t>(x));
  for(float x:v.road_coordinates)add(std::bit_cast<std::uint32_t>(x));
  add(v.road_flags);add(v.road_profile);add(v.asset_material);hashes.push_back(h);
 }
 std::multiset<std::array<std::uint64_t,3>> result;
 for(std::size_t i=0;i<mesh.indices.size();i+=3){std::array<std::uint64_t,3> t{hashes[mesh.indices[i]],hashes[mesh.indices[i+1]],hashes[mesh.indices[i+2]]};std::sort(t.begin(),t.end());result.insert(t);}return result;
}
int main(int argc,char** argv)try{
 require(argc==2,"assets_source argument required");std::filesystem::path root=argv[1];
 assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins();const auto& current=catalog.assets()[46];
 require(current.revision.revision==4,"current Minamo revision4");
 const auto* previous=catalog.resolve({current.revision.id,3});require(previous!=nullptr,"completed revision3 preserved");
 require(assets::deterministic_hash(*previous)==assets::deterministic_hash(assets::high_commercial::reference_document(46)),"revision3 generator remains frozen");
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__==14
 require(assets::deterministic_hash(*previous)==4868205841499488202ULL,"published GCC14 revision3 document fixture");
#endif
 for(unsigned i:{25U,26U}){const auto& a=current.document.materials[i];const auto& b=previous->materials[i];
  require(a.name==b.name && a.texture==b.texture && a.base_color==b.base_color && a.emission==b.emission && a.reflectivity==b.reflectivity && a.roughness==b.roughness,"hero campaign photographs remain exact");}
 std::string error;require(assets::validate(current.document,&error),error.c_str());
 std::set<unsigned> department_cells;unsigned backings=0,entry_flags=0;
 for(const auto& o:current.document.objects){
  if(o.name=="Minamo individual apparel window display"){++backings;department_cells.insert(o.face_materials[0]);require(o.dimensions[0]==3.55F && o.position[2]<7,"single full bay backdrop remains behind furnishings/glass");}
  entry_flags+=o.name=="Detail reference Minamo entrance campaign flag";
  require(o.name!="Detail reference fashion spring banner","outer duplicate campaign flags removed");
  require(o.name!="Detail Minamo upper red sale window sticker","repeated upper discount panel removed");
 }
 require(backings==21 && department_cells.size()==6 && entry_flags==1,"varied departments and single entrance campaign flag");
 for(unsigned i=41;i<47;++i)require(current.document.materials[i].texture=="commercial_minamo_departments_v3","new artwork bindings");
 std::ifstream image(root/"textures/buildings/commercial_minamo_departments_v3.png",std::ios::binary);char signature[8]{};image.read(signature,8);
 require(std::string(signature,8)==std::string("\x89PNG\r\n\x1a\n",8),"actual new PNG bytes, not LFS pointer");
 graphics::RoadRenderMesh full,compact,detail;graphics::AssetPreviewLimits compact_limits,detail_limits;compact_limits.compact_facade_panels=true;detail_limits.facade_detail_only=true;
 require(graphics::build_asset_preview_mesh(root,current.document,full,&error),error.c_str());
 require(graphics::build_asset_preview_mesh(root,current.document,compact,&error,compact_limits),error.c_str());
 require(graphics::build_asset_preview_mesh(root,current.document,detail,&error,detail_limits),error.c_str());
 auto partition=triangles(compact);const auto extra=triangles(detail);partition.insert(extra.begin(),extra.end());require(partition==triangles(full),"Compact + Detail exactly partition Near geometry/UV/materials");
 bool new_texture=false,identity_atlas=false,banner_atlas=false;for(const auto& v:full.vertices){const auto texture=((v.road_flags>>24)&127U)|((v.asset_material&(1U<<23)) && (v.asset_material&(1U<<7)) && !(v.asset_material&(1U<<30))?128U:0U);new_texture|=texture==174;identity_atlas|=texture==172 && (v.asset_material&1);banner_atlas|=texture==173 && (v.asset_material&1);}
 require(new_texture,"new texture slice reaches production vertices");
 require(identity_atlas && banner_atlas,"new OBJ retains native lettering material/alpha/UV contract");
 const auto saved_catalog=std::filesystem::temp_directory_path()/("minamo-polish-review-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 for(unsigned revision=1;revision<=4;++revision){
  const auto* doc=catalog.resolve({current.revision.id,revision});require(doc!=nullptr,"all Minamo revisions resolve");
  const assets::PublishedBuildingAsset asset{{current.revision.id,revision},*doc};const auto spec=*building::direct_building_spec(asset);
  assets::PublishedAssetCatalog published;assets::AssetRevision published_ref;
  require(published.load_directory(saved_catalog,&error) && published.publish(*doc,saved_catalog,published_ref,&error),error.c_str());
  require(published_ref==asset.revision,"publish archived revisions in original order");
  assets::GrowableBuildingCatalog placement_catalog;placement_catalog.append(published);
  building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&placement_catalog);
  const auto ref=world.create_direct_building(0,1,{0,0,spec.width,spec.depth,0},1,asset.revision,spec.base_cost,1);
  require(ref.id!=0,"place exact revision");std::vector<std::uint8_t> bytes;building::ParcelBuildingPersistentState decoded;
  require(persistence::encode_building_state(world.capture_persistent_state(),bytes) && persistence::decode_building_state(bytes,decoded),"save codec");
  building::ParcelBuildingSystem restored(1);restored.set_growable_asset_catalog(&catalog);require(restored.restore_persistent_state(decoded) && restored.asset_binding(ref.id)->revision==asset.revision,"save restores exact old/current revision");
  if(revision<4)continue;
  require(graphics::storefront_route(asset.revision,*doc).has_value(),"current entrance route retained");
  for(auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}){
   graphics::RoadRenderMesh mesh;require(graphics::build_growable_building_mesh(world,catalog,root,nullptr,1,mesh,nullptr,&error,{},layer),error.c_str());
   const unsigned budget=layer==graphics::GrowableMeshLayer::Combined?12000:layer==graphics::GrowableMeshLayer::CompactBase?4500:256;
   require(mesh.vertices.size()<=budget && mesh.indices.size()/3<=budget/2,"unchanged Minamo LOD budgets");
   for(const auto& v:mesh.vertices)require(std::abs(v.position[0])<=20.002F && std::abs(v.position[2])<=16.002F,"complete site bounds retained");
   std::cout<<"LOD "<<int(layer)<<": "<<mesh.vertices.size()<<" vertices, "<<mesh.indices.size()/3<<" triangles\n";
  }
 }
 const auto far=assets::high_commercial::distant_document(current.document);require(far.mesh_path.empty(),"Far has no lettering/display OBJ");
 std::filesystem::remove_all(saved_catalog);
 std::cout<<"PASS: revision preservation, artwork bindings, display hierarchy, exact LOD partition, budgets and save compatibility\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}

#include "tools/lod_review_checks.h"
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
 assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins(assets::BuiltinBuildingRevisions::BeforeReferenceBatch);const auto& current=catalog.assets()[45];
 require(current.revision.revision==4,"current Gojo revision4");
 const auto* previous=catalog.resolve({current.revision.id,3});require(previous!=nullptr,"revision3 preserved");
 require(assets::deterministic_hash(*previous)==assets::deterministic_hash(assets::high_commercial::previous_document(45)),"revision3 generator frozen");
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__==14
 require(assets::deterministic_hash(*previous)==15531463806772086688ULL,"published GCC14 revision3 fixture");
#endif
 std::string error;require(assets::validate(current.document,&error),error.c_str());
 unsigned roof=0,signs=0;std::set<float> widths;
 for(const auto& old:previous->objects)if(old.position[1]>26.4F){
  const auto found=std::find_if(current.document.objects.begin(),current.document.objects.end(),[&](const auto& o){return o.name==old.name && o.position==old.position && o.dimensions==old.dimensions && o.rotation_degrees==old.rotation_degrees && o.face_materials==old.face_materials;});
  require(found!=current.document.objects.end(),"all existing rooftop equipment remains exact");++roof;
 }
 require(roof>20,"roof equipment inventory exercised");
 for(const auto& o:current.document.objects){
  if(o.name.starts_with("Ekimae coloured tenant face")){++signs;widths.insert(o.dimensions[0]);}
  require(o.name!="Detail Ekimae old tenant blind","repeated old blinds removed");
  // Axis-aligned solid objects may not intersect the continuous 1.6m-wide
  // approach from pavement to the elevator (y=.30..2.30, z=2.50..8).
  if(o.kind!=assets::AssetObjectKind::Box || o.rotation_degrees!=std::array<float,3>{})continue;
  for(unsigned x=0;x<o.array_count[0];++x)for(unsigned y=0;y<o.array_count[1];++y)for(unsigned z=0;z<o.array_count[2];++z){
   const std::array<unsigned,3> cell{x,y,z};bool overlap=true;
   constexpr std::array<float,3> lo{.65F,.30F,2.50F},hi{2.25F,2.30F,8.F};
   for(unsigned k=0;k<3;++k){const float p=o.position[k]+float(cell[k])*o.array_spacing[k];overlap&=p+o.dimensions[k]*.5F>lo[k] && p-o.dimensions[k]*.5F<hi[k];}
   require(!overlap,("common approach blocked by "+o.name).c_str());
  }
 }
 for(unsigned i=36;i<39;++i)require(current.document.materials[i].emission==0,"privacy panels do not glow like tenant signs");
 require(signs==5 && widths.size()==5,"tenant boards vary by floor");
 for(unsigned i=23;i<28;++i)require(std::abs(current.document.materials[i].base_color[0]-.53F)<.02F,"clay contrast bounded");
 for(unsigned i:{34U,35U}){
  require(current.document.materials[i].alpha_mode==assets::AssetAlphaMode::Mask,"native alpha type");
  std::ifstream image(root/("textures/buildings/"+current.document.materials[i].texture+".png"),std::ios::binary);char signature[8]{};image.read(signature,8);
  require(std::string(signature,8)==std::string("\x89PNG\r\n\x1a\n",8),"actual new PNG bytes, not LFS pointer");
 }
 graphics::RoadRenderMesh full,compact,detail;graphics::AssetPreviewLimits compact_limits,detail_limits;compact_limits.compact_facade_panels=true;detail_limits.facade_detail_only=true;
 require(graphics::build_asset_preview_mesh(root,current.document,full,&error),error.c_str());
 require(graphics::build_asset_preview_mesh(root,current.document,compact,&error,compact_limits),error.c_str());
 require(graphics::build_asset_preview_mesh(root,current.document,detail,&error,detail_limits),error.c_str());
 auto partition=triangles(compact);const auto extra=triangles(detail);partition.insert(extra.begin(),extra.end());require(partition==triangles(full),"Compact + Detail exactly partition Near geometry/UV/materials");
 std::set<unsigned> native_type;
 for(const auto& v:full.vertices){const auto texture=((v.road_flags>>24)&127U)|((v.asset_material&(1U<<23)) && (v.asset_material&(1U<<7)) && !(v.asset_material&(1U<<30))?128U:0U);if((texture==175 || texture==176) && (v.asset_material&1))native_type.insert(texture);}
 require(native_type==std::set<unsigned>{175,176},"both native alpha typography slices reach production vertices");
 const auto saved_catalog=std::filesystem::temp_directory_path()/("gojo-polish-review-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 for(unsigned revision=1;revision<=4;++revision){
  const auto* doc=catalog.resolve({current.revision.id,revision});require(doc!=nullptr,"all Gojo revisions resolve");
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
  graphics::RoadRenderMesh quality_compact;
 for(auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}){
   graphics::RoadRenderMesh mesh;require(graphics::build_growable_building_mesh(world,catalog,root,nullptr,1,mesh,nullptr,&error,{},layer),error.c_str());
   const unsigned budget=layer==graphics::GrowableMeshLayer::Combined?24000:6000;
   require(mesh.vertices.size()<=budget && mesh.indices.size()/3<=budget/2,"unchanged Gojo LOD budgets");
   if(layer==graphics::GrowableMeshLayer::CompactBase)quality_compact=mesh;
   if(layer==graphics::GrowableMeshLayer::FarBase)require(graphics::exact_lod_surface(mesh,quality_compact),"uncertified Far changes visible surfaces");
   for(const auto& v:mesh.vertices)require(std::abs(v.position[0])<=7.002F && std::abs(v.position[2])<=10.002F,"complete site bounds retained");
   std::cout<<"LOD "<<int(layer)<<": "<<mesh.vertices.size()<<" vertices, "<<mesh.indices.size()/3<<" triangles\n";
  }
 }
 const auto far=assets::high_commercial::distant_document(current.document);require(far.mesh_path.empty(),"Far has no lettering/display OBJ");
 std::filesystem::remove_all(saved_catalog);
 std::cout<<"PASS: revision preservation, native type, rooftop equipment, lobby clearance, exact LOD partition, budgets and save compatibility\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}

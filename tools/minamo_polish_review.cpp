#include "tools/lod_review_checks.h"
#include "engine/assets/high_commercial.h"
#include "shaders/parcel_material.h"
#include "shaders/retail_operations.h"
#include "shaders/minamo_operations.h"
#include "engine/assets/growable_buildings.h"
#include "engine/building/direct_construction.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/asset_sky_visibility.h"
#include "engine/graphics/day_night.h"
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
 // Material-only rooftop distinction must not recolour the protected lettering.
 const auto& paint=current.document.materials[7];const auto& old_paint=previous->materials[7];
 require(paint.base_color==old_paint.base_color && paint.roughness==old_paint.roughness && paint.texture==old_paint.texture,"lettering material preserved");
 require(current.document.materials[37].name.starts_with("Architectural bare metal: "),"brushed steel semantic retained");
 unsigned coated_units=0;
 for(const auto& o:current.document.objects)if(o.name=="Detail rooftop air handling unit"){
  for(const auto face:o.face_materials)require(face!=7,"equipment paint separated from lettering");
  ++coated_units;
 }
 require(coated_units>0,"existing rooftop units still present");
 std::string error;if(!assets::validate(current.document,&error))throw std::runtime_error(error);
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
 unsigned routing_assets=0;
 for(const auto& entry:catalog.assets()){
  if(entry.revision.id==current.revision.id)continue;
  graphics::RoadRenderMesh other;
  if(!graphics::build_asset_preview_mesh(root,entry.document,other,&error))throw std::runtime_error(entry.document.name+": "+error);
  for(const auto& v:other.vertices){
   if((v.road_flags&0x80000000U)!=0U && (v.asset_material&0x80000000U)!=0U)
    if((v.road_profile&0xf0000000U)==0x50000000U && graphics::retail_profile(v.road_profile,v.asset_material))throw std::runtime_error(entry.document.name+": unexpected tall tag profile="+std::to_string(v.road_profile)+" flags="+std::to_string(v.road_flags)+" material="+std::to_string(v.asset_material));
   if((v.road_flags&0x80000000U)!=0U && ((v.road_flags>>24U)&127U)==0U &&
      (v.asset_material&0x01800000U)==graphics::authored_bare_metal_marker)
   throw std::runtime_error(entry.document.name+": unrelated material routed as bare metal flags="+std::to_string(v.asset_material)+" road="+std::to_string(v.road_flags));
  }
  ++routing_assets;
 }
 std::cout<<"PASS: no bare-metal routing on "<<routing_assets<<" other current catalog buildings\n";
 graphics::RoadRenderMesh full,compact,detail;graphics::AssetPreviewLimits compact_limits,detail_limits;compact_limits.compact_facade_panels=true;detail_limits.facade_detail_only=true;
 if(!(graphics::build_asset_preview_mesh(root,current.document,full,&error)))throw std::runtime_error(error);
 if(!(graphics::build_asset_preview_mesh(root,current.document,compact,&error,compact_limits)))throw std::runtime_error(error);
 if(!(graphics::build_asset_preview_mesh(root,current.document,detail,&error,detail_limits)))throw std::runtime_error(error);
 unsigned bare_vertices=0,dielectric_vertices=0;for(const auto& v:full.vertices){
  if((v.asset_material&0x01800000U)==graphics::authored_bare_metal_marker)++bare_vertices;else ++dielectric_vertices;
 }
 require(bare_vertices>0 && dielectric_vertices>bare_vertices,"bare-metal semantic must remain selective");
 unsigned movable_lettering=0;
 for(const auto& v:full.vertices)if(v.position[0]>8.15F && v.position[0]<9.45F && v.position[1]>.1F && v.position[1]<2.3F && v.position[2]>9.65F && v.position[2]<10.35F){
  require(graphics::retail_role(v.road_profile)==2U,"A-frame insert/lettering follows trading stand");
  require(!graphics::retail_role_visible(graphics::retail_role(v.road_profile),0U),"no floating A-frame lettering while closed");
  ++movable_lettering;
 }
 require(movable_lettering>0,"movable A-frame artwork present");
 unsigned tall_upper=0;
 for(const auto& v:full.vertices)if((v.road_profile&0xf0000000U)==0x50000000U){
  require(graphics::retail_profile(v.road_profile,v.asset_material),"tall profile must use existing retail schedule");
  const float y=float((v.road_profile>>8U)&127U)*(64.F/127.F);
  require(std::abs(y-v.position[1])<.253F,"upper-store local height not clamped to8m");
  if(v.position[1]>12.F)++tall_upper;
 }
 require(tall_upper>100,"upper storeys retain operational coordinates");
 unsigned task_fixtures=0,sales_fixtures=0;
 for(const auto& object:current.document.objects){task_fixtures+=object.name=="Detail Minamo ceiling work light [retail:task]";
  sales_fixtures+=object.name=="Detail Minamo ceiling sales light [retail:sales]";
 }
 require(task_fixtures==11 && sales_fixtures==22,"physical task and sales circuits span all storeys");
 require(!assets::high_commercial::minamo_operational(*previous),"old Minamo revision keeps old operation profile");
 // The room blocks noon sun at its rear while preserving a genuinely sunlit
 // aperture edge. Existing floor albedo remains the archived plaster material.
 unsigned open_wings=0;
 for(const auto& o:current.document.objects)if(o.name=="Fashion wing open sales volume [interior aperture +Z]"){
  const auto old=std::find_if(previous->objects.begin(),previous->objects.end(),[&](const auto& b){return b.name=="Fashion wing closed sales volume" && b.position[0]==o.position[0];});
  require(old!=previous->objects.end() && o.position==old->position && o.dimensions==old->dimensions && o.face_materials==old->face_materials,"external wing faces remain exact");
  ++open_wings;
 }
 require(open_wings==2,"both wings have genuine open interior fronts");
 unsigned ceiling_bays=0,floor_bays=0;std::set<unsigned> floor_finishes;
 for(const auto& o:current.document.objects) {
  if(o.name=="Detail Minamo recessed display ceiling") {
   ceiling_bays+=o.array_count[0]*o.array_count[1];
   require(o.position[2]+o.dimensions[2]*.5F<=8.151F,"ceiling remains behind existing glass");
   require(o.position[1]-o.dimensions[1]*.5F>8.5F && o.position[1]<8.72F,"real room ceiling preserves window head");
  }
  if(o.name=="Detail Minamo shallow display floor"){
   floor_bays+=o.array_count[0]*o.array_count[1];floor_finishes.insert(o.face_materials[0]);
   for(auto slot:o.face_materials)require(current.document.materials[slot].name.starts_with("Protected Minamo department floor ") && current.document.materials[slot].emission==0,"dedicated nonemissive department floor finish");
  }
 }
 require(ceiling_bays==21 && floor_bays==21 && floor_finishes.size()==3,"complete rooms and coherent department floor palette");
 require(current.document.materials[36].base_color==previous->materials[36].base_color,"atrium plaster unaffected by department floor finishes");
 auto shell_document=current.document;shell_document.mesh_path.clear();
 std::erase_if(shell_document.objects,[](const auto& o){return o.name!="Fashion wing open sales volume [interior aperture +Z]";});
 graphics::RoadRenderMesh shell;if(!(graphics::build_asset_preview_mesh(root,shell_document,shell,&error)))throw std::runtime_error(error);
 graphics::asset_sky_detail::SkyMesh shell_rays(shell);
 require(!shell_rays.blocked({-14.3F,7.25F,6.1F},{0,0,1}),"window aperture is real geometry");
 require(shell_rays.blocked({-16.85F,7.25F,6.1F},{0,0,1}),"original outer front infill closes side view");
 for(std::size_t i=0;i<shell.indices.size();i+=3){
  const auto&a=shell.vertices[shell.indices[i]];const auto&b=shell.vertices[shell.indices[i+1]];const auto&c=shell.vertices[shell.indices[i+2]];
  if(std::abs(a.position[2]-6.3F)>.0001F || std::abs(b.position[2]-6.3F)>.0001F || std::abs(c.position[2]-6.3F)>.0001F)continue;
  for(unsigned k=0;k<3;++k){const auto&v=shell.vertices[shell.indices[i+k]];const float center=v.position[0]<0?-10.5F:10.5F,top=v.position[0]<0?31.2F:26.8F;
   require(std::abs(v.road_coordinates[0]-(v.position[0]-center+6.5F)/current.document.materials[0].texture_scale_m)<.0001F &&
    std::abs(v.road_coordinates[1]-(top-v.position[1])/current.document.materials[0].texture_scale_m)<.0001F,"retained front infill original UVs");
  }
 }
 graphics::asset_sky_detail::SkyMesh occluders(full);
 auto sun=graphics::evaluate_solar_lighting(12.F).direction;sun[0]=-sun[0];sun[2]=-sun[2];
 require(occluders.blocked({-14.833F,5.82F,6.65F},sun),"real ceiling must shadow rear display floor");
 require(!occluders.blocked({-14.833F,5.82F,7.85F},sun),"window edge must retain direct sunlight");
 auto partition=triangles(compact);const auto extra=triangles(detail);partition.insert(extra.begin(),extra.end());require(partition==triangles(full),"Compact + Detail exactly partition Near geometry/UV/materials");
 bool new_texture=false,identity_atlas=false,banner_atlas=false;for(const auto& v:full.vertices){const auto texture=((v.road_flags>>24)&127U)|((v.asset_material&(1U<<23)) && (v.asset_material&(1U<<7)) && !(v.asset_material&(1U<<30))?128U:0U);new_texture|=texture==174;identity_atlas|=texture==172 && (v.asset_material&1);banner_atlas|=texture==173 && (v.asset_material&1);}
 require(new_texture,"new texture slice reaches production vertices");
 require(identity_atlas && banner_atlas,"new OBJ retains native lettering material/alpha/UV contract");
 const auto saved_catalog=std::filesystem::temp_directory_path()/("minamo-polish-review-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 for(unsigned revision=1;revision<=4;++revision){
  const auto* doc=catalog.resolve({current.revision.id,revision});require(doc!=nullptr,"all Minamo revisions resolve");
  const assets::PublishedBuildingAsset asset{{current.revision.id,revision},*doc};const auto spec=*building::direct_building_spec(asset);
  assets::PublishedAssetCatalog published;assets::AssetRevision published_ref;
  if(!(published.load_directory(saved_catalog,&error) && published.publish(*doc,saved_catalog,published_ref,&error)))throw std::runtime_error(error);
  require(published_ref==asset.revision,"publish archived revisions in original order");
  assets::GrowableBuildingCatalog placement_catalog;placement_catalog.append(published);
  building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&placement_catalog);
  const auto ref=world.create_direct_building(0,1,{0,0,spec.width,spec.depth,0},1,asset.revision,spec.base_cost,1);
  require(ref.id!=0,"place exact revision");std::vector<std::uint8_t> bytes;building::ParcelBuildingPersistentState decoded;
  require(persistence::encode_building_state(world.capture_persistent_state(),bytes) && persistence::decode_building_state(bytes,decoded),"save codec");
  building::ParcelBuildingSystem restored(1);restored.set_growable_asset_catalog(&catalog);require(restored.restore_persistent_state(decoded) && restored.asset_binding(ref.id)->revision==asset.revision,"save restores exact old/current revision");
  if(revision<4)continue;
  require(graphics::storefront_route(asset.revision,*doc).has_value(),"current entrance route retained");
  graphics::RoadRenderMesh restored_mesh;
  if(!graphics::build_growable_building_mesh(restored,catalog,root,nullptr,1,restored_mesh,nullptr,&error))throw std::runtime_error(error);
  require(std::any_of(restored_mesh.vertices.begin(),restored_mesh.vertices.end(),[](const auto& v){return (v.road_profile&0xf0000000U)==0x50000000U;}),"save restore retains tall retail circuits");
  graphics::RoadRenderMesh quality_compact;
 for(auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}){
   graphics::RoadRenderMesh mesh;if(!(graphics::build_growable_building_mesh(world,catalog,root,nullptr,1,mesh,nullptr,&error,{},layer)))throw std::runtime_error(error);
   if(layer==graphics::GrowableMeshLayer::Combined){
    unsigned metals=0;for(const auto& v:mesh.vertices)metals+=(v.asset_material&0x01800000U)==graphics::authored_bare_metal_marker;
    require(metals>0 && metals<mesh.vertices.size()/4,"placed-building lighting must not mark walls/signs as bare metal");
    require(std::any_of(mesh.vertices.begin(),mesh.vertices.end(),[](const auto& v){return graphics::authored_texture_index(v)==174U;}),"placed Minamo keeps its dedicated department photographs, not generic storefront texture");
   }
   const unsigned budget=layer==graphics::GrowableMeshLayer::Combined?12000:4500;
   if(mesh.vertices.size()>budget || mesh.indices.size()/3>budget/2)throw std::runtime_error("Minamo LOD budget layer="+std::to_string(int(layer))+" vertices="+std::to_string(mesh.vertices.size())+" triangles="+std::to_string(mesh.indices.size()/3));
   if(layer==graphics::GrowableMeshLayer::CompactBase)quality_compact=mesh;
   if(layer==graphics::GrowableMeshLayer::FarBase)require(graphics::exact_lod_surface(mesh,quality_compact),"uncertified Far changes visible surfaces");
   for(const auto& v:mesh.vertices)require(std::abs(v.position[0])<=20.002F && std::abs(v.position[2])<=16.002F,"complete site bounds retained");
   std::cout<<"LOD "<<int(layer)<<": "<<mesh.vertices.size()<<" vertices, "<<mesh.indices.size()/3<<" triangles\n";
  }
 }
 const auto far=assets::high_commercial::distant_document(current.document);require(far.mesh_path.empty(),"Far has no lettering/display OBJ");
 std::filesystem::remove_all(saved_catalog);
 std::cout<<"PASS: revision preservation, artwork bindings, display hierarchy, exact LOD partition, budgets and save compatibility\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}

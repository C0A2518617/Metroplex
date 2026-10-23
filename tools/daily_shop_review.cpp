#include "tools/lod_review_checks.h"
#include "engine/assets/growable_buildings.h"
#include "engine/building/direct_construction.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/storefront_pedestrians.h"
#include "engine/persistence/building_save.h"
#include <bit>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <numbers>
#include <set>
#include <stdexcept>
void check(bool ok,const std::string& e){if(!ok)throw std::runtime_error(e);}
using namespace metroplex;
std::multiset<std::array<std::uint64_t,3>> triangles(const graphics::RoadRenderMesh& m){
 std::multiset<std::array<std::uint64_t,3>> result;
 auto hash=[](const auto& v){std::uint64_t h=14695981039346656037ULL;auto mix=[&](std::uint32_t x){h^=x;h*=1099511628211ULL;};for(float x:v.position)mix(std::bit_cast<std::uint32_t>(x));for(float x:v.color)mix(std::bit_cast<std::uint32_t>(x));for(float x:v.road_coordinates)mix(std::bit_cast<std::uint32_t>(x));mix(v.road_profile);mix(v.road_flags);mix(v.asset_material);return h;};
 for(std::size_t t=0;t<m.indices.size();t+=3){std::array<std::uint64_t,3> tri{hash(m.vertices[m.indices[t]]),hash(m.vertices[m.indices[t+1]]),hash(m.vertices[m.indices[t+2]])};std::sort(tri.begin(),tri.end());result.insert(tri);}return result;
}
int main(int argc,char**argv)try{
 if(argc!=4)return 2;
 const auto slot=static_cast<unsigned>(std::stoul(argv[3]));
 std::filesystem::path root=argv[1],out=argv[2];std::filesystem::create_directories(out);
 assets::GrowableBuildingCatalog c;c.reset_to_builtins(assets::BuiltinBuildingRevisions::BeforeReferenceBatch);const auto&a=c.assets()[slot];std::string err;
 auto spec=*building::direct_building_spec(a);building::ParcelBuildingSystem w(1);w.set_growable_asset_catalog(&c);
 auto ref=w.create_direct_building(0,1,{0,0,spec.width,spec.depth,0},1,a.revision,spec.base_cost,1);
 if(!ref.id)return 3;
 check(assets::daily_shops::owns_lot(a.document),"current authored shop");
 std::set<unsigned> low;for(unsigned i=0;i<c.size();++i){const auto& d=c.assets()[i].document;if(d.growable.use==assets::GrowableBuildingUse::Commercial && d.growable.density==assets::GrowableBuildingDensity::Low)low.insert(i);}
 check(low==std::set<unsigned>{8,9,10,56,59,66,67,82,91,92,93},"exactly eleven selectable low-commercial types; archived revisions are not extra types");
 const auto previous=assets::daily_shops::previous_document(slot);
 const auto* published_previous=c.resolve({a.revision.id,assets::daily_shops::previous_revision(slot)});
 check(published_previous && assets::deterministic_hash(*published_previous)==assets::deterministic_hash(previous),"pre-loop published daily shop resolves unchanged");
 if(slot==82){const auto* old=c.resolve({a.revision.id,1});check(old!=nullptr,"teal rev1 archive");auto preserved=previous;preserved.objects.resize(old->objects.size());preserved.materials.resize(old->materials.size());preserved.provenance=old->provenance;for(auto& o:preserved.objects)if(const auto tag=o.name.find(" [retail:closed]");tag!=std::string::npos)o.name.resize(tag);check(assets::deterministic_hash(preserved)==assets::deterministic_hash(*old),"teal pre-loop exterior objects and materials unchanged except closed-state tags");}

 check(std::abs(spec.width-a.document.growable.footprint_width)<1.e-5 && std::abs(spec.depth-a.document.growable.footprint_depth)<1.e-5 && spec.photo_palette_variation,"exact direct site and palette");
 std::ifstream baseline(root.parent_path()/"references/visual/review_inputs/daily-shops-2026-10-12/baseline-document-hashes.txt");unsigned oldslot,rev;std::uint64_t hash;
 check(bool(baseline),"baseline available");
 while(baseline>>oldslot>>rev>>hash){const auto* old=c.resolve({assets::make_test_asset_uuid(0x47524F5741424C45ULL+oldslot),rev});check(old != nullptr,"archived document exists slot="+std::to_string(oldslot)+" revision="+std::to_string(rev));
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ == 14
 check(assets::deterministic_hash(*old)==hash,"GCC14 immutable document hash");
#endif
 }
 bool found=false;for(std::uint64_t seed=1;seed<2048;++seed){const auto pick=c.select(a.document.growable.use,a.document.growable.density,1,float(spec.width),float(spec.depth),seed);found|=pick && pick->revision==a.revision;
 const auto reject=c.select(a.document.growable.use,a.document.growable.density,1,float(spec.width-.1),float(spec.depth-.1),seed);check(!reject || reject->revision!=a.revision,"undersized site rejected");}
 check(found,"new shop reachable by growth");
 for(const auto& palette:a.document.appearances)for(const auto& m:palette.overrides)check(slot==82?(m.slot==1||m.slot==13):(m.slot==0||m.slot==8),"semantic palette protects glass products signs equipment");


 check(assets::validate(a.document,&err),err);
 auto object=[&](const char* name)->const assets::AssetObject&{const auto it=std::find_if(a.document.objects.begin(),a.document.objects.end(),[&](const auto& o){return o.name==name;});check(it!=a.document.objects.end(),std::string("required assembly: ")+name);return *it;};
 if(slot==82){const auto& slab=object("Site ground structural slab");const auto& approach=object("Teal flush entry walk");check(std::abs(slab.position[2]+slab.dimensions[2]*.5F-(approach.position[2]-approach.dimensions[2]*.5F))<1.e-5F,"teal new approach meets original floor without coplanar overlap");check(std::none_of(a.document.objects.begin(),a.document.objects.end(),[](const auto& o){return o.name=="Teal interior level floor";}),"teal uses original floor without duplicate overlay");}
 if(slot==93){const auto& condenser=object("Rear condenser enclosure");const auto& flue=object("Chinese diner outside exhaust riser");check(condenser.position[0]+condenser.dimensions[0]*.5F+.1F<flue.position[0]-flue.dimensions[0]*.5F,"kitchen flue clears condenser by at least0.1m");}
 if(slot==59){const auto& post=object("Restaurant roadside sign grounded post");const auto& sign=object("Restaurant roadside sign housing");check(std::abs(post.position[1]+post.dimensions[1]*.5F-(sign.position[1]-sign.dimensions[1]*.5F))<1.e-5F,"roadside sign rests on post without coplanar penetration");}

 graphics::RoadRenderMesh full,compact,details;graphics::AssetPreviewLimits compact_limits,detail_limits;compact_limits.compact_facade_panels=true;detail_limits.facade_detail_only=true;
 check(graphics::build_asset_preview_mesh(root,a.document,full,&err),err);
 check(graphics::build_asset_preview_mesh(root,a.document,compact,&err,compact_limits),err);
 check(graphics::build_asset_preview_mesh(root,a.document,details,&err,detail_limits),err);
 auto assembled=triangles(compact);const auto extra=triangles(details);assembled.insert(extra.begin(),extra.end());
 check(assembled==triangles(full),"Compact + Detail exactly partition Near geometry and metadata");
 const auto state=w.capture_persistent_state();std::vector<std::uint8_t> bytes;building::ParcelBuildingPersistentState decoded;
 check(persistence::encode_building_state(state,bytes) && persistence::decode_building_state(bytes,decoded),"save codec");
 building::ParcelBuildingSystem restored(1);restored.set_growable_asset_catalog(&c);
 check(restored.restore_persistent_state(decoded) && restored.asset_binding(ref.id)->revision==a.revision && restored.find(ref)->variation_seed==w.find(ref)->variation_seed,"save restores current revision and appearance seed");
 if(const auto* old=c.resolve({a.revision.id,1});slot<91 && old){
 const assets::PublishedBuildingAsset archived_asset{{a.revision.id,1},*old};const auto oldspec=*building::direct_building_spec(archived_asset);
 assets::PublishedAssetCatalog oldpublished;assets::AssetRevision oldpublished_ref;
 check(oldpublished.load_directory(out/"legacy-catalog",&err),err);
 check(oldpublished.publish(*old,out/"legacy-catalog",oldpublished_ref,&err),err);
 assets::GrowableBuildingCatalog oldcatalog;oldcatalog.append(oldpublished);
 building::ParcelBuildingSystem oldworld(1);oldworld.set_growable_asset_catalog(&oldcatalog);
 const auto oldref=oldworld.create_direct_building(0,1,{0,0,oldspec.width,oldspec.depth,0},1,archived_asset.revision,oldspec.base_cost,1);
 check(oldref.id!=0,"place archived document with original lot specification");
 const auto archived=oldworld.capture_persistent_state();
 check(persistence::encode_building_state(archived,bytes) && persistence::decode_building_state(bytes,decoded),"old save codec");
 check(restored.restore_persistent_state(decoded) && restored.asset_binding(oldref.id)->revision.revision==1 && c.resolve(restored.asset_binding(oldref.id)->revision)==old,"old save binding remains old revision");}
 const auto far_doc=assets::daily_shops::distant_document(a.document);
 std::ofstream far_inventory(out/"far-inventory.txt");
 far_inventory<<"Far is sealed architectural massing. Unused material definitions do not emit geometry.\n";
 for(const auto& o:far_doc.objects){
  far_inventory<<o.name<<" | kind="<<int(o.kind)<<"\n";
  check(o.kind==assets::AssetObjectKind::Box || o.kind==assets::AssetObjectKind::Plane,"Far architectural primitives only");
  for(const auto word:{"Interior","interior","shelf","counter","chair","garment","condenser","task light","ceiling","recycling","loaf","stool","register","blind","shutter"})
   check(o.name.find(word)==std::string::npos,"Far excludes shop furniture/equipment: "+o.name);
  for(const auto mat:o.face_materials)check(far_doc.materials[mat].base_color[3]==1.F,"Far used materials are opaque");
 }
 check(far_doc.mesh_path.empty() || (slot==56 && far_doc.mesh_path=="models/daily_shops/mugi_gable_v2.obj"),"Far imported path limited to closed external bakery gable");
 far_inventory<<"external_mesh="<<far_doc.mesh_path<<"\n";
 if(!assets::save_document(out/"shop-document.massetproj",a.document,&err)){std::cerr<<err;return 4;}
 std::ofstream report(out/"metrics.txt");report<<"name="<<a.document.name<<"\nuuid="<<assets::to_string(a.revision.id)<<"\nrevision="<<a.revision.revision<<"\nobjects="<<a.document.objects.size()<<"\nmaterials="<<a.document.materials.size()<<"\nappearances="<<a.document.appearances.size()<<"\nwidth="<<spec.width<<"\ndepth="<<spec.depth<<"\npreview_seed="<<w.find(ref)->variation_seed<<"\n";
 report<<"selected_appearance="<<assets::select_asset_appearance(a.document,w.find(ref)->variation_seed)->id<<"\nbinding_scale="<<w.asset_binding(ref.id)->scale<<"\n";
 graphics::RoadRenderMesh quality_compact;
 for(auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}){
  graphics::RoadRenderMesh m;graphics::GrowableBuildingMeshMetrics metrics;
  if(!graphics::build_growable_building_mesh(w,c,root,nullptr,1,m,&metrics,&err,{},layer)){std::cerr<<err;return 5;}
  check(m.vertices.size()<=(slot==82?20000:slot==59?5000:slot==67?6500:slot==66?6000:5000) && m.indices.size()/3<=(slot==82?10000:slot==59?2500:slot==67?3300:slot==66?3000:2500),"Near budget: vertices="+std::to_string(m.vertices.size())+" triangles="+std::to_string(m.indices.size()/3));
  for(const auto& v:m.vertices)check(std::abs(v.position[0])<=spec.width*.5+.002 && std::abs(v.position[2])<=spec.depth*.5+.002,"mesh within complete site");
  if(layer==graphics::GrowableMeshLayer::CompactBase)check(m.vertices.size()<=(slot==82?10000:slot==59?3000:slot==67?4500:slot==66?3200:3000),"Compact budget: vertices="+std::to_string(m.vertices.size()));
  if(layer==graphics::GrowableMeshLayer::CompactBase)quality_compact=m;
  if(layer==graphics::GrowableMeshLayer::FarBase)check(graphics::exact_lod_surface(m,quality_compact),"uncertified Far must preserve compact geometry, colours and UVs");
  const std::string name=layer==graphics::GrowableMeshLayer::Combined?"near":layer==graphics::GrowableMeshLayer::CompactBase?"compact":"far";
  std::ofstream f(out/("shop-"+name+".mesh"));f<<std::setprecision(9)<<m.vertices.size()<<' '<<m.indices.size()<<'\n';
  for(const auto&v:m.vertices){for(float p:v.position)f<<p<<' ';for(float p:v.color)f<<p<<' ';f<<v.road_profile<<' '<<v.road_flags<<' '<<v.road_coordinates[0]<<' '<<v.road_coordinates[1]<<' '<<v.asset_material<<'\n';}for(auto i:m.indices)f<<i<<' ';
  report<<name<<"_vertices="<<m.vertices.size()<<"\n"<<name<<"_triangles="<<m.indices.size()/3<<"\n"<<name<<"_dressed_props="<<metrics.dressed_props<<"\n";
 }
 if(slot==59 || slot==93 || slot==82){
  std::ofstream palettes(out/"palettes.json");palettes<<"[";
  for(std::size_t i=0;i<a.document.appearances.size();++i){
   std::uint64_t seed=1;while(seed<100000 && assets::select_asset_appearance(a.document,seed)->id!=a.document.appearances[i].id)++seed;check(seed<100000,"palette seed reachable");
   building::ParcelBuildingSystem pw(1);pw.set_growable_asset_catalog(&c);auto pr=pw.create_direct_building(0,1,{0,0,spec.width,spec.depth,0},1,a.revision,spec.base_cost,1,seed);check(pr.id!=0,"palette review placement");
   graphics::RoadRenderMesh m;check(graphics::build_growable_building_mesh(pw,c,root,nullptr,1,m,nullptr,&err),err);
   std::ofstream f(out/("shop-palette"+std::to_string(i)+".mesh"));f<<std::setprecision(9)<<m.vertices.size()<<' '<<m.indices.size()<<'\n';for(const auto&v:m.vertices){for(float p:v.position)f<<p<<' ';for(float p:v.color)f<<p<<' ';f<<v.road_profile<<' '<<v.road_flags<<' '<<v.road_coordinates[0]<<' '<<v.road_coordinates[1]<<' '<<v.asset_material<<'\n';}for(auto index:m.indices)f<<index<<' ';
   if(i)palettes<<",";palettes<<"{\"index\":"<<i<<",\"id\":\""<<a.document.appearances[i].id<<"\",\"seed\":"<<seed<<"}";
  }palettes<<"]";
  const auto route=graphics::storefront_route(a.revision,a.document);check(route.has_value(),"valid authored route");std::ofstream path(out/"route.json");path<<std::setprecision(9)<<"{\"schedule\":"<<route->schedule<<",\"points\":[";int n=0;for(const auto& stop:route->waypoints){if(n++)path<<",";path<<"["<<stop.position.x<<","<<stop.position.y<<","<<stop.position.z<<"]";}path<<"],\"reserved_width\":0.8,\"max_visible_people\":12}";
 }
 std::ofstream cams(out/"cameras.json");cams<<std::setprecision(12)<<"[";int n=0;
 for(auto name:{"near","medium","front","rear","left","right","roof"}){graphics::RoadCamera cam;cam.world_height=std::string(name)=="medium"?(slot==59?55:slot==67||slot==82?45:30):std::string(name)=="roof"?(slot==59?32:slot==82?26:slot==67?25:16):(slot==59?28:slot==82?24:slot==67?20:slot==91||slot==93?15:12);cam.pitch=std::string(name)=="front"?1.40:1.02;cam.yaw=std::string(name)=="left"?-std::numbers::pi*.5:std::string(name)=="right"?std::numbers::pi*.5:std::string(name)=="front"?std::numbers::pi:std::string(name)=="rear"?-.55:std::numbers::pi-.55;if(std::string(name)=="roof")cam.pitch=.35;cam.target_height=0;cam.allow_horizon=true;graphics::sanitize_camera(cam,2,250000);auto eye=cam.eye_position();if(n++)cams<<",";cams<<"{\"name\":\""<<name<<"\",\"world_height\":"<<cam.world_height<<",\"pitch\":"<<cam.pitch<<",\"yaw\":"<<cam.yaw<<",\"distance\":"<<cam.distance<<",\"vertical_fov\":"<<cam.vertical_fov<<",\"near_clip\":"<<cam.near_clip_distance()<<",\"eye\":["<<eye[0]<<","<<eye[1]<<","<<eye[2]<<"],\"target\":[0,0,0]}";}cams<<"]";
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}

#include "tools/lod_review_checks.h"
#include "engine/assets/growable_buildings.h"
#include "engine/building/direct_construction.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/storefront_pedestrians.h"
#include "engine/persistence/building_save.h"
#include <bit>
#include <chrono>
#include "shaders/retail_operations.h"
#include "engine/assets/medium_commercial.h"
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
 check(assets::medium_commercial::owns_lot(a.document),"current authored shop");
 check(a.revision.revision==assets::medium_commercial::revision(slot),"published revision follows reviewed medium catalog");
 const auto frozen_revision2=assets::medium_commercial::document_revision2(slot);
 if(a.revision.revision>2){
  const auto* previous_revision2=c.resolve({a.revision.id,2});
  check(previous_revision2!=nullptr,"revision2 remains resolvable for saved buildings");
  check(assets::deterministic_hash(*previous_revision2)==assets::deterministic_hash(frozen_revision2),"saved revision2 retains its original authored document");
  const assets::PublishedBuildingAsset old_asset{{a.revision.id,2},*previous_revision2};
  const auto old_spec=*building::direct_building_spec(old_asset);
  assets::PublishedAssetCatalog old_published;assets::AssetRevision old_published_ref;
  check(old_published.load_directory(out/"revision2-save-catalog",&err),err);
  const auto* first_revision=c.resolve({a.revision.id,1});
  check(first_revision!=nullptr,"revision1 available to reproduce original publication sequence");
  check(old_published.publish(*first_revision,out/"revision2-save-catalog",old_published_ref,&err),err);
  check(old_published.publish(*previous_revision2,out/"revision2-save-catalog",old_published_ref,&err),err);
  check(old_published_ref==old_asset.revision,"temporary historical catalog preserves revision2 identity");
  assets::GrowableBuildingCatalog old_catalog;old_catalog.append(old_published);
  building::ParcelBuildingSystem old_world(1);old_world.set_growable_asset_catalog(&old_catalog);
  const auto old_ref=old_world.create_direct_building(0,1,{0,0,old_spec.width,old_spec.depth,0},1,old_asset.revision,old_spec.base_cost,1,37);
  check(old_ref.id!=0,"place revision2 using its historical published catalog");
  std::vector<std::uint8_t> old_bytes;building::ParcelBuildingPersistentState old_decoded;
  check(persistence::encode_building_state(old_world.capture_persistent_state(),old_bytes) && persistence::decode_building_state(old_bytes,old_decoded),"revision2 save codec");
  building::ParcelBuildingSystem old_restored(1);old_restored.set_growable_asset_catalog(&c);
  check(old_restored.restore_persistent_state(old_decoded) && old_restored.asset_binding(old_ref.id)->revision==old_asset.revision,"revision2 save reload does not upgrade appearance");
 }
 std::set<unsigned> medium;for(unsigned i=0;i<c.size();++i){const auto& d=c.assets()[i].document;if(d.growable.use==assets::GrowableBuildingUse::Commercial && d.growable.density==assets::GrowableBuildingDensity::Medium)medium.insert(i);}
 check(medium==std::set<unsigned>{11,12,39,41,49,50,53,58,68,73,75},"exact eleven medium commercial slots");
 check(w.find(ref)->residential_capacity==0 && w.find(ref)->office_capacity==0,"visual housing/clinics add no residential or office simulation");
 check(w.find(ref)->floor_count==5 && std::abs(w.find(ref)->commercial_capacity-spec.width*spec.depth*.55*5/32)<1.e-8,"existing area-based five-floor commercial employment model");

 check(std::abs(spec.width-a.document.growable.footprint_width)<1.e-5 && std::abs(spec.depth-a.document.growable.footprint_depth)<1.e-5 && spec.photo_palette_variation,"exact direct site and palette");
 std::ifstream baseline(root.parent_path()/"references/visual/review_inputs/daily-shops-2026-10-12/baseline-document-hashes.txt");unsigned oldslot,rev;std::uint64_t hash;
 check(bool(baseline),"baseline available");
 while(baseline>>oldslot>>rev>>hash){const auto* old=c.resolve({assets::make_test_asset_uuid(0x47524F5741424C45ULL+oldslot),rev});check(old != nullptr,"archived document exists slot="+std::to_string(oldslot)+" revision="+std::to_string(rev));
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ == 14
 check(assets::deterministic_hash(*old)==hash,"GCC14 immutable document hash");
#endif
 }
 std::ifstream previous(root.parent_path()/"references/visual/review_inputs/medium-commercial-batch4-2026-10-12/baseline-current-hashes.txt");
 std::uint64_t oldmesh;check(bool(previous),"current baseline exists");
 while(previous>>oldslot>>rev>>hash>>oldmesh){const auto* old=c.resolve({assets::make_test_asset_uuid(0x47524F5741424C45ULL+oldslot),rev});check(old!=nullptr,"all previous current revisions retained");
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ == 14
 check(assets::deterministic_hash(*old)==hash,"all previous current documents unchanged");
 graphics::RoadRenderMesh m;check(graphics::build_asset_preview_mesh(root,*old,m,&err),err);
 std::uint64_t h=1469598103934665603ULL;auto mix=[&](std::uint32_t v){h=(h^v)*1099511628211ULL;};
 for(const auto&v:m.vertices){for(float p:v.position)mix(std::bit_cast<std::uint32_t>(p));for(float p:v.color)mix(std::bit_cast<std::uint32_t>(p));for(float p:v.road_coordinates)mix(std::bit_cast<std::uint32_t>(p));mix(v.road_profile);mix(v.road_flags);mix(v.asset_material);}for(auto i:m.indices)mix(i);
 check(h==oldmesh,"all previous current Near meshes unchanged");
#endif
 }
 bool found=false;for(std::uint64_t seed=1;seed<2048;++seed){const auto pick=c.select(a.document.growable.use,a.document.growable.density,2,float(spec.width),float(spec.depth),seed);found|=pick && pick->revision==a.revision;
 const auto reject=c.select(a.document.growable.use,a.document.growable.density,2,float(spec.width-.1),float(spec.depth-.1),seed);check(!reject || reject->revision!=a.revision,"undersized site rejected");}
 check(found,"new shop reachable by growth");
 for(const auto& palette:a.document.appearances)for(const auto& m:palette.overrides)check(m.slot==0||m.slot==1,"semantic palette protects glass products signs equipment");


 if(!assets::validate(a.document,&err))throw std::runtime_error("current medium validation slot="+std::to_string(slot)+" objects="+std::to_string(a.document.objects.size())+": "+err);
 if(slot==49){unsigned balconies=0;for(const auto& o:a.document.objects)if(o.name=="Residential cantilever balcony slab" || o.name=="Residential solid balcony parapet"){check(o.position[0]==0 && o.dimensions[0]>=10.F,"balcony floor/guard cover all three full-height front openings");++balconies;}check(balconies==8,"four complete balcony floor and guard pairs");}


 graphics::RoadRenderMesh full,compact,details;graphics::AssetPreviewLimits compact_limits,detail_limits;compact_limits.compact_facade_panels=true;detail_limits.facade_detail_only=true;
 check(graphics::build_asset_preview_mesh(root,a.document,full,&err),err);
 check(graphics::build_asset_preview_mesh(root,a.document,compact,&err,compact_limits),err);
 check(graphics::build_asset_preview_mesh(root,a.document,details,&err,detail_limits),err);
 bool common=false,shop=false;for(const auto& v:full.vertices)if(graphics::retail_profile(v.road_profile,v.asset_material)){const auto schedule=graphics::retail_schedule_index(v.road_profile);common|=schedule==3;shop|=schedule==assets::medium_commercial::schedule(a.document);}
 check(common && shop,"independent common/residential and shop circuits exist");
 check(graphics::retail_state(0,20)==2 && graphics::retail_state(0,20.5F)==0 && graphics::retail_state(3,1)==1,"closing boundary and independent midnight circuit");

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
 for(unsigned seed=1;seed<64;++seed){const auto appearance=assets::resolve_asset_appearance(a.document,seed);const auto distant=assets::medium_commercial::distant_document(appearance.document);for(std::size_t m=0;m<distant.materials.size();++m)check(distant.materials[m].base_color==appearance.document.materials[m].base_color && distant.materials[m].texture==appearance.document.materials[m].texture && distant.materials[m].emission==appearance.document.materials[m].emission,"Far preserves resolved semantic materials across all palettes");}
 if(slot==73){std::set<unsigned> circuits;for(const auto& o:a.document.objects)circuits.insert(assets::medium_commercial::object_schedule(a.document,o.name));check(circuits.contains(1) && circuits.contains(2) && circuits.contains(3),"dining mixed tenant circuits");for(const auto& o:a.document.objects)if(o.name.starts_with("Vertical dining pylon")){const auto floor=unsigned(std::lround((o.position[1]-5.F)/3.15F));check(assets::medium_commercial::object_schedule(a.document,o.name)==(floor%2?1U:2U),"blade signs follow their own floor tenant rather than the whole building");}check(graphics::retail_state(1,1)==1 && graphics::retail_state(2,1)==0 && graphics::retail_state(1,3)==0,"late karaoke stays open after dining closes");}
 if(slot==11 || slot==39 || slot==73){check(assets::medium_commercial::lighting_region(a.document)==15,"shared medium region avoids four-bit ordinal exhaustion");for(const auto& v:full.vertices)if(graphics::retail_profile(v.road_profile,v.asset_material))check(((v.asset_material>>3)&15)==15,"shared lighting marker emitted");}
 if(assets::medium_commercial::broad_site(slot)){
  check(assets::medium_commercial::lighting_region(a.document)==14,"shared broad sales pocket marker");
  bool clear_glass=false;
  for(const auto& v:full.vertices){if(graphics::retail_profile(v.road_profile,v.asset_material))check(((v.asset_material>>3)&15)==14,"broad lighting marker emitted");clear_glass|=(v.asset_material&0x40000080U)==0x40000080U;}
  check(clear_glass,"broad display windows use production clear glazing marker");
  if(slot==53)check(assets::medium_commercial::schedule(a.document)==2 && graphics::retail_state(2,21)==1 && graphics::retail_state(2,3)==0,"supermarket evening trade and overnight closure");
 }
 if(assets::medium_commercial::final_site(slot)){
  const unsigned expected_region=slot==68?14U:13U;
  check(assets::medium_commercial::lighting_region(a.document)==expected_region,"final uses bounded shared lighting region");
  bool clear_glass=false;
  for(const auto& v:full.vertices){if(graphics::retail_profile(v.road_profile,v.asset_material))check(((v.asset_material>>3)&15)==expected_region,"final lighting marker reaches production mesh");clear_glass|=(v.asset_material&0x40000080U)==0x40000080U;}
  check(clear_glass,"final ground glazing uses production transparency marker");
  for(const auto& o:a.document.objects)if(o.name=="Specialist continuous stockroom floor" || o.name=="Amusement acoustic floor")check(o.dimensions[0]<=2*assets::medium_commercial::layout(slot).half-.44F,"upper slabs stay inside solid side walls without coplanar exterior bands");
  if(slot==41){
   check(assets::medium_commercial::schedule(a.document)==3 && graphics::retail_state(3,3)==1,"hotel lobby stays open overnight");
   unsigned late=0,quiet=0,dark=0;
   for(const auto& o:a.document.objects){if(o.name.starts_with("Upper hotel guest")){check(assets::medium_commercial::object_schedule(a.document,o.name)==1,"guest windows independent of lobby");++late;}if(o.name.starts_with("Common hotel night reader"))++quiet;if(o.name.starts_with("Upper hotel unoccupied"))++dark;}
   check(late>0 && quiet>0 && dark>0,"hotel occupied night-reader and unoccupied windows coexist");
   std::vector<const assets::AssetObject*> approaches;
   for(const auto& o:a.document.objects)if(o.name=="Flush public approach" || o.name=="Common hotel drop-off paved apron")approaches.push_back(&o);
   for(std::size_t i=0;i<approaches.size();++i)for(std::size_t j=i+1;j<approaches.size();++j){const auto& x=*approaches[i];const auto& y=*approaches[j];
    const float overlap_x=(x.dimensions[0]+y.dimensions[0])*.5F-std::abs(x.position[0]-y.position[0]);
    const float overlap_z=(x.dimensions[2]+y.dimensions[2])*.5F-std::abs(x.position[2]-y.position[2]);
    check(overlap_x<=0 || overlap_z<=0,"hotel vehicle apron does not stack coplanar pedestrian approach surfaces");
   }
  }
  if(slot==75){check(assets::medium_commercial::schedule(a.document)==2,"amusement lobby spans karaoke hours");for(const auto& o:a.document.objects)if(o.name.starts_with("Interior arcade screen") || o.name.starts_with("Arcade directory"))check(assets::medium_commercial::object_schedule(a.document,o.name)==0,"arcade signs/screens shut before karaoke");}
 }
 const auto far_doc=assets::medium_commercial::distant_document(a.document);
 std::ofstream far_inventory(out/"far-inventory.txt");
 far_inventory<<"Far is sealed architectural massing. Unused material definitions do not emit geometry.\n";
 for(const auto& o:far_doc.objects){
  far_inventory<<o.name<<" | kind="<<int(o.kind)<<"\n";
  check(o.kind==assets::AssetObjectKind::Box || o.kind==assets::AssetObjectKind::Plane,"Far architectural primitives only");
  for(const auto word:{"Interior","interior","shelf","counter","chair","garment","condenser","task light","ceiling","recycling","loaf","stool","register","blind","shutter"})
   check(o.name.find(word)==std::string::npos,"Far excludes shop furniture/equipment: "+o.name);
  for(const auto mat:o.face_materials)check(far_doc.materials[mat].base_color[3]==1.F,"Far used materials are opaque");
 }
 check(far_doc.mesh_path.empty(),"Far imported path limited to closed external bakery gable");
 far_inventory<<"external_mesh="<<far_doc.mesh_path<<"\n";
 if(!assets::save_document(out/"shop-document.massetproj",a.document,&err)){std::cerr<<err;return 4;}
 std::ofstream report(out/"metrics.txt");report<<"name="<<a.document.name<<"\nuuid="<<assets::to_string(a.revision.id)<<"\nrevision="<<a.revision.revision<<"\nobjects="<<a.document.objects.size()<<"\nmaterials="<<a.document.materials.size()<<"\nappearances="<<a.document.appearances.size()<<"\nwidth="<<spec.width<<"\ndepth="<<spec.depth<<"\npreview_seed="<<w.find(ref)->variation_seed<<"\n";
 report<<"selected_appearance="<<assets::select_asset_appearance(a.document,w.find(ref)->variation_seed)->id<<"\nbinding_scale="<<w.asset_binding(ref.id)->scale<<"\n";
 graphics::RoadRenderMesh quality_compact;
 for(auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}){
  graphics::RoadRenderMesh m;graphics::GrowableBuildingMeshMetrics metrics;
  if(!graphics::build_growable_building_mesh(w,c,root,nullptr,1,m,&metrics,&err,{},layer)){std::cerr<<err;return 5;}
  check(m.vertices.size()<=24000 && m.indices.size()/3<=12000,"five-floor Near budget: vertices="+std::to_string(m.vertices.size())+" triangles="+std::to_string(m.indices.size()/3));
  for(const auto& v:m.vertices)check(std::abs(v.position[0])<=spec.width*.5+.002 && std::abs(v.position[2])<=spec.depth*.5+.002,"mesh within complete site");
  if(layer==graphics::GrowableMeshLayer::CompactBase)check(m.vertices.size()<=(assets::medium_commercial::refined_lod(a.document)?8000:15000) && m.indices.size()/3<=(assets::medium_commercial::refined_lod(a.document)?4000:7500),"five-floor Compact budget: vertices="+std::to_string(m.vertices.size())+" triangles="+std::to_string(m.indices.size()/3));
  if(layer==graphics::GrowableMeshLayer::CompactBase)quality_compact=m;
  if(layer==graphics::GrowableMeshLayer::FarBase)check(graphics::exact_lod_surface(m,quality_compact),"uncertified Far must preserve compact geometry, colours and UVs");
  const std::string name=layer==graphics::GrowableMeshLayer::Combined?"near":layer==graphics::GrowableMeshLayer::CompactBase?"compact":"far";
  std::ofstream f(out/("shop-"+name+".mesh"));f<<std::setprecision(9)<<m.vertices.size()<<' '<<m.indices.size()<<'\n';
  for(const auto&v:m.vertices){for(float p:v.position)f<<p<<' ';for(float p:v.color)f<<p<<' ';f<<v.road_profile<<' '<<v.road_flags<<' '<<v.road_coordinates[0]<<' '<<v.road_coordinates[1]<<' '<<v.asset_material<<'\n';}for(auto i:m.indices)f<<i<<' ';
  report<<name<<"_vertices="<<m.vertices.size()<<"\n"<<name<<"_triangles="<<m.indices.size()/3<<"\n"<<name<<"_dressed_props="<<metrics.dressed_props<<"\n";
 }
 {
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
 building::ParcelBuildingSystem block(1);block.set_growable_asset_catalog(&c);
 for(unsigned i=0;i<12;++i){const auto& ba=c.assets()[(slot==49 || slot==50)?assets::medium_commercial::indices[i%2]:std::array<std::size_t,3>{68,41,75}[i%3]];auto bs=*building::direct_building_spec(ba);check(block.create_direct_building(0,1,{double(i%4)*32,double(i/4)*30,bs.width,bs.depth,0},1,ba.revision,bs.base_cost,1,i+1).id!=0,"12-building mixed block placement");}
 for(auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}){graphics::RoadRenderMesh m;const auto start=std::chrono::steady_clock::now();check(graphics::build_growable_building_mesh(block,c,root,nullptr,1,m,nullptr,&err,{},layer),err);report<<"block12_layer="<<int(layer)<<" vertices="<<m.vertices.size()<<" triangles="<<m.indices.size()/3<<" generation_cpu_ms="<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()<<" GPU=unmeasured\n";}
 std::ofstream cams(out/"cameras.json");cams<<std::setprecision(12)<<"[";int n=0;
 for(auto name:{"near","medium","front","rear","left","right","roof"}){graphics::RoadCamera cam;cam.world_height=std::string(name)=="medium"?65:std::string(name)=="roof"?50:(assets::medium_commercial::broad_site(slot)||assets::medium_commercial::final_site(slot))?42:32;cam.pitch=std::string(name)=="front"?1.40:1.02;cam.yaw=std::string(name)=="left"?-std::numbers::pi*.5:std::string(name)=="right"?std::numbers::pi*.5:std::string(name)=="front"?std::numbers::pi:std::string(name)=="rear"?-.55:std::numbers::pi-.55;if(std::string(name)=="roof")cam.pitch=.35;cam.target_height=7;cam.allow_horizon=true;graphics::sanitize_camera(cam,2,250000);auto eye=cam.eye_position();if(n++)cams<<",";cams<<"{\"name\":\""<<name<<"\",\"world_height\":"<<cam.world_height<<",\"pitch\":"<<cam.pitch<<",\"yaw\":"<<cam.yaw<<",\"distance\":"<<cam.distance<<",\"vertical_fov\":"<<cam.vertical_fov<<",\"near_clip\":"<<cam.near_clip_distance()<<",\"eye\":["<<eye[0]<<","<<eye[1]<<","<<eye[2]<<"],\"target\":[0,7,0]}";}cams<<"]";
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}

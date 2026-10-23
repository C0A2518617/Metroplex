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
#include "shaders/retail_surface_wear.h"
#include "engine/assets/high_commercial.h"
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
 check(assets::high_commercial::owns_lot(a.document),"current authored shop");
 std::set<unsigned> high;for(unsigned i=0;i<c.size();++i){const auto& d=c.assets()[i].document;if(d.growable.use==assets::GrowableBuildingUse::Commercial && d.growable.density==assets::GrowableBuildingDensity::High)high.insert(i);}
 check(high==std::set<unsigned>{13,14,32,33,45,46,60,69,74,76},"exact ten high commercial slots");
 check(w.find(ref)->residential_capacity==0 && w.find(ref)->office_capacity==0,"visual housing/clinics add no residential or office simulation");
 check(w.find(ref)->floor_count==12 && std::abs(w.find(ref)->commercial_capacity-spec.width*spec.depth*.55*12/32)<1.e-8,"existing area-based high-commercial commercial employment model");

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
 bool found=false;for(std::uint64_t seed=1;seed<2048;++seed){const auto pick=c.select(a.document.growable.use,a.document.growable.density,3,float(spec.width),float(spec.depth),seed);found|=pick && pick->revision==a.revision;
 const auto reject=c.select(a.document.growable.use,a.document.growable.density,3,float(spec.width-.1),float(spec.depth-.1),seed);check(!reject || reject->revision!=a.revision,"undersized site rejected");}
 check(found,"new shop reachable by growth");
 std::vector<graphics::GrowableBuildingPhysicalBounds> physical;
 check(graphics::capture_growable_building_physical_bounds(w,c,root,nullptr,0,physical,nullptr,&err),err);
 check(physical.size()==1 && std::abs(physical[0].width-spec.width)<.01 && std::abs(physical[0].depth-spec.depth)<.01,"current successor picking bounds match complete real-scale site");

 if(slot==45){
  for(std::uint64_t seed=1;seed<256;++seed)check(!c.select(assets::GrowableBuildingUse::Commercial,assets::GrowableBuildingDensity::High,3,13,11,seed),"complete high-commercial sites never shrink into 13x11 lots");
  unsigned landings=0,doors=0;
  // Published rev2 keeps its exterior stair; rev3 follows the reference's
  // closed side wall with an internal stair headhouse instead.
  const auto archived=assets::high_commercial::revision2_document(45);
  for(const auto& o:archived.objects){
   if(o.name=="Ekimae stair supported floor landing"){++landings;check(o.position[0]-o.dimensions[0]*.5F<3.9F,"external landing overlaps building wall");}
   if(o.name=="Detail Ekimae stair access doorway")++doors;
  }
  check(landings==12 && doors==12,"all exterior stair floors retain connected landings and access doors");
 }
 bool naturally_grown=false;
 for(std::uint64_t seed=1;seed<=512 && !naturally_grown;++seed){
  building::ParcelBuildingConfig config;config.seed=seed;config.chunk_world_size=128;config.minimum_area=20;config.minimum_frontage=4;config.maximum_frontage=64;config.usable_depth=64;
  building::ParcelBuildingSystem growth(1,config);growth.set_growable_asset_catalog(&c);
  building::ParcelFormationInput formation;formation.use_explicit_candidates=true;
  building::ParcelFormationInput::Candidate candidate;candidate.footprint={64,64,spec.width,spec.depth,0};candidate.road_id=1;candidate.municipality=1;candidate.land_use=building::BuildingUse::Commercial;candidate.road_access=1;candidate.terrain_suitability=1;candidate.maximum_density=building::DevelopmentDensity::High;formation.candidates.push_back(candidate);
  if(growth.rebuild_dirty(std::span{&formation,1})!=1 || growth.parcels().size()!=1)continue;
  building::ParcelDevelopmentInput market;market.demand[std::size_t(building::BuildingUse::Commercial)]=1;market.land_value=market.accessibility=market.rail_accessibility=market.freight_accessibility=market.civic_quality=market.municipality_condition=1;market.utility_service={1,1,1,1,1};
  for(std::uint64_t tick=0;tick<64 && growth.buildings().empty();++tick)(void)growth.tick(tick,std::span{&market,1},true);
  if(growth.buildings().empty())continue;
  const auto& entity=growth.buildings().front();const auto* binding=growth.asset_binding(entity.id);
  if(!binding || binding->revision!=a.revision)continue;
  check(binding->scale==1 && entity.floor_count==12 && std::abs(entity.commercial_capacity-spec.width*spec.depth*.55*12/32)<1.e-8,"natural growth preserves exact site scale and commercial capacity model");naturally_grown=true;
 }
 check(naturally_grown,"current successor actually selected through normal development ticks");
 for(const auto& palette:a.document.appearances)for(const auto& m:palette.overrides)check(m.slot==0||m.slot==1,"semantic palette protects glass products signs equipment");


 check(assets::validate(a.document,&err),err);
 if(assets::high_commercial::reference_improved(slot)){
  const auto previous_revision=assets::high_commercial::previous_revision(slot);
  const auto* previous_asset=c.resolve({a.revision.id,previous_revision});
  check(previous_asset && assets::deterministic_hash(*previous_asset)==assets::deterministic_hash(assets::high_commercial::previous_document(slot)),"pre-reference high-commercial document preserved exactly");
 }


 graphics::RoadRenderMesh full,compact,details;graphics::AssetPreviewLimits compact_limits,detail_limits;compact_limits.compact_facade_panels=true;detail_limits.facade_detail_only=true;
 check(graphics::build_asset_preview_mesh(root,a.document,full,&err),err);
 check(graphics::build_asset_preview_mesh(root,a.document,compact,&err,compact_limits),err);
 check(graphics::build_asset_preview_mesh(root,a.document,details,&err,detail_limits),err);
 bool common=false,shop=false;for(const auto& v:full.vertices)if(graphics::retail_profile(v.road_profile,v.asset_material)){const auto schedule=graphics::retail_schedule_index(v.road_profile);common|=schedule==3;shop|=schedule==assets::high_commercial::schedule(a.document);}
 check(common && shop,"independent common/residential and shop circuits exist");
 check(graphics::retail_state(0,20)==2 && graphics::retail_state(0,20.5F)==0 && graphics::retail_state(3,1)==1,"closing boundary and independent midnight circuit");

 auto assembled=triangles(compact);const auto extra=triangles(details);assembled.insert(extra.begin(),extra.end());
 check(assembled==triangles(full),"Compact + Detail exactly partition Near geometry and metadata");
 const auto state=w.capture_persistent_state();std::vector<std::uint8_t> bytes;building::ParcelBuildingPersistentState decoded;
 check(persistence::encode_building_state(state,bytes) && persistence::decode_building_state(bytes,decoded),"save codec");
 building::ParcelBuildingSystem restored(1);restored.set_growable_asset_catalog(&c);
 check(restored.restore_persistent_state(decoded) && restored.asset_binding(ref.id)->revision==a.revision && restored.find(ref)->variation_seed==w.find(ref)->variation_seed,"save restores current revision and appearance seed");
 for(unsigned old_revision=1;old_revision<a.revision.revision;++old_revision) if(const auto* old=c.resolve({a.revision.id,old_revision});slot<91 && old){
 const assets::PublishedBuildingAsset archived_asset{{a.revision.id,old_revision},*old};const auto oldspec=*building::direct_building_spec(archived_asset);
 assets::PublishedAssetCatalog oldpublished;assets::AssetRevision oldpublished_ref;
 check(oldpublished.load_directory(out/"legacy-catalog",&err),err);
 check(oldpublished.publish(*old,out/"legacy-catalog",oldpublished_ref,&err),err);
 assets::GrowableBuildingCatalog oldcatalog;oldcatalog.append(oldpublished);
 building::ParcelBuildingSystem oldworld(1);oldworld.set_growable_asset_catalog(&oldcatalog);
 const auto oldref=oldworld.create_direct_building(0,1,{0,0,oldspec.width,oldspec.depth,0},1,archived_asset.revision,oldspec.base_cost,1);
 check(oldref.id!=0,"place archived document with original lot specification");
 const auto archived=oldworld.capture_persistent_state();
 check(persistence::encode_building_state(archived,bytes) && persistence::decode_building_state(bytes,decoded),"old save codec");
 check(restored.restore_persistent_state(decoded) && restored.asset_binding(oldref.id)->revision.revision==old_revision && c.resolve(restored.asset_binding(oldref.id)->revision)==old,"old save binding remains old revision");}
 for(unsigned seed=1;seed<64;++seed){const auto appearance=assets::resolve_asset_appearance(a.document,seed);const auto distant=assets::high_commercial::distant_document(appearance.document);for(std::size_t m=0;m<distant.materials.size();++m)check(distant.materials[m].base_color==appearance.document.materials[m].base_color && distant.materials[m].texture==appearance.document.materials[m].texture && distant.materials[m].emission==appearance.document.materials[m].emission,"Far preserves resolved semantic materials across all palettes");}
 bool glass=false;for(const auto& v:full.vertices){if(graphics::retail_profile(v.road_profile,v.asset_material))check(((v.asset_material>>3)&15)==assets::high_commercial::lighting_region(a.document),"bounded shared lighting region");glass|=(v.asset_material&0x40000080U)==0x40000080U;}
 check(glass,"production clear glazing marker");
 if(slot==13){bool overnight=false,always=false,unlit=false;for(const auto&o:a.document.objects){overnight|=o.name.starts_with("Hotel room proxy") && assets::high_commercial::object_schedule(a.document,o.name)==1;always|=o.name.starts_with("Hotel room proxy") && assets::high_commercial::object_schedule(a.document,o.name)==3;unlit|=o.name.starts_with("Hotel room proxy") && a.document.materials[o.face_materials[0]].emission==0;}check(overnight && always && unlit,"guest rooms have overnight, late-awake and unlit subsets; no hotel economy");}
 if(slot==69 || slot==74){
  const assets::AssetObject *staff=nullptr,*loading=nullptr,*core=nullptr;
  for(const auto&o:a.document.objects){if(o.name=="Rear staff doorway")staff=&o;if(o.name=="Rear recessed loading shutter")loading=&o;if(o.name=="Rear grounded escape core")core=&o;}
  check(staff&&loading&&core,"rear service ports and grounded escape core exist");
  check(core->position[2]+core->dimensions[2]*.5F>assets::high_commercial::layout(int(slot)).back,"rear escape core joins the upper volume without an air gap");
  for(const auto* port:{staff,loading})check(std::abs(port->position[0]-core->position[0])>(port->dimensions[0]+core->dimensions[0])*.5F+.15F,"rear staff and loading approaches are clear of solid escape core");
 }
 if(slot==45){
  check(assets::high_commercial::lighting_region(a.document)==15 && assets::high_commercial::layout(45).entry==-1,"narrow ground reuses bounded central lighting region15");
  check(a.revision.revision==4 && a.document.mesh_path=="models/high_commercial/45_letters_polish_v4.obj","reference successor publishes new lettering and revision");
  const auto* old=c.resolve({a.revision.id,2});
  check(old && assets::deterministic_hash(*old)==assets::deterministic_hash(assets::high_commercial::revision2_document(45)),"published rev2 is preserved exactly");
  check(graphics::storefront_route({a.revision.id,2},*old).has_value(),"published rev2 retains its ground-floor pedestrian route");
  check(a.document.materials[0].texture=="wall_brick_narrow_warm_03","warm tiled reference exterior");
  float tallest_weather_sample=0;
  for(const auto&v:full.vertices)if(graphics::retail_wear_profile(v.road_profile,v.asset_material) && graphics::retail_wear_semantic(v.road_profile)==6)
   tallest_weather_sample=std::max(tallest_weather_sample,float((v.road_profile>>8U)&127U)*32.F/127.F);
  check(tallest_weather_sample>25,"weather coordinates retain upper-storey height instead of clipping at 8m");
  const auto wear_a=graphics::retail_surface_wear(6,-3.91F,24.F,1.F,1,0,0,.02F);
  const auto wear_b=graphics::retail_surface_wear(6,-3.91F,11.F,-2.F,1,0,0,.02F);
  check(wear_a.gain>=.45F && wear_a.gain<=1.15F && wear_a.gain!=wear_b.gain &&
        graphics::retail_surface_wear(6,0,33,0,1,0,0,.02F).gain==1,"bounded spatial weathering and out-of-range fallback");
  unsigned tenant_faces=0;bool tank=false,lantern=false;float top=0;
  std::set<std::uint16_t> sign_colours;
  for(const auto&o:a.document.objects){
   top=std::max(top,o.position[1]+o.dimensions[1]*.5F);
   if(o.name.starts_with("Ekimae coloured tenant face")){++tenant_faces;sign_colours.insert(o.face_materials[0]);}
   tank|=o.name=="Detail Ekimae cylindrical rooftop water tank" && o.kind==assets::AssetObjectKind::Cylinder;
   lantern|=o.name.starts_with("Detail Ekimae red entrance lantern");
  }
  check(top>29 && top<31 && tenant_faces==5 && sign_colours.size()==5 && tank && lantern,"six-storey reference mass, coloured tenants, roof tank and entry lanterns");
  const assets::AssetObject* water_tank=nullptr;
  for(const auto&o:a.document.objects)if(o.name=="Detail Ekimae cylindrical rooftop water tank")water_tank=&o;
  unsigned ladder_parts=0;
  for(const auto&o:a.document.objects)if(o.name.starts_with("Detail Ekimae tank access ladder")){
   ++ladder_parts;
   check(water_tank && o.position[2]-o.dimensions[2]*.5F>water_tank->position[2]+water_tank->dimensions[2]*.5F,
         "roof access ladder stays outside the round tank after depth refinement");
  }
  check(ladder_parts>=3,"roof tank has visible ladder rails and rungs");
 }
 if(slot==46){
  unsigned units=0;
  for(const auto& unit:a.document.objects)if(unit.name=="Detail rooftop air handling unit"){
   ++units;
   for(const auto& head:a.document.objects)if(head.name=="Roof lift headhouse" && std::abs(head.position[1]-unit.position[1])<2.F){
    const bool overlap_x=std::abs(head.position[0]-unit.position[0])<(head.dimensions[0]+unit.dimensions[0])*.5F;
    const bool overlap_z=std::abs(head.position[2]-unit.position[2])<(head.dimensions[2]+unit.dimensions[2])*.5F;
    check(!(overlap_x&&overlap_z),"Minamo condenser must not intersect the roof headhouse");
    // Equipment in front of the headhouse leaves an access lane along its door.
    if(overlap_x && unit.position[2]>head.position[2])check(unit.position[2]-unit.dimensions[2]*.5F-(head.position[2]+head.dimensions[2]*.5F)>=1.F,"Minamo roof door access clearance");
   }
  }
  check(units==5,"Minamo keeps two lower and three upper roof condensers");
  for(const auto& o:a.document.objects){
   if(o.name=="Minamo individual apparel window display")check(std::abs(o.position[2]-4.95F)<.001F,"Minamo display backgrounds remain behind real furnishings");
   if(o.name=="Detail reference Minamo coloured window tenant sign")check(o.position[2]<8.15F,"Minamo window labels stay behind glass");
  }
 }
 if(slot==74){bool restaurant=false,karaoke=false,dark=false;for(const auto&o:a.document.objects){restaurant|=o.name.starts_with("Koyo restaurant room proxy") && assets::high_commercial::object_schedule(a.document,o.name)==2;karaoke|=o.name.starts_with("Koyo karaoke room proxy") && assets::high_commercial::object_schedule(a.document,o.name)==1;dark|=o.name.find("room proxy")!=std::string::npos && a.document.materials[o.face_materials[0]].emission==0;}check(restaurant&&karaoke&&dark,"Koyo dining evening, karaoke overnight and dark windows coexist");}
 if(slot==76){bool foyer=false;for(const auto&o:a.document.objects)foyer|=o.name.starts_with("Cinema foyer") && assets::high_commercial::object_schedule(a.document,o.name)==2;check(foyer,"cinema foyer extended evening operation");}
 if(slot==14 || slot==32){bool restaurant=false,retail=false;for(const auto&o:a.document.objects){restaurant|=o.name.starts_with("Restaurant room proxy") && assets::high_commercial::object_schedule(a.document,o.name)==2;retail|=assets::high_commercial::object_schedule(a.document,o.name)==0;}check(restaurant&&retail,"independent restaurant and daytime sales circuits");}
 const auto far_doc=assets::high_commercial::distant_document(a.document);
 std::ofstream far_inventory(out/"far-inventory.txt");
 far_inventory<<"Far is sealed architectural massing. Unused material definitions do not emit geometry.\n";
 for(const auto& o:far_doc.objects){
  far_inventory<<o.name<<" | kind="<<int(o.kind)<<"\n";
  check(o.kind==assets::AssetObjectKind::Box || o.kind==assets::AssetObjectKind::Plane,"Far architectural primitives only");
  for(const auto word:{"Interior","interior","shelf","counter","chair","garment","condenser","task light","ceiling","recycling","loaf","stool","register","blind","shutter"})
   check(o.name.find(word)==std::string::npos,"Far excludes shop furniture/equipment: "+o.name);
  for(const auto mat:o.face_materials)check(far_doc.materials[mat].base_color[3]==1.F,"Far used materials are opaque");
 }
 check(far_doc.mesh_path.empty(),"Far contains no imported lettering or detail meshes");
 far_inventory<<"external_mesh="<<far_doc.mesh_path<<"\n";
 if(!assets::save_document(out/"shop-document.massetproj",a.document,&err)){std::cerr<<err;return 4;}
 std::ofstream report(out/"metrics.txt");report<<"name="<<a.document.name<<"\nuuid="<<assets::to_string(a.revision.id)<<"\nrevision="<<a.revision.revision<<"\nobjects="<<a.document.objects.size()<<"\nmaterials="<<a.document.materials.size()<<"\nappearances="<<a.document.appearances.size()<<"\nwidth="<<spec.width<<"\ndepth="<<spec.depth<<"\npreview_seed="<<w.find(ref)->variation_seed<<"\n";
 report<<"selected_appearance="<<assets::select_asset_appearance(a.document,w.find(ref)->variation_seed)->id<<"\nbinding_scale="<<w.asset_binding(ref.id)->scale<<"\n";
 graphics::RoadRenderMesh quality_compact;
 for(auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}){
  graphics::RoadRenderMesh m;graphics::GrowableBuildingMeshMetrics metrics;
  if(!graphics::build_growable_building_mesh(w,c,root,nullptr,1,m,&metrics,&err,{},layer)){std::cerr<<err;return 5;}
  const std::size_t near_budget=slot==33?36000:slot==45?24000:slot==69?16000:slot==74?20000:slot==13?28000:slot==46?12000:slot==76?8500:40000;
  const std::size_t compact_budget=slot==33?11000:slot==45?6000:slot==69?5500:slot==74?6500:slot==13?6500:slot==46?4500:slot==76?4200:12000;
  check(m.vertices.size()<=near_budget && m.indices.size()/3<=near_budget/2,"per-building high-commercial Near budget: vertices="+std::to_string(m.vertices.size())+" triangles="+std::to_string(m.indices.size()/3)+" max="+std::to_string(near_budget)+"/"+std::to_string(near_budget/2));
  for(const auto& v:m.vertices)check(std::abs(v.position[0])<=spec.width*.5+.002 && std::abs(v.position[2])<=spec.depth*.5+.002,"mesh within complete site");
  if(layer==graphics::GrowableMeshLayer::CompactBase)check(m.vertices.size()<=compact_budget && m.indices.size()/3<=compact_budget/2,"high-commercial Compact budget: vertices="+std::to_string(m.vertices.size())+" triangles="+std::to_string(m.indices.size()/3)+" max="+std::to_string(compact_budget)+"/"+std::to_string(compact_budget/2));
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
 for(unsigned i=0;i<12;++i){const auto& ba=c.assets()[assets::high_commercial::indices[slot==33 || slot==45?8+i%2:slot==69 || slot==74?6+i%2:(slot==13 || slot==46 || slot==76?3:0)+i%3]];auto bs=*building::direct_building_spec(ba);check(block.create_direct_building(0,1,{double(i%4)*52,double(i/4)*46,bs.width,bs.depth,0},1,ba.revision,bs.base_cost,1,i+1).id!=0,"12-building mixed block placement");}
 for(auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}){graphics::RoadRenderMesh m;const auto start=std::chrono::steady_clock::now();check(graphics::build_growable_building_mesh(block,c,root,nullptr,1,m,nullptr,&err,{},layer),err);report<<"block12_layer="<<int(layer)<<" vertices="<<m.vertices.size()<<" triangles="<<m.indices.size()/3<<" generation_cpu_ms="<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()<<" GPU=unmeasured\n";}
 std::ofstream cams(out/"cameras.json");cams<<std::setprecision(12)<<"[";int n=0;
 for(auto name:{"near","medium","front","rear","left","right","roof","street","actual-mid","actual-far"}){graphics::RoadCamera cam;std::string v=name;cam.world_height=v=="street"?32:v=="actual-mid"?1400:v=="actual-far"?4000:v=="medium"?135:v=="roof"?(slot==13 || slot==46 || slot==76 || slot==69 || slot==74 || slot==33 || slot==45?110:95):(slot==13 || slot==46 || slot==76 || slot==69 || slot==74 || slot==33 || slot==45?115:100);cam.pitch=(v=="front" || v=="street")?1.40:1.02;cam.yaw=v=="left"?-std::numbers::pi*.5:v=="right"?std::numbers::pi*.5:v=="front"?std::numbers::pi:v=="rear"?-.55:std::numbers::pi-.55;if(v=="roof")cam.pitch=.35;cam.target_height=v=="street"?3:24;cam.allow_horizon=true;graphics::sanitize_camera(cam,2,250000);auto eye=cam.eye_position();if(n++)cams<<",";cams<<"{\"name\":\""<<name<<"\",\"world_height\":"<<cam.world_height<<",\"pitch\":"<<cam.pitch<<",\"yaw\":"<<cam.yaw<<",\"distance\":"<<cam.distance<<",\"vertical_fov\":"<<cam.vertical_fov<<",\"near_clip\":"<<cam.near_clip_distance()<<",\"eye\":["<<eye[0]<<","<<eye[1]<<","<<eye[2]<<"],\"target\":[0,"<<cam.target_height<<",0]}";}cams<<"]";
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}

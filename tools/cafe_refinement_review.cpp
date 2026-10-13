#include "engine/assets/growable_buildings.h"
#include "engine/assets/cafe_refinement.h"
#include "engine/building/direct_construction.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/residential_buildings.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/persistence/building_save.h"
#include "shaders/retail_operations.h"
#include "shaders/retail_surface_wear.h"
#include "engine/graphics/visual_tuning.h"
#include <algorithm>
#include <bit>
#include <chrono>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
using namespace metroplex;
void check(bool ok,const std::string& message) {if(!ok)throw std::runtime_error(message);}
void same_mesh(const graphics::RoadRenderMesh& a,const graphics::RoadRenderMesh& b,
    const std::string& label) {
    check(a.indices==b.indices && a.structural_values==b.structural_values &&
        a.vertices.size()==b.vertices.size(),label+" topology");
    for(std::size_t i=0;i<a.vertices.size();++i) {
        const auto& x=a.vertices[i];const auto& y=b.vertices[i];
        check(std::equal(std::begin(x.position),std::end(x.position),std::begin(y.position)) &&
            std::equal(std::begin(x.color),std::end(x.color),std::begin(y.color)) &&
            std::equal(std::begin(x.road_coordinates),std::end(x.road_coordinates),std::begin(y.road_coordinates)) &&
            x.road_profile==y.road_profile && x.road_flags==y.road_flags && x.asset_material==y.asset_material,
            label+" vertex attributes");
    }
}
void export_mesh(const graphics::RoadRenderMesh& mesh,const std::filesystem::path& path) {
    std::ofstream out(path);out.precision(9);out<<mesh.vertices.size()<<' '<<mesh.indices.size()<<'\n';
    for(const auto& v:mesh.vertices) {
        for(float p:v.position)out<<p<<' ';
        for(float c:v.color)out<<c<<' ';
        out<<v.road_profile<<' '<<v.road_flags<<' '<<v.road_coordinates[0]<<' '<<v.road_coordinates[1]<<' '<<v.asset_material<<'\n';
    }
    for(auto i:mesh.indices)out<<i<<' ';
    check(bool(out),"mesh export");
}

std::string slug(std::string name) {
    for(auto& c:name)c=c==' '?'\x2d':static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return name;
}
void inspect(const graphics::RoadRenderMesh& mesh,double width,double depth) {
    check(!mesh.vertices.empty() && !mesh.indices.empty() && mesh.indices.size()%3==0,"drawable mesh");
    for(const auto& v:mesh.vertices) {
        for(float p:v.position)check(std::isfinite(p),"finite geometry");
        check(std::abs(v.position[0])<=width*.5+.003 && std::abs(v.position[2])<=depth*.5+.003,"inside complete site");
        check(v.position[1]>=-.41 && v.position[1]<160,"ground and height bounds");
    }
    for(const auto i:mesh.indices)check(i<mesh.vertices.size(),"triangle indices");
}
graphics::RoadRenderMesh visible_mesh(const graphics::RoadRenderMesh& raw,float hour){
    auto visible=raw;visible.indices.clear();
    for(std::size_t t=0;t<raw.indices.size();t+=3){const auto& first=raw.vertices[raw.indices[t]];
        bool draw=true;
        if(graphics::retail_profile(first.road_profile,first.asset_material)){
            const auto role=graphics::retail_role(first.road_profile),schedule=graphics::retail_schedule_index(first.road_profile);
            for(unsigned k=1;k<3;++k){const auto& v=raw.vertices[raw.indices[t+k]];check(graphics::retail_profile(v.road_profile,v.asset_material) && graphics::retail_role(v.road_profile)==role && graphics::retail_schedule_index(v.road_profile)==schedule,"triangle operation metadata uniform");}
            draw=graphics::retail_role_visible(role,graphics::retail_state(schedule,hour));
        }
        if(draw)visible.indices.insert(visible.indices.end(),raw.indices.begin()+std::ptrdiff_t(t),raw.indices.begin()+std::ptrdiff_t(t+3));
    }
    return visible;
}
void circulation(std::size_t slot,const graphics::RoadRenderMesh& raw,bool far=false) {
    const auto mesh=visible_mesh(raw,12.F);
    using P=std::array<double,3>;
    struct Sweep {const char* name;double x0,z0,x1,z1,floor,height;};
    std::vector<Sweep> sweeps;
    check(slot==9,"cafe circulation slot");
    sweeps={{"Indoor entry and counter aisle",.82,-2.5,1.80,3.10,.15,2.08},
        {"Front arrival",.82,3.25,1.80,4.28,.13,2.10},
        {"Right maintenance lane",2.53,-4.20,3.34,4.20,.06,2.10},
        {"Rear service standing area",.74,-4.20,1.85,-3.26,.06,2.10}};
    if(far)sweeps.erase(sweeps.begin()); // Far is a sealed visual proxy; exterior ground remains real.
    const auto fail=[&](const std::string& text){std::string error_text=std::to_string(slot)+": "+text;throw std::runtime_error(error_text);};
    const auto point=[&](std::uint32_t i)->P{const auto& p=mesh.vertices[i].position;return {p[0],p[1],p[2]};};
    for(const auto& s:sweeps){
        const std::array<std::array<double,3>,6> planes{{{0,s.x0,1},{0,s.x1,-1},{2,s.z0,1},{2,s.z1,-1},{1,s.floor+.045,1},{1,s.floor+s.height,-1}}};
        for(std::size_t t=0;t+2<mesh.indices.size();t+=3){
            std::vector<P> poly{point(mesh.indices[t]),point(mesh.indices[t+1]),point(mesh.indices[t+2])};
            for(auto p:planes){std::vector<P> next;auto axis=static_cast<unsigned>(p[0]);
                for(std::size_t j=0;j<poly.size();++j){auto a=poly[j],b=poly[(j+1)%poly.size()];
                    double da=(a[axis]-p[1])*p[2],db=(b[axis]-p[1])*p[2];
                    if(da>=0)next.push_back(a);
                    if((da<0)!=(db<0)){double u=da/(da-db);next.push_back({a[0]+u*(b[0]-a[0]),a[1]+u*(b[1]-a[1]),a[2]+u*(b[2]-a[2])});}}
                poly=std::move(next);if(poly.empty())break;}
            if(!poly.empty())fail(std::string(s.name)+" obstructed at "+std::to_string(poly[0][0])+","+std::to_string(poly[0][1])+","+std::to_string(poly[0][2]));
        }
        // Centre and both edges at <=0.35m intervals: support is assessed from
        // actual projected triangle barycentrics, not document box metadata.
        const unsigned steps=static_cast<unsigned>(std::ceil((s.z1-s.z0)/.35));
        for(double x:{s.x0+.01,(s.x0+s.x1)/2,s.x1-.01})for(unsigned j=0;j<=steps;++j){
            const double z=s.z0+(s.z1-s.z0)*double(j)/double(steps);bool support=false;
            for(std::size_t t=0;t+2<mesh.indices.size();t+=3){auto a=point(mesh.indices[t]),b=point(mesh.indices[t+1]),c=point(mesh.indices[t+2]);
                double bx=b[0]-a[0],bz=b[2]-a[2],cx=c[0]-a[0],cz=c[2]-a[2],det=bx*cz-bz*cx;
                if(std::abs(det)<1.e-10)continue;
                double dx=x-a[0],dz=z-a[2],u=(dx*cz-dz*cx)/det,v=(bx*dz-bz*dx)/det;
                if(u<-.0001 || v<-.0001 || u+v>1.0001)continue;
                double y=a[1]+u*(b[1]-a[1])+v*(c[1]-a[1]);
                if(y>=s.floor-.001 && y<=s.floor+.025){support=true;break;}}
            if(!support)fail(std::string(s.name)+" missing ground support");}
    }
}
void natural_binding(const assets::GrowableBuildingCatalog& catalog,const assets::PublishedBuildingAsset& asset,const std::filesystem::path& root) {
    const auto& g=asset.document.growable;
    // Respect production minimum_frontage=10 and minimum_area=120. A deep
    // 10x13 commercial parcel keeps the original small shop eligible without
    // invoking the broad-street-wall coverage filter or changing global policy.
    const building::ParcelFootprint footprint{30,30,std::min(32.,std::max(10.,double(g.footprint_width)+.2)),std::max(13.,double(g.footprint_depth)+1),.37};
    std::uint64_t seed=0;
    for(std::uint64_t candidate=1;candidate<1024 && !seed;++candidate) {
        const auto pick=catalog.select(g.use,g.density,g.level,float(footprint.width),float(footprint.depth),candidate,30,30);
        if(pick && pick->revision==catalog.assets()[9].revision)seed=candidate;
    }
    check(seed!=0,"new plan reachable on a larger natural parcel");
    building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);
    building::ParcelFormationInput formation;formation.use_explicit_candidates=true;
    formation.candidates.push_back({footprint,1,building::BuildingUse::Commercial,1,1,1,0,building::DevelopmentDensity::Low});
    check(world.rebuild_dirty(std::span{&formation,1})==1 && world.parcels().size()==1,"natural parcel formation");
    building::BuildingEntity prototype;prototype.asset_id=1;prototype.land_use=building::BuildingUse::Commercial;
    prototype.use_shares={};prototype.use_shares[static_cast<std::size_t>(building::BuildingUse::Commercial)]=1.;
    prototype.floor_count=2;
    prototype.floor_area=footprint.width*footprint.depth;prototype.variation_seed=seed;
    prototype.lifecycle=building::BuildingLifecycleState::Active;
    prototype.development_level=building::DevelopmentDensity::Low;
    const auto& parcel=world.parcels().front();const auto ref=world.create_building({parcel.id,parcel.generation},prototype);
    world.set_growable_asset_catalog(&catalog);
    if(asset.revision!=catalog.assets()[9].revision){auto saved=world.capture_persistent_state();check(!saved.asset_bindings.empty(),"natural current fixture binding");saved.asset_bindings.front().revision=asset.revision;saved.metrics.state_hash=0;check(world.restore_persistent_state(saved),"restore archived natural binding");}
    const auto* binding=world.asset_binding(ref.id);
    check(ref.id && binding && binding->revision==asset.revision && binding->scale==1 && !binding->player_placed,"natural world binds new full-size revision");
    check(world.validate_invariants() && world.buildings().front().use_shares[static_cast<std::size_t>(building::BuildingUse::Commercial)]==1.,"natural commercial shares and world invariants");
    const auto fitted=building::fitted_building_occupancy_footprint(footprint,g.footprint_width,g.footprint_depth,
        binding->scale,binding->offset_x,binding->offset_z);
    check(std::abs(fitted.width-g.footprint_width)<1e-6 && std::abs(fitted.depth-g.footprint_depth)<1e-6 &&
        binding->offset_z>0,"natural placement front-aligns the whole site without scaling");
    terrain::TerrainConfig config;config.fixture=terrain::TerrainFixture::Flat;config.water_level=-10;
    terrain::TerrainHeightfield terrain(config);
    const auto support=graphics::sample_building_grounding(&terrain,fitted.center_x,fitted.center_z,fitted.rotation,fitted.width,fitted.depth);
    check(support.valid,"natural site terrain support");
    graphics::RoadRenderMesh mesh;graphics::GrowableBuildingMeshMetrics metrics;std::string error;
    check(graphics::build_growable_building_mesh(world,catalog,root,&terrain,1,mesh,&metrics,&error),error);
    check(metrics.authored_buildings==1 && metrics.skipped_steep_terrain==0,"terrain-grounded natural mesh");
    graphics::transform_asset_preview_mesh(mesh,float(-fitted.center_x),-support.placement_height,float(-fitted.center_z),0);
    graphics::transform_asset_preview_mesh(mesh,0,0,0,-fitted.rotation);inspect(mesh,g.footprint_width,g.footprint_depth);

}

std::multiset<std::array<std::uint64_t,3>> triangles(const graphics::RoadRenderMesh& m){
 std::multiset<std::array<std::uint64_t,3>> result;
 auto hash=[](const auto& v){std::uint64_t h=14695981039346656037ULL;auto mix=[&](std::uint32_t x){h^=x;h*=1099511628211ULL;};for(float x:v.position)mix(std::bit_cast<std::uint32_t>(x));for(float x:v.color)mix(std::bit_cast<std::uint32_t>(x));for(float x:v.road_coordinates)mix(std::bit_cast<std::uint32_t>(x));mix(v.road_profile);mix(v.road_flags);mix(v.asset_material);return h;};
 for(std::size_t t=0;t<m.indices.size();t+=3){std::array<std::uint64_t,3> tri{hash(m.vertices[m.indices[t]]),hash(m.vertices[m.indices[t+1]]),hash(m.vertices[m.indices[t+2]])};std::sort(tri.begin(),tri.end());result.insert(tri);}return result;
}
int main(int argc,char**argv){try{
 check(argc>=2,"asset root argument");const std::filesystem::path root=argv[1];
 assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins();const auto& a=catalog.assets()[9];const auto& d=a.document;
 check(a.revision.revision>=2 && assets::cafe_refinement::owns_lot(d),"current complete-site cafe revision");
 const auto* previous=catalog.resolve({d.id,2});check(previous!=nullptr,"pre-loop cafe revision2 retained");
 auto expected_previous=d;assets::cafe_refinement::rebuild(expected_previous);
 check(assets::deterministic_hash(*previous)==assets::deterministic_hash(expected_previous),"pre-loop cafe geometry materials operations and palettes unchanged");
 std::string error;check(assets::validate(d,&error),error);
 const auto* old=catalog.resolve({d.id,1});check(old && old->growable.footprint_width==5 && old->growable.footprint_depth==6.5F,"revision1 saved document retained");
 auto copied=catalog;check(assets::deterministic_hash(*copied.resolve({d.id,1}))==assets::deterministic_hash(*old),"catalog copy retains archive");
 const auto spec=*building::direct_building_spec(a);check(spec.width==6.8 && spec.depth==8.6 && spec.photo_palette_variation,"exact site reservation and palette");
 const auto oldspec=*building::direct_building_spec({{d.id,1},*old});check(oldspec.width==10 && oldspec.depth==12,"legacy placement specification unchanged");
 for(std::uint64_t seed=0;seed<512;++seed){auto p=catalog.select(d.growable.use,d.growable.density,1,6.7F,8.5F,seed);check(!p || p->revision!=a.revision,"undersized parcels reject complete site");}
 std::set<std::string> palettes;
 for(std::uint64_t seed=1;seed<=256;++seed){const auto* p=assets::select_asset_appearance(d,seed);check(p,"palette selected");palettes.insert(p->id);check(p==assets::select_asset_appearance(d,seed),"stable palette");for(const auto& o:p->overrides)check(o.slot==0||o.slot==1||o.slot==6||o.slot==8||o.slot==13,"glass sign timber equipment and lamps protected");}
 check(palettes.size()==3,"all dedicated palettes reachable");
 for(const auto& o:d.objects){if(o.name=="Cafe chair cushioned seat")check(std::abs(o.position[1]+o.dimensions[1]/2-.1625F-.4925F)<.001,"real chair seat height");if(o.name=="Cafe round walnut table top")check(std::abs(o.position[1]+o.dimensions[1]/2-.1625F-.73F)<.001,"real table height");}
 const auto wear=graphics::retail_surface_wear(5,2.30F,.2F,-3.03F,0,0,-1,.01F);check(wear.gain<1 && wear.gain>.90F,"bounded rear damp wear");
 check(graphics::retail_surface_wear(5,0,2,-3.03F,0,0,-1,.01F).gain==1,"upper plaster protected from damp");
 graphics::RoadRenderMesh full,compact,details;graphics::AssetPreviewLimits compact_limits,detail_limits;compact_limits.compact_facade_panels=true;detail_limits.facade_detail_only=true;
 check(graphics::build_asset_preview_mesh(root,d,full,&error),error);
 check(graphics::build_asset_preview_mesh(root,d,compact,&error,compact_limits),error);
 check(graphics::build_asset_preview_mesh(root,d,details,&error,detail_limits),error);
 auto assembled=triangles(compact);const auto extra=triangles(details);assembled.insert(extra.begin(),extra.end());
 check(assembled==triangles(full),"Compact and Detail exactly partition Near triangles and material/operation metadata");
 natural_binding(catalog,a,root);
 building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);
 const auto seed=world.direct_building_variation_seed(a.revision);
 auto ref=world.create_direct_building(0,1,{0,0,spec.width,spec.depth,0},1,a.revision,spec.base_cost,1,seed);
 check(ref.id && world.asset_binding(ref.id)->scale==1 && world.find(ref)->variation_seed==seed,"ghost seed and original scale committed");
 graphics::RoadRenderMesh original;
 std::size_t near_triangles=0;
 for(auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}){
  graphics::RoadRenderMesh m;graphics::GrowableBuildingMeshMetrics metrics;
  check(graphics::build_growable_building_mesh(world,catalog,root,nullptr,1,m,&metrics,&error,{},layer),error);inspect(m,6.8,8.6);
  check(metrics.authored_buildings==1 && metrics.dressed_props==1,"one authored site plus bounded terrain foundation");
  float height=0;std::set<unsigned> roles;
  for(const auto& v:m.vertices){height=std::max(height,v.position[1]);if(!graphics::retail_profile(v.road_profile,v.asset_material)){check(v.position[1]<=.021F,"only underground foundation lacks operation metadata");continue;}check(graphics::retail_schedule_index(v.road_profile)==2,"dedicated cafe schedule in each LOD");roles.insert(graphics::retail_role(v.road_profile));}
  const bool far=layer==graphics::GrowableMeshLayer::FarBase;
  if(far){
   check(m.vertices.size()<=320 && m.indices.size()/3<=180,"Far hard city-scale budget including foundation");
   check(height>3.20F && height<3.25F,"Far preserves main roof height, omits rooftop equipment");
   check(roles==std::set<unsigned>{0},"Far has no operating-state geometry");
   for(const auto& v:m.vertices){
    check((v.asset_material&(1U<<30U))==0,"Far has no transparent glazing");
    check(!(std::abs(v.position[0])<2.30F && std::abs(v.position[2])<2.90F && v.position[1]>.20F && v.position[1]<2.90F),"Far has no internal geometry");
   }
  }else{
   check(std::abs(height-3.78F)<.005F,"original height without 86 percent compression");
   check(roles.contains(2)&&roles.contains(3)&&roles.contains(5)&&roles.contains(7),"near and compact operating roles");
   if(layer==graphics::GrowableMeshLayer::CompactBase)check(m.vertices.size()<=3688,"Compact does not exceed legacy vertex budget");
  }
  circulation(9,m,far);
  const auto open=visible_mesh(m,12),closed=visible_mesh(m,1),closing=visible_mesh(m,22.75F);
  check(far ? open.indices==closed.indices : (open.indices!=closed.indices && closing.indices==open.indices),"Far static; near and compact operating geometry switches");
  const auto label=layer==graphics::GrowableMeshLayer::Combined?"near":layer==graphics::GrowableMeshLayer::CompactBase?"compact":"far";
  check(m.indices.size()/3<4000,"bounded cafe triangle budget");
  if(layer==graphics::GrowableMeshLayer::Combined){original=m;near_triangles=m.indices.size()/3;}
  if(layer==graphics::GrowableMeshLayer::FarBase)check(m.indices.size()/3<near_triangles*.65,"Far removes fine furniture");
  std::cout<<label<<" vertices="<<m.vertices.size()<<" triangles="<<m.indices.size()/3<<" open_triangles="<<open.indices.size()/3<<" closed_triangles="<<closed.indices.size()/3<<" height="<<height<<"\n";
  if(argc>2){std::filesystem::create_directories(argv[2]);export_mesh(m,std::filesystem::path(argv[2])/(std::string("cafe-")+label+".mesh"));}
 }
 auto saved=world.capture_persistent_state();std::vector<std::uint8_t> bytes;persistence::BuildingSaveError se;
 check(persistence::encode_building_state(saved,bytes,&se),se.message);building::ParcelBuildingPersistentState decoded;
 check(persistence::decode_building_state(bytes,decoded,&se),se.message);building::ParcelBuildingSystem restored(1);restored.set_growable_asset_catalog(&catalog);check(restored.restore_persistent_state(decoded),"save restoration");
 graphics::RoadRenderMesh again;check(graphics::build_growable_building_mesh(restored,catalog,root,nullptr,1,again,nullptr,&error),error);same_mesh(original,again,"save restored geometry palette and operations");
 check(restored.restore_persistent_state(saved),"rollback restoration");
 check(graphics::build_growable_building_mesh(restored,catalog,root,nullptr,1,again,nullptr,&error),error);same_mesh(original,again,"rollback geometry");
 const auto far_document=assets::cafe_refinement::distant_document(d);
 check(far_document.objects.size()<=20,"Far explicit small proxy, not name-filtered Near");
 for(const auto& o:far_document.objects)check(o.name.starts_with("Cafe Far ") && o.name.find("[retail:")==std::string::npos &&
  o.name.find("interior")==std::string::npos && o.name.find("chair")==std::string::npos && o.name.find("curtain")==std::string::npos && o.name.find("condenser")==std::string::npos,"Far omits interiors, furniture, curtains and equipment");
 graphics::VisualTuningValues tuning;
 for(double height:{2500.,2800.}){graphics::RoadCamera camera;camera.world_height=height;camera.pitch=1.02;camera.allow_horizon=true;graphics::sanitize_camera(camera,2,250000);
  const auto band=graphics::visual_detail_band_for_camera(720,camera.distance,camera.vertical_fov,height,true,graphics::VisualDetailBand::Mid,tuning);
  check(band==(height==2500?graphics::VisualDetailBand::Mid:graphics::VisualDetailBand::Far),"actual 720p default Mid-to-Far boundary");
  std::cout<<"LOD world_height="<<height<<" distance="<<camera.distance<<" feature_pixels="<<graphics::visual_detail_feature_pixels(.35,720,camera.distance,camera.vertical_fov,height,true)<<" band="<<int(band)<<"\n";
 }
 const auto start=std::chrono::steady_clock::now();building::ParcelBuildingSystem street(1);street.set_growable_asset_catalog(&catalog);
 for(int n=0;n<24;++n)check(street.create_direct_building(0,1,{double(n%8)*8,double(n/8)*10,spec.width,spec.depth,0},1,a.revision,spec.base_cost,1).id!=0,"24-building fixture");
 std::cout<<"24-building placement CPU ms="<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()<<"\n";
 for(auto layer:{graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}){const auto layer_start=std::chrono::steady_clock::now();graphics::RoadRenderMesh mesh;graphics::GrowableBuildingMeshMetrics metrics;check(graphics::build_growable_building_mesh(street,catalog,root,nullptr,1,mesh,&metrics,&error,{},layer),error);check(metrics.authored_buildings==24,"no multi-building fallback");std::cout<<"24-buildings layer="<<int(layer)<<" vertices="<<mesh.vertices.size()<<" triangles="<<mesh.indices.size()/3<<" build_cpu_ms="<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-layer_start).count()<<"\n";}
 std::cout<<"24-building CPU fixture ms="<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()<<" (not GPU timing)\nPASS cafe revision, fitting, circulation, states, palettes, wear, LOD, save and rollback\n";
 return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}}

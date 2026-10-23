#include "engine/assets/photo_building_sites.h"
#include "tools/builtin_review_hashes.h"
#include "engine/assets/low_office_rebuilds.h"
#include "engine/graphics/photo_detached_lot.h"
#include "engine/graphics/residential_buildings.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/building/direct_construction.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/persistence/building_save.h"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <iostream>
#include <numbers>
#include <stdexcept>

using namespace metroplex;
namespace {
void check(bool ok,const std::string& message) {if(!ok)throw std::runtime_error(message);}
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
        check(v.position[1]>=-.41 && v.position[1]<45,"ground and height bounds");
    }
    for(const auto i:mesh.indices)check(i<mesh.vertices.size(),"triangle indices");
}
void circulation(std::size_t slot,const graphics::RoadRenderMesh& mesh) {
    using P=std::array<double,3>;
    struct Sweep {const char* name;double x0,z0,x1,z1,height;};
    std::vector<Sweep> sweeps;
    switch(slot) {
    case 22:sweeps={{"road to recessed entrance",1.85,1.2,2.85,6.9,2.2},{"service approach",4.5,-6.6,5.5,6.9,2.2}};break;
    case 23:sweeps={{"road to recessed entrance",-.5,1.2,.5,7.9,2.2},{"service approach",5.6,-7.6,6.6,7.9,2.2}};break;
    case 24:sweeps={{"road to recessed entrance",2.10,1.40,3.30,6.75,2.08},{"service approach",4.70,-5.70,5.50,3.5,2.08}};break;
    case 57:sweeps={{"road to recessed entrance",1.15,1.30,2.55,7.75,2.08},{"service approach",5.30,-6.95,6.40,4.0,2.08}};break;
    default:return;
    }
    const auto fail=[&](const std::string& text){std::string error_text=std::to_string(slot)+": "+text;throw std::runtime_error(error_text);};
    const auto point=[&](std::uint32_t i)->P{const auto& p=mesh.vertices[i].position;return {p[0],p[1],p[2]};};
    for(const auto& s:sweeps){
        const std::array<std::array<double,3>,6> planes{{{0,s.x0,1},{0,s.x1,-1},{2,s.z0,1},{2,s.z1,-1},{1,.20,1},{1,s.height,-1}}};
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
                if(y>=.079 && y<=.181){support=true;break;}}
            if(!support)fail(std::string(s.name)+" missing ground support");}
    }
}
bool closed_front_corners(std::size_t slot,const graphics::RoadRenderMesh& mesh) {
    using P=std::array<double,3>;
    const auto sub=[](P a,P b){return P{a[0]-b[0],a[1]-b[1],a[2]-b[2]};};
    const auto cross=[](P a,P b){return P{a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};};
    const auto dot=[](P a,P b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];};
    const double half=slot==22?3.9:slot==23?4.7:slot==24?4.5:5.1;
    const double front=slot==22 || slot==23?2.8:slot==24?2.3:2.1;
    for(double side:{-1.,1.})for(double y:slot==22 || slot==23?std::vector<double>{1.5,4.5}:std::vector<double>{1.5}) {
        const P origin{side*(half+.6),y,front+.6},direction{-side,0,-1};
        double distance=1e20;
        for(std::size_t t=0;t<mesh.indices.size();t+=3) {
            const auto point=[&](unsigned corner){const auto& p=mesh.vertices[mesh.indices[t+corner]].position;return P{p[0],p[1],p[2]};};
            const P a=point(0),e1=sub(point(1),a),e2=sub(point(2),a),h=cross(direction,e2);
            double det=dot(e1,h);if(std::abs(det)<1e-10)continue;
            P q=sub(origin,a);double u=dot(q,h)/det;if(u<0 || u>1)continue;
            P r=cross(q,e1);double v=dot(direction,r)/det;if(v<0 || u+v>1)continue;
            double d=dot(e2,r)/det;if(d>=0)distance=std::min(distance,d);
        }
        if(distance>.70)return false;
    }
    return true;
}
void prop_support(std::size_t slot,const graphics::RoadRenderMesh& mesh) {
    const auto floor_at=[&](double x,double z,double ceiling) {
        double highest=-1e20;
        for(std::size_t t=0;t<mesh.indices.size();t+=3) {
            const auto& a=mesh.vertices[mesh.indices[t]].position;const auto& b=mesh.vertices[mesh.indices[t+1]].position;const auto& c=mesh.vertices[mesh.indices[t+2]].position;
            double bx=b[0]-a[0],bz=b[2]-a[2],cx=c[0]-a[0],cz=c[2]-a[2],det=bx*cz-bz*cx;
            if(std::abs(det)<1e-10)continue;
            double dx=x-a[0],dz=z-a[2],u=(dx*cz-dz*cx)/det,v=(bx*dz-bz*dx)/det;
            if(u<-.0001 || v<-.0001 || u+v>1.0001)continue;
            double y=a[1]+u*(b[1]-a[1])+v*(c[1]-a[1]);if(y<=ceiling)highest=std::max(highest,y);
        }
        return highest;
    };
    for(const auto& item:graphics::photo_detached_lot::layout(int(slot))) {
        std::vector<std::array<double,2>> feet=item.kind==graphics::residential_props::Kind::Bicycle?
            std::vector<std::array<double,2>>{{-.53,0},{.53,0},{-.29,-.12}}:
            std::vector<std::array<double,2>>{{0,0},{-.1,0},{.1,0},{0,-.1},{0,.1}};
        for(auto foot:feet) {
            double c=std::cos(item.heading),sn=std::sin(item.heading);
            const double y=floor_at(item.origin[0]+foot[0]*c-foot[1]*sn,item.origin[2]+foot[0]*sn+foot[1]*c,item.origin[1]+.003);
            check(std::abs(y-item.origin[1])<.003,"shared bicycle/pot feet supported by authored mesh");
        }
    }
}
void prop_rejections(const building::ParcelRecord& parcel,const building::BuildingEntity& entity,const graphics::ParcelLifeDressingContext& ctx) {
    const auto reject=[&](const auto& invalid) {
        graphics::RoadRenderMesh none;
        check(graphics::photo_detached_lot::plan(parcel,invalid,0).empty() &&
            graphics::photo_detached_lot::append(none,parcel,invalid,0,entity.variation_seed)==0 && none.vertices.empty(),"invalid prop support/boundary emits nothing");
    };
    auto invalid=ctx;invalid.photo_detached_house_height.reset();reject(invalid);
    invalid=ctx;invalid.sample_ground_height=[](double x,double){return float(x*.08);};reject(invalid);
    invalid=ctx;invalid.ground_boundary={{-1,-1},{1,-1},{1,1},{-1,1}};reject(invalid);
    invalid=ctx;invalid.surface_only=true;reject(invalid);
    invalid=ctx;invalid.building_mesh_present=false;reject(invalid);
    graphics::RoadRenderMesh none;graphics::ParcelLifeDressingBudget zero;zero.max_vertices=0;
    check(graphics::append_parcel_life_dressing(none,parcel,entity,entity.variation_seed,zero,0,ctx).props==0 && none.vertices.empty(),"zero prop budget atomic rejection");
}
void natural_binding(const assets::GrowableBuildingCatalog& catalog,const assets::PublishedBuildingAsset& asset,const std::filesystem::path& root) {
    const auto& g=asset.document.growable;
    const building::ParcelFootprint footprint{30,30,std::max(10.,double(g.footprint_width)+.2),double(g.footprint_depth)+1,.37};
    std::uint64_t seed=0;
    for(std::uint64_t candidate=1;candidate<1024 && !seed;++candidate) {
        const auto pick=catalog.select(g.use,g.density,g.level,float(footprint.width),float(footprint.depth),candidate,30,30);
        if(pick && pick->revision==asset.revision)seed=candidate;
    }
    check(seed!=0,"new plan reachable on a larger natural parcel");
    building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);
    building::ParcelFormationInput formation;formation.use_explicit_candidates=true;
    formation.candidates.push_back({footprint,1,building::BuildingUse::Office});
    check(world.rebuild_dirty(std::span{&formation,1})==1 && world.parcels().size()==1,"natural parcel formation");
    building::BuildingEntity prototype;prototype.asset_id=1;prototype.land_use=building::BuildingUse::Office;
    prototype.use_shares={};prototype.use_shares[static_cast<std::size_t>(building::BuildingUse::Office)]=1.;
    prototype.floor_count=2;
    prototype.floor_area=footprint.width*footprint.depth;prototype.variation_seed=seed;
    prototype.lifecycle=building::BuildingLifecycleState::Active;
    prototype.development_level=building::DevelopmentDensity::Low;
    const auto& parcel=world.parcels().front();const auto ref=world.create_building({parcel.id,parcel.generation},prototype);
    world.set_growable_asset_catalog(&catalog);const auto* binding=world.asset_binding(ref.id);
    check(ref.id && binding && binding->revision==asset.revision && binding->scale==1 && !binding->player_placed,"natural world binds new full-size revision");
    check(world.validate_invariants() && world.buildings().front().use_shares[static_cast<std::size_t>(building::BuildingUse::Office)]==1.,"natural office shares and world invariants");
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
void construction(const assets::GrowableBuildingCatalog& catalog,const building::ParcelBuildingPersistentState& state,
    const std::filesystem::path& root) {
    auto staged=state;staged.buildings.front().lifecycle=building::BuildingLifecycleState::UnderConstruction;
    staged.buildings.front().construction_started_tick=1;staged.buildings.front().construction_duration=160;
    staged.parcels.front().development_state=building::ParcelDevelopmentState::UnderConstruction;staged.metrics.state_hash=0;
    building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);
    check(world.restore_persistent_state(state),"completed fixture restore");
    graphics::RoadRenderMesh completed;graphics::GrowableBuildingMeshMetrics completed_metrics;std::string completed_error;
    check(graphics::build_growable_building_mesh(world,catalog,root,nullptr,1,completed,&completed_metrics,&completed_error,{},graphics::GrowableMeshLayer::FarBase),completed_error);
    check(completed_metrics.authored_buildings==1,"warm completed Far cache");
    check(world.restore_persistent_state(staged),"construction fixture restore");
    graphics::RoadRenderMesh previous;
    const auto same_geometry=[](const auto& a,const auto& b) {
        if(a.indices!=b.indices || a.vertices.size()!=b.vertices.size())return false;
        for(std::size_t i=0;i<a.vertices.size();++i)if(!std::equal(a.vertices[i].position,a.vertices[i].position+3,b.vertices[i].position))return false;
        return true;
    };
    for(std::uint64_t tick:{1,81,159}) {
        graphics::RoadRenderMesh mesh;graphics::GrowableBuildingMeshMetrics metrics;std::string error;
        check(graphics::build_growable_building_mesh(world,catalog,root,nullptr,tick,mesh,&metrics,&error,{},graphics::GrowableMeshLayer::FarBase),error);
        check(metrics.construction_proxies==1 && !mesh.vertices.empty(),"Far retains construction state");
        double height=0;for(const auto& v:mesh.vertices)height=std::max(height,double(v.position[1]));
        std::cout<<"  construction tick="<<tick<<" height="<<height<<std::endl;
        // A temporary 8m crane can be taller than the final small office and
        // remain fixed across early phases; compare the actual staged geometry.
        check(!same_geometry(mesh,completed) && !same_geometry(mesh,previous),"construction stage changes and never substitutes completed Far");
        previous=std::move(mesh);
    }
}
void inspect_office(const std::filesystem::path& root,const std::filesystem::path& output,
    assets::GrowableBuildingCatalog& catalog,std::size_t ordinal) {
    const auto slot=assets::low_office_rebuilds::indices[ordinal];
    const auto& a=catalog.assets()[slot];const auto& d=a.document;const auto& g=d.growable;
    const auto dimensions=assets::low_office_rebuilds::footprints[ordinal];
    const double width=dimensions[0],depth=dimensions[1];std::string error;
    std::cout<<"Review "<<slot<<" "<<d.name<<std::endl;
    check(a.revision.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+slot) && a.revision.revision==2 && d.revision==0,"stable UUID/new immutable revision");
    check(assets::low_office_rebuilds::index(d)==static_cast<int>(slot) && assets::photo_building_sites::owns_lot(d),"complete site dispatch");
    check(assets::validate(d,&error),error);
    check(g.use==assets::GrowableBuildingUse::Office && g.density==assets::GrowableBuildingDensity::Low,"office low density preserved");
    auto altered=d;altered.transform.size=.9F;check(!assets::photo_building_sites::owns_lot(altered),"edited transform cannot borrow canonical site policy");
    const auto* old=catalog.resolve({a.revision.id,1});
    constexpr std::array<std::uint64_t,4> baseline{16750032187993698806ULL,13168247772458269422ULL,16481108139712812379ULL,2829359576578916662ULL};
    check(old && assets::deterministic_hash(*old)==metroplex::review::baseline_hash(slot,baseline[ordinal]),"immutable baseline revision1 document including old lot and palette");
    check(!assets::photo_building_sites::owns_lot(*old),"old binding retains old site policy");
    check(!building::find_direct_building(catalog,building::direct_building_key({a.revision.id,1})),"archive excluded from new construction");
    const auto filename=slug(d.name);
    const auto roundtrip=output/"editor-roundtrip";
    std::filesystem::create_directories(roundtrip/"archive");
    check(assets::save_document(roundtrip/(filename+".massetproj"),d,&error),error);
    check(assets::save_document(roundtrip/"archive"/(filename+"-revision1.massetproj"),*old,&error),error);
    assets::AssetDocument decoded;
    check(assets::load_document(roundtrip/(filename+".massetproj"),decoded,&error) &&
        assets::deterministic_hash(decoded)==assets::deterministic_hash(d),"editable project roundtrip");
    std::vector<std::byte> runtime;assets::AssetRevision revision;
    check(assets::encode_runtime(d,a.revision,runtime,&error),error);
    check(assets::decode_runtime(runtime,decoded,revision,&error) && revision==a.revision &&
        assets::deterministic_hash(decoded)==assets::deterministic_hash(d),"published runtime roundtrip");
    bool selected=false;
    for(std::uint64_t seed=1;seed<512;++seed) {
        const auto p=catalog.select(g.use,g.density,g.level,float(width),float(depth),seed,30,30);
        if(p && p->revision==a.revision){selected=true;check(p->scale==1,"natural scale 1");}
        for(const auto site:std::array<std::array<float,2>,2>{{{float(width-.1),float(depth)},{float(width),float(depth-.1)}}}) {
            const auto small=catalog.select(g.use,g.density,g.level,site[0],site[1],seed,30,30);
            check(!small || small->revision.id!=a.revision.id,"undersized sites reject new revision");
        }
    }
    check(selected,"reachable through natural selection");
    natural_binding(catalog,a,root);
    graphics::RoadRenderMesh near,compact,detail,far,before;
    check(graphics::build_asset_preview_mesh(root,d,near,&error),error);
    graphics::AssetPreviewLimits limits;limits.compact_facade_panels=true;
    check(graphics::build_asset_preview_mesh(root,d,compact,&error,limits),error);
    limits.compact_facade_panels=false;limits.facade_detail_only=true;
    check(graphics::build_asset_preview_mesh(root,d,detail,&error,limits),error);
    check(near.indices.size()==compact.indices.size()+detail.indices.size(),"complementary near/compact/detail");
    check(graphics::build_asset_preview_mesh(root,assets::photo_building_sites::distant_document(d),far,&error),error);
    check(near.vertices.size()<50000 && far.vertices.size()<18000,"expanded geometry budgets");
    check(d.objects.size()<=512,"editable object budget");
    check(d.appearances.size()>=2,"coherent authored finish variants");
    for(const auto& appearance:d.appearances) {
        auto painted=d;
        for(const auto& change:appearance.overrides) {
            check(change.slot<painted.materials.size(),"valid semantic palette slot");
            painted.materials[change.slot]=change.material;
        }
        graphics::RoadRenderMesh palette_mesh;
        check(graphics::build_asset_preview_mesh(root,painted,palette_mesh,&error),error);
        export_mesh(palette_mesh,output/("office-"+std::to_string(slot)+"-palette-"+appearance.id+".mesh"));
        const auto distant=assets::photo_building_sites::distant_document(painted);
        for(std::size_t m=0;m<painted.materials.size();++m)
            check(distant.materials[m].base_color==painted.materials[m].base_color && distant.materials[m].texture==painted.materials[m].texture,"far preserves resolved finish");
    }
    inspect(near,width,depth);inspect(far,width,depth);circulation(slot,near);circulation(slot,compact);circulation(slot,far);prop_support(slot,near);prop_support(slot,compact);
    check(closed_front_corners(slot,near) && closed_front_corners(slot,compact) && closed_front_corners(slot,far),"Near Compact Far retain structural corner caps");
    // Excise a bounded front-left corner patch. This negative fixture tests
    // a real opening even where two thicker structural walls overlap in plan.
    auto missing_caps=compact;missing_caps.indices.clear();
    const float corner_x=slot==22?-3.9F:slot==23?-4.7F:slot==24?-4.5F:-5.1F;
    const float corner_z=slot==22 || slot==23?2.8F:slot==24?2.3F:2.1F;
    for(std::size_t t=0;t<compact.indices.size();t+=3) {
        std::array<float,3> lo{1e20F,1e20F,1e20F},hi{-1e20F,-1e20F,-1e20F};
        for(unsigned k=0;k<3;++k)for(unsigned axis=0;axis<3;++axis) {
            const float value=compact.vertices[compact.indices[t+k]].position[axis];
            lo[axis]=std::min(lo[axis],value);hi[axis]=std::max(hi[axis],value);
        }
        if(lo[0]<corner_x+.25F && hi[0]>corner_x-.25F && lo[2]<corner_z+.25F && hi[2]>corner_z-.25F && lo[1]<1.8F && hi[1]>1.2F)continue;
        missing_caps.indices.insert(missing_caps.indices.end(),compact.indices.begin()+t,compact.indices.begin()+t+3);
    }
    check(!closed_front_corners(slot,missing_caps),"corner-cap omission negative fixture is detected");
    // Negative fixtures prove these route checks reject blocked and unsupported paths.
    auto blocked=near;const float entry=slot==22?2.35F:slot==23?0.F:slot==24?2.70F:1.85F;
    const auto start=static_cast<std::uint32_t>(blocked.vertices.size());
    for(const auto point:std::array<std::array<float,3>,3>{{{entry-.2F,1.F,4.F},{entry+.2F,1.F,4.F},{entry,2.F,4.F}}}) {
        auto v=near.vertices.front();std::copy(point.begin(),point.end(),v.position);blocked.vertices.push_back(v);
    }
    blocked.indices.insert(blocked.indices.end(),{start,start+1,start+2});
    bool rejected=false;try{circulation(slot,blocked);}catch(const std::runtime_error&){rejected=true;}
    check(rejected,"route test detects obstruction negative fixture");
    graphics::RoadRenderMesh unsupported;rejected=false;
    try{circulation(slot,unsupported);}catch(const std::runtime_error&){rejected=true;}
    check(rejected,"route test detects missing floor negative fixture");
    check(graphics::build_asset_preview_mesh(root,*old,before,&error),error);

    const auto spec=*building::direct_building_spec(a);
    check(spec.photo_palette_variation,"direct construction cycles coherent wall finishes");
    check(spec.width==width && spec.depth==depth && spec.completed_photo_detached==static_cast<int>(slot),"direct reservation matches authored site");
    std::uint64_t preview_seed=17;
    while(assets::select_asset_appearance(d,preview_seed)->id!=d.appearances.front().id)++preview_seed;
    for(const double rotation:{0.,.37,std::numbers::pi*.5,std::numbers::pi}) {
        building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);int charges=0;
        const building::ParcelFootprint footprint{0,0,width,depth,rotation};
        const auto place=[&](double quote,bool pay) {
            return building::commit_direct_building(world,catalog,building::direct_building_key(a.revision),
                footprint,0,1,1,1,quote,100000,1,[]{return true;},[&](double){++charges;return pay;},preview_seed);
        };
        check(!place(spec.base_cost+1,true).id && charges==0,"stale quote does not charge");
        check(!place(spec.base_cost,false).id && world.buildings().empty(),"failed payment is atomic");
        const auto ref=place(spec.base_cost,true);check(ref.id && world.validate_invariants(),"direct world invariants");
        std::vector<std::uint8_t> bytes;building::ParcelBuildingPersistentState saved;
        check(persistence::encode_building_state(world.capture_persistent_state(),bytes) && persistence::decode_building_state(bytes,saved),"save codec");
        building::ParcelBuildingSystem loaded(1);loaded.set_growable_asset_catalog(&catalog);
        check(loaded.restore_persistent_state(saved) && loaded.asset_binding(ref.id)->revision==a.revision,"new revision restored");
        if(rotation==0)construction(catalog,saved,root);
        check(saved.buildings.front().variation_seed==preview_seed,"fixed appearance seed saved");
        const auto charged=charges;check(!place(spec.base_cost,true).id && charges==charged,"collision rejects without charging");
        auto legacy=saved;legacy.asset_bindings.front().revision={a.revision.id,1};legacy.metrics.state_hash=0;
        const auto legacy_spec=*building::direct_building_spec({{a.revision.id,1},*old});
        legacy.parcels.front().footprint.width=legacy_spec.width;legacy.parcels.front().footprint.depth=legacy_spec.depth;
        legacy.parcels.front().area=legacy_spec.width*legacy_spec.depth;
        check(loaded.restore_persistent_state(legacy) && loaded.asset_binding(ref.id)->revision.revision==1,"old revision restored");
        if(rotation==0) {
            graphics::RoadRenderMesh old_runtime;graphics::GrowableBuildingMeshMetrics old_metrics;
            check(graphics::build_growable_building_mesh(loaded,catalog,root,nullptr,1,old_runtime,&old_metrics,&error),error);
            check(old_metrics.authored_buildings==1,"legacy runtime lot still renders");
            export_mesh(old_runtime,output/("office-"+std::to_string(slot)+"-before.mesh"));
        }
        for(const auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}) {
            graphics::RoadRenderMesh mesh;graphics::GrowableBuildingMeshMetrics metrics;
            check(graphics::build_growable_building_mesh(world,catalog,root,nullptr,1,mesh,&metrics,&error,{},layer),error);
            check(metrics.authored_buildings==1 && !metrics.skipped_limits,"placed mesh generated");
            const auto& authored=layer==graphics::GrowableMeshLayer::Combined?near:compact;
            float authored_height=0,placed_height=0;
            for(const auto& v:authored.vertices)authored_height=std::max(authored_height,v.position[1]);
            for(const auto& v:mesh.vertices)placed_height=std::max(placed_height,v.position[1]);
            check(std::abs(authored_height-placed_height)<.005F,"fixed-storey height is not randomly stretched");
            graphics::RoadRenderMesh repeated;graphics::GrowableBuildingMeshMetrics repeated_metrics;
            check(graphics::build_growable_building_mesh(world,catalog,root,nullptr,1,repeated,&repeated_metrics,&error,{},layer),error);
            check(mesh.indices==repeated.indices && mesh.vertices.size()==repeated.vertices.size(),"repeat mesh topology");
            for(std::size_t v=0;v<mesh.vertices.size();++v)check(std::equal(mesh.vertices[v].position,mesh.vertices[v].position+3,repeated.vertices[v].position) && std::equal(mesh.vertices[v].color,mesh.vertices[v].color+4,repeated.vertices[v].color) && std::equal(mesh.vertices[v].road_coordinates,mesh.vertices[v].road_coordinates+2,repeated.vertices[v].road_coordinates) && mesh.vertices[v].road_flags==repeated.vertices[v].road_flags && mesh.vertices[v].asset_material==repeated.vertices[v].asset_material,"deterministic geometry colors UV and packed materials");
            if(layer!=graphics::GrowableMeshLayer::FarBase) {
                graphics::ParcelLifeDressingContext ctx;ctx.photo_detached_index=int(slot);ctx.photo_detached_house_height=0.F;
                ctx.building_occupancy=footprint;ctx.ground_boundary=graphics::parcel_ground::corners(footprint);
                ctx.sample_ground_height=[](double,double){return 0.F;};
                ctx.detail_density=layer==graphics::GrowableMeshLayer::Combined?1.F:.5F;
                check(graphics::photo_detached_lot::plan(world.parcels().front(),ctx,0).size()==2,"both authored shared props planned at every rotation and LOD");
                const auto before_props=mesh.vertices.size();
                const auto props=graphics::append_parcel_life_dressing(mesh,world.parcels().front(),world.buildings().front(),preview_seed,{},0,ctx);
                check(props.props>0 && mesh.vertices.size()>before_props,"shared props actually emitted");
                prop_rejections(world.parcels().front(),world.buildings().front(),ctx);
            }
            graphics::transform_asset_preview_mesh(mesh,0,0,0,-rotation);inspect(mesh,width,depth);circulation(slot,mesh);
            check(mesh.vertices.size()<(layer==graphics::GrowableMeshLayer::FarBase?18000U:50000U),"placed geometry budget");
            if(rotation==0)export_mesh(mesh,output/("office-"+std::to_string(slot)+"-"+
                (layer==graphics::GrowableMeshLayer::Combined?"near":layer==graphics::GrowableMeshLayer::CompactBase?"compact":"far")+".mesh"));
        }
    }
    std::ofstream metrics(output/("office-"+std::to_string(slot)+"-metrics.txt"));
    metrics<<"name="<<d.name<<"\nslot="<<slot<<"\nrevision=2\nobjects="<<d.objects.size()<<"\nmaterials="<<d.materials.size()
        <<"\nnear_vertices="<<near.vertices.size()<<"\ncompact_vertices="<<compact.vertices.size()<<"\ndetail_vertices="<<detail.vertices.size()
        <<"\nfar_vertices="<<far.vertices.size()<<"\nnear_triangles="<<near.indices.size()/3<<"\nfar_triangles="<<far.indices.size()/3
        <<"\npreview_seed="<<preview_seed<<"\nappearance="<<assets::select_asset_appearance(d,preview_seed)->id<<"\ndocument_hash="<<assets::deterministic_hash(d)
        <<"\nwidth="<<width<<"\ndepth="<<depth<<'\n';
    std::cout<<"  Near="<<near.vertices.size()<<" Compact="<<compact.vertices.size()<<" Detail="<<detail.vertices.size()<<" Far="<<far.vertices.size()<<std::endl;
}
}
int main(int argc,char** argv) try {
    check(argc==2 || argc==3,"usage: low_office_review assets_source [output]");
    const std::filesystem::path root=argv[1],output=argc==3?argv[2]:"out/low-office-review";
    std::filesystem::create_directories(output);
    assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins(assets::BuiltinBuildingRevisions::BeforeReferenceBatch);check(catalog.size()==94,"catalog includes industrial expansion");
    for(std::size_t i=0;i<assets::low_office_rebuilds::indices.size();++i)inspect_office(root,output,catalog,i);
    std::cout<<"PASS: 4 low-office revisions, immutable archives, editor/runtime/save, growth, rotated construction and LOD\n";
    return 0;
} catch(const std::exception& e) {std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}

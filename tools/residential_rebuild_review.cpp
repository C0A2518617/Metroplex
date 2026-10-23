#include "engine/assets/photo_building_sites.h"
#include "tools/builtin_review_hashes.h"
#include "tools/urban_residences_clearance.h"
#include "tools/court_residences_clearance.h"
#include "tools/medium_residences_clearance.h"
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
double headroom(const graphics::RoadRenderMesh& mesh,double x0,double floor,double z0,double x1,double z1) {
    using P=std::array<double,3>;double clearance=1e20;
    for(std::size_t i=0;i<mesh.indices.size();i+=3) {
        std::vector<P> poly;
        for(unsigned j=0;j<3;++j){const auto& p=mesh.vertices[mesh.indices[i+j]].position;poly.push_back({p[0],p[1],p[2]});}
        for(auto clip:std::array<std::array<double,3>,4>{{{0,x0,1},{0,x1,-1},{2,z0,1},{2,z1,-1}}}) {
            const auto axis=static_cast<unsigned>(clip[0]);std::vector<P> next;
            for(std::size_t j=0;j<poly.size();++j) {
                const auto& a=poly[j];const auto& b=poly[(j+1)%poly.size()];
                const double da=(a[axis]-clip[1])*clip[2],db=(b[axis]-clip[1])*clip[2];
                if(da>=0)next.push_back(a);
                if((da<0)!=(db<0)){const double t=da/(da-db);next.push_back({a[0]+t*(b[0]-a[0]),a[1]+t*(b[1]-a[1]),a[2]+t*(b[2]-a[2])});}
            }
            poly=std::move(next);
        }
        if(poly.empty())continue;
        double lo=1e20,hi=-1e20;for(auto p:poly){lo=std::min(lo,p[1]);hi=std::max(hi,p[1]);}
        if(hi>floor+.015)clearance=std::min(clearance,std::max(lo,floor)-floor);
    }
    return clearance;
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

// Intersect production triangles, excluding authored clear glass and dark
// reflective panes when testing for an opaque plate in front of a window.
double ray_depth(const graphics::RoadRenderMesh& mesh,std::array<double,3> origin,
    std::array<double,3> direction,bool skip_glass=false) {
    using P=std::array<double,3>;
    const auto sub=[](P a,P b){return P{a[0]-b[0],a[1]-b[1],a[2]-b[2]};};
    const auto cross=[](P a,P b){return P{a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};};
    const auto dot=[](P a,P b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];};
    double result=1e20;
    for(std::size_t i=0;i<mesh.indices.size();i+=3) {
        const auto& v=mesh.vertices[mesh.indices[i]];
        if(skip_glass && ((v.asset_material&graphics::clear_glazing_material_marker)==graphics::clear_glazing_material_marker ||
            ((v.road_flags&255U)>=59U && ((v.road_flags>>8U)&255U)<52U)))continue;
        const auto point=[&](unsigned corner) {const auto& p=mesh.vertices[mesh.indices[i+corner]].position;return P{p[0],p[1],p[2]};};
        const P a=point(0),e1=sub(point(1),a),e2=sub(point(2),a),h=cross(direction,e2);
        const double det=dot(e1,h);if(std::abs(det)<1e-9)continue;
        const P s=sub(origin,a);const double u=dot(s,h)/det;if(u<0 || u>1)continue;
        const P q=cross(s,e1);const double w=dot(direction,q)/det;if(w<0 || u+w>1)continue;
        const double t=dot(e2,q)/det;if(t>=0)result=std::min(result,t);
    }
    return result;
}


constexpr std::array<std::uint64_t,13> gcc_original{
    4743679782441083557ULL,15627799288186810068ULL,17606619178143229160ULL,
    15373522462831056418ULL,8666779039278751327ULL,137045995589946138ULL,
    5597779033872575294ULL,15359200423609664988ULL,5955519474628536142ULL,
    14127706901440944118ULL,2244188171284195540ULL,13367793954545326380ULL,
    12334676174241984276ULL};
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
void circulation(const graphics::RoadRenderMesh& mesh,std::size_t slot) {
    // Actual triangle clipping above complete walkable rectangles, rather than
    // a pass inferred from object names or a centre-only ray.
    if(slot==63) {
        check(headroom(mesh,-.3,.18,8.2,.3,9.3)>=2,"open-court entrance headroom");
        check(ray_depth(mesh,{-1,30,0},{0,-1,0})>29,"court is an actual open void");
    }
    if(slot==62)check(ray_depth(mesh,{0,30,3},{0,-1,0})>26,"L garden retains sky above planting");
    if(slot==31)check(ray_depth(mesh,{0,40,3},{0,-1,0})>39,"paired wings retain open garden");
}
void side_face_contract(const std::filesystem::path& root) {
    assets::AssetDocument doc;doc.id=assets::make_test_asset_uuid(173);doc.name="Court-side face probe";
    doc.materials.push_back({"Probe",""});
    assets::AssetObject pane;pane.name="Inward court aperture [face -X]";
    pane.position={10,1,0};pane.dimensions={.1F,2,2};doc.objects.push_back(pane);
    graphics::RoadRenderMesh mesh;graphics::AssetPreviewLimits limits;limits.compact_facade_panels=true;std::string error;
    check(graphics::build_asset_preview_mesh(root,doc,mesh,&error,limits),error);
    check(mesh.vertices.size()==4,"compact retains one explicit courtyard-side face");
    for(const auto& v:mesh.vertices)check(std::abs(v.position[0]-9.95F)<.0001F,"negative X tag overrides outward-from-origin heuristic");
    doc.objects.front().name="Inward court aperture [face +X]";doc.objects.front().position[0]=-10;
    check(graphics::build_asset_preview_mesh(root,doc,mesh,&error,limits),error);
    for(const auto& v:mesh.vertices)check(std::abs(v.position[0]+9.95F)<.0001F,"positive X tag overrides outward-from-origin heuristic");
}
void natural_binding(const assets::GrowableBuildingCatalog& catalog,const assets::PublishedBuildingAsset& asset) {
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
    formation.candidates.push_back({footprint,1,building::BuildingUse::Residential});
    check(world.rebuild_dirty(std::span{&formation,1})==1 && world.parcels().size()==1,"natural parcel formation");
    building::BuildingEntity prototype;prototype.asset_id=1;prototype.land_use=building::BuildingUse::Residential;
    prototype.floor_count=g.density==assets::GrowableBuildingDensity::High?12:5;
    prototype.floor_area=footprint.width*footprint.depth;prototype.variation_seed=seed;
    prototype.lifecycle=building::BuildingLifecycleState::Active;
    prototype.development_level=g.density==assets::GrowableBuildingDensity::High?building::DevelopmentDensity::High:building::DevelopmentDensity::Medium;
    const auto& parcel=world.parcels().front();const auto ref=world.create_building({parcel.id,parcel.generation},prototype);
    world.set_growable_asset_catalog(&catalog);const auto* binding=world.asset_binding(ref.id);
    check(ref.id && binding && binding->revision==asset.revision && binding->scale==1 && !binding->player_placed,"natural world binds new full-size revision");
    const auto fitted=building::fitted_building_occupancy_footprint(footprint,g.footprint_width,g.footprint_depth,
        binding->scale,binding->offset_x,binding->offset_z);
    check(std::abs(fitted.width-g.footprint_width)<1e-6 && std::abs(fitted.depth-g.footprint_depth)<1e-6 &&
        binding->offset_z>0,"natural placement front-aligns the whole site without scaling");
}
void inspect_residence(const std::filesystem::path& root,const std::filesystem::path& output,
    assets::GrowableBuildingCatalog& catalog,std::size_t ordinal) {
    const auto slot=assets::residential_rebuilds::indices[ordinal];
    const auto& a=catalog.assets()[slot];const auto& d=a.document;const auto& g=d.growable;
    const auto dimensions=assets::residential_rebuilds::footprints[ordinal];
    const double width=dimensions[0],depth=dimensions[1];std::string error;
    std::cout<<"Review "<<slot<<" "<<d.name<<std::endl;
    check(a.revision.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+slot) && a.revision.revision==2 && d.revision==0,"stable UUID/new immutable revision");
    check(assets::residential_rebuilds::index(d)==static_cast<int>(slot) && assets::photo_building_sites::owns_lot(d),"complete site dispatch");
    check(assets::validate(d,&error),error);
    const auto* old=catalog.resolve({a.revision.id,1});
    check(old && assets::deterministic_hash(*old)==metroplex::review::baseline_hash(slot,gcc_original[ordinal]),"immutable pre-change revision 1 hash");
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
    natural_binding(catalog,a);
    graphics::RoadRenderMesh near,compact,detail,far,before;
    check(graphics::build_asset_preview_mesh(root,d,near,&error),error);
    graphics::AssetPreviewLimits limits;limits.compact_facade_panels=true;
    check(graphics::build_asset_preview_mesh(root,d,compact,&error,limits),error);
    limits.compact_facade_panels=false;limits.facade_detail_only=true;
    check(graphics::build_asset_preview_mesh(root,d,detail,&error,limits),error);
    check(near.indices.size()==compact.indices.size()+detail.indices.size(),"complementary near/compact/detail");
    check(graphics::build_asset_preview_mesh(root,assets::photo_building_sites::distant_document(d),far,&error),error);
    check(near.vertices.size()<50000 && far.vertices.size()<9000,"expanded geometry budgets");
    check(d.appearances.size()==3,"coherent original and two finish variants");
    for(const auto& appearance:d.appearances) {
        auto painted=d;
        for(const auto& change:appearance.overrides) {
            check(change.slot==0,"palette protects glazing metal timber equipment and planting");
            painted.materials[change.slot]=change.material;
        }
        const auto distant=assets::photo_building_sites::distant_document(painted);
        for(std::size_t m=0;m<painted.materials.size();++m)
            check(distant.materials[m].base_color==painted.materials[m].base_color && distant.materials[m].texture==painted.materials[m].texture,"far preserves resolved finish");
    }
    inspect(near,width,depth);inspect(far,width,depth);circulation(near,slot);
    if(assets::medium_residences::owns_lot(d))check(metroplex::review::medium_residences::verify(slot,near,&error),error);
    if(assets::urban_residences::owns_lot(d))check(metroplex::review::urban_residences::verify(slot,near,&error),error);
    check(metroplex::review::court_residences::verify(slot,near,&error),error);
    check(graphics::build_asset_preview_mesh(root,*old,before,&error),error);
    export_mesh(before,output/("house-"+std::to_string(slot)+"-before.mesh"));
    const auto spec=*building::direct_building_spec(a);
    check(spec.photo_palette_variation,"direct construction cycles coherent wall finishes");
    check(spec.width==width && spec.depth==depth && spec.completed_photo_detached==static_cast<int>(slot),"direct reservation matches authored site");
    std::uint64_t preview_seed=17;
    while(assets::select_asset_appearance(d,preview_seed)->id!="original")++preview_seed;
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
        auto legacy=saved;legacy.asset_bindings.front().revision={a.revision.id,1};legacy.metrics.state_hash=0;
        check(loaded.restore_persistent_state(legacy) && loaded.asset_binding(ref.id)->revision.revision==1,"old revision restored");
        for(const auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}) {
            graphics::RoadRenderMesh mesh;graphics::GrowableBuildingMeshMetrics metrics;
            check(graphics::build_growable_building_mesh(world,catalog,root,nullptr,1,mesh,&metrics,&error,{},layer),error);
            check(metrics.authored_buildings==1 && !metrics.skipped_limits,"placed mesh generated");
            graphics::transform_asset_preview_mesh(mesh,0,0,0,-rotation);inspect(mesh,width,depth);
            check(mesh.vertices.size()<50000U,"runtime certified Near/compact shell budget");
            if(rotation==0)export_mesh(mesh,output/("house-"+std::to_string(slot)+"-"+
                (layer==graphics::GrowableMeshLayer::Combined?"near":layer==graphics::GrowableMeshLayer::CompactBase?"compact":"far")+".mesh"));
        }
    }
    std::ofstream metrics(output/("house-"+std::to_string(slot)+"-metrics.txt"));
    metrics<<"name="<<d.name<<"\nslot="<<slot<<"\nrevision=2\nobjects="<<d.objects.size()<<"\nmaterials="<<d.materials.size()
        <<"\nnear_vertices="<<near.vertices.size()<<"\ncompact_vertices="<<compact.vertices.size()<<"\ndetail_vertices="<<detail.vertices.size()
        <<"\nfar_vertices="<<far.vertices.size()<<"\nnear_triangles="<<near.indices.size()/3<<"\nfar_triangles="<<far.indices.size()/3
        <<"\nwidth="<<width<<"\ndepth="<<depth<<'\n';
    std::cout<<"  Near="<<near.vertices.size()<<" Compact="<<compact.vertices.size()<<" Detail="<<detail.vertices.size()<<" Far="<<far.vertices.size()<<std::endl;
}
}
int main(int argc,char** argv) try {
    check(argc==2 || argc==3,"usage: residential_rebuild_review assets_source [output]");
    const std::filesystem::path root=argv[1],output=argc==3?argv[2]:"out/residential-rebuild-review";
    std::filesystem::create_directories(output);
    assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins(assets::BuiltinBuildingRevisions::BeforeReferenceBatch);check(catalog.size()==94,"catalog includes industrial expansion");
    side_face_contract(root);
    for(std::size_t i=0;i<assets::residential_rebuilds::indices.size();++i)inspect_residence(root,output,catalog,i);
    std::cout<<"PASS: 13 residential revisions, immutable archives, editor/runtime/save, growth, rotated construction and LOD\n";
    return 0;
} catch(const std::exception& e) {std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}

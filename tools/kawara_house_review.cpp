#include "engine/assets/photo_building_sites.h"
#include "engine/building/direct_construction.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/photo_detached_lot.h"
#include "engine/persistence/building_save.h"
#include <fstream>
#include <iostream>
#include <numbers>
#include <stdexcept>

using namespace metroplex;
namespace {
void check(bool value,const std::string& message) {if(!value)throw std::runtime_error(message);}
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
// Triangle clipping tests the full route rectangle, including sloping eaves.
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
void routes(const graphics::RoadRenderMesh& mesh) {
    check(headroom(mesh,5.06,.11,3.86,5.96,6.50)>=2,"street to entry route");
    check(headroom(mesh,5.06,.24,3.34,5.96,3.80)>=2,"lower tread headroom");
    check(headroom(mesh,5.06,.39,2.84,5.96,3.30)>=2,"upper tread headroom");
    check(headroom(mesh,5.06,.53,1.42,5.96,2.78)>=2,"landing and side doorway approach");
    check(headroom(mesh,-4.8,.11,3.76,-2.7,6.50)>=2,"left parking approach");
    check(headroom(mesh,-1.9,.11,3.76,.2,6.50)>=2,"right parking approach");
}
void inspect(const graphics::RoadRenderMesh& m) {
    check(!m.vertices.empty() && m.indices.size()%3==0,"drawable mesh");
    for(auto& v:m.vertices) {
        for(float p:v.position)check(std::isfinite(p),"finite positions");
        check(std::abs(v.position[0])<=6.301F && std::abs(v.position[2])<=6.901F,"completed site inside reservation");
    }
    for(auto i:m.indices)check(i<m.vertices.size(),"valid indices");
}
}
int main(int argc,char** argv)try {
    check(argc==2 || argc==3,"usage: kawara_house_review assets_source [output]");
    const std::filesystem::path root=argv[1],output=argc==3?argv[2]:"out/kawara-house-review";
    std::filesystem::create_directories(output);
    assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins();
    check(catalog.size()==94,"catalog includes seven new industrial sites");
    const auto& a=catalog.assets()[0];
    check(a.revision.id==assets::photo_house_0::id() && a.revision.revision==2 && a.document.revision==0,"same UUID, published revision2, editable revision0");
    const auto* old=catalog.resolve({a.revision.id,1});
    check(old && old->name=="Maple Detached" && assets::deterministic_hash(*old)==11989062824352436400ULL,"exact original archive");
    check(!assets::photo_building_sites::owns_lot(*old),"old revision retains original fitting");
    check(!building::find_direct_building(catalog,building::direct_building_key({a.revision.id,1})),"archive excluded from new placement");
    std::string error;check(assets::validate(a.document,&error),error);
    check(assets::save_document(output/"shirakabe-kawara-house.massetproj",a.document,&error),error);
    assets::AssetDocument decoded;
    check(assets::load_document(output/"shirakabe-kawara-house.massetproj",decoded,&error),error);
    check(assets::deterministic_hash(decoded)==assets::deterministic_hash(a.document),"editable roundtrip");
    std::vector<std::byte> runtime;assets::AssetRevision revision;
    check(assets::encode_runtime(a.document,a.revision,runtime,&error),error);
    check(assets::decode_runtime(runtime,decoded,revision,&error) && revision==a.revision &&
        assets::deterministic_hash(decoded)==assets::deterministic_hash(a.document),"runtime roundtrip");
    bool selected=false;
    for(std::uint64_t seed=1;seed<1024;++seed) {
        auto p=catalog.select(assets::GrowableBuildingUse::Residential,assets::GrowableBuildingDensity::Low,1,12.6F,13.8F,seed);
        if(p && p->revision==a.revision){selected=true;check(p->scale==1,"natural selection preserves full scale");}
        auto small=catalog.select(assets::GrowableBuildingUse::Residential,assets::GrowableBuildingDensity::Low,1,12.5F,13.8F,seed);
        check(!small || small->revision.id!=a.revision.id,"no shrinking to undersized site");
    }
    check(selected,"replacement reachable by natural growth");
    const auto spec=*building::direct_building_spec(a);
    check(spec.width==12.6 && spec.depth==13.8 && spec.completed_photo_detached==0,"canonical direct site dimensions");
    graphics::RoadRenderMesh full,compact,detail;
    check(graphics::build_asset_preview_mesh(root,a.document,full,&error),error);
    graphics::AssetPreviewLimits limits;limits.compact_facade_panels=true;
    check(graphics::build_asset_preview_mesh(root,a.document,compact,&error,limits),error);
    limits.compact_facade_panels=false;limits.facade_detail_only=true;
    check(graphics::build_asset_preview_mesh(root,a.document,detail,&error,limits),error);
    check(full.indices.size()==compact.indices.size()+detail.indices.size(),"complementary LOD detail");
    inspect(full);routes(full);
    std::cout<<"editable objects="<<a.document.objects.size()<<" near="<<full.vertices.size()<<" compact="<<compact.vertices.size()<<'\n';
    for(double rotation:{0.,.37,std::numbers::pi*.5,std::numbers::pi}) {
        building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);
        const building::ParcelFootprint frame{0,0,12.6,13.8,rotation};int charges=0;
        const auto commit=[&](double quote,bool pay){return building::commit_direct_building(world,catalog,
            building::direct_building_key(a.revision),frame,0,1,1,1,quote,10000,1,
            []{return true;},[&](double){++charges;return pay;},17);};
        check(!commit(spec.base_cost+1,true).id && charges==0,"stale quote no charge");
        check(!commit(spec.base_cost,false).id && world.buildings().empty(),"payment failure leaves world empty");
        const auto ref=commit(spec.base_cost,true);check(ref.id && world.validate_invariants(),"paid placement");
        const auto binding=*world.asset_binding(ref.id);
        check(binding.revision==a.revision && binding.scale==1 && binding.offset_x==0 && binding.offset_z==0,"fixed site binding");
        std::vector<std::uint8_t> bytes;building::ParcelBuildingPersistentState saved;
        check(persistence::encode_building_state(world.capture_persistent_state(),bytes) && persistence::decode_building_state(bytes,saved),"save encoding");
        building::ParcelBuildingSystem loaded(1);loaded.set_growable_asset_catalog(&catalog);
        check(loaded.restore_persistent_state(saved) && loaded.asset_binding(ref.id)->revision==a.revision && loaded.validate_invariants(),"save restore");
        // Explicitly restore an old placement, preserving its smaller footprint.
        auto legacy=saved;legacy.asset_bindings.front().revision={a.revision.id,1};legacy.metrics.state_hash=0;
        check(loaded.restore_persistent_state(legacy) && loaded.asset_binding(ref.id)->revision.revision==1,"old saved binding remains resolvable");
        for(auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}) {
            graphics::RoadRenderMesh placed;graphics::GrowableBuildingMeshMetrics metrics;
            check(graphics::build_growable_building_mesh(world,catalog,root,nullptr,1,placed,&metrics,&error,{},layer),error);
            check(metrics.authored_buildings==1 && !metrics.skipped_limits,"production path renders replacement");
            graphics::transform_asset_preview_mesh(placed,0,0,0,-rotation);inspect(placed);routes(placed);
            const bool far=layer==graphics::GrowableMeshLayer::FarBase;
            check(placed.vertices.size()<(far?9000U:50000U),"LOD geometry budget");
            if(!far) {
                auto parcel=*world.find(world.find(ref)->parcel);parcel.footprint.rotation=0;
                graphics::ParcelLifeDressingContext ctx;ctx.building_mesh_present=true;ctx.photo_detached_index=0;
                ctx.building_occupancy=parcel.footprint;ctx.detail_density=1;
                check(graphics::photo_detached_lot::plan(parcel,ctx,0).size()==1,"shared pot remains on reserved site");
                graphics::photo_detached_lot::append(placed,parcel,ctx,0,17);inspect(placed);routes(placed);
                ctx.sample_ground_height=[](double,double){return .5F;};
                check(graphics::photo_detached_lot::plan(parcel,ctx,0).empty(),"unsupported terrain suppresses props");
            }
            if(rotation==0) {
                const std::string label=far?"far":layer==graphics::GrowableMeshLayer::Combined?"near":"compact";
                std::cout<<label<<" vertices="<<placed.vertices.size()<<" triangles="<<placed.indices.size()/3<<'\n';
                if(argc==3)export_mesh(placed,output/("house-0-"+label+".mesh"));
            }
        }
    }
    std::cout<<"PASS: archive, editable/runtime roundtrips, growth, payment rollback, rotated placement/save, routes, bounds, LOD, prop support\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}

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

void inspect_house(const graphics::RoadRenderMesh& m,float half_w,float half_d) {
    check(!m.vertices.empty() && m.indices.size()%3==0,"drawable mesh");
    for(auto& v:m.vertices) {
        for(float p:v.position)check(std::isfinite(p),"finite positions");
        check(std::abs(v.position[0])<=half_w+.002F && std::abs(v.position[2])<=half_d+.002F,"inside site reservation");
    }
    for(auto i:m.indices)check(i<m.vertices.size(),"valid indices");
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

void check_revision2_archive(const assets::GrowableBuildingCatalog& catalog,
    const assets::PublishedBuildingAsset& a,const std::filesystem::path& root,const std::filesystem::path& output,int slot) {
    const auto* old=catalog.resolve({a.revision.id,2});
    check(old!=nullptr,"photo revision 2 archive retained");
    check(assets::photo_building_sites::owns_lot(*old),"archived photo revision retains completed-lot fitting");
    check(!building::find_direct_building(catalog,building::direct_building_key({a.revision.id,2})),
        "archived photo revision excluded from new direct placement");
    assets::AssetDocument snapshot;std::string error;
    const std::string filename=slot==3?"modern-eaves-court-villa":"yamate-tile-gate-estate";
    check(assets::load_document(root/"projects"/"buildings"/"archive"/(filename+"-revision2.massetproj"),snapshot,&error),error);
    check(assets::deterministic_hash(snapshot)==assets::deterministic_hash(*old),"published revision 2 hash unchanged");
    graphics::RoadRenderMesh before;
    check(graphics::build_asset_preview_mesh(root,*old,before,&error),error);
    export_mesh(before,output/("house-"+std::to_string(slot)+"-before.mesh"));
    const auto far=assets::photo_building_sites::distant_document(*old);
    check(graphics::build_asset_preview_mesh(root,far,before,&error),error);
    check(before.vertices.size()<9000,"revision 2 far geometry retained");
}

void test_colonnade_wave_villa(const std::filesystem::path& root,const std::filesystem::path& output,assets::GrowableBuildingCatalog& catalog) {
    (void)output;
    std::cout<<"[Review] Testing Slot 2: Colonnade Wave Villa...\n";
    const auto& a=catalog.assets()[2];
    check(a.revision.id==assets::photo_house_2::id() && a.revision.revision==2 && a.document.revision==0,"slot 2 revision");
    const auto* old=catalog.resolve({a.revision.id,1});
    check(old && old->name=="Canal Row House" && assets::deterministic_hash(*old)==9842006414649319894ULL,"canal row house archive");
    check(!assets::photo_building_sites::owns_lot(*old),"old revision retains original fitting");
    check(!building::find_direct_building(catalog,building::direct_building_key({a.revision.id,1})),"archive excluded from direct placement");

    std::string error;
    check(assets::validate(a.document,&error),error);
    check(assets::save_document(root/"projects"/"buildings"/"colonnade-wave-villa.massetproj",a.document,&error),error);
    assets::AssetDocument decoded;
    check(assets::load_document(root/"projects"/"buildings"/"colonnade-wave-villa.massetproj",decoded,&error),error);
    check(assets::deterministic_hash(decoded)==assets::deterministic_hash(a.document),"editable roundtrip");

    std::vector<std::byte> runtime;assets::AssetRevision revision;
    check(assets::encode_runtime(a.document,a.revision,runtime,&error),error);
    check(assets::decode_runtime(runtime,decoded,revision,&error) && revision==a.revision &&
        assets::deterministic_hash(decoded)==assets::deterministic_hash(a.document),"runtime roundtrip");

    bool selected=false;
    for(std::uint64_t seed=1;seed<1024;++seed) {
        auto p=catalog.select(assets::GrowableBuildingUse::Residential,assets::GrowableBuildingDensity::Low,1,13.8F,12.6F,seed);
        if(p && p->revision==a.revision){selected=true;check(p->scale==1,"scale 1 on full lot");}
        auto small=catalog.select(assets::GrowableBuildingUse::Residential,assets::GrowableBuildingDensity::Low,1,13.7F,12.6F,seed);
        check(!small || small->revision.id!=a.revision.id,"no undersized growth");
    }
    check(selected,"reachable by growth");

    const auto spec=*building::direct_building_spec(a);
    check(spec.width==13.8 && spec.depth==12.6 && spec.completed_photo_detached==2,"direct spec");

    graphics::RoadRenderMesh full,compact,detail;
    check(graphics::build_asset_preview_mesh(root,a.document,full,&error),error);
    graphics::AssetPreviewLimits limits;limits.compact_facade_panels=true;
    check(graphics::build_asset_preview_mesh(root,a.document,compact,&error,limits),error);
    limits.compact_facade_panels=false;limits.facade_detail_only=true;
    check(graphics::build_asset_preview_mesh(root,a.document,detail,&error,limits),error);
    check(full.indices.size()==compact.indices.size()+detail.indices.size(),"complementary LOD");
    inspect_house(full,6.901F,6.301F);

    // Routes: street (Z = 6.2) through grand gate (Z = 5.6), steps (Z = 3.6 to 5.2), to porch (Z = 2.0 to 3.6)
    check(headroom(full,-1.0,.11,5.6,1.0,6.2)>=2.0,"street to gate headroom");
    check(headroom(full,-1.0,.23,4.6,1.0,5.1)>=2.0,"stair step 1 headroom");
    check(headroom(full,-1.0,.38,3.9,1.0,4.3)>=2.0,"stair step 2 headroom");
    check(headroom(full,-1.0,.53,3.2,1.0,3.6)>=2.0,"stair step 3 headroom");
    check(headroom(full,-1.0,.64,2.0,1.0,2.8)>=2.0,"portico and grand entry approach");

    std::cout<<"  Colonnade Villa near="<<full.vertices.size()<<" compact="<<compact.vertices.size()<<" detail="<<detail.vertices.size()<<'\n';

    for(double rotation:{0.,.37,std::numbers::pi*.5,std::numbers::pi}) {
        building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);
        const building::ParcelFootprint frame{0,0,13.8,12.6,rotation};int charges=0;
        const auto commit=[&](double quote,bool pay){return building::commit_direct_building(world,catalog,
            building::direct_building_key(a.revision),frame,0,1,1,1,quote,10000,1,
            []{return true;},[&](double){++charges;return pay;},17);};
        check(!commit(spec.base_cost+1,true).id && charges==0,"stale quote no charge");
        check(!commit(spec.base_cost,false).id && world.buildings().empty(),"payment rollback");
        const auto ref=commit(spec.base_cost,true);check(ref.id && world.validate_invariants(),"direct placement");

        std::vector<std::uint8_t> bytes;building::ParcelBuildingPersistentState saved;
        check(persistence::encode_building_state(world.capture_persistent_state(),bytes) && persistence::decode_building_state(bytes,saved),"save");
        building::ParcelBuildingSystem loaded(1);loaded.set_growable_asset_catalog(&catalog);
        check(loaded.restore_persistent_state(saved) && loaded.asset_binding(ref.id)->revision==a.revision,"restore");

        auto legacy=saved;legacy.asset_bindings.front().revision={a.revision.id,1};legacy.metrics.state_hash=0;
        check(loaded.restore_persistent_state(legacy) && loaded.asset_binding(ref.id)->revision.revision==1,"legacy binding restore");

        for(auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}) {
            graphics::RoadRenderMesh placed;graphics::GrowableBuildingMeshMetrics metrics;
            check(graphics::build_growable_building_mesh(world,catalog,root,nullptr,1,placed,&metrics,&error,{},layer),error);
            check(metrics.authored_buildings==1 && !metrics.skipped_limits,"mesh rendered");
            graphics::transform_asset_preview_mesh(placed,0,0,0,-rotation);
            inspect_house(placed,6.901F,6.301F);
            const bool far=layer==graphics::GrowableMeshLayer::FarBase;
            check(placed.vertices.size()<(far?9000U:50000U),"LOD budget");
            if(!far) {
                auto parcel=*world.find(world.find(ref)->parcel);parcel.footprint.rotation=0;
                graphics::ParcelLifeDressingContext ctx;ctx.building_mesh_present=true;ctx.photo_detached_index=2;
                ctx.building_occupancy=parcel.footprint;ctx.detail_density=1;
                check(graphics::photo_detached_lot::plan(parcel,ctx,0).size()==1,"prop plan");
                graphics::photo_detached_lot::append(placed,parcel,ctx,0,17);
                inspect_house(placed,6.901F,6.301F);
            }
            if(rotation==0.) {
                const std::string label=far?"far":layer==graphics::GrowableMeshLayer::Combined?"near":"compact";
                export_mesh(placed,output/("house-2-"+label+".mesh"));
            }
        }
    }
}

void test_ochre_louver_house(const std::filesystem::path& root,const std::filesystem::path& output,assets::GrowableBuildingCatalog& catalog) {
    (void)output;
    std::cout<<"[Review] Testing Slot 36: Ochre Louver House...\n";
    const auto& a=catalog.assets()[36];
    check(a.revision.id==assets::photo_house_36::id() && a.revision.revision==2 && a.document.revision==0,"slot 36 revision");
    const auto* old=catalog.resolve({a.revision.id,1});
    check(old && old->name=="Machiya Shop House" && assets::deterministic_hash(*old)==11208344754685211518ULL,"machiya archive");
    check(!assets::photo_building_sites::owns_lot(*old),"old revision retains original fitting");
    check(!building::find_direct_building(catalog,building::direct_building_key({a.revision.id,1})),"archive excluded from direct placement");

    std::string error;
    check(assets::validate(a.document,&error),error);
    check(assets::save_document(root/"projects"/"buildings"/"ochre-louver-house.massetproj",a.document,&error),error);
    assets::AssetDocument decoded;
    check(assets::load_document(root/"projects"/"buildings"/"ochre-louver-house.massetproj",decoded,&error),error);
    check(assets::deterministic_hash(decoded)==assets::deterministic_hash(a.document),"editable roundtrip");

    std::vector<std::byte> runtime;assets::AssetRevision revision;
    check(assets::encode_runtime(a.document,a.revision,runtime,&error),error);
    check(assets::decode_runtime(runtime,decoded,revision,&error) && revision==a.revision &&
        assets::deterministic_hash(decoded)==assets::deterministic_hash(a.document),"runtime roundtrip");

    bool selected=false;
    for(std::uint64_t seed=1;seed<1024;++seed) {
        auto p=catalog.select(assets::GrowableBuildingUse::Residential,assets::GrowableBuildingDensity::Low,1,12.0F,12.8F,seed);
        if(p && p->revision==a.revision){selected=true;check(p->scale==1,"scale 1 on full lot");}
        auto small=catalog.select(assets::GrowableBuildingUse::Residential,assets::GrowableBuildingDensity::Low,1,11.9F,12.8F,seed);
        check(!small || small->revision.id!=a.revision.id,"no undersized growth");
    }
    check(selected,"reachable by growth");

    const auto spec=*building::direct_building_spec(a);
    check(spec.width==12.0 && spec.depth==12.8 && spec.completed_photo_detached==36,"direct spec");

    graphics::RoadRenderMesh full,compact,detail;
    check(graphics::build_asset_preview_mesh(root,a.document,full,&error),error);
    graphics::AssetPreviewLimits limits;limits.compact_facade_panels=true;
    check(graphics::build_asset_preview_mesh(root,a.document,compact,&error,limits),error);
    limits.compact_facade_panels=false;limits.facade_detail_only=true;
    check(graphics::build_asset_preview_mesh(root,a.document,detail,&error,limits),error);
    check(full.indices.size()==compact.indices.size()+detail.indices.size(),"complementary LOD");
    inspect_house(full,6.001F,6.401F);

    // Routes: parking apron (Z = 2.8 to 6.2) and approach through gateway (X = -0.8 to 0.3, Z = 0.8 to 6.2)
    check(headroom(full,1.0,.11,2.8,4.8,6.2)>=2.0,"forecourt parking headroom");
    check(headroom(full,-0.8,.11,2.3,0.3,6.2)>=2.0,"entry approach from street");
    check(headroom(full,-0.8,.19,1.85,0.3,2.15)>=2.0,"porch lower step headroom");
    check(headroom(full,-0.8,.34,0.92,0.3,1.70)>=2.0,"porch landing headroom");

    std::cout<<"  Ochre House near="<<full.vertices.size()<<" compact="<<compact.vertices.size()<<" detail="<<detail.vertices.size()<<'\n';

    for(double rotation:{0.,.37,std::numbers::pi*.5,std::numbers::pi}) {
        building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);
        const building::ParcelFootprint frame{0,0,12.0,12.8,rotation};int charges=0;
        const auto commit=[&](double quote,bool pay){return building::commit_direct_building(world,catalog,
            building::direct_building_key(a.revision),frame,0,1,1,1,quote,10000,1,
            []{return true;},[&](double){++charges;return pay;},17);};
        check(!commit(spec.base_cost+1,true).id && charges==0,"stale quote no charge");
        check(!commit(spec.base_cost,false).id && world.buildings().empty(),"payment rollback");
        const auto ref=commit(spec.base_cost,true);check(ref.id && world.validate_invariants(),"direct placement");

        std::vector<std::uint8_t> bytes;building::ParcelBuildingPersistentState saved;
        check(persistence::encode_building_state(world.capture_persistent_state(),bytes) && persistence::decode_building_state(bytes,saved),"save");
        building::ParcelBuildingSystem loaded(1);loaded.set_growable_asset_catalog(&catalog);
        check(loaded.restore_persistent_state(saved) && loaded.asset_binding(ref.id)->revision==a.revision,"restore");

        auto legacy=saved;legacy.asset_bindings.front().revision={a.revision.id,1};legacy.metrics.state_hash=0;
        check(loaded.restore_persistent_state(legacy) && loaded.asset_binding(ref.id)->revision.revision==1,"legacy binding restore");

        for(auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}) {
            graphics::RoadRenderMesh placed;graphics::GrowableBuildingMeshMetrics metrics;
            check(graphics::build_growable_building_mesh(world,catalog,root,nullptr,1,placed,&metrics,&error,{},layer),error);
            check(metrics.authored_buildings==1 && !metrics.skipped_limits,"mesh rendered");
            graphics::transform_asset_preview_mesh(placed,0,0,0,-rotation);
            inspect_house(placed,6.001F,6.401F);
            const bool far=layer==graphics::GrowableMeshLayer::FarBase;
            check(placed.vertices.size()<(far?9000U:50000U),"LOD budget");
            if(!far) {
                auto parcel=*world.find(world.find(ref)->parcel);parcel.footprint.rotation=0;
                graphics::ParcelLifeDressingContext ctx;ctx.building_mesh_present=true;ctx.photo_detached_index=36;
                ctx.building_occupancy=parcel.footprint;ctx.detail_density=1;
                check(graphics::photo_detached_lot::plan(parcel,ctx,0).size()==1,"prop plan");
                graphics::photo_detached_lot::append(placed,parcel,ctx,0,17);
                inspect_house(placed,6.001F,6.401F);
            }
            if(rotation==0.) {
                const std::string label=far?"far":layer==graphics::GrowableMeshLayer::Combined?"near":"compact";
                export_mesh(placed,output/("house-36-"+label+".mesh"));
            }
        }
    }
}

void test_modern_eaves_villa(const std::filesystem::path& root,const std::filesystem::path& output,assets::GrowableBuildingCatalog& catalog) {
    (void)output;
    std::cout<<"[Review] Testing Slot 3: Modern Eaves Court Villa...\n";
    const auto& a=catalog.assets()[3];
    check(a.revision.id==assets::photo_house_3::id() && a.revision.revision==3 && a.document.revision==0,"slot 3 revision");
    check_revision2_archive(catalog,a,root,output,3);
    const auto* old=catalog.resolve({a.revision.id,1});
    check(old && old->name=="Sakura Walkup","sakura walkup archive");
    check(!assets::photo_building_sites::owns_lot(*old),"old revision retains original fitting");
    check(!building::find_direct_building(catalog,building::direct_building_key({a.revision.id,1})),"archive excluded from direct placement");

    std::string error;
    check(assets::validate(a.document,&error),error);
    check(assets::save_document(root/"projects"/"buildings"/"modern-eaves-court-villa.massetproj",a.document,&error),error);
    assets::AssetDocument decoded;
    check(assets::load_document(root/"projects"/"buildings"/"modern-eaves-court-villa.massetproj",decoded,&error),error);
    check(assets::deterministic_hash(decoded)==assets::deterministic_hash(a.document),"editable roundtrip");

    std::vector<std::byte> runtime;assets::AssetRevision revision;
    check(assets::encode_runtime(a.document,a.revision,runtime,&error),error);
    check(assets::decode_runtime(runtime,decoded,revision,&error) && revision==a.revision &&
        assets::deterministic_hash(decoded)==assets::deterministic_hash(a.document),"runtime roundtrip");

    bool selected=false;
    for(std::uint64_t seed=1;seed<1024;++seed) {
        auto p=catalog.select(assets::GrowableBuildingUse::Residential,assets::GrowableBuildingDensity::Low,1,15.0F,13.0F,seed);
        if(p && p->revision==a.revision){selected=true;check(p->scale==1,"scale 1 on full lot");}
        auto small=catalog.select(assets::GrowableBuildingUse::Residential,assets::GrowableBuildingDensity::Low,1,14.9F,13.0F,seed);
        check(!small || small->revision.id!=a.revision.id,"no undersized growth");
    }
    check(selected,"reachable by growth");

    const auto spec=*building::direct_building_spec(a);
    check(spec.width==15.0 && spec.depth==13.0 && spec.completed_photo_detached==3,"direct spec");

    graphics::RoadRenderMesh full,compact,detail;
    check(graphics::build_asset_preview_mesh(root,a.document,full,&error),error);
    graphics::AssetPreviewLimits limits;limits.compact_facade_panels=true;
    check(graphics::build_asset_preview_mesh(root,a.document,compact,&error,limits),error);
    limits.compact_facade_panels=false;limits.facade_detail_only=true;
    check(graphics::build_asset_preview_mesh(root,a.document,detail,&error,limits),error);
    check(full.indices.size()==compact.indices.size()+detail.indices.size(),"complementary LOD");
    inspect_house(full,7.501F,6.501F);
    check(ray_depth(full,{-3.8,1.9,2.1},{0,0,-1},true)>.45,"modern living pane remains open behind its four-part frame");

    // Routes: motor court (Z = 2.4 to 6.2) and entrance porch (X = 2.2 to 3.4, Z = 1.9 to 2.6)
    check(headroom(full,-2.0,.08,2.4,2.0,6.2)>=2.0,"motor court headroom");
    check(headroom(full,2.2,.44,1.9,3.4,2.6)>=2.0,"entrance porch headroom");

    std::cout<<"  Modern Eaves Villa near="<<full.vertices.size()<<" compact="<<compact.vertices.size()<<" detail="<<detail.vertices.size()<<'\n';

    for(double rotation:{0.,.37,std::numbers::pi*.5,std::numbers::pi}) {
        building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);
        const building::ParcelFootprint frame{0,0,15.0,13.0,rotation};int charges=0;
        const auto commit=[&](double quote,bool pay){return building::commit_direct_building(world,catalog,
            building::direct_building_key(a.revision),frame,0,1,1,1,quote,10000,1,
            []{return true;},[&](double){++charges;return pay;},17);};
        check(!commit(spec.base_cost+1,true).id && charges==0,"stale quote no charge");
        check(!commit(spec.base_cost,false).id && world.buildings().empty(),"payment rollback");
        const auto ref=commit(spec.base_cost,true);check(ref.id && world.validate_invariants(),"direct placement");

        std::vector<std::uint8_t> bytes;building::ParcelBuildingPersistentState saved;
        check(persistence::encode_building_state(world.capture_persistent_state(),bytes) && persistence::decode_building_state(bytes,saved),"save");
        building::ParcelBuildingSystem loaded(1);loaded.set_growable_asset_catalog(&catalog);
        check(loaded.restore_persistent_state(saved) && loaded.asset_binding(ref.id)->revision==a.revision,"restore");

        auto legacy=saved;legacy.asset_bindings.front().revision={a.revision.id,1};legacy.metrics.state_hash=0;
        check(loaded.restore_persistent_state(legacy) && loaded.asset_binding(ref.id)->revision.revision==1,"legacy binding restore");

        for(auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}) {
            graphics::RoadRenderMesh placed;graphics::GrowableBuildingMeshMetrics metrics;
            check(graphics::build_growable_building_mesh(world,catalog,root,nullptr,1,placed,&metrics,&error,{},layer),error);
            check(metrics.authored_buildings==1 && !metrics.skipped_limits,"mesh rendered");
            graphics::transform_asset_preview_mesh(placed,0,0,0,-rotation);
            inspect_house(placed,7.501F,6.501F);
            const bool far=layer==graphics::GrowableMeshLayer::FarBase;
            check(placed.vertices.size()<(far?9000U:50000U),"LOD budget");
            if(!far) {
                auto parcel=*world.find(world.find(ref)->parcel);parcel.footprint.rotation=0;
                graphics::ParcelLifeDressingContext ctx;ctx.building_mesh_present=true;ctx.photo_detached_index=3;
                ctx.building_occupancy=parcel.footprint;ctx.detail_density=1;
                check(graphics::photo_detached_lot::plan(parcel,ctx,0).size()==3,"prop plan");
                graphics::photo_detached_lot::append(placed,parcel,ctx,0,17);
                inspect_house(placed,7.501F,6.501F);
            }
            if(rotation==0.) {
                const std::string label=far?"far":layer==graphics::GrowableMeshLayer::Combined?"near":"compact";
                export_mesh(placed,output/("house-3-"+label+".mesh"));
            }
        }
    }
}

void test_yamate_tile_estate(const std::filesystem::path& root,const std::filesystem::path& output,assets::GrowableBuildingCatalog& catalog) {
    (void)output;
    std::cout<<"[Review] Testing Slot 4: Yamate Tile Gate Estate...\n";
    const auto& a=catalog.assets()[4];
    check(a.revision.id==assets::photo_house_4::id() && a.revision.revision==3 && a.document.revision==0,"slot 4 revision");
    check_revision2_archive(catalog,a,root,output,4);
    const auto* old=catalog.resolve({a.revision.id,1});
    check(old && old->name=="Riverside Flats","riverside flats archive");
    check(!assets::photo_building_sites::owns_lot(*old),"old revision retains original fitting");
    check(!building::find_direct_building(catalog,building::direct_building_key({a.revision.id,1})),"archive excluded from direct placement");

    std::string error;
    check(assets::validate(a.document,&error),error);
    check(assets::save_document(root/"projects"/"buildings"/"yamate-tile-gate-estate.massetproj",a.document,&error),error);
    assets::AssetDocument decoded;
    check(assets::load_document(root/"projects"/"buildings"/"yamate-tile-gate-estate.massetproj",decoded,&error),error);
    check(assets::deterministic_hash(decoded)==assets::deterministic_hash(a.document),"editable roundtrip");

    std::vector<std::byte> runtime;assets::AssetRevision revision;
    check(assets::encode_runtime(a.document,a.revision,runtime,&error),error);
    check(assets::decode_runtime(runtime,decoded,revision,&error) && revision==a.revision &&
        assets::deterministic_hash(decoded)==assets::deterministic_hash(a.document),"runtime roundtrip");

    bool selected=false;
    for(std::uint64_t seed=1;seed<1024;++seed) {
        auto p=catalog.select(assets::GrowableBuildingUse::Residential,assets::GrowableBuildingDensity::Low,1,14.6F,13.0F,seed);
        if(p && p->revision==a.revision){selected=true;check(p->scale==1,"scale 1 on full lot");}
        auto small=catalog.select(assets::GrowableBuildingUse::Residential,assets::GrowableBuildingDensity::Low,1,14.5F,13.0F,seed);
        check(!small || small->revision.id!=a.revision.id,"no undersized growth");
    }
    check(selected,"reachable by growth");

    const auto spec=*building::direct_building_spec(a);
    check(spec.width==14.6 && spec.depth==13.0 && spec.completed_photo_detached==4,"direct spec");

    graphics::RoadRenderMesh full,compact,detail;
    check(graphics::build_asset_preview_mesh(root,a.document,full,&error),error);
    graphics::AssetPreviewLimits limits;limits.compact_facade_panels=true;
    check(graphics::build_asset_preview_mesh(root,a.document,compact,&error,limits),error);
    limits.compact_facade_panels=false;limits.facade_detail_only=true;
    check(graphics::build_asset_preview_mesh(root,a.document,detail,&error,limits),error);
    check(full.indices.size()==compact.indices.size()+detail.indices.size(),"complementary LOD");
    inspect_house(full,7.301F,6.501F);
    check(ray_depth(full,{-2.7,5.8,1.6},{0,0,-1},true)>.65,"yamate balcony pane remains open behind its four-part frame");
    const double ridge=12-ray_depth(full,{-3.,12.,-1.8},{0,-1,0});
    const double slope=12-ray_depth(full,{-3.,12.,1.0},{0,-1,0});
    check(ridge-slope>.8,"yamate roof has real pitched production triangles");
    check(ray_depth(full,{-9.,1.,0},{1,0,0})<2.,"left retaining wall reaches the ground");
    check(ray_depth(full,{9.,1.,0},{-1,0,0})<2.,"right retaining wall reaches the ground");

    // Routes: garage driveway apron and street approach to gate steps
    check(headroom(full,2.4,.06,5.6,4.0,6.2)>=2.0,"garage driveway bay 1 headroom");
    check(headroom(full,4.9,.06,5.6,6.5,6.2)>=2.0,"garage driveway bay 2 headroom");
    check(headroom(full,-0.5,.09,6.0,0.9,6.2)>=2.0,"gate entry street approach headroom");
    for(int step=0;step<12;++step) {
        const double z=4.85-.25*step,top=.08+.16*(step+1);
        check(std::abs(.10-ray_depth(full,{.2,top+.10,z},{0,-1,0}))<.005,"gate stair has continuous supported treads");
        check(headroom(full,-.65,top,z-.10,1.05,z+.10)>=2.,"gate stair walking envelope has headroom at tread "+std::to_string(step));
    }
    check(headroom(full,2.4,.12,2.6,4.0,5.0)>=2.0,"garage interior remains hollow below the raised garden");

    std::cout<<"  Yamate Tile Estate near="<<full.vertices.size()<<" compact="<<compact.vertices.size()<<" detail="<<detail.vertices.size()<<'\n';

    for(double rotation:{0.,.37,std::numbers::pi*.5,std::numbers::pi}) {
        building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);
        const building::ParcelFootprint frame{0,0,14.6,13.0,rotation};int charges=0;
        const auto commit=[&](double quote,bool pay){return building::commit_direct_building(world,catalog,
            building::direct_building_key(a.revision),frame,0,1,1,1,quote,10000,1,
            []{return true;},[&](double){++charges;return pay;},17);};
        check(!commit(spec.base_cost+1,true).id && charges==0,"stale quote no charge");
        check(!commit(spec.base_cost,false).id && world.buildings().empty(),"payment rollback");
        const auto ref=commit(spec.base_cost,true);check(ref.id && world.validate_invariants(),"direct placement");

        std::vector<std::uint8_t> bytes;building::ParcelBuildingPersistentState saved;
        check(persistence::encode_building_state(world.capture_persistent_state(),bytes) && persistence::decode_building_state(bytes,saved),"save");
        building::ParcelBuildingSystem loaded(1);loaded.set_growable_asset_catalog(&catalog);
        check(loaded.restore_persistent_state(saved) && loaded.asset_binding(ref.id)->revision==a.revision,"restore");

        auto legacy=saved;legacy.asset_bindings.front().revision={a.revision.id,1};legacy.metrics.state_hash=0;
        check(loaded.restore_persistent_state(legacy) && loaded.asset_binding(ref.id)->revision.revision==1,"legacy binding restore");

        for(auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}) {
            graphics::RoadRenderMesh placed;graphics::GrowableBuildingMeshMetrics metrics;
            check(graphics::build_growable_building_mesh(world,catalog,root,nullptr,1,placed,&metrics,&error,{},layer),error);
            check(metrics.authored_buildings==1 && !metrics.skipped_limits,"mesh rendered");
            graphics::transform_asset_preview_mesh(placed,0,0,0,-rotation);
            inspect_house(placed,7.301F,6.501F);
            const bool far=layer==graphics::GrowableMeshLayer::FarBase;
            check(placed.vertices.size()<(far?9000U:50000U),"LOD budget");
            if(!far) {
                auto parcel=*world.find(world.find(ref)->parcel);parcel.footprint.rotation=0;
                graphics::ParcelLifeDressingContext ctx;ctx.building_mesh_present=true;ctx.photo_detached_index=4;
                ctx.building_occupancy=parcel.footprint;ctx.detail_density=1;
                check(graphics::photo_detached_lot::plan(parcel,ctx,0).size()==3,"prop plan");
                graphics::photo_detached_lot::append(placed,parcel,ctx,0,17);
                inspect_house(placed,7.301F,6.501F);
            }
            if(rotation==0.) {
                const std::string label=far?"far":layer==graphics::GrowableMeshLayer::Combined?"near":"compact";
                export_mesh(placed,output/("house-4-"+label+".mesh"));
            }
        }
    }
}
}

int main(int argc,char** argv) try {
    check(argc==2 || argc==3,"usage: metroplex_new_photo_houses_review assets_source [output]");
    const std::filesystem::path root=argv[1],output=argc==3?argv[2]:"out/new-photo-houses-review";
    std::filesystem::create_directories(output);
    assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins();
    check(catalog.size()==91,"catalog size 91");

    test_colonnade_wave_villa(root,output,catalog);
    test_ochre_louver_house(root,output,catalog);
    test_modern_eaves_villa(root,output,catalog);
    test_yamate_tile_estate(root,output,catalog);

    std::cout<<"PASS: All checks passed for Slots 2, 36, 3, and 4!\n";
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"FAIL: "<<e.what()<<'\n';
    return 1;
}

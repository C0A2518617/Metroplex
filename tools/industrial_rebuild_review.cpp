#include "engine/assets/photo_building_sites.h"
#include "tools/builtin_review_hashes.h"
#include "tools/industrial_heavy_clearance.h"
#include "tools/industrial_small_clearance.h"
#include "tools/industrial_medium_clearance.h"
#include "engine/building/direct_construction.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/industrial_smoke.h"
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
    formation.candidates.push_back({footprint,1,building::BuildingUse::Industrial});
    check(world.rebuild_dirty(std::span{&formation,1})==1 && world.parcels().size()==1,"natural parcel formation");
    building::BuildingEntity prototype;prototype.asset_id=1;prototype.land_use=building::BuildingUse::Industrial;
    prototype.floor_count=g.density==assets::GrowableBuildingDensity::High?12:g.density==assets::GrowableBuildingDensity::Medium?5:2;
    prototype.floor_area=footprint.width*footprint.depth;prototype.variation_seed=seed;
    prototype.lifecycle=building::BuildingLifecycleState::Active;
    prototype.development_level=g.density==assets::GrowableBuildingDensity::High?building::DevelopmentDensity::High:
        g.density==assets::GrowableBuildingDensity::Medium?building::DevelopmentDensity::Medium:building::DevelopmentDensity::Low;
    const auto& parcel=world.parcels().front();const auto ref=world.create_building({parcel.id,parcel.generation},prototype);
    world.set_growable_asset_catalog(&catalog);const auto* binding=world.asset_binding(ref.id);
    check(ref.id && binding && binding->revision==asset.revision && binding->scale==1 && !binding->player_placed,"natural world binds new full-size revision");
    const auto fitted=building::fitted_building_occupancy_footprint(footprint,g.footprint_width,g.footprint_depth,
        binding->scale,binding->offset_x,binding->offset_z);
    check(std::abs(fitted.width-g.footprint_width)<1e-6 && std::abs(fitted.depth-g.footprint_depth)<1e-6 &&
        binding->offset_z>0,"natural placement front-aligns the whole site without scaling");
}
void inspect_industrial(const std::filesystem::path& root,const std::filesystem::path& output,
    assets::GrowableBuildingCatalog& catalog,std::size_t ordinal,std::size_t& immutable_archives) {
    const auto slot=assets::industrial_rebuilds::indices[ordinal];
    const auto& a=catalog.assets()[slot];const auto& d=a.document;const auto& g=d.growable;
    const auto dimensions=assets::industrial_rebuilds::footprints[ordinal];
    const double width=dimensions[0],depth=dimensions[1];std::string error;
    std::cout<<"Review "<<slot<<" "<<d.name<<std::endl;
    check(a.revision.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+slot) && a.revision.revision==(slot==15?6U:slot<84?3U:2U) && d.revision==0,"stable UUID/new immutable revision");
    const auto filename=slug(d.name);
    const std::vector<unsigned> previous_revisions=slot==15?std::vector<unsigned>{2U,3U,4U,5U}:
        std::vector<unsigned>{slot<84?2U:1U};
    for(const unsigned previous_revision:previous_revisions) {
        const auto* previous=catalog.resolve({a.revision.id,previous_revision});
        assets::AssetDocument archived;
        if(previous)check(assets::save_document(output/(filename+"-runtime-revision"+
            std::to_string(previous_revision)+".massetproj"),*previous,&error),error);
        check(previous && assets::load_document(root/"projects/buildings/archive"/
            (filename+"-revision"+std::to_string(previous_revision)+".massetproj"),archived,&error) &&
            assets::deterministic_hash(archived)==assets::deterministic_hash(*previous),"immutable previous industrial revision "+std::to_string(previous_revision)+" "+error);
        check(!building::find_direct_building(catalog,building::direct_building_key({a.revision.id,previous_revision})),
            "previous industrial revision excluded from construction");
        ++immutable_archives;
        const auto previous_far=assets::photo_building_sites::distant_document(*previous);
        check(assets::deterministic_hash(previous_far)==assets::deterministic_hash(
            assets::photo_building_sites::distant_document(archived)),"frozen source retains previous distant document");
        for(const bool distant:{false,true}) {
            graphics::RoadRenderMesh geometry;
            check(graphics::build_asset_preview_mesh(root,distant?previous_far:*previous,geometry,&error),error);
            inspect(geometry,width,depth);
            check(geometry.vertices.size()<(distant?10000U:18000U),"previous industrial geometry budget");
            check(metroplex::review::industrial_small::verify(slot,geometry,&error),error);
            check(metroplex::review::industrial_medium::verify(slot,geometry,&error),error);
            check(metroplex::review::industrial_heavy::verify(slot,geometry,&error),error);
            export_mesh(geometry,output/("factory-"+std::to_string(slot)+"-revision"+
                std::to_string(previous_revision)+(distant?"-far.mesh":"-near.mesh")));
        }
    }
    check(assets::industrial_rebuilds::index(d)==static_cast<int>(slot) && assets::photo_building_sites::owns_lot(d),"complete site dispatch");
    check(assets::validate(d,&error),error);
    check(g.use==assets::GrowableBuildingUse::Industrial && assets::photo_building_sites::use(static_cast<int>(slot))==g.use,"industrial reservation use");
    auto transformed=d;transformed.transform.size=.9F;
    check(!assets::photo_building_sites::owns_lot(transformed),"edited transform cannot borrow canonical complete-site policy");
    const auto* old=catalog.resolve({a.revision.id,1});
    if(slot<84) {
        check(old && !assets::photo_building_sites::owns_lot(*old),"old binding retains old site policy");
#if defined(_MSC_VER)
        check(assets::deterministic_hash(*old)==metroplex::review::baseline_hash(slot,0),"immutable pre-change MSVC revision 1 hash");
#endif
        check(!building::find_direct_building(catalog,building::direct_building_key({a.revision.id,1})),"archive excluded from construction");
        assets::AssetDocument frozen_original;
        check(assets::load_document(root/"projects/buildings/archive"/(filename+"-revision1.massetproj"),frozen_original,&error) &&
            assets::deterministic_hash(frozen_original)==assets::deterministic_hash(*old),"frozen original industrial archive");
        ++immutable_archives;
    }
    const auto roundtrip=output/"editor-roundtrip";
    std::filesystem::create_directories(roundtrip/"archive");
    check(assets::save_document(roundtrip/(filename+".massetproj"),d,&error),error);
    if(slot<84)check(assets::save_document(roundtrip/"archive"/(filename+"-revision1.massetproj"),*old,&error),error);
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
    check(near.vertices.size()<18000 && far.vertices.size()<10000,"expanded geometry budgets");
    check(d.objects.size()<=512,"editable object budget");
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
    inspect(near,width,depth);inspect(far,width,depth);
    for(const auto* geometry:{&near,&far}) {
        check(metroplex::review::industrial_small::verify(slot,*geometry,&error),error);
        check(metroplex::review::industrial_medium::verify(slot,*geometry,&error),error);
        check(metroplex::review::industrial_heavy::verify(slot,*geometry,&error),error);
    }
    if(slot<84) {
        check(graphics::build_asset_preview_mesh(root,*old,before,&error),error);
        export_mesh(before,output/("factory-"+std::to_string(slot)+"-before.mesh"));
    }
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
        for(const unsigned previous_revision:previous_revisions) {
            auto previous=saved;previous.asset_bindings.front().revision={a.revision.id,previous_revision};previous.metrics.state_hash=0;
            check(loaded.restore_persistent_state(previous) && loaded.asset_binding(ref.id)->revision.revision==previous_revision,
                "previous industrial save restored at every rotation");
        }
        if(slot<84) {
            auto legacy=saved;legacy.asset_bindings.front().revision={a.revision.id,1};legacy.metrics.state_hash=0;
            const auto previous=*building::direct_building_spec({{a.revision.id,1},*old});
            legacy.parcels.front().footprint.width=previous.width;
            legacy.parcels.front().footprint.depth=previous.depth;
            legacy.parcels.front().area=previous.width*previous.depth;
            check(loaded.restore_persistent_state(legacy) && loaded.asset_binding(ref.id)->revision.revision==1,"old lot and revision restored");
        }
        for(const auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}) {
            graphics::RoadRenderMesh mesh;graphics::GrowableBuildingMeshMetrics metrics;
            check(graphics::build_growable_building_mesh(world,catalog,root,nullptr,1,mesh,&metrics,&error,{},layer),error);
            check(metrics.authored_buildings==1 && !metrics.skipped_limits,"placed mesh generated");
            graphics::transform_asset_preview_mesh(mesh,0,0,0,-rotation);inspect(mesh,width,depth);
            if(mesh.vertices.size()>=(layer==graphics::GrowableMeshLayer::FarBase?10000U:18000U)) std::cerr<<"placed slot="<<slot<<" rotation="<<rotation<<" layer="<<static_cast<int>(layer)<<" vertices="<<mesh.vertices.size()<<std::endl;
            check(mesh.vertices.size()<(layer==graphics::GrowableMeshLayer::FarBase?10000U:18000U),"placed geometry budget");
            if(rotation==0)export_mesh(mesh,output/("factory-"+std::to_string(slot)+"-"+
                (layer==graphics::GrowableMeshLayer::Combined?"near":layer==graphics::GrowableMeshLayer::CompactBase?"compact":"far")+".mesh"));
        }
        if(rotation==0) {
            auto operating=world;
            auto* factory=operating.find(ref);
            check(factory!=nullptr,"operating factory reference");
            factory->industrial_capacity=100;factory->industrial_occupancy=80;
            graphics::RoadRenderMesh active;graphics::GrowableBuildingMeshMetrics metrics;
            check(graphics::build_growable_building_mesh(operating,catalog,root,nullptr,1,active,&metrics,&error),error);
            const auto plumes=graphics::industrial_smoke_ranges(active.vertices,active.indices);
            check((slot==20)==!plumes.empty(),"only authored foundry exhaust emits during production");
            factory->industrial_occupancy=0;
            check(graphics::build_growable_building_mesh(operating,catalog,root,nullptr,1,active,&metrics,&error),error);
            check(graphics::industrial_smoke_ranges(active.vertices,active.indices).empty(),"idle factory stops emitting");
        }
    }
    std::ofstream metrics(output/("factory-"+std::to_string(slot)+"-metrics.txt"));
    metrics<<"name="<<d.name<<"\nslot="<<slot<<"\nrevision="<<a.revision.revision<<"\nobjects="<<d.objects.size()<<"\nmaterials="<<d.materials.size()
        <<"\nnear_vertices="<<near.vertices.size()<<"\ncompact_vertices="<<compact.vertices.size()<<"\ndetail_vertices="<<detail.vertices.size()
        <<"\nfar_vertices="<<far.vertices.size()<<"\nnear_triangles="<<near.indices.size()/3<<"\nfar_triangles="<<far.indices.size()/3
        <<"\nwidth="<<width<<"\ndepth="<<depth<<'\n';
    std::cout<<"  Near="<<near.vertices.size()<<" Compact="<<compact.vertices.size()<<" Detail="<<detail.vertices.size()<<" Far="<<far.vertices.size()<<std::endl;
}
}
int main(int argc,char** argv) try {
    check(argc==2 || argc==3,"usage: industrial_rebuild_review assets_source [output]");
    const std::filesystem::path root=argv[1],output=argc==3?argv[2]:"out/industrial-rebuild-review";
    std::filesystem::create_directories(output);
    assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins(assets::BuiltinBuildingRevisions::BeforeReferenceBatch);check(catalog.size()==94,"94 selectable assets");
    std::size_t industrial_count=0;
    for(const auto& a:catalog.assets())if(a.document.growable.use==assets::GrowableBuildingUse::Industrial)++industrial_count;
    check(industrial_count==14,"14 industrial models");
    std::size_t immutable_archives=0;
    for(std::size_t i=0;i<assets::industrial_rebuilds::indices.size();++i)inspect_industrial(root,output,catalog,i,immutable_archives);
    // Workshop revisions 1..5 (5), six other original factories' 1..2 (12),
    // and seven later factories' revision 1 (7): 24 distinct old revisions.
    constexpr std::size_t expected_archives=5U+6U*2U+7U;
    check(immutable_archives==expected_archives,"24 independently verified immutable industrial archives");
    std::cout<<"PASS: 14 industrial models, 24 immutable archives, editor/runtime/save, growth, rotated construction and LOD\n";
    return 0;
} catch(const std::exception& e) {std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}

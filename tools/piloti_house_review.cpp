#include "engine/assets/piloti_house.h"
#include "engine/building/direct_construction.h"
#include "engine/graphics/piloti_lot.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/async_parcel_dressing.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/road_activity.h"
#include "engine/graphics/residential_buildings.h"
#include "engine/persistence/building_save.h"
#include <fstream>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>
using namespace metroplex;
static void check(bool ok,const std::string& msg){if(!ok)throw std::runtime_error(msg);}
using Box=std::array<double,6>;
static bool overlap(Box a,Box b) {
    return a[0]<b[3]-1e-5 && a[3]>b[0]+1e-5 && a[1]<b[4]-1e-5 &&
        a[4]>b[1]+1e-5 && a[2]<b[5]-1e-5 && a[5]>b[2]+1e-5;
}
static void inspect(const graphics::RoadRenderMesh& mesh,bool routes=true) {
    check(!mesh.vertices.empty() && mesh.indices.size()%3==0,"drawable triangles");
    for(const auto& v:mesh.vertices) {
        for(float a:v.position)check(std::isfinite(a),"finite geometry");
        check(std::abs(v.position[0])<=3.1001 && std::abs(v.position[2])<=5.2001,"whole authored lot stays in parcel");
        check(v.position[1]>=-.40 && v.position[1]<=9.511,"height bound");
    }
    for(std::size_t i=0;i<mesh.indices.size();i+=3) {
        Box b{1e20,1e20,1e20,-1e20,-1e20,-1e20};
        for(unsigned j=0;j<3;++j) {
            check(mesh.indices[i+j]<mesh.vertices.size(),"valid index");
            const auto& v=mesh.vertices[mesh.indices[i+j]];
            for(unsigned k=0;k<3;++k){b[k]=std::min(b[k],double(v.position[k]));b[k+3]=std::max(b[k+3],double(v.position[k]));}
        }
        if(routes) {
            check(!overlap(b,{-.98,.16,-1.50,2.30,2.68,5.18}),"garage/drive route obstructed");
            check(!overlap(b,{-2.37,.16,-1.50,-1.39,2.20,5.18}),"pedestrian route obstructed");
        }
        const auto& a=mesh.vertices[mesh.indices[i]].position;
        const auto& c=mesh.vertices[mesh.indices[i+1]].position;
        const auto& d=mesh.vertices[mesh.indices[i+2]].position;
        double u[3],v[3];for(unsigned k=0;k<3;++k){u[k]=c[k]-a[k];v[k]=d[k]-a[k];}
        const double nx=u[1]*v[2]-u[2]*v[1],ny=u[2]*v[0]-u[0]*v[2],nz=u[0]*v[1]-u[1]*v[0];
        check(nx*nx+ny*ny+nz*nz>1e-16,"nondegenerate triangles");
    }
}
static void export_mesh(const graphics::RoadRenderMesh& mesh,const std::filesystem::path& path) {
    std::ofstream out(path);out.precision(9);out<<mesh.vertices.size()<<' '<<mesh.indices.size()<<'\n';
    for(const auto& v:mesh.vertices) {
        for(float x:v.position)out<<x<<' ';
        for(float x:v.color)out<<x<<' ';
        out<<v.road_profile<<' '<<v.road_flags<<' '<<v.road_coordinates[0]<<' '<<v.road_coordinates[1]<<' '<<v.asset_material<<'\n';
    }
    for(auto i:mesh.indices)out<<i<<' ';
    check(bool(out),"mesh export");
}
int main(int argc,char** argv)try {
    check(argc==2 || argc==3,"usage: piloti_house_review assets [output]");
    assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins();
    check(catalog.size()==82,"append-only catalogue count");
    const auto& house=catalog.assets()[81];
    check(house.revision.id==assets::piloti_house::id() && assets::piloti_house::owns_lot(house.document),"new independent ID");
    check(catalog.assets()[44].document.name=="Two Tone Townhouse","house44 preserved");
    std::string error;check(assets::validate(house.document,&error),error);
    std::vector<std::byte> encoded;assets::AssetDocument decoded;assets::AssetRevision revision;
    check(assets::encode_runtime(house.document,house.revision,encoded,&error),error);
    check(assets::decode_runtime(encoded,decoded,revision,&error),error);
    check(assets::deterministic_hash(decoded)==assets::deterministic_hash(house.document),"editable runtime round trip");
    const auto spec=*building::direct_building_spec(house);
    check(spec.completed_piloti && !spec.completed_townhouse && spec.width==6.2 && spec.depth==10.4 && spec.floors==2,"compact residential defaults");
    bool selectable=false;
    for(std::uint64_t seed=0;seed<1024;++seed) {
        const auto pick=catalog.select(assets::GrowableBuildingUse::Residential,assets::GrowableBuildingDensity::Low,1,6.2F,10.4F,seed);
        selectable|=pick && pick->revision.id==house.revision.id && pick->scale==1;
        const auto small=catalog.select(assets::GrowableBuildingUse::Residential,assets::GrowableBuildingDensity::Low,1,5.9F,10.4F,seed);
        check(!small || small->revision.id!=house.revision.id,"small lots cannot shrink clearances");
    }
    check(selectable,"natural selection can reach piloti");
    graphics::RoadRenderMesh full,compact,detail;
    check(graphics::build_asset_preview_mesh(argv[1],house.document,full,&error),error);
    graphics::AssetPreviewLimits limits;limits.compact_facade_panels=true;
    check(graphics::build_asset_preview_mesh(argv[1],house.document,compact,&error,limits),error);
    limits.compact_facade_panels=false;limits.facade_detail_only=true;
    check(graphics::build_asset_preview_mesh(argv[1],house.document,detail,&error,limits),error);
    inspect(full);inspect(compact);inspect(detail);
    check(full.indices.size()==compact.indices.size()+detail.indices.size(),"compact/detail complementary topology");
    check(full.vertices.size()<20000 && compact.vertices.size()<10000,"explicit body budget");
    std::cout<<"body near="<<full.vertices.size()<<" compact="<<compact.vertices.size()<<" detail="<<detail.vertices.size()<<" vertices\n";
    if(argc==3){std::filesystem::create_directories(argv[2]);check(assets::save_document(std::filesystem::path(argv[2])/"charcoal-piloti-house.massetproj",house.document,&error),error);}
    for(double rotation:{0.,.37,std::numbers::pi*.5,std::numbers::pi}) {
        building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);
        const building::ParcelFootprint parcel{0,0,spec.width,spec.depth,rotation};
        int charges=0;
        const auto commit=[&] {return building::commit_direct_building(world,catalog,building::direct_building_key(house.revision),
            parcel,0,1,1,1,spec.base_cost,1000,1,[]{return true;},[&](double){++charges;return true;});};
        const auto ref=commit();check(ref.id && charges==1 && world.validate_invariants(),"compact direct placement");
        check(!commit().id && charges==1,"overlap rejected without charge");
        const auto entity=*world.find(ref);const auto lot=*world.find(entity.parcel);
        const auto binding=*world.asset_binding(ref.id);
        check(binding.scale==1 && binding.offset_x==0 && binding.offset_z==0 && entity.variation_seed==81,"real-size saved binding");
        std::vector<std::uint8_t> bytes;building::ParcelBuildingPersistentState restored;
        check(persistence::encode_building_state(world.capture_persistent_state(),bytes) && persistence::decode_building_state(bytes,restored),"save encode/decode");
        building::ParcelBuildingSystem loaded(1);loaded.set_growable_asset_catalog(&catalog);
        check(loaded.restore_persistent_state(restored) && loaded.validate_invariants(),"compact save restore");
        auto forged=restored;forged.asset_bindings.front().player_placed=false;forged.metrics.state_hash=0;
        check(!loaded.restore_persistent_state(forged),"compact exception requires paid binding");
        check(loaded.demolish(ref) && loaded.restore_persistent_state(loaded.capture_persistent_state()),"demolition remnant reload");
        graphics::ParcelLifeDressingContext ctx;ctx.piloti_frontage=true;ctx.building_occupancy=parcel;
        ctx.piloti_house_height=0;ctx.sample_ground_height=[](double,double){return 0.F;};
        ctx.ground_boundary=graphics::parcel_ground::corners(parcel);
        for(float density:{1.F,.5F})for(std::uint64_t seed=0;seed<12;++seed) {
            ctx.detail_density=density;graphics::RoadRenderMesh a,b;
            auto household=entity;household.variation_seed=seed;
            const auto stats=graphics::append_parcel_life_dressing(a,lot,household,seed,{},0,ctx);
            const auto repeat=graphics::append_parcel_life_dressing(b,lot,household,seed,{},0,ctx);
            check(stats.props>0 && a.indices==b.indices && a.vertices.size()==b.vertices.size() && stats.props==repeat.props,"deterministic shared props");
            check(a.vertices.size()<6000 && a.indices.size()<30000,"explicit household budget");
            graphics::transform_asset_preview_mesh(a,0,0,0,-rotation);inspect(a);
        }
        ctx.detail_density=1;
        graphics::RoadRenderMesh none;ctx.surface_only=true;
        check(graphics::append_parcel_life_dressing(none,lot,entity,81,{},0,ctx).props==0 && none.vertices.empty(),"far household suppression");ctx.surface_only=false;
        ctx.piloti_house_height.reset();check(graphics::piloti_lot::append(none,lot,ctx,0,81)==0,"missing host support rejected");ctx.piloti_house_height=0;
        ctx.sample_ground_height=[](double x,double){return float(x*.05);};check(graphics::piloti_lot::append(none,lot,ctx,0,81)==0,"sloping property rejects rigid props");
        ctx.sample_ground_height=[](double,double){return 0.F;};
        ctx.ground_boundary={{-1,-1},{1,-1},{1,1},{-1,1}};check(graphics::piloti_lot::append(none,lot,ctx,0,81)==0,"clipped property rejected");
        ctx.ground_boundary=graphics::parcel_ground::corners(parcel);
        graphics::ParcelLifeDressingBudget zero;zero.max_vertices=0;
        check(graphics::append_parcel_life_dressing(none,lot,entity,81,zero,0,ctx).props==0 && none.vertices.empty(),"atomic budget rejection");
        if(rotation==0) {
            graphics::ParcelLifeDressingCache cache;cache.begin_update();
            const auto& first=cache.get(lot,entity,81,{},0,ctx,1);
            check(!first.mesh.vertices.empty(),"cached piloti props");
            const float first_y=first.mesh.vertices.front().position[1];
            (void)cache.get(lot,entity,81,{},0,ctx,1);
            check(cache.reused()==1,"unchanged piloti cache reused");
            auto raised=ctx;raised.piloti_house_height=2;
            raised.sample_ground_height=[](double,double){return 2.F;};
            const auto& higher=cache.get(lot,entity,81,{},0,raised,1);
            check(cache.rebuilt()==2 && std::abs(higher.mesh.vertices.front().position[1]-first_y-2)<1e-5,
                "host height invalidates piloti cache independently of ground_y");
            terrain::TerrainConfig config;config.fixture=terrain::TerrainFixture::Flat;config.water_level=-10;
            terrain::TerrainHeightfield terrain(config);
            graphics::parcel_ground::Plan plan;plan.prepare(world.parcels());
            const std::array ids{ref.id};
            const auto tile=graphics::build_parcel_dressing_tile(world,catalog,terrain,plan,ids,{}, {},{0,0});
            graphics::RoadRenderMesh direct;
            auto production_ctx=ctx;
            production_ctx.building_occupancy=building::fitted_building_occupancy_footprint(lot.footprint,
                house.document.growable.footprint_width,house.document.growable.footprint_depth,1,0,0);
            const auto& f=*production_ctx.building_occupancy;
            production_ctx.piloti_house_height=graphics::sample_building_grounding(&terrain,
                f.center_x,f.center_z,f.rotation,f.width,f.depth).placement_height;
            (void)graphics::append_parcel_life_dressing(direct,lot,entity,81,{},0,production_ctx);
            check(tile.mesh.indices==direct.indices && tile.mesh.vertices.size()==direct.vertices.size(),
                "production worker context uses piloti planner");
            for(std::size_t i=0;i<direct.vertices.size();++i) {
                check(std::equal(std::begin(direct.vertices[i].position),std::end(direct.vertices[i].position),
                    std::begin(tile.mesh.vertices[i].position)),"worker/synchronous placement parity");
            }
        }
        for(auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}) {
            graphics::RoadRenderMesh placed;graphics::GrowableBuildingMeshMetrics metrics;
            check(graphics::build_growable_building_mesh(world,catalog,argv[1],nullptr,1,placed,&metrics,&error,{},layer),error);
            check(metrics.authored_buildings==1 && metrics.skipped_limits==0,"actual production placement");
            graphics::transform_asset_preview_mesh(placed,0,0,0,-rotation);
            inspect(placed);
            if(layer==graphics::GrowableMeshLayer::FarBase)
                check(placed.vertices.size()<1000,"piloti far silhouette budget");
            const bool near=layer==graphics::GrowableMeshLayer::Combined;
            if(near) {
                placed.structural_values.resize(placed.vertices.size(),0);
                auto local_ctx=ctx;local_ctx.building_occupancy=building::ParcelFootprint{0,0,6.2,10.4,0};
                auto local_lot=lot;local_lot.footprint=*local_ctx.building_occupancy;
                local_ctx.ground_boundary=graphics::parcel_ground::corners(local_lot.footprint);
                graphics::piloti_lot::append(placed,local_lot,local_ctx,0,81);inspect(placed);
            }
            if(rotation==0) {
                const std::string name=near?"near":layer==graphics::GrowableMeshLayer::CompactBase?"compact":"far";
                std::cout<<"production "<<name<<" vertices="<<placed.vertices.size()<<" triangles="<<placed.indices.size()/3<<'\n';
                if(argc==3) {
                    export_mesh(placed,std::filesystem::path(argv[2])/("piloti-"+name+".mesh"));
                    if(near) {
                        // Existing production tall van, review scale evidence
                        // only. No runtime parking or curb access is invented.
                        auto van=graphics::build_parked_road_vehicle_visual(4,.65,1.1,.13,std::numbers::pi*.5);
                        for(const auto& v:van.vertices)check(v.position[0]>=-.98 && v.position[0]<=2.30 && v.position[1]<=2.68 && v.position[2]>=-1.50 && v.position[2]<=4.05,"actual tall van fits reserved clear bay");
                        const auto base=static_cast<std::uint32_t>(placed.vertices.size());
                        placed.vertices.insert(placed.vertices.end(),van.vertices.begin(),van.vertices.end());
                        for(auto i:van.indices)placed.indices.push_back(base+i);
                        export_mesh(placed,std::filesystem::path(argv[2])/"piloti-with-van.mesh");
                    }
                }
            }
        }
    }
    std::cout<<"PASS: catalogue, editable roundtrip, real-size selection, routes/clearance, bounds, compact save, rotations, support/clipping, shared props, LOD and budgets\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}

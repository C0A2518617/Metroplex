#include "engine/graphics/townhouse_lot.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/road_activity.h"
#include "engine/terrain/terrain_heightfield.h"
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace metroplex;
static void check(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
static void export_mesh(const graphics::RoadRenderMesh& mesh,const std::filesystem::path& file) {
    std::ofstream out(file);out<<mesh.vertices.size()<<' '<<mesh.indices.size()<<'\n';
    for(const auto& v:mesh.vertices) {for(float x:v.position)out<<x<<' ';for(float x:v.color)out<<x<<' ';
        out<<v.road_profile<<' '<<v.road_flags<<' '<<v.road_coordinates[0]<<' '<<v.road_coordinates[1]<<' '<<v.asset_material<<'\n';}
    for(auto i:mesh.indices)out<<i<<' ';
    check(bool(out),"export");
}
int main(int argc,char** argv)try {
    check(argc>=2,"usage: townhouse_lot_review assets [output]");
    assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins();
    const auto builtins=assets::make_builtin_growable_buildings();const auto& house=builtins.at(44);
    const bool changed=graphics::owns_townhouse_lot(house.document);
    const auto car=graphics::road_vehicle_visual_footprint(0);
    std::cout<<"Actual production kei envelope including mirrors/bumpers: "<<car[0]<<" x "<<car[1]<<" m\n";
    check(car[0]+.60<=2.7 && car[1]+.70<=5.4,"production car plus access clearance fits the fixed bay");
    if(argc>2)std::filesystem::create_directories(argv[2]);
    for(double width:{4.6,11.2})for(double rotation:{0.,1.5707963267948966,3.141592653589793,.37}) {
        building::ParcelBuildingConfig config;config.minimum_area=20;config.minimum_frontage=4;
        building::ParcelBuildingSystem base(1,config);building::ParcelFormationInput formation;
        formation.use_explicit_candidates=true;
        formation.candidates.push_back({{0,0,width,9.4,rotation},1U,building::BuildingUse::Residential});
        check(base.rebuild_dirty(std::span{&formation,1U})==1 && base.parcels().size()==1,"parcel fixture");
        building::BuildingEntity entity;entity.asset_id=1;entity.floor_count=2;entity.floor_area=55;
        entity.land_use=building::BuildingUse::Residential;entity.lifecycle=building::BuildingLifecycleState::Active;entity.variation_seed=44;
        const auto parcel=base.parcels().front();auto id=base.create_building({parcel.id,parcel.generation},entity);
        check(id.id!=0,"building fixture");
        auto saved=base.capture_persistent_state();saved.asset_bindings={{id.id,house.revision,1.F,0.F,1.F}};saved.metrics.state_hash=0;
        building::ParcelBuildingSystem system(0);std::string error;
        check(system.restore_persistent_state(saved,&error),error.c_str());
        graphics::ParcelLifeDressingContext ctx;ctx.townhouse_frontage=changed;ctx.townhouse_vehicle_access=true;
        ctx.building_occupancy=building::fitted_building_occupancy_footprint(parcel.footprint,4.6,7.4,1,0,1);
        ctx.ground_boundary=graphics::parcel_ground::corners(parcel.footprint);ctx.entrance_local=std::array<float,2>{-1.092F,4.59F};
        if(changed) {
            auto plan=graphics::plan_townhouse_lot(parcel,ctx);
            check(plan.approach.has_value(),"continuous road approach");
            check(plan.parking.has_value()==(width>10),"only roomy lot has car bay");
            if(plan.parking) {
                auto b=*plan.parking;check(b.x1-b.x0>=2.699 && b.z1-b.z0>=5.399,"real car envelope");
                check(b.x0>2.3+.29 && b.x0>plan.approach->x1,"setback and separate pedestrian access");
            }
            auto closed=ctx;closed.townhouse_vehicle_access=false;
            check(!graphics::plan_townhouse_lot(parcel,closed).parking,"no bay behind unverified curb");
            auto clipped=ctx;clipped.ground_boundary=graphics::parcel_ground::corners(*ctx.building_occupancy);
            check(!graphics::plan_townhouse_lot(parcel,clipped).parking,"clipped road/neighbor excludes bay");
            auto steep=ctx;steep.sample_ground_height=[](double x,double z){return static_cast<float>(x+z);};
            check(!graphics::plan_townhouse_lot(parcel,steep).parking,"steep site excludes fixed bay");
            auto missing=ctx;missing.building_mesh_present=false;check(!graphics::plan_townhouse_lot(parcel,missing).parking,"no detached parking without house");
            graphics::RoadRenderMesh first_lot;
            for(unsigned seed=0;seed<128;++seed) {
                graphics::RoadRenderMesh lot;auto e=entity;e.variation_seed=seed;
                auto metrics=graphics::append_parcel_life_dressing(lot,parcel,e,seed,{},0,ctx);
                check(metrics.vertices==(width>10?40U:8U),"deterministic bounded lot cost");
                if(seed==0)first_lot=lot;
                else {
                    check(lot.indices==first_lot.indices,"stable seeded topology");
                    for(std::size_t i=0;i<lot.vertices.size();++i)
                        check(std::equal(std::begin(lot.vertices[i].position),std::end(lot.vertices[i].position),std::begin(first_lot.vertices[i].position)),"stable seeded placement");
                }
                for(const auto& v:lot.vertices)check(graphics::parcel_ground::contains(ctx.ground_boundary,{v.position[0],v.position[2]}),"rotated lot stays in actual boundary");
            }
            auto far=ctx;far.surface_only=true;graphics::RoadRenderMesh lot;
            (void)graphics::append_parcel_life_dressing(lot,parcel,entity,44,{},0,far);
            check(lot.vertices.size()==(width>10?24U:8U),"surface LOD keeps road and parking access");
        }
        graphics::RoadRenderMesh mesh;
        check(graphics::build_growable_building_mesh(system,catalog,argv[1],nullptr,0,mesh,nullptr,&error,{true,0,0,10000}),error.c_str());
        auto metrics=graphics::append_parcel_life_dressing(mesh,parcel,entity,44,{},0,ctx);(void)metrics;
        const auto after=system.capture_persistent_state();check(after.asset_bindings[0].revision==saved.asset_bindings[0].revision && after.asset_bindings[0].offset_z==1.F,"render preserves saved placement");
        if(rotation==0) {
            std::cout<<(width>10?"roomy":"narrow")<<" vertices="<<mesh.vertices.size()<<" triangles="<<mesh.indices.size()/3<<'\n';
            if(argc>2) {
                transport::RoadNetworkSource roads;
                check(roads.add_node({1,{-20,7.95},{}})&&roads.add_node({2,{20,7.95},{}}),"road nodes");
                transport::RoadSourceSegment segment;segment.id=1;segment.from_node=1;segment.to_node=2;segment.profile=transport::RoadProfile::Local;
                check(roads.add_segment(segment),"road segment");
                std::vector<graphics::RoadDrivewayAccess> accesses;
                if(changed && width>10)accesses.push_back({1,{3.95,4.7},2.7});
                terrain::TerrainConfig flat;flat.fixture=terrain::TerrainFixture::Flat;terrain::TerrainHeightfield terrain(flat);
                if(!accesses.empty()) {
                    const auto obstacles=graphics::query_road_pedestrian_obstacles(roads,*roads.find_segment(1),&terrain,{},accesses);
                    check(obstacles.complete && !obstacles.driveway_ramps.empty(),"production road accepts actual curb opening");
                }
                const auto road=graphics::build_road_segment_mesh(roads,*roads.find_segment(1),nullptr,nullptr,nullptr,graphics::CorridorRenderLod::Near,nullptr,accesses);
                const auto base_index=static_cast<std::uint32_t>(mesh.vertices.size());
                mesh.vertices.insert(mesh.vertices.end(),road.vertices.begin(),road.vertices.end());
                for(auto i:road.indices)mesh.indices.push_back(base_index+i);
                export_mesh(mesh,std::filesystem::path(argv[2])/(std::string("townhouse-")+(width>10?"roomy":"narrow")+".mesh"));
            }
        }
    }
    std::cout<<(changed?"PASS: ":"BASELINE export (new lot assertions disabled): ")<<"production placement/road edge, rotations, seeded determinism, original/clipped bounds, car envelope, slope rejection, save placement, surface LOD\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}

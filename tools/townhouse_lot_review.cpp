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
    const bool baseline=argc>3 && std::string(argv[3])=="baseline";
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
        graphics::parcel_ground::Plan ground_plan;
        const double c=std::cos(rotation),sn=std::sin(rotation);
        const auto world=[&](double x,double z){return graphics::parcel_ground::Point{x*c-z*sn,x*sn+z*c};};
        ground_plan.corridors.push_back({world(-20,7.95),world(20,7.95),3.25});
        ground_plan.prepare(base.parcels());
        ctx.ground_boundary=ground_plan.property(parcel,base.parcels(),3.0);ctx.entrance_local=std::array<float,2>{-1.092F,4.59F};
        if(changed && !baseline) {
            auto plan=graphics::plan_townhouse_lot(parcel,ctx);
            check(plan.approach.has_value(),"continuous road approach");
            check(std::abs(plan.approach->z1-3.665)<.00001,"approach ends at production 35 mm road separation");
            check(plan.shed.has_value()==(width>10),"shed only where door apron and independent walking aisle fit");
            check(!plan.boundaries.empty(),"side/rear boundary present");
            if(plan.shed) {
                check(plan.shed_access.has_value(),"shed door apron");
                check(plan.shed_access->z1-plan.shed_access->z0>=.949,"shed door clearance");
                check(!graphics::townhouse_overlap(*plan.shed,*plan.parking,.1),"shed away from car bay");
                check(!graphics::townhouse_overlap(*plan.shed_access,*plan.parking,.1),"shed approach away from bay");
            }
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
            for(unsigned seed=0;seed<128;++seed) {
                graphics::RoadRenderMesh lot;auto e=entity;e.variation_seed=seed;
                auto metrics=graphics::append_parcel_life_dressing(lot,parcel,e,seed,{},0,ctx);
                check(metrics.vertices>8 && metrics.vertices<=1800,"bounded furnished lot cost");
                graphics::RoadRenderMesh repeated;
                (void)graphics::append_parcel_life_dressing(repeated,parcel,e,seed,{},0,ctx);
                check(repeated.indices==lot.indices && repeated.vertices.size()==lot.vertices.size(),"same saved seed topology");
                for(std::size_t i=0;i<lot.vertices.size();++i) {
                    check(std::equal(std::begin(lot.vertices[i].position),std::end(lot.vertices[i].position),std::begin(repeated.vertices[i].position)),"same saved seed positions");
                    check(std::equal(std::begin(lot.vertices[i].color),std::end(lot.vertices[i].color),std::begin(repeated.vertices[i].color)),"same saved seed colors");
                }
                for(const auto& v:lot.vertices)check(graphics::parcel_ground::contains(ctx.ground_boundary,{v.position[0],v.position[2]}),"rotated lot stays in actual boundary");
            }
            auto far=ctx;far.surface_only=true;graphics::RoadRenderMesh lot;
            (void)graphics::append_parcel_life_dressing(lot,parcel,entity,44,{},0,far);
            check(lot.vertices.size()>8 && lot.vertices.size()<=400,"surface LOD retains ground, boundary foundations and shed silhouette");
        }
        graphics::RoadRenderMesh mesh;
        check(graphics::build_growable_building_mesh(system,catalog,argv[1],nullptr,0,mesh,nullptr,&error,{true,0,0,10000}),error.c_str());
        auto metrics=graphics::append_parcel_life_dressing(mesh,parcel,entity,44,{},0,ctx);(void)metrics;
        const auto after=system.capture_persistent_state();check(after.asset_bindings[0].revision==saved.asset_bindings[0].revision && after.asset_bindings[0].offset_z==1.F,"render preserves saved placement");
        if(rotation==0) {
            std::cout<<"Lot only: "<<metrics.vertices<<" vertices / "<<metrics.indices/3<<" triangles / "<<metrics.props<<" parts\n";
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
    if(changed && !baseline) {
        std::size_t scenarios=0;
        for(double width:{4.6,7.8,11.2,14.})for(double depth:{7.4,9.4,13.})
        for(double rotation:{0.,.37,1.5707963267948966,3.141592653589793,4.1})
        for(double scale:{.75,1.,1.25}) {
            if(width<4.6*scale || depth<7.4*scale)continue;
            const double c=std::cos(rotation),sn=std::sin(rotation);
            const auto world=[&](double x,double z){return graphics::parcel_ground::Point{50+x*c-z*sn,-40+x*sn+z*c};};
            building::ParcelRecord parcel;parcel.id=1;parcel.footprint={50,-40,width,depth,rotation};
            auto neighbor=parcel;neighbor.id=2;auto pos=world(width*.5+2.3,0);neighbor.footprint.center_x=pos[0];neighbor.footprint.center_z=pos[1];neighbor.footprint.width=4.6;
            std::array neighbors{parcel,neighbor};
            graphics::parcel_ground::Plan ground;ground.corridors.push_back({world(-40,depth*.5+3.25),world(40,depth*.5+3.25),3.25});ground.prepare(neighbors);
            graphics::ParcelLifeDressingContext ctx;ctx.townhouse_frontage=true;ctx.townhouse_vehicle_access=true;
            ctx.ground_boundary=ground.property(parcel,neighbors,3.0);
            ctx.building_occupancy=building::fitted_building_occupancy_footprint(parcel.footprint,4.6,7.4,scale,0,(depth-7.4*scale)*.5);
            auto plan=graphics::plan_townhouse_lot(parcel,ctx);
            check(plan.approach.has_value(),"production property matrix keeps entrance");
            check(std::abs(plan.approach->z1-(3.7*scale-.035))<.00001,"matrix road seam is retained");
            for(const auto& boundary:plan.boundaries) {
                check(!graphics::townhouse_overlap(boundary.area,*plan.approach),"perimeter leaves entrance open");
                if(plan.parking)check(!graphics::townhouse_overlap(boundary.area,*plan.parking),"perimeter leaves car access open");
                if(plan.shed)check(!graphics::townhouse_overlap(boundary.area,*plan.shed),"shed avoids perimeter");
            }
            if(plan.shed) {
                check(plan.shed_access.has_value(),"shed door clearance is reserved");
                if(plan.parking)check(!graphics::townhouse_overlap(*plan.shed_access,*plan.parking),"shed door does not open into parking");
            }
            graphics::RoadRenderMesh mesh;graphics::append_townhouse_lot(mesh,parcel,ctx,0,44);
            check(mesh.vertices.size()<=1800,"matrix lot geometry budget");
            const auto original=graphics::parcel_ground::corners(parcel.footprint);
            for(const auto& v:mesh.vertices) {
                check(graphics::parcel_ground::contains(original,{v.position[0],v.position[2]}),"matrix stays inside original parcel");
                check(graphics::parcel_ground::contains(ctx.ground_boundary,{v.position[0],v.position[2]}),"matrix stays inside production clipped property");
            }
            auto cut=ctx;cut.ground_boundary=graphics::parcel_ground::clip(cut.ground_boundary,{ -sn,c },graphics::parcel_ground::dot(world(0,depth*.5-.20),{-sn,c}));
            check(!graphics::plan_townhouse_lot(parcel,cut).approach,"genuine road encroachment is not relaxed");
            ++scenarios;
        }
        std::cout<<"Production ground-plan matrix: "<<scenarios<<" lot/scale/rotation/neighbor scenarios passed\n";
    }
    std::cout<<(changed?"PASS: ":"BASELINE export (new lot assertions disabled): ")<<"production placement/road edge, rotations, seeded determinism, original/clipped bounds, car envelope, slope rejection, save placement, surface LOD\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}

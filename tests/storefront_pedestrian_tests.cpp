#include "engine/graphics/road_render.h"
#include "engine/graphics/storefront_pedestrians.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/residential_buildings.h"
#include "engine/building/direct_construction.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/terrain_edit.h"
#include "engine/transport/road_corridor.h"
#include "shaders/retail_operations.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numbers>
#include <set>
#include <stdexcept>
#include "station_geometry_probe.h"
using namespace metroplex;
using Point=rail::StationPedestrianPoint;
void check(bool value,const std::string& message){if(!value)throw std::runtime_error(message);}
terrain::TerrainConfig flat(){terrain::TerrainConfig c;c.fixture=terrain::TerrainFixture::Flat;c.amplitude=0;c.water_level=-100;return c;}
const assets::GrowableBuildingCatalog& shared_catalog() {
    static const auto instance = [] {
        assets::GrowableBuildingCatalog c;
        c.reset_to_builtins(assets::BuiltinBuildingRevisions::Current, assets::GeneratedBuildingMode::Off);
        return c;
    }();
    return instance;
}
struct Fixture {
    const assets::GrowableBuildingCatalog& catalog{shared_catalog()};
    building::ParcelBuildingSystem buildings{1};
    terrain::TerrainHeightfield terrain{flat()};
    transport::RoadNetworkSource roads;
    graphics::StorefrontPedestrians runtime;
    building::BuildingReference ref;
    double angle;
    Fixture(unsigned slot,double yaw=0,double elevation=0,double road_phase=0):angle(yaw) {
        buildings.set_growable_asset_catalog(&catalog);
        const auto& a=catalog.assets()[slot];const auto spec=*building::direct_building_spec(a);
        ref=buildings.create_direct_building(0,1,{0,0,spec.width,spec.depth,yaw},1,a.revision,spec.base_cost,1);
        check(ref.id!=0,"place store");
        auto route=graphics::storefront_route(catalog,a.revision,a.document);
        check(route.has_value(),"local route rejected for slot "+std::to_string(slot));
        const auto width=transport::road_corridor_type(transport::RoadProfile::Local).total_width;
        const double z=route->port.position.z+width*.5;
        const auto a1=rail::station_pedestrian_world_point({-60+road_phase,0,z},{0,0,0,yaw});
        const auto b1=rail::station_pedestrian_world_point({60+road_phase,0,z},{0,0,0,yaw});
        check(roads.add_node({1,{a1.x,a1.z},{}})&&roads.add_node({2,{b1.x,b1.z},{}}),"road nodes");
        transport::RoadSourceSegment s;s.id=1;s.from_node=1;s.to_node=2;s.profile=transport::RoadProfile::Local;
        s.elevation_mode=transport::RoadElevationMode::Fixed;s.fixed_elevation=s.fixed_elevation_end=elevation;
        check(roads.add_segment(s),"road segment");
        sync();
    }
    void sync(std::uint64_t revision=0,double x=0,bool visible=true,std::span<const building::ParcelFootprint> obstacles={}) {
        runtime.synchronize(buildings,catalog,roads,terrain,x,0,visible,revision,{},obstacles);
    }
};
void export_mesh(const graphics::RoadRenderMesh& m,const std::filesystem::path& path) {
    std::ofstream f(path);f.precision(9);f<<"{\"vertices\":[";
    for(std::size_t i=0;i<m.vertices.size();++i){if(i)f<<',';const auto& v=m.vertices[i];f<<'['<<v.position[0]<<','<<v.position[1]<<','<<v.position[2]<<','<<v.color[0]<<','<<v.color[1]<<','<<v.color[2]<<','<<v.road_profile<<','<<v.asset_material<<']';}
    f<<"],\"indices\":[";for(std::size_t i=0;i<m.indices.size();++i){if(i)f<<',';f<<m.indices[i];}f<<"]}";
}
// Clip every real triangle against a continuous swept gait prism in segment
// coordinates. This is not a node-only or obstacle-metadata test.
void mesh_clearance(const graphics::RoadRenderMesh& raw,const graphics::StorefrontVisit& visit,float hour) {
    using Triangle=station_geometry_test::Triangle;
    std::vector<Triangle> triangles;
    for(std::size_t i=0;i<raw.indices.size();i+=3) {
        const auto& first=raw.vertices[raw.indices[i]];
        if(graphics::retail_profile(first.road_profile,first.asset_material) &&
            !graphics::retail_role_visible(graphics::retail_role(first.road_profile),
                graphics::retail_state(graphics::retail_schedule_index(first.road_profile),hour)))continue;
        Triangle t;
        for(unsigned j=0;j<3;++j){const auto& v=raw.vertices[raw.indices[i+j]];t.p[j]={v.position[0],v.position[1],v.position[2]};t.bounds.add(t.p[j]);}
        triangles.push_back(t);
    }
    for(std::size_t edge=1;edge<visit.path.size();++edge) {
        const auto a=visit.path[edge-1].position,b=visit.path[edge].position;
        const double length=std::hypot(b.x-a.x,b.z-a.z);if(length<.001)continue;
        const double c=(b.x-a.x)/length,s=(b.z-a.z)/length;
        bool step=false;
        for(std::size_t i=1;i<visit.path.size();++i) {
            const auto p=visit.path[i-1].position,q=visit.path[i].position;
            if(std::abs(p.y-q.y)>.02 && std::min({std::hypot(a.x-p.x,a.z-p.z),std::hypot(a.x-q.x,a.z-q.z),
                std::hypot(b.x-p.x,b.z-p.z),std::hypot(b.x-q.x,b.z-q.z)})<.60)step=true;
        }
        const station_geometry_test::Box sweep{{-.525,std::max(a.y,b.y)+(step?.23:.045),-.347},
            {length+.525,std::max(a.y,b.y)+1.858,.347}};
        for(const auto& t:triangles) {
            Triangle local;
            for(unsigned j=0;j<3;++j){const auto p=t.p[j];local.p[j]={(p[0]-a.x)*c+(p[2]-a.z)*s,p[1],-(p[0]-a.x)*s+(p[2]-a.z)*c};local.bounds.add(local.p[j]);}
            check(!local.intersects(sweep),"actual mesh swept gait collision edge="+std::to_string(edge)+
                " at "+std::to_string(t.bounds.low[0])+","+std::to_string(t.bounds.low[1])+","+std::to_string(t.bounds.low[2]));
        }
        const unsigned steps=std::max(1U,static_cast<unsigned>(std::ceil(length/.1)));
        for(unsigned j=0;j<=steps;++j)for(double offset:{-.22,0.,.22}) {
            const double fraction=double(j)/steps;
            const double x=std::lerp(a.x,b.x,fraction)-s*offset,z=std::lerp(a.z,b.z,fraction)+c*offset,y=std::lerp(a.y,b.y,fraction);
            double support=-1.e9;
            for(const auto& t:triangles)support=std::max(support,t.surface(x,z,y+.10));
            check(std::abs(support-y)<.12,"route lacks actual floor support edge="+std::to_string(edge));
        }
    }
}
void feet_at_curb(unsigned slot,const std::filesystem::path& root) {
    Fixture f(slot);graphics::RoadRenderMesh mesh;std::string error;
    check(graphics::build_growable_building_mesh(f.buildings,f.catalog,root,&f.terrain,1,mesh,nullptr,&error),error);
    // Remove closed-only geometry for the actual trading state.
    std::vector<std::uint32_t> visible;
    for(std::size_t i=0;i<mesh.indices.size();i+=3){const auto& v=mesh.vertices[mesh.indices[i]];
        if(graphics::retail_profile(v.road_profile,v.asset_material)&&!graphics::retail_role_visible(graphics::retail_role(v.road_profile),1))continue;
        visible.insert(visible.end(),mesh.indices.begin()+static_cast<std::ptrdiff_t>(i),mesh.indices.begin()+static_cast<std::ptrdiff_t>(i+3));}
    mesh.indices=std::move(visible);
    const auto road=graphics::build_road_segment_mesh(f.roads,f.roads.segments().front(),nullptr,&f.terrain);
    const auto base=static_cast<std::uint32_t>(mesh.vertices.size());mesh.vertices.insert(mesh.vertices.end(),road.vertices.begin(),road.vertices.end());
    for(auto i:road.indices)mesh.indices.push_back(base+i);
    mesh.structural_values.assign(mesh.vertices.size(),graphics::rail_station_visual_code);
    rail::RailStation origin;origin.elevation=0;
    station_geometry_test::MeshProbe probe(mesh,origin,0);
    std::size_t samples=0;
    for(int tick=0;tick<700;++tick) {
        f.runtime.tick(tick<350?12.F:(slot==8?20.F:22.5F));
        const auto poses=f.runtime.poses();if(poses.empty())continue;
        graphics::RoadRenderMesh actor;(void)graphics::append_station_pedestrian_visuals(actor,poses);
        for(const auto& v:actor.vertices)if(v.position[1]<poses.front().position.y+.30) {
            const double floor=probe.floor(v.position[0],v.position[2],poses.front().position.y+.25);
            check(floor>-1.e8,"actual boot lacks nearby supporting geometry");
            check(v.position[1]>=floor-.02,"actual boot penetrates curb/floor at tick="+std::to_string(tick));++samples;
        }
    }
    check(samples>1000,"insufficient actual boot samples");
    std::cout<<"actual boot/floor samples slot="<<slot<<" count="<<samples<<"\n";
}
void bounded_runtime_tests() {
    Fixture f(8),other(8);
    for(int i=0;i<900;++i){f.runtime.tick(12);other.runtime.tick(12);check(f.runtime.poses()==other.runtime.poses(),"deterministic pose mismatch");}
    f.buildings.find(f.buildings.find(f.ref)->parcel)->footprint.width+=2.;
    check(f.buildings.set_asset_placement(f.ref.id,.10F,0),"placement offset");f.sync();
    check(std::abs(f.runtime.visits().front().transform.x-.1)<1.e-6,"placement did not transform route");
    for(int i=0;i<500;++i)f.runtime.tick(12);
    f.runtime.apply_opening_state(23.F);check(!f.runtime.has_active_guests(),"paused closed-hour change retains guests");
    const auto builds=f.runtime.statistics().route_builds;
    for(int i=0;i<10;++i)f.sync();
    check(f.runtime.statistics().route_builds==builds,"mutable unchanged geometry rebuilt routes");
    const std::array<building::ParcelFootprint,1> block{{{0,1.8,2,.1,0}}};
    f.sync(1,0,true,block);check(f.runtime.statistics().connected==0,"interior world obstacle ignored");
    f.sync(2);check(f.runtime.statistics().connected==1,"removed obstacle did not invalidate");
    // Elevation and arbitrary placement use the same physical discovery code.
    const auto local=*graphics::storefront_route(f.catalog,f.catalog.assets()[8].revision,f.catalog.assets()[8].document);
    const rail::StationPedestrianTransform transform{80,-40,5,.63};
    transport::RoadNetworkSource elevated;
    const double road_z=local.port.position.z+transport::road_corridor_type(transport::RoadProfile::Local).total_width*.5;
    const auto a=rail::station_pedestrian_world_point({-60,0,road_z},transform),b=rail::station_pedestrian_world_point({60,0,road_z},transform);
    check(elevated.add_node({1,{a.x,a.z},{}})&&elevated.add_node({2,{b.x,b.z},{}}),"elevated road nodes");
    transport::RoadSourceSegment road;road.id=1;road.from_node=1;road.to_node=2;road.elevation_mode=transport::RoadElevationMode::Fixed;
    road.fixed_elevation=road.fixed_elevation_end=5;check(elevated.add_segment(road),"elevated road");
    terrain::TerrainHeightfield high(flat());
    check(terrain::apply_terrain_brush(high,{terrain::TerrainEditOperation::Flatten,80,-40,100.,1.,5.,terrain::TerrainBrushFalloff::Constant}).success,"raised terrain fixture");
    const auto link=rail::discover_public_sidewalk_connection(graphics::road_pedestrian_access_query(),local.port,transform,elevated,&high);
    check(link.connected()&&std::abs(link.path.points.back().y-5.12)<1.e-7,"height/rotation/placement connection");
    auto bad=transform;bad.elevation=9;check(!rail::discover_public_sidewalk_connection(graphics::road_pedestrian_access_query(),local.port,bad,elevated,&high).connected(),"unsafe vertical connection");
    // 15 candidate stores, one street, authoritative buildings remain untouched.
    Fixture crowded(8);
    crowded.roads.remove_segment(1);crowded.roads.remove_node(1);crowded.roads.remove_node(2);
    const double rz=local.port.position.z+transport::road_corridor_type(transport::RoadProfile::Local).total_width*.5;
    check(crowded.roads.add_node({1,{-200,rz},{}})&&crowded.roads.add_node({2,{200,rz},{}}),"long road nodes");
    road.fixed_elevation=road.fixed_elevation_end=0;check(crowded.roads.add_segment(road),"long road");
    const auto& asset=crowded.catalog.assets()[8];const auto spec=*building::direct_building_spec(asset);
    for(int i=-7;i<=7;++i)if(i)check(crowded.buildings.create_direct_building(0,1,{double(i)*13,0,spec.width,spec.depth,0},1,asset.revision,spec.base_cost,1).id!=0,"crowded placement");
    crowded.sync();check(crowded.runtime.statistics().candidates==15,"candidate fixture count");
    check(crowded.runtime.visits().size()==graphics::StorefrontPedestrians::maximum_stores,"store residency cap");
    const auto authority=crowded.buildings.metrics().state_hash;
    std::size_t peak=0;
    for(int i=0;i<1000;++i){crowded.runtime.tick(12);peak=std::max(peak,crowded.runtime.poses().size());}
    check(peak>0&&peak<=graphics::StorefrontPedestrians::maximum_stores,"actor cap");
    check(crowded.buildings.metrics().state_hash==authority,"decorative guests changed economics");
    const auto start=std::chrono::steady_clock::now();
    for(int i=0;i<20000;++i)crowded.runtime.tick(12);
    const auto us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/20000.;
    for(int i=0;i<100;++i)crowded.sync();
    const auto warm_start=std::chrono::steady_clock::now();
    for(int i=0;i<20000;++i)crowded.sync();
    const auto sync_us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-warm_start).count()/20000.;
    auto poses=crowded.runtime.poses();if(poses.empty()){for(int i=0;i<200;++i)crowded.runtime.tick(12);poses=crowded.runtime.poses();}
    graphics::RoadRenderMesh warm;(void)graphics::append_station_pedestrian_visuals(warm,poses);
    const auto render_start=std::chrono::steady_clock::now();
    for(int i=0;i<500;++i){graphics::RoadRenderMesh mesh;(void)graphics::append_station_pedestrian_visuals(mesh,poses);}
    const auto render_us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-render_start).count()/500.;
    graphics::RoadRenderMesh far;const auto hidden=graphics::append_station_pedestrian_visuals(far,poses,1.,nullptr,graphics::CorridorRenderLod::Far);
    check(hidden.rendered_agents==0&&far.vertices.empty(),"Far actor geometry emitted");
    const auto discovery_start=std::chrono::steady_clock::now();
    for(unsigned i=0;i<32;++i)crowded.sync(100U+i);
    const auto discovery_us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-discovery_start).count()/32.;
    std::cout<<"CPU bounded scene candidates=15 stores="<<crowded.runtime.visits().size()<<" peak_actors="<<peak
        <<" warm_tick_us="<<us<<" cached_sync_us="<<sync_us<<" rebuild_sync_us="<<discovery_us<<" render_actors="<<poses.size()<<" mesh_build_us="<<render_us
        <<" vertices="<<warm.vertices.size()<<" triangles="<<warm.indices.size()/3<<" GPU=unmeasured\n";
    crowded.sync(0,0,false);check(!crowded.runtime.has_active_guests(),"zoom suppression");
}
int main(int argc,char**argv)try {
    const std::filesystem::path root=argc>1?argv[1]:"assets_source";
    const std::filesystem::path out=argc>2?argv[2]:"";
    if(!out.empty())std::filesystem::create_directories(out);
    // Original road furniture phase puts a physical obstruction at x=-5.
    // Preserve fail-closed behavior, then exercise the complete route on a clear frontage.
    for(unsigned slot:{53U,58U,12U,68U,14U,32U,60U,13U,46U,76U,69U,74U,33U}){
        Fixture blocked(slot);check(blocked.runtime.statistics().connected==0 &&
            blocked.runtime.visits().front().sidewalk.status==rail::StationSidewalkStatus::Blocked,
            "real street furniture blocks broad store entrance");
        for(int tick=0;tick<100;++tick)blocked.runtime.tick(slot==74?21.F:12.F);
        check(blocked.runtime.poses().empty(),"blocked furniture never spawns visitors");
    }
    for(unsigned slot:{10U,56U,66U,67U,91U,92U,59U,93U,82U,49U,50U,11U,39U,73U,53U,58U,12U,68U,41U,75U,14U,32U,60U,13U,46U,76U,69U,74U,33U,45U})for(double angle:{0.,.63,std::numbers::pi*.5,std::numbers::pi}) {
        std::cout<<"shop="<<slot<<" rotation="<<angle<<std::endl;
        Fixture f(slot,angle,0,(slot==53 || slot==58 || slot==12 || slot==68 || slot==14 || slot==32 || slot==60 || slot==13 || slot==46 || slot==76 || slot==69 || slot==74 || slot==33)?3.:0.);check(f.runtime.statistics().connected==1,"daily shop sidewalk connection status="+std::to_string(f.runtime.visits().empty()?-1:int(f.runtime.visits().front().sidewalk.status)));
        for(auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase}) {
            graphics::RoadRenderMesh mesh;std::string error;
            check(graphics::build_growable_building_mesh(f.buildings,f.catalog,root,&f.terrain,1,mesh,nullptr,&error,{},layer),error);
            const auto road=graphics::build_road_segment_mesh(f.roads,f.roads.segments().front(),nullptr,&f.terrain);
            const auto base=std::uint32_t(mesh.vertices.size());mesh.vertices.insert(mesh.vertices.end(),road.vertices.begin(),road.vertices.end());
            for(auto n:road.indices)mesh.indices.push_back(base+n);
            mesh_clearance(mesh,f.runtime.visits().front(),slot==74?21.F:12.F);
            mesh_clearance(mesh,f.runtime.visits().front(),(slot==10||slot==41)?0.F:(slot==59||slot==93||slot==73||slot==53||slot==75||slot==32||slot==13||slot==76||slot==33||slot==45)?22.5F:slot==74?2.F:20.F);
        }
        for(int tick=0;tick<1600;++tick)f.runtime.tick(slot==74?21.F:12.F);
        check(f.runtime.statistics().completed>0,"daily shop complete visit");
        if(slot!=10 && slot!=41){const auto count=f.runtime.statistics().spawned;for(int tick=0;tick<1000;++tick)f.runtime.tick((slot==59||slot==93||slot==73||slot==53||slot==75||slot==32||slot==13||slot==76||slot==33||slot==45)?22.5F:slot==74?2.F:20.F);check(f.runtime.poses().empty() && f.runtime.statistics().spawned==count,"scheduled shop closing exits");}
        else {const auto count=f.runtime.statistics().completed;for(int tick=0;tick<1600;++tick)f.runtime.tick(0);check(f.runtime.statistics().completed>count,"24h storefront continues at midnight");}
        if(slot==49 || slot==50 || slot==11 || slot==39 || slot==73 || slot==53 || slot==58 || slot==12 || slot==68 || slot==41 || slot==75 || slot==14 || slot==32 || slot==60 || slot==13 || slot==46 || slot==76 || slot==69 || slot==74 || slot==33 || slot==45){
            const auto revision=f.catalog.assets()[slot].revision;
            check(!graphics::storefront_route(f.catalog,{revision.id,1},*f.catalog.resolve({revision.id,1})),"old medium revision has no new visitor route");
            building::ParcelFootprint blocked{0,0,100,100,0};
            const std::array barriers{blocked};f.sync(2,0,true,barriers);
            check(f.runtime.statistics().connected==0 && !f.runtime.has_active_guests(),"blocked medium entrance fails closed");
            transport::RoadNetworkSource empty;
            f.runtime.synchronize(f.buildings,f.catalog,empty,f.terrain,0,0,true,3);
            check(f.runtime.statistics().connected==0,"disconnected medium site has no visits");
        }
        f.sync(1,500);check(f.runtime.visits().empty(),"daily shop distance suppression");
    }
    for(unsigned slot:{8U,9U}) {
        for(double angle:{0.,.63,std::numbers::pi*.5,std::numbers::pi}) {
            Fixture f(slot,angle);
            check(f.runtime.statistics().connected==1,"no connected store "+std::to_string(slot)+" angle="+std::to_string(angle));
            for(const auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase}) {
                graphics::RoadRenderMesh mesh;std::string error;
                check(graphics::build_growable_building_mesh(f.buildings,f.catalog,root,&f.terrain,1,mesh,nullptr,&error,{},layer),error);
                const auto road=graphics::build_road_segment_mesh(f.roads,f.roads.segments().front(),nullptr,&f.terrain);
                const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
                mesh.vertices.insert(mesh.vertices.end(),road.vertices.begin(),road.vertices.end());
                for(const auto i:road.indices)mesh.indices.push_back(base+i);
                mesh_clearance(mesh,f.runtime.visits().front(),12.F);
                mesh_clearance(mesh,f.runtime.visits().front(),slot==8?20.F:22.5F);
            }
            const auto before=f.roads.state_hash();const auto builds=f.runtime.statistics().route_builds;
            for(int i=0;i<200;++i)f.sync();
            check(f.runtime.statistics().route_builds==builds,"unchanged sync rebuilt routes");
            std::set<graphics::StorefrontStop> stops;
            for(int i=0;i<1600;++i){f.runtime.tick(12);for(const auto& v:f.runtime.visits())if(v.active){
                stops.insert(v.stop);
                check(std::hypot(std::hypot(v.pose.position.x-v.pose.previous_position.x,v.pose.position.z-v.pose.previous_position.z),
                    v.pose.position.y-v.pose.previous_position.y)<=.050001,"actor jumped beyond fixed-tick speed");
            }}
            check(f.runtime.statistics().completed>0,"full entry to exit did not complete");
            check(stops.contains(slot==8?graphics::StorefrontStop::Pay:graphics::StorefrontStop::Seat),"missing destination dwell");
            check(stops.contains(slot==8?graphics::StorefrontStop::Browse:graphics::StorefrontStop::Order),"missing first activity");
            check(f.roads.state_hash()==before,"presentation mutated road authority");
            f.runtime.reset();f.sync();
            for(int i=0;i<250;++i)f.runtime.tick(12);
            const auto arrivals=f.runtime.statistics().spawned;
            const float closing=slot==8?20.F:22.5F;
            for(int i=0;i<1000;++i)f.runtime.tick(closing);
            check(f.runtime.poses().empty(),"closing guests failed to exit");
            check(f.runtime.statistics().spawned==arrivals,"arrivals during closing");
            f.runtime.tick(23.5F);check(f.runtime.poses().empty(),"closed guests");
            f.sync(1);check(f.runtime.statistics().route_builds>builds,"content invalidation");
            f.sync(1,500);check(f.runtime.poses().empty()&&f.runtime.visits().empty(),"distance suppression");
            f.sync(1,0,false);check(f.runtime.visits().empty(),"LOD suppression");
        }
        Fixture f(slot);
        auto route=*graphics::storefront_route(f.catalog,f.catalog.assets()[slot].revision,f.catalog.assets()[slot].document);
        const double middle=(route.waypoints[0].position.z+route.waypoints[1].position.z)*.5;
        auto blocked=route;blocked.exclusions.push_back({"thin mid-edge obstruction",{-1,0,middle-.001},{2,2.1,middle+.001}});
        check(graphics::storefront_sweep_clear(blocked,route.waypoints[0].position,route.waypoints[0].position) &&
            graphics::storefront_sweep_clear(blocked,route.waypoints[1].position,route.waypoints[1].position),"thin-wall fixture endpoints not clear");
        check(!graphics::storefront_sweep_clear(blocked,route.waypoints[0].position,route.waypoints[1].position),"sweep missed mid-edge wall");
        auto old=f.catalog.assets()[slot].revision;old.revision=slot==8?6U:2U;
        const auto* operational_archive=f.catalog.resolve(old);
        check(operational_archive && graphics::storefront_route(f.catalog,old,*operational_archive).has_value(),"published operational revision retains its visitor route");
        old.revision=slot==8?5U:1U;
        const auto* pre_operations=f.catalog.resolve(old);
        check(pre_operations && !graphics::storefront_route(f.catalog,old,*pre_operations),"pre-operational revision has no visitor route");
        if(!out.empty()) {
            const std::string prefix=slot==8?"grocery":"cafe";
            graphics::RoadRenderMesh mesh;std::string error;
            check(graphics::build_growable_building_mesh(f.buildings,f.catalog,root,&f.terrain,1,mesh,nullptr,&error),error);
            export_mesh(mesh,out/(prefix+"-building.json"));
            std::ofstream paths(out/(prefix+"-route.json"));paths<<"[";bool first=true;
            for(const auto& w:f.runtime.visits().front().path){if(!first)paths<<',';first=false;paths<<'['<<w.position.x<<','<<w.position.y<<','<<w.position.z<<','<<static_cast<unsigned>(w.stop)<<']';}paths<<']';
            for(int i=0;i<1000;++i){f.runtime.tick(12);if(f.runtime.visits().front().active &&
                f.runtime.visits().front().stop==(slot==8?graphics::StorefrontStop::Pay:graphics::StorefrontStop::Seat))break;}
            f.runtime.tick(12);
            graphics::RoadRenderMesh people;const auto stats=graphics::append_station_pedestrian_visuals(people,f.runtime.poses());
            check(stats.rendered_agents==1,"actor not rendered");export_mesh(people,out/(prefix+"-actor.json"));
            std::cout<<prefix<<" actor "<<stats.vertices<<" vertices "<<stats.triangles<<" triangles\n";
        }
        f.roads.remove_segment(1);f.sync();check(f.runtime.statistics().connected==0,"missing road still connected");
        for(int i=0;i<300;++i)f.runtime.tick(12);
        check(f.runtime.poses().empty(),"missing road spawned");
    }
    // Minamo uses the same street-connected visitor runtime and clock as lights.
    {
        Fixture mall(46,0,0,3.);check(mall.runtime.statistics().connected==1,"Minamo connected frontage");
        for(int i=0;i<100;++i)mall.runtime.tick(19.5F);
        check(mall.runtime.has_active_guests(),"Minamo open at night has active visitors");
        const auto spawned=mall.runtime.statistics().spawned,builds=mall.runtime.statistics().route_builds;
        for(int i=0;i<1000;++i)mall.runtime.tick(20.F);
        check(!mall.runtime.has_active_guests() && mall.runtime.statistics().spawned==spawned,"Minamo cleanup exits without new arrivals");
        for(float hour:{21.F,24.F,0.F,7.75F}){mall.runtime.tick(hour);check(!mall.runtime.has_active_guests(),"Minamo closed/pre-open has no visitors");}
        for(int i=0;i<300;++i)mall.runtime.tick(8.F);
        check(mall.runtime.statistics().spawned>spawned,"Minamo reopens next morning");
        mall.runtime.apply_opening_state(21.F);check(!mall.runtime.has_active_guests(),"forced closed time immediately culls guests");
        for(int i=0;i<100;++i)mall.runtime.tick(32.F);
        check(mall.runtime.has_active_guests(),"wrapped forced time reopens Minamo");
        check(mall.runtime.statistics().route_builds==builds,"clock changes do not rebuild Minamo route");
    }
    feet_at_curb(8,root);feet_at_curb(9,root);
    bounded_runtime_tests();
    Fixture f(8);for(int i=0;i<300;++i)f.runtime.tick(12);
    const auto start=std::chrono::steady_clock::now();
    for(int i=0;i<20000;++i)f.runtime.tick(12);
    std::cout<<"CPU tick one store warm us="<<std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/20000.<<" (GPU not measured)\n";
    std::cout<<"storefront pedestrian tests passed\n";
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}

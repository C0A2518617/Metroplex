#include "tests/rail_cant_fixture.h"
#include "engine/graphics/rail_cant.h"
#include "engine/graphics/product_geometry.h"
#include <chrono>
#include <iostream>
#include <limits>

using namespace metroplex;
#define CHECK(x) do { if(!(x)){std::cerr<<__LINE__<<": "<<#x<<'\n';return 1;} }while(false)
int main() {
    const auto state=cant_fixture::alignment();auto network=cant_fixture::network(state);
    graphics::RailCantProfile profile(network);
    CHECK(profile.cross_level(150,.5)<-.075);
    for(const auto& e:state.edges) {
        double previous=profile.cross_level(e.id,0.);
        for(unsigned j=1;j<=100;++j) {
            const double level=profile.cross_level(e.id,static_cast<double>(j)/100.);
            CHECK(std::isfinite(level)&&std::abs(level)<=.08000001);
            CHECK(std::abs(level-previous)/(e.length/100.)<=graphics::rail_cant_ramp+1.e-7);
            previous=level;
        }
        if(e.id<300)CHECK(std::abs(profile.cross_level(e.id,1)-profile.cross_level(e.id+1,0))<1.e-10);
    }
    auto straight=cant_fixture::network(cant_fixture::alignment(1,0,.04,true));
    graphics::RailCantProfile zero(straight);
    for(const auto& e:straight.edges())CHECK(zero.cross_level(e.id,.5)==0.);
    auto mirror=cant_fixture::network(cant_fixture::alignment(-1));graphics::RailCantProfile reflected(mirror);
    auto rotated=cant_fixture::network(cant_fixture::alignment(1,1.17));graphics::RailCantProfile turned(rotated);
    auto reversed_state=state;for(auto& e:reversed_state.edges)std::swap(e.from,e.to);
    auto reversed=cant_fixture::network(reversed_state);graphics::RailCantProfile reverse_profile(reversed);
    for(const auto& e:state.edges)for(double t:{0.,.2,.5,1.}) {
        CHECK(std::abs(profile.cross_level(e.id,t)+reflected.cross_level(e.id,t))<1.e-10);
        CHECK(std::abs(profile.cross_level(e.id,t)-turned.cross_level(e.id,t))<1.e-10);
        CHECK(std::abs(profile.cross_level(e.id,t)+reverse_profile.cross_level(e.id,1.-t))<1.e-10);
    }
    auto slow_state=state;for(auto& e:slow_state.edges)e.maximum_speed_kmh=15.;
    auto slow=cant_fixture::network(slow_state);graphics::RailCantProfile slow_profile(slow);
    CHECK(std::abs(slow_profile.cross_level(150,.5))<.006);
    auto s_state=state;
    for(std::size_t i=151;i<s_state.nodes.size();++i)s_state.nodes[i].z=-s_state.nodes[i].z;
    auto s_curve=cant_fixture::network(s_state);graphics::RailCantProfile s_profile(s_curve);
    CHECK(s_profile.cross_level(90,.5)<0.&&s_profile.cross_level(210,.5)>0.);
    CHECK(std::abs(s_profile.cross_level(150,1.))<1.e-6);
    auto branched=state;branched.nodes.push_back({302,0.,80.,0.});
    rail::RailEdge branch;branch.id=301;branch.from=151;branch.to=302;branch.length=80.;branched.edges.push_back(branch);
    branched.next_node_id=303;branched.next_edge_id=302;
    auto junction=cant_fixture::network(branched);graphics::RailCantProfile junction_profile(junction);
    CHECK(junction_profile.cross_level(150,1.)==0.&&junction_profile.cross_level(151,0.)==0.);
    CHECK(std::abs(junction_profile.cross_level(140,.5))<.012);
    auto loaded=cant_fixture::network(network.capture_persistent_state());graphics::RailCantProfile restored(loaded);
    CHECK(restored.cross_level(150,.5)==profile.cross_level(150,.5));
    const auto before_hash=network.metrics().state_hash;
    const graphics::RoadRenderBounds bounds{-18,-5,18,5};
    for(auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Medium,graphics::CorridorRenderLod::Far}) {
        const auto mesh=graphics::build_rail_mesh(network,0,nullptr,&bounds,nullptr,lod);
        CHECK(!mesh.vertices.empty()&&mesh.vertices.size()==mesh.structural_values.size());
        for(auto index:mesh.indices)CHECK(index<mesh.vertices.size());
        // Sample the actual upper running surfaces near the central section.
        double high=-1.e9,low=1.e9;unsigned count=0;
        for(std::size_t i=0;i<mesh.vertices.size();++i) {
            const auto& v=mesh.vertices[i];
            for(float p:v.position)CHECK(std::isfinite(p));
            if(mesh.structural_values[i]==graphics::rail_track_visual_code)CHECK(!(v.road_flags&graphics::product::smooth_normal_flag));
            if(std::abs(v.position[0])<.06&&std::abs(v.position[2])>.5&&std::abs(v.position[2])<.65&&v.position[1]>.175&&v.position[1]<.27) {
                high=std::max(high,static_cast<double>(v.position[1]));low=std::min(low,static_cast<double>(v.position[1]));++count;
            }
        }
        CHECK(count>0);CHECK(high-low>.074&&high-low<.12);
        if(lod==graphics::CorridorRenderLod::Far) {
            CHECK(mesh.vertices.size()%12==0);
            for(std::size_t base=0;base+24<=mesh.vertices.size();base+=12)
                for(std::size_t ribbon=0;ribbon<3;++ribbon)for(std::size_t side=0;side<2;++side) {
                    const auto& end=mesh.vertices[base+ribbon*4+3-side].position;
                    const auto& next=mesh.vertices[base+12+ribbon*4+side].position;
                    for(unsigned axis=0;axis<3;++axis)CHECK(std::abs(end[axis]-next[axis])<.0001);
                }
        }
    }
    CHECK(network.metrics().state_hash==before_hash);
    cant_fixture::Live live;
    graphics::RailTrainElevationResolver elevations(live.network,nullptr,nullptr);
    const auto rig=graphics::rail_vehicle_render_rig(live.network,live.runtime,0,0.,19.35,elevations);
    CHECK(rig.active&&rig.frames[0].roll<-.06);
    const auto original=live.runtime.capture_persistent_state();auto saved=original;
    saved.vehicles[0].travelling_forward=false;
    CHECK(live.runtime.restore_persistent_state(live.network,saved));
    const auto reverse_rig=graphics::rail_vehicle_render_rig(live.network,live.runtime,0,0.,19.35,elevations);
    CHECK(reverse_rig.frames[0].roll>.06);
    // Physical banking does not disappear when speed is zero, or grow with
    // current speed. Only the saved infrastructure speed limit designs it.
    saved=original;saved.vehicles[0].speed_metres_per_second=12.;
    CHECK(live.runtime.restore_persistent_state(live.network,saved));
    const auto moving=graphics::rail_vehicle_render_rig(live.network,live.runtime,0,0.,19.35,elevations);
    CHECK(std::abs(moving.frames[0].roll-rig.frames[0].roll)<1.e-10);
    const auto requests = graphics::rail_cant_profile_requests();
    rail::RailVehicleRuntime empty_runtime;
    CHECK(graphics::build_rail_service_train_visuals(network,empty_runtime).vertices.empty());
    const graphics::RoadRenderBounds outside{10000.,10000.,10010.,10010.};
    CHECK(graphics::build_rail_service_train_visuals(live.network,live.runtime,nullptr,&outside).vertices.empty());
    CHECK(graphics::rail_cant_profile_requests() == requests);
    // Passenger demand still renders when there are no runtime trains.
    auto passenger_state = live.network.capture_persistent_state();
    passenger_state.stations.front().waiting_passengers = 100.;
    passenger_state.stations.front().usage = 100.;
    auto passenger_network = cant_fixture::network(passenger_state);
    CHECK(!graphics::build_rail_service_train_visuals(passenger_network,empty_runtime).vertices.empty());
    CHECK(graphics::rail_cant_profile_requests() == requests);
    const auto trains=graphics::build_rail_service_train_visuals(live.network,live.runtime,nullptr,&bounds);
    CHECK(graphics::rail_cant_profile_requests() == requests + 1U);

    CHECK(!trains.vertices.empty());
    for(const auto& v:trains.vertices) {
        for(float p:v.position)CHECK(std::isfinite(p));
        if(v.road_flags&graphics::product::smooth_normal_flag) {
            double norm=0.;for(unsigned k=0;k<3;++k){const double n=static_cast<double>((v.road_profile>>(10*k))&1023U)/1023.*2.-1.;norm+=n*n;}
            CHECK(std::abs(norm-1.)<.008);
        }
    }
    // Intersect actual triangle surfaces, not the attitude helper alone.
    rail::TrainDocument train{"Cant contact",{}};
    rail::TrainCar car;car.asset={assets::make_test_asset_uuid(42),1};car.motor=true;car.length=19.35;train.cars.push_back(car);
    const auto source=live.runtime.pose_at_formation_offset(live.network,0,0.);
    graphics::RailPresetPlacement placement{source->x,source->z,elevations.formation_elevation(*source),source->heading_radians};
    placement.rig=moving;placement.wheel_travel=.137;
    const std::array<graphics::RailPresetPlacement,1> placements{placement};
    const auto one_car=graphics::build_commuter_train_visual(train,placements);
    const auto intersect=[](const graphics::RoadRenderMesh& mesh,double x,double z,bool lowest) {
        double hit=lowest?1.e9:-1.e9;
        for(std::size_t i=0;i<mesh.indices.size();i+=3) {
            const auto& a=mesh.vertices[mesh.indices[i]].position;
            const auto& b=mesh.vertices[mesh.indices[i+1]].position;
            const auto& c=mesh.vertices[mesh.indices[i+2]].position;
            const double d=(b[2]-c[2])*(a[0]-c[0])+(c[0]-b[0])*(a[2]-c[2]);
            if(std::abs(d)<1.e-10)continue;
            const double u=((b[2]-c[2])*(x-c[0])+(c[0]-b[0])*(z-c[2]))/d;
            const double v=((c[2]-a[2])*(x-c[0])+(a[0]-c[0])*(z-c[2]))/d;
            if(u< -1.e-6||v< -1.e-6||u+v>1.+1.e-6)continue;
            const double y=u*a[1]+v*b[1]+(1.-u-v)*c[1];
            if(!lowest&&y>1.)continue;
            hit=lowest?std::min(hit,y):std::max(hit,y);
        }
        return hit;
    };
    double largest_contact_gap=0.;
    for(auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Medium,graphics::CorridorRenderLod::Far}) {
        const auto rails=graphics::build_rail_mesh(live.network,0,nullptr,&bounds,nullptr,lod);
        for(std::size_t axle=3;axle<7;++axle)for(double side:{-1.,1.}) {
            const auto& f=moving.frames[axle];
            const double lateral=side*rail::rail_head_center_offset;
            const double x=f.x-std::sin(f.heading)*lateral*std::cos(f.roll);
            const double z=f.z+std::cos(f.heading)*lateral*std::cos(f.roll);
            const double steel=intersect(rails,x,z,false),wheel=intersect(one_car,x,z,true);
            const double gap=std::abs(wheel-steel);
            largest_contact_gap=std::max(largest_contact_gap,gap);
            if(gap>=.004)std::cerr<<"contact lod="<<static_cast<int>(lod)<<" axle="<<axle<<" side="<<side<<" steel="<<steel<<" wheel="<<wheel<<'\n';
            CHECK(gap<.004);
        }
    }
    std::cout<<"largest actual wheel/rail triangle gap m="<<largest_contact_gap<<'\n';
    cant_fixture::Live grade(.04);graphics::RailTrainElevationResolver slope(grade.network,nullptr,nullptr);
    const auto graded=graphics::rail_vehicle_render_rig(grade.network,grade.runtime,0,0.,19.35,slope);
    CHECK(graded.frames[0].pitch>.039&&graded.frames[0].pitch<.041);
    // A platform anywhere on the curve protects its complete physical length.
    auto station_state=state;rail::RailStation st;st.id=1;st.x=0;st.z=0;st.connected_edges={150,151};
    station_state.stations.push_back(st);station_state.next_station_id=2;
    auto platform=cant_fixture::network(station_state);graphics::RailCantProfile platform_profile(platform);
    CHECK(platform_profile.cross_level(150,.5)==0.);
    CHECK(std::abs(platform_profile.cross_level(135,.5))<.012);
    // Bridges keep their civil deck upright; both rail and train still use
    // the same derived cant. Underground track stays hidden at every LOD.
    for(auto mode:{rail::RailElevationMode::Bridge,rail::RailElevationMode::Elevated,rail::RailElevationMode::Underground}) {
        auto mode_state=state;for(auto& e:mode_state.edges)e.elevation_mode=mode;
        auto mode_network=cant_fixture::network(mode_state);graphics::RailCantProfile mode_profile(mode_network);
        CHECK(mode_profile.cross_level(150,.5)==profile.cross_level(150,.5));
        const auto mesh=graphics::build_rail_mesh(mode_network,0,nullptr,&bounds);
        if(mode==rail::RailElevationMode::Underground) {
            for(const auto& v:mesh.vertices)CHECK(!(v.asset_material&graphics::rail_running_steel_marker));
        } else CHECK(!mesh.vertices.empty());
    }
    // A full circular alignment must remain continuous at the graph seam.
    rail::RailPersistentState ring;
    for(unsigned i=0;i<360;++i) {
        const double a=static_cast<double>(i)*6.283185307179586/360.;
        ring.nodes.push_back({i+1,400.*std::cos(a),400.*std::sin(a),0.});
        rail::RailEdge e;e.id=i+1;e.from=i+1;e.to=(i+1)%360+1;e.length=800.*std::sin(3.141592653589793/360.);ring.edges.push_back(e);
    }
    ring.next_node_id=ring.next_edge_id=361;
    auto loop=cant_fixture::network(ring);graphics::RailCantProfile loop_profile(loop);
    CHECK(std::abs(loop_profile.cross_level(1,0.)-loop_profile.cross_level(360,1.))<1.e-10);
    CHECK(std::abs(loop_profile.cross_level(1,0.))>.075);
    // Every physical track gets its own radius/sign, including a neighbouring
    // track with reversed graph edges; no global corridor banking is applied.
    auto dual=state;
    for(auto n:state.nodes){n.id+=1000;n.x*=1.01;n.z=n.z*1.01+4.;dual.nodes.push_back(n);}
    for(auto e:state.edges){e.id+=1000;const auto from=e.from;e.from=e.to+1000;e.to=from+1000;e.length*=1.01;dual.edges.push_back(e);}
    dual.next_node_id=1302;dual.next_edge_id=1301;
    auto paired=cant_fixture::network(dual);graphics::RailCantProfile paired_profile(paired);
    CHECK(paired_profile.cross_level(150,.5)<-.075&&paired_profile.cross_level(1150,.5)>.075);
    const double cached_fast=graphics::rail_cant_profile(network).cross_level(150,.5);
    auto edited=state;for(auto& e:edited.edges)e.maximum_speed_kmh=15.;
    CHECK(network.restore_persistent_state(edited));
    CHECK(std::abs(graphics::rail_cant_profile(network).cross_level(150,.5))<std::abs(cached_fast)*.1);
    const auto start=std::chrono::steady_clock::now();double sink=0.;
    for(unsigned i=0;i<100000;++i)sink+=profile.cross_level(150,.37);
    std::cout<<"100k samples ms="<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()<<" checksum="<<sink<<'\n';
    std::cout<<"cant geometry, reversal, S bend, station, grade, save and LOD checks passed\n";
}

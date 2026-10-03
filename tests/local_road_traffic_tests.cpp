#include "engine/graphics/road_activity.h"
#include "engine/graphics/junction_traffic_control.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <map>
#include <stdexcept>
#include <vector>

using namespace metroplex;
namespace {
void require(bool value,const char* message) {if(!value)throw std::runtime_error(message);}
struct Fixture {
    transport::RoadNetworkSource roads;
    std::vector<transport::RoadSegmentTrafficStats> statistics;
    explicit Fixture(double spacing=120.,bool priority=false) {
        for(std::uint64_t z=0;z<3;++z)for(std::uint64_t x=0;x<3;++x)
            require(roads.add_node({1U+z*3U+x,{static_cast<double>(x)*spacing,static_cast<double>(z)*spacing},{}}),"nodes");
        std::uint64_t id=1U;
        auto segment=[&](std::uint64_t from,std::uint64_t to,transport::RoadProfile profile) {
            require(roads.add_segment({id,from,to,profile,transport::RoadDirectionality::TwoWay,300.,1.,{}}),"segments");
            statistics.push_back({id,1U,120.,120.,240.,.35,.35,.35});++id;
        };
        for(std::uint64_t z=0;z<3;++z)for(std::uint64_t x=0;x<2;++x)
            segment(1U+z*3U+x,2U+z*3U+x,priority?transport::RoadProfile::Collector:transport::RoadProfile::Arterial);
        for(std::uint64_t x=0;x<3;++x)for(std::uint64_t z=0;z<2;++z)
            segment(1U+z*3U+x,4U+z*3U+x,priority?transport::RoadProfile::Local:transport::RoadProfile::Collector);
    }
};
std::map<std::uint64_t,graphics::RoadActorInstance> actors(const graphics::RoadActorInstanceScene& scene) {
    std::map<std::uint64_t,graphics::RoadActorInstance> result;
    for(const auto& group:scene.groups)for(const auto& actor:group.instances)
        require(result.emplace(actor.stable_id,actor).second,"duplicate persistent ID");
    require(result.size()==scene.actor_count,"actor count mismatch");return result;
}
void persistence_and_safe_motion() {
    Fixture fixture;
    graphics::RoadActivityCache cache;
    graphics::RoadActivityConfig config;
    config.compact_instances=true;config.persistent_local_traffic=true;
    config.minimum_vehicles_per_origin=4U;config.minimum_pedestrians_per_origin=2U;
    config.boundary_fade_distance=0.;config.minimum_visible_flow=0.;
    graphics::RoadRenderBounds bounds{-100.,-100.,340.,340.};
    graphics::RoadActorInstanceScene scene;
    graphics::RoadActivityMetrics metrics;
    auto build=[&](double time) {
        static_cast<void>(graphics::build_representative_road_activity(fixture.roads,fixture.statistics,
            time,nullptr,&bounds,config,&metrics,&cache,&scene));return actors(scene);
    };
    auto previous=build(0.);
    require(previous.size()>20U,"initial city not inhabited");
    const auto initial_count=previous.size();
    // Removing all demand cannot make a displayed trip disappear. The camera
    // guard moves slightly while each accepted person and vehicle continues.
    fixture.statistics.clear();config.minimum_visible_flow=.25;
    bounds.minimum_x-=8.;bounds.maximum_x+=8.;
    bool vehicle_waited=false,pedestrian_waited=false,pedestrian_crossed=false;
    for(unsigned step=1;step<=1800;++step) {
        const auto current=build(static_cast<double>(step)*.1);
        vehicle_waited=vehicle_waited || metrics.waiting_vehicle_count>0U;
        pedestrian_waited=pedestrian_waited || metrics.waiting_pedestrian_count>0U;
        pedestrian_crossed=pedestrian_crossed || metrics.crossing_pedestrian_count>0U;
        require(current.size()==initial_count,"visible actor spawned or disappeared after demand/camera refresh");
        for(const auto& [id,actor]:current) {
            const auto old=previous.find(id);require(old!=previous.end(),"actor identity replaced");
            const auto distance=std::hypot(actor.position[0]-old->second.position[0],actor.position[2]-old->second.position[2]);
            if(distance>=2.1) {
                std::cerr<<"teleport step="<<step<<" id="<<id<<" distance="<<distance
                    <<" segment="<<old->second.current_segment<<" -> "<<actor.current_segment
                    <<" speed="<<actor.speed_kmh<<" from="<<old->second.position[0]<<','<<old->second.position[2]
                    <<" to="<<actor.position[0]<<','<<actor.position[2]<<'\n';
                throw std::runtime_error("trip teleported at a junction or finite route endpoint");
            }
            require(std::isfinite(actor.speed_kmh) && actor.speed_kmh>=0.F,"invalid speed");
        }
        previous=current;
    }
    require(metrics.resident_local_actor_count==initial_count,"resident population changed");
    require(vehicle_waited && pedestrian_waited && pedestrian_crossed,
        "signal queues or marked pedestrian crossings never operated");
    // A paused repeated build neither rewinds nor advances any accepted trip.
    const auto paused=build(180.);
    for(const auto& [id,actor]:paused)require(actor.position==previous.at(id).position,"paused traffic moved");
    // An unrelated road edit reallocates the source snapshot but cannot reset
    // intact on-screen trips or dereference the old scene's segment pointers.
    require(fixture.roads.add_node({100U,{900.,900.},{}}),"road edit");
    const auto edited=build(180.);
    require(edited.size()==paused.size(),"road edit erased intact residents");
    for(const auto& [id,actor]:edited)require(actor.position==paused.at(id).position,"road edit reset trip");
}
void distant_handoff_keeps_identity() {
    Fixture fixture;
    graphics::RoadActivityCache cache;graphics::RoadActivityConfig config;
    config.compact_instances=true;config.persistent_local_traffic=true;
    config.minimum_vehicles_per_origin=4U;config.minimum_pedestrians_per_origin=2U;
    config.boundary_fade_distance=0.;config.minimum_visible_flow=0.;
    graphics::RoadRenderBounds bounds{-20.,-20.,80.,80.};
    graphics::RoadActorInstanceScene scene;graphics::RoadActivityMetrics metrics;
    auto build=[&](double time) {
        static_cast<void>(graphics::build_representative_road_activity(fixture.roads,fixture.statistics,
            time,nullptr,&bounds,config,&metrics,&cache,&scene));return actors(scene);
    };
    build(0.);
    const auto residents=metrics.resident_local_actor_count;
    require(metrics.coarse_local_actor_count>0U,"hidden prewarm trips did not use coarse updates");
    fixture.statistics.clear();config.minimum_visible_flow=.25;
    for(unsigned step=1;step<=50;++step)build(static_cast<double>(step)*.1);
    bounds={-100.,-100.,340.,340.};
    const auto promoted=build(5.);
    require(metrics.coarse_local_actor_count==0U && metrics.physical_local_actor_count==residents,
        "coarse trips did not join physical traffic before visibility");
    require(promoted.size()==residents,"camera reveal replaced hidden trip identities");
    const auto current=build(5.1);
    for(const auto& [id,actor]:current) {
        const auto old=promoted.find(id);require(old!=promoted.end(),"handoff replaced actor ID");
        require(std::hypot(actor.position[0]-old->second.position[0],actor.position[2]-old->second.position[2])<2.1,
            "coarse-to-physical handoff teleported a visible trip");
    }
}
void dense_grid_does_not_gridlock(bool pedestrians,bool priority=false) {
    Fixture fixture{45.,priority};
    graphics::RoadActivityCache cache;graphics::RoadActivityConfig config;
    config.compact_instances=true;config.persistent_local_traffic=true;
    config.minimum_vehicles_per_origin=6U;config.minimum_pedestrians_per_origin=0U;
    if(!pedestrians)config.maximum_pedestrians=0U;
    config.boundary_fade_distance=0.;config.minimum_visible_flow=0.;
    graphics::RoadRenderBounds bounds{-100.,-100.,190.,190.};
    graphics::RoadActorInstanceScene scene;graphics::RoadActivityMetrics metrics;
    auto build=[&](double time) {
        static_cast<void>(graphics::build_representative_road_activity(fixture.roads,fixture.statistics,
            time,nullptr,&bounds,config,&metrics,&cache,&scene));
    };
    build(0.);const auto population=metrics.resident_local_actor_count;
    std::cout<<"dense initial cars="<<metrics.vehicle_count<<" peds="<<metrics.pedestrian_count<<'\n';
    require(metrics.vehicle_count>3U,"dense grid has no initial lane traffic");
    fixture.statistics.clear();config.minimum_visible_flow=.25;
    std::array<std::size_t,6> moving{};
    std::array<std::size_t,6> crossing{};
    std::array<double,6> travelled{};
    const auto vehicle_poses=[&]() {
        std::map<std::uint64_t,graphics::RoadActorInstance> result;
        for(const auto& group:scene.groups)if(graphics::road_actor_instance_template_is_vehicle(group.template_key))
            for(const auto& actor:group.instances)result.emplace(actor.stable_id,actor);
        return result;
    };
    auto previous=vehicle_poses();const auto car_count=previous.size();
    for(unsigned step=1;step<=4800;++step) {
        build(static_cast<double>(step)*.1);
        moving[std::min((step-1U)/800U,5U)]+=metrics.vehicle_count-metrics.waiting_vehicle_count;
        crossing[std::min((step-1U)/800U,5U)]+=metrics.crossing_pedestrian_count;
        require(metrics.resident_local_actor_count==population,"deadlock recovery deleted trips");
        const auto current=vehicle_poses();require(current.size()==car_count,"dense vehicle disappeared");
        for(const auto& [id,actor]:current) {
            const auto old=previous.find(id);require(old!=previous.end(),"dense vehicle ID replaced");
            const auto distance=std::hypot(actor.position[0]-old->second.position[0],actor.position[2]-old->second.position[2]);
            require(distance<2.1,"dense traffic recovery teleported a car");
            travelled[std::min((step-1U)/800U,5U)]+=distance;
        }
        previous=current;
    }
    std::cout<<"dense grid moving samples per signal cycle: "<<moving[0]<<','<<moving[1]<<','<<moving[2]<<','<<moving[3]<<','<<moving[4]<<','<<moving[5]<<'\n';
    std::cout<<"dense crossing samples: "<<crossing[0]<<','<<crossing[1]<<','<<crossing[2]<<'\n';
    std::cout<<"dense actual vehicle metres: "<<travelled[0]<<','<<travelled[1]<<','<<travelled[2]<<','<<travelled[3]<<','<<travelled[4]<<','<<travelled[5]<<'\n';
    const auto initial_moving=moving[0]+moving[1]+moving[2],final_moving=moving[3]+moving[4]+moving[5];
    const auto initial_distance=travelled[0]+travelled[1]+travelled[2],final_distance=travelled[3]+travelled[4]+travelled[5];
    // Routes and pedestrian trips span several light cycles. Compare complete
    // three-cycle windows to distinguish those waves from irreversible stalls.
    // At least ten percent of the fleet must move throughout the final window.
    require(final_moving>car_count*240U && final_moving>=initial_moving*.5 &&
        final_distance>car_count*30. && final_distance>=initial_distance*.5 &&
        travelled[3]>50. && travelled[4]>50. && travelled[5]>50.,
        "dense traffic lost movement over successive full signal cycles");
}
}
int main() {
    try {persistence_and_safe_motion();distant_handoff_keeps_identity();dense_grid_does_not_gridlock(false);dense_grid_does_not_gridlock(true);dense_grid_does_not_gridlock(true,true);std::cout<<"local road traffic regression passed\n";return 0;}
    catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}

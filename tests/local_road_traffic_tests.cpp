#include "engine/graphics/road_activity.h"
#include "engine/app/population_city_fixture.h"
#include "engine/corridor/corridor_registry.h"
#include "engine/graphics/passenger_fleet_geometry.h"
#include "engine/graphics/commercial_fleet_geometry.h"
#include "engine/graphics/liftback_geometry.h"
#include "engine/graphics/local_traffic_geometry.h"
#include "engine/graphics/junction_traffic_control.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <map>
#include <stdexcept>
#include <vector>
#include <unordered_set>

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
void require_vehicle_separation(const graphics::RoadActorInstanceScene& scene,
    const std::map<std::uint64_t,graphics::RoadActorInstance>& current) {
        // Use each actual fleet body's length and width, including the long
        // commercial vehicles, rather than a shared central approximation.
        std::map<std::uint64_t,std::array<double,2>> dimensions;
        for(const auto& group:scene.groups) {
            const auto style=(group.template_key%graphics::road_actor_templates_per_lod)/4U;
            std::array<double,2> size;
            if(style==1U)size={graphics::product::liftback::length,graphics::product::liftback::width};
            else if(style<4U) {const auto d=graphics::product::passenger_fleet::dimensions_for(static_cast<std::uint8_t>(style));size={d.length,d.width};}
            else {const auto d=graphics::product::commercial_fleet::dimensions(static_cast<std::uint8_t>(style));size={d.length,d.width};}
            for(const auto& actor:group.instances)dimensions.emplace(actor.stable_id,size);
        }
        for(auto left=current.begin();left!=current.end();++left) {
            for(auto right=std::next(left);right!=current.end();++right) {
                const auto& a=left->second;const auto& b=right->second;
                const double ax=std::cos(a.yaw),az=std::sin(a.yaw);
                const double bx=std::cos(b.yaw),bz=std::sin(b.yaw);
                const double dx=b.position[0]-a.position[0],dz=b.position[2]-a.position[2];
                const auto separated=[&](double x,double z) {
                    const auto da=dimensions.at(left->first),db=dimensions.at(right->first);
                    return std::abs(dx*x+dz*z)+1.e-4>=.5*(da[0]*std::abs(ax*x+az*z)+db[0]*std::abs(bx*x+bz*z)+
                        da[1]*std::abs(-az*x+ax*z)+db[1]*std::abs(-bz*x+bx*z));
                };
                require(separated(ax,az)||separated(-az,ax)||separated(bx,bz)||separated(-bz,bx),
                    "acute bend traffic bodies intersected");
            }
        }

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
void stopped_traffic_only_blocks_occupied_crosswalks() {
    using graphics::detail::VehicleFootprint;
    using graphics::detail::crosswalk_obstacle_blocks;
    require(!graphics::detail::crosswalk_progress_is_inside(0.,6.),"waiting walker reserved crossing before admission");
    require(!graphics::detail::crosswalk_progress_is_inside(6.,6.),"finished walker retained crossing reservation");
    require(graphics::detail::crosswalk_progress_is_inside(.1,6.) &&
        graphics::detail::crosswalk_progress_is_inside(5.9,6.),"walking body lost its crossing reservation");
    const VehicleFootprint crosswalk{0.,0.,0.,1.,0.,5.,.4};
    // This car is in the same junction and uses the same road, but leaves
    // the complete walking corridor open. Congestion alone must not block it.
    VehicleFootprint car{0.,4.,0.,0.,1.,2.5,1.};
    require(!crosswalk_obstacle_blocks(crosswalk,car,true,0.),"stopped car outside crossing blocked walkers");
    require(crosswalk_obstacle_blocks(crosswalk,car,true,4.),"approaching car lost crossing reservation");
    require(crosswalk_obstacle_blocks(crosswalk,car,true,0.,true),"queued car lost its pending crossing reservation");
    car.z=2.;
    require(crosswalk_obstacle_blocks(crosswalk,car,true,0.),"car body inside crossing admitted walkers");
    car.axis_x=std::sqrt(.5);car.axis_z=std::sqrt(.5);car.z=1.;
    require(crosswalk_obstacle_blocks(crosswalk,car,false,0.),"turning car overlapping crossing admitted walkers");
    car.z=8.;
    require(!crosswalk_obstacle_blocks(crosswalk,car,false,0.),"unrelated stopped turn blocked walking corridor");
}
void acute_bend_keeps_both_directions_moving(double angle=40.,bool merge=false,bool mixed=false) {
    transport::RoadNetworkSource roads;
    require(roads.add_node({1U,{0.,100.},{}}),"bend node");
    require(roads.add_node({2U,{0.,0.},{}}),"bend node");
    const double radians=angle*3.141592653589793/180.;
    require(roads.add_node({3U,{120.*std::sin(radians),120.*std::cos(radians)},{}}),"bend node");
    if(merge)require(roads.add_node({4U,{-110.,-60.},{}}),"merge node");
    require(roads.add_segment({1U,1U,2U,transport::RoadProfile::Local,transport::RoadDirectionality::TwoWay,300.,1.,{}}),"bend road");
    require(roads.add_segment({2U,2U,3U,transport::RoadProfile::Local,transport::RoadDirectionality::TwoWay,300.,1.,{}}),"bend road");
    std::vector<transport::RoadSegmentTrafficStats> stats{{1U,1U,120.,120.,240.,.35,.35,.35},{2U,1U,120.,120.,240.,.35,.35,.35}};
    if(merge) {
        require(roads.add_segment({3U,4U,2U,transport::RoadProfile::Collector,transport::RoadDirectionality::TwoWay,300.,1.,{}}),"merge road");
        stats.push_back({3U,1U,120.,120.,240.,.35,.35,.35});
    }
    graphics::RoadActivityCache cache;graphics::RoadActivityConfig config;
    config.compact_instances=true;config.persistent_local_traffic=true;
    if(mixed) {
        auto layouts=std::make_shared<std::vector<graphics::RoadActivityRoadLayout>>();
        for(const auto& road:roads.segments()) {
            auto runtime=std::make_shared<const corridor::RuntimeCorridorType>(corridor::built_in_runtime_corridor(
                road.id==2U?corridor::BuiltInCorridorPreset::Japanese4Lane:corridor::BuiltInCorridorPreset::Japanese2Lane));
            graphics::RoadActivityRoadLayout layout;
            layout.segment=road.id;layout.total_width=runtime->total_width;layout.corridor_runtime=runtime;
            layout.minimum_walk_offset=-runtime->left_extent+.3;layout.maximum_walk_offset=runtime->right_extent-.3;
            layout.sidewalk_height=.16;layout.maximum_speed_kmh=30.;
            layout.forward_lane_offset=layout.reverse_lane_offset=100.;
            for(const auto& band:runtime->bands)if(band.type==corridor::CorridorElementType::VehicleLane) {
                const auto centre=(band.minimum_offset+band.maximum_offset)*.5;
                if(band.direction==corridor::CorridorDirection::Forward && std::abs(centre)<std::abs(layout.forward_lane_offset))layout.forward_lane_offset=centre;
                if(band.direction==corridor::CorridorDirection::Backward && std::abs(centre)<std::abs(layout.reverse_lane_offset))layout.reverse_lane_offset=-centre;
            }
            layouts->push_back(layout);
        }
        config.road_layouts=layouts;
    }
    config.minimum_vehicles_per_origin=4U;config.maximum_pedestrians=0U;
    config.boundary_fade_distance=0.;config.minimum_visible_flow=0.;
    graphics::RoadRenderBounds bounds{-150.,-150.,150.,150.};
    graphics::RoadActorInstanceScene scene;graphics::RoadActivityMetrics metrics;
    auto build=[&](double time) {
        static_cast<void>(graphics::build_representative_road_activity(roads,stats,time,nullptr,&bounds,config,&metrics,&cache,&scene));
        return actors(scene);
    };
    auto previous=build(0.);require(previous.size()>=4U,"bend traffic missing");
    const auto count=previous.size();stats.clear();config.minimum_visible_flow=.25;
    std::map<std::uint64_t,double> travelled;
    for(unsigned step=1;step<=3000;++step) {
        const auto current=build(step*.1);require(current.size()==count,"bend deleted traffic");
        for(const auto& [id,actor]:current) {
            const auto& before=previous.at(id);
            const auto distance=std::hypot(actor.position[0]-before.position[0],actor.position[2]-before.position[2]);
            require(distance<2.1,"bend recovery teleported traffic");
            if(step>1500)travelled[id]+=distance;
        }
        require_vehicle_separation(scene,current);
        previous=current;
    }
    for(const auto& [id,distance]:travelled) {
        if(distance<=30.)std::cerr<<"locked angle="<<angle<<" merge="<<merge<<" mixed="<<mixed<<" id="<<id<<" distance="<<distance<<" @ "<<previous.at(id).position[0]<<","<<previous.at(id).position[2]<<"\n";
        require(distance>30.,"acute bend permanently locked a vehicle");
    }
}


void short_link_traffic(double length,bool one_way=false,bool bend=false) {
    transport::RoadNetworkSource roads;
    std::array<transport::RoadWorldPosition,6> points{{{0.,0.},{length,0.},{-100.,0.},{0.,-100.},{length+100.,0.},{length,100.}}};
    if(bend)points={{{0.,0.},{.061,8.281},{-19.55,-100.},{0.,-100.},{.806,108.281},{187.21,22.009}}};
    for(std::size_t i=0;i<points.size();++i)require(roads.add_node({i+1U,points[i],{}}),"short-link node");
    std::vector<transport::RoadSegmentTrafficStats> stats;
    const std::array<std::array<std::uint64_t,2>,5> edges{{{3U,1U},{1U,2U},{2U,5U},{4U,1U},{2U,6U}}};
    for(std::size_t i=0;i<edges.size();++i) {
        if((one_way || bend) && i==3U)continue;
        require(roads.add_segment({i+1U,edges[i][0],edges[i][1],transport::RoadProfile::Local,transport::RoadDirectionality::TwoWay,300.,1.,{}}),"short-link road");
        stats.push_back({i+1U,1U,120.,120.,240.,.35,.35,.35});
    }
    graphics::RoadActivityCache cache;graphics::RoadActivityConfig config;
    config.compact_instances=true;config.persistent_local_traffic=true;
    config.minimum_vehicles_per_origin=one_way?6U:2U;config.maximum_pedestrians=0U;config.boundary_fade_distance=0.;config.minimum_visible_flow=0.;
    if(one_way) {
        stats.resize(1U);
        config.maximum_route_legs=2U;
        auto layouts=std::make_shared<std::vector<graphics::RoadActivityRoadLayout>>();
        graphics::RoadActivityRoadLayout layout;
        layout.segment=2U;
        layout.corridor_runtime=std::make_shared<const corridor::RuntimeCorridorType>(
            corridor::built_in_runtime_corridor(corridor::BuiltInCorridorPreset::JapaneseOneLane));
        layout.total_width=layout.corridor_runtime->total_width;
        layout.minimum_walk_offset=-layout.total_width*.5+.3;layout.maximum_walk_offset=layout.total_width*.5-.3;
        layout.maximum_speed_kmh=20.;layouts->push_back(layout);config.road_layouts=layouts;
    }
    std::size_t one_way_samples=0;
    graphics::RoadRenderBounds bounds{-200.,-200.,200.,200.};
    graphics::RoadActorInstanceScene scene;graphics::RoadActivityMetrics metrics;
    auto build=[&](double time) {
        static_cast<void>(graphics::build_representative_road_activity(roads,stats,time,nullptr,&bounds,config,&metrics,&cache,&scene));return actors(scene);
    };
    auto previous=build(0.);const auto count=previous.size();require(count>3U,"short-link no traffic");
    stats.clear();config.minimum_visible_flow=.25;
    std::map<std::uint64_t,double> travelled;
    for(unsigned step=1;step<=3000;++step) {
        const auto current=build(step*.1);require(current.size()==count,"short-link lost vehicles");
        for(const auto& [id,actor]:current) {
            const auto& before=previous.at(id);
            const auto distance=std::hypot(actor.position[0]-before.position[0],actor.position[2]-before.position[2]);
            require(distance<2.1,"short-link teleported a vehicle");
            if(step>1500)travelled[id]+=distance;
            if(one_way && actor.current_segment==2U && actor.position[0]>5. && actor.position[0]<length-5.) {
                ++one_way_samples;
                require(std::cos(actor.yaw)>.5,"one-lane corridor admitted opposing traffic");
            }
        }
        require_vehicle_separation(scene,current);
        previous=current;
    }
    if(one_way)require(one_way_samples>0,"one-lane connector carried no traffic");
    std::cout<<"Short link: "<<length<<" m, "<<count<<" cars, 300 seconds, one-way="<<one_way<<", shallow bend="<<bend<<", forward samples="<<one_way_samples<<'\n';
    for(const auto& [id,distance]:travelled)if(distance<30.) {
        std::cerr<<"short-link "<<length<<" locked "<<id<<" @ "<<previous.at(id).position[0]<<","<<previous.at(id).position[2]<<"\n";
        require(false,"short-link permanent vehicle stall");
    }
}

void new200k_acute_traffic() {
    auto city=app::make_population_city_blueprint(app::new200k_city_config());
    // The reported junction at (655.971,692) connects a 15.971 m link,
    // a 29.029 m link and the narrow diagonal. Keep the entire real graph
    // so trips can continue naturally after leaving the inspected junctions.
    std::unordered_set<transport::RoadSourceNodeId> narrow_nodes;
    auto layouts=std::make_shared<std::vector<graphics::RoadActivityRoadLayout>>();
    const auto narrow=std::make_shared<const corridor::RuntimeCorridorType>(
        corridor::built_in_runtime_corridor(corridor::BuiltInCorridorPreset::JapaneseOneLane));
    const auto has_return_path=[&](const transport::RoadSourceSegment& excluded) {
        std::vector<transport::RoadSourceNodeId> pending{excluded.to_node};
        std::unordered_set<transport::RoadSourceNodeId> visited{excluded.to_node};
        for(std::size_t i=0;i<pending.size();++i) {
            const auto* node=city.roads.find_node(pending[i]);if(!node)continue;
            for(const auto id:node->connected_segments) {
                if(id==excluded.id)continue;
                const auto* edge=city.roads.find_segment(id);
                if(!edge || (edge->directionality==transport::RoadDirectionality::OneWay && edge->from_node!=node->id))continue;
                const auto next=edge->from_node==node->id?edge->to_node:edge->from_node;
                if(next==excluded.from_node)return true;
                if(visited.insert(next).second)pending.push_back(next);
            }
        }
        return false;
    };
    for(const auto& segment:city.roads.segments()) {
        if(segment.profile!=transport::RoadProfile::Local || segment.id%4U!=1U ||
           city.roads.node_degree(segment.from_node)<2U || city.roads.node_degree(segment.to_node)<2U ||
           narrow_nodes.contains(segment.from_node) || narrow_nodes.contains(segment.to_node) || !has_return_path(segment))continue;
        require(city.roads.update_segment_directionality(segment.id,transport::RoadDirectionality::OneWay),"new200k narrow direction");
        narrow_nodes.insert(segment.from_node);narrow_nodes.insert(segment.to_node);
        graphics::RoadActivityRoadLayout layout;layout.segment=segment.id;layout.corridor_runtime=narrow;
        layout.total_width=narrow->total_width;layout.minimum_walk_offset=-narrow->left_extent+.3;
        layout.maximum_walk_offset=narrow->right_extent-.3;layout.maximum_speed_kmh=20.;layouts->push_back(layout);
    }
    graphics::RoadActivityCache cache;graphics::RoadActivityConfig config;
    config.compact_instances=true;config.persistent_local_traffic=true;config.road_layouts=layouts;
    config.minimum_vehicles_per_origin=3U;config.maximum_pedestrians=0U;
    config.boundary_fade_distance=0.;config.minimum_visible_flow=0.;config.origin_query_margin=0.;
    graphics::RoadRenderBounds bounds{-100.,-100.,10000.,10000.};
    graphics::RoadActorInstanceScene scene;graphics::RoadActivityMetrics metrics;
    std::vector<transport::RoadSegmentTrafficStats> stats;
    for(std::uint64_t id:{443U,444U,689U,442U,472U,426U,427U,1173U,445U,26U})
        stats.push_back({id,1U,120.,120.,240.,.35,.35,.35});
    auto build=[&](double time) {
        static_cast<void>(graphics::build_representative_road_activity(city.roads,stats,time,nullptr,&bounds,config,&metrics,&cache,&scene));
        return actors(scene);
    };
    auto previous=build(0.);const auto count=previous.size();require(count>=6U,"new200k target traffic missing");
    stats.clear();config.minimum_vehicles_per_origin=0U;config.minimum_visible_flow=.25;
    std::map<std::uint64_t,double> travelled;
    for(unsigned step=1;step<=2400;++step) {
        const auto current=build(step*.1);require(current.size()==count,"new200k deleted a visible trip");
        for(const auto& [id,actor]:current) {
            const auto& before=previous.at(id);
            const auto distance=std::hypot(actor.position[0]-before.position[0],actor.position[2]-before.position[2]);
            require(distance<2.1,"new200k recovery teleported traffic");
            if(step>1200)travelled[id]+=distance;
        }
        require_vehicle_separation(scene,current);previous=current;
    }
    std::cout<<"New200K targeted traffic: "<<count<<" cars, 240 seconds\n";
    bool all_moving=true;
    for(const auto& [id,distance]:travelled) {
        if(distance<=30.)std::cerr<<"new200k stopped "<<id<<" @ "<<previous.at(id).position[0]<<","<<previous.at(id).position[2]<<" segment="<<previous.at(id).current_segment<<"\n";
        all_moving=all_moving && distance>30.;
    }
    require(all_moving,"new200k target trip remained permanently stopped");
}

}
int main() {
    try {
        stopped_traffic_only_blocks_occupied_crosswalks();
        persistence_and_safe_motion();distant_handoff_keeps_identity();
        dense_grid_does_not_gridlock(false);dense_grid_does_not_gridlock(true);
        dense_grid_does_not_gridlock(true,true);
        for(double angle:{30.,40.,60.})for(bool merge:{false,true})for(bool mixed:{false,true})
            acute_bend_keeps_both_directions_moving(angle,merge,mixed);
        std::cout<<"Acute matrix: 12 conditions, 300 seconds each\n";
        short_link_traffic(8.28);short_link_traffic(16.);short_link_traffic(27.5);short_link_traffic(27.5,true);
        short_link_traffic(8.28,false,true);new200k_acute_traffic();
        std::cout<<"local road traffic regression passed\n";return 0;
    } catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}

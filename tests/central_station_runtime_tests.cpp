#include "engine/graphics/road_render.h"
#include "engine/rail/station_pedestrian_runtime.h"
#include "engine/graphics/rail_station_information.h"
#include "engine/graphics/station_pedestrian_render.h"
#include "engine/rail/station_pedestrian_routes.h"
#include "station_pedestrian_test_fixture.h"
#include <chrono>
#include <iostream>
#include <set>
using namespace metroplex;
using station_pedestrian_test::require;
int main(){try {
    terrain::TerrainHeightfield terrain(station_pedestrian_test::flat_config());
    (void)terrain.update_residency(0,0,24);
    rail::RailNetwork network;rail::RailVehicleRuntime trains;
    const auto a=network.add_station(0,0,"Central",terrain,2,rail::RailElevationMode::Surface,{},rail::RailStationLayout::CentralTenCar,0,205);
    const auto b=network.add_station(600,0,"East",terrain,2,rail::RailElevationMode::Surface,{},rail::RailStationLayout::CentralTenCar,0,205);
    require(a&&b,"stations");
    const auto port=network.station_port(b,0,0);
    const auto depot=network.add_depot(port->x,port->z,terrain,8);
    std::array<rail::RailServiceId,4> services{};
    for(unsigned track=0;track<4;++track) {
        const auto ap=network.station_port(a,track,1),bp=network.station_port(b,track,0);
        rail::RailTrackPlacementRequest request{};request.start_x=ap->x;request.start_z=ap->z;request.end_x=bp->x;request.end_z=bp->z;
        const auto edge=network.build_track(request,terrain);require(edge.success(),"physical track connection");
        const auto as=network.station_stop(a,track),bs=network.station_stop(b,track);
        const std::array<rail::RailServiceStop,2> stops{{{a,as->node_id,0,track},{b,bs->node_id,0,track}}};
        const std::array<rail::RailEdgeId,1> edges{edge.edge};
        const auto service=network.create_service("Track "+std::to_string(track+1),rail::RailServiceType::Local,stops,edges);
        require(service!=0,"create service track="+std::to_string(track));
        require(network.assign_depot(service,depot),"assign depot track="+std::to_string(track));
        require(network.assign_trainsets(service,1),"assign train track="+std::to_string(track));
        require(network.set_service_state(service,rail::RailOperatingState::Active),"activate track="+std::to_string(track));
        services[track]=service;require(trains.bind_service(network,service,rail::default_rail_service_motion_spec).success(),"runtime bind");
    }
    auto state=network.capture_persistent_state();for(auto& station:state.stations){station.waiting_passengers=64;station.usage=240;}
    require(network.restore_persistent_state(state),"restore aggregate waiting");
    transport::RoadNetworkSource roads;
    transport::RoadSourceNode from{},to{};from.id=1;from.position={-80,-25.35};to.id=2;to.position={80,-25.35};
    require(roads.add_node(from)&&roads.add_node(to),"sidewalk nodes");
    transport::RoadSourceSegment road{};road.id=1;road.from_node=1;road.to_node=2;road.profile=transport::RoadProfile::Local;
    require(roads.add_segment(road),"sidewalk");
    rail::StationPedestrianRuntimeConfig config{};config.maximum_agents_per_station=48;config.maximum_agents=48;
    rail::StationPedestrianRuntime people(graphics::road_pedestrian_access_query(),config);
    people.synchronize(network,roads,terrain);
    for(const auto& status:people.station_status())if(status.station_id==a)std::cout<<"support="<<int(status.support)<<'\n';
    require(people.supports_station(a),"Central connected route not supported");
    transport::RoadNetworkSource front_roads;from.position={-80,39.0};to.position={80,39.0};
    require(front_roads.add_node(from)&&front_roads.add_node(to)&&front_roads.add_segment(road),"front sidewalk");
    rail::StationPedestrianRuntime front_people(graphics::road_pedestrian_access_query(),config);front_people.synchronize(network,front_roads,terrain);
    require(front_people.supports_station(a),"main entrance is not connected");
    const auto front_routes=rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),network.stations().front(),0,0,&front_roads,&terrain,{}, {},&network);
    require(front_routes.sidewalk.connected()&&front_routes.definition.nodes[front_routes.sidewalk.entrance_node].position.z>0,"front road uses opposite entrance");
    const auto anchors=graphics::rail_station_information_anchors(network);
    require(anchors.size()==8,"two Central stations need eight track boards");
    const std::array<const rail::RailVehicleRuntime*,1> inputs{&trains};
    const auto snapshot=graphics::build_rail_station_information(network,inputs,anchors);
    for(const auto& board:snapshot.boards) {
        require(board.anchor.track_index>=0&&board.anchor.track_index<4,"board lost physical track");
        const unsigned track=static_cast<unsigned>(board.anchor.track_index);
        require(board.anchor.platform==track/2,"board assigned to wrong island");
        require(board.line_name=="Track "+std::to_string(track+1),"sibling track contaminated board");
        require(board.row_count>0,"known service has no live departure/arrival row");
        for(std::size_t row=0;row<board.row_count;++row)require(board.rows[row].track_index==track&&board.rows[row].service_id==services[track],"live row on wrong boarding edge");
        const auto& station=network.stations()[board.anchor.station_id==a?0:1];
        const auto guide=graphics::rail_station_service_guide(network,station,track/2,static_cast<int>(track));
        require(guide.line_name==board.line_name,"static and live route disagree");
    }
    const auto before=network.capture_persistent_state();std::set<unsigned> waiting,boarding,alighting;
    const auto start=std::chrono::steady_clock::now();
    const std::array<const rail::RailVehicleRuntime*,0> absent{};
    for(unsigned tick=0;tick<600;++tick) {
        people.tick(network,absent);
        for(const auto& agent:people.agents()) {
            require(agent.track_index<4,"track array overflow");waiting.insert(agent.track_index);
            require(agent.phase!=rail::StationPedestrianPhase::Boarding&&agent.phase!=rail::StationPedestrianPhase::Alighting,"no train invented boarding");
        }
    }
    const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    require(waiting.size()==4,"representatives failed to reach all four queues");
    graphics::StationPedestrianRenderStats draw_stats{};
    const auto draw_begin=std::chrono::steady_clock::now();
    const auto drawn=graphics::build_station_pedestrian_mesh(people,1.,nullptr,graphics::CorridorRenderLod::Near,&draw_stats);
    const auto draw_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-draw_begin).count();
    require(draw_stats.rendered_agents<=48&&draw_stats.invalid_agents==0,"draw budget or invalid citizens");
    std::vector<double> warm_render;
    for(unsigned sample=0;sample<20;++sample) {
        const auto begin=std::chrono::steady_clock::now();
        const auto mesh=graphics::build_station_pedestrian_mesh(people);
        warm_render.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count());
        require(mesh.vertices.size()==drawn.vertices.size(),"unstable representative mesh count");
    }
    std::sort(warm_render.begin(),warm_render.end());
    std::cout<<"representative_mesh agents="<<draw_stats.rendered_agents<<" vertices="<<drawn.vertices.size()<<" triangles="<<drawn.indices.size()/3<<" cold_build_ms="<<draw_ms<<" warm_median_ms="<<warm_render[10]<<" warm_p95_ms="<<warm_render[19]<<'\n';
    const auto after=network.capture_persistent_state();
    require(before.stations.front().waiting_passengers==after.stations.front().waiting_passengers&&before.stations.front().usage==after.stations.front().usage,"visual citizens double counted");
    bool main_stairs_seen=false,main_gate_seen=false;
    for(unsigned tick=0;tick<6000;++tick) {
        network.tick(tick+1);require(trains.tick(network).invalid_vehicles==0,"train invalid");people.tick(network,inputs);front_people.tick(network,inputs);
        for(const auto& agent:front_people.agents()) {
            main_gate_seen|=agent.phase==rail::StationPedestrianPhase::TicketGate;
            main_stairs_seen|=agent.position.x<-3.35&&agent.position.x>-6.75&&agent.position.z>14.6&&agent.position.z<19.6&&agent.position.y>.5&&agent.position.y<5.5;
        }
        for(const auto& agent:people.agents())if(agent.phase==rail::StationPedestrianPhase::Alighting)alighting.insert(agent.track_index);
        for(const auto& agent:people.agents())if(agent.phase==rail::StationPedestrianPhase::Boarding || agent.phase==rail::StationPedestrianPhase::Alighting) {
            if(agent.phase==rail::StationPedestrianPhase::Boarding)boarding.insert(agent.track_index);
            const double track=rail::rail_station_track_offset(rail::RailStationLayout::CentralTenCar,agent.track_index);
            const double side=rail::rail_station_boarding_side(rail::RailStationLayout::CentralTenCar,agent.track_index);
            require((agent.position.z-track)*side>0,"boarding crosses wrong side of track");
        }
    }
    require(main_stairs_seen&&main_gate_seen,"main entrance did not walk through gate and stair room");
    require(boarding.size()==4,"not every physical service boarded representatives");
    const std::array<rail::RailDemandLocation,2> demand{{
        {0,0,50000,30000,30000,10000,0},{600,0,50000,30000,30000,10000,1}}};
    network.update_passenger_demand(demand,2);
    require(!network.demand().stations.empty()&&network.demand().stations.front().alightings>0,"actual aggregate alighting demand");
    for(unsigned tick=6000;tick<12000;++tick) {
        network.tick(tick+1);require(trains.tick(network).invalid_vehicles==0,"alighting runtime invalid");people.tick(network,inputs);
        for(const auto& agent:people.agents())if(agent.phase==rail::StationPedestrianPhase::Alighting) {
            alighting.insert(agent.track_index);
            const double center=rail::rail_station_track_offset(rail::RailStationLayout::CentralTenCar,agent.track_index);
            require((agent.position.z-center)*rail::rail_station_boarding_side(rail::RailStationLayout::CentralTenCar,agent.track_index)>0,"alighting uses wrong side");
        }
    }
    if(alighting.size()!=4) {
        std::cerr<<"alighting tracks=";for(auto track:alighting)std::cerr<<track<<',';
        std::cerr<<" agents="<<people.agents().size()<<" spawned="<<people.statistics().spawned<<" alighted="<<people.statistics().alighted<<" waiting="<<network.demand().stations.front().waiting<<" flow="<<network.demand().stations.front().alightings<<'\n';
        for(const auto& agent:people.agents())std::cerr<<agent.id<<":"<<int(agent.phase)<<":"<<agent.track_index<<" @"<<agent.position.x<<","<<agent.position.y<<","<<agent.position.z<<'\n';
    }
    require(alighting.size()==4,"not every physical service alighted representatives");
    require(people.agents().size()<=48,"presentation cap changed");
    const auto revision=people.visual_revision();
    for(const auto service:services)require(network.set_service_state(service,rail::RailOperatingState::Suspended),"suspend for extension");
    const auto extension=network.extend_station(a,245);require(extension.success(),"runtime extension: "+extension.error);
    for(const auto service:services)require(network.set_service_state(service,rail::RailOperatingState::Active),"resume after extension");
    people.synchronize(network,roads,terrain);
    require(people.visual_revision()>revision&&people.supports_station(a),"extension kept stale graph");
    std::cout<<"four-track queues, exact service boards, correct sill direction, aggregate isolation, extension passed; agents="<<people.agents().size()<<" tick_mean_ms="<<elapsed/600<<" boarded="<<people.statistics().boarded<<" alighted="<<people.statistics().alighted<<'\n';
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}

#pragma once

#include "engine/graphics/rail_render.h"
#include "engine/transport/road_network_source.h"

#include <array>
#include <cmath>
#include <stdexcept>
#include <string>

namespace metroplex::station_pedestrian_test {
inline void require(bool value,const std::string& message) {
    if(!value) throw std::runtime_error(message);
}
inline terrain::TerrainConfig flat_config() {
    terrain::TerrainConfig config{};
    config.fixture=terrain::TerrainFixture::Flat;
    config.water_level=-100;
    config.amplitude=0;
    return config;
}

// Genuine stock service on explicit physical track zero. All boarding phases
// in integration/capture tests come from RailVehicleRuntime, not a synthetic
// repeating clock or a fabricated dwelling pose.
struct Fixture {
    terrain::TerrainHeightfield terrain{flat_config()};
    rail::RailNetwork network;
    rail::RailVehicleRuntime runtime;
    transport::RoadNetworkSource roads;
    rail::RailStationId a=0,b=0;
    rail::RailServiceId service=0;
    double angle=0, length=65;
    std::uint64_t tick=0;
    graphics::RoadRenderBounds bounds{};

    std::array<double,2> world(double u,double v) const {
        return {std::cos(angle)*u-std::sin(angle)*v,
            std::sin(angle)*u+std::cos(angle)*v};
    }
    explicit Fixture(double platform_length=65,double heading=0,unsigned parity=1,
        bool install_modules=false,double waiting=48,double usage=240)
        :angle(heading),length(platform_length) {
        (void)terrain.update_residency(0,0,24U);
        auto initial=network.capture_persistent_state();
        initial.next_station_id=parity;
        require(network.restore_persistent_state(initial),"initial parity fixture");
        auto other=world(600,0);
        a=network.add_station(0,0,"South station",terrain,2,
            rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar,angle,65);
        b=network.add_station(other[0],other[1],"North station",terrain,2,
            rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar,angle,65);
        require(a&&b,"station creation");
        if(length!=65) {
            require(network.extend_station(a,length).success(),"extend first platform");
            require(network.extend_station(b,length).success(),"extend second platform");
        }
        if(install_modules) {
            require(network.add_station_module(a,rail::RailStationModuleKind::Shop,
                rail::rail_station_shop_slot).success(),"install shop");
            require(network.add_station_module(a,rail::RailStationModuleKind::ElevatorSet,
                rail::rail_station_elevator_slot).success(),"install static lifts");
        }
        const auto ap=network.station_port(a,0,1),bp=network.station_port(b,0,0);
        require(ap&&bp,"physical station ports");
        rail::RailTrackPlacementRequest track_request{};
        track_request.start_x=ap->x;track_request.start_z=ap->z;
        track_request.end_x=bp->x;track_request.end_z=bp->z;
        auto track=network.build_track(track_request,terrain);
        require(track.success(),"connect physical track zero");
        const auto as=network.station_stop(a,0),bs=network.station_stop(b,0);
        require(as&&bs,"physical station stops");
        const std::array<rail::RailServiceStop,2> stops{{{a,as->node_id,0,0},{b,bs->node_id,0,0}}};
        const std::array<rail::RailEdgeId,1> edges{track.edge};
        service=network.create_service("Local",rail::RailServiceType::Local,stops,edges);
        const auto depot=network.add_depot(bp->x,bp->z,terrain,8);
        require(service&&depot&&network.assign_depot(service,depot)&&
            network.assign_trainsets(service,1)&&
            network.set_service_state(service,rail::RailOperatingState::Active),"activate service");
        set_aggregate(waiting,usage);
        require(runtime.bind_service(network,service,rail::default_rail_service_motion_spec).success(),
            "bind real three-car runtime");
        const double reach=length*.5+30;
        bounds={-reach,-reach,reach,reach};
    }
    void set_aggregate(double waiting,double usage) {
        auto state=network.capture_persistent_state();
        for(auto& station:state.stations) {
            station.waiting_passengers=waiting;
            station.usage=usage;
        }
        require(network.restore_persistent_state(state),"restore aggregate fixture");
    }
    void generate_demand(double residents=50000) {
        network.tick(tick);
        const auto other=world(600,0);
        const std::array<rail::RailDemandLocation,2> locations{{
            {0,0,residents,residents*.6,residents*.6,residents*.2,0},
            {other[0],other[1],residents,residents*.6,residents*.6,residents*.2,1}}};
        network.update_passenger_demand(locations,2);
        require(network.demand().stations.size()==2&&network.demand().stations.front().alightings>0&&
            network.demand().stations.front().waiting>0,"actual aggregate demand fixture");
    }
    void advance() {
        network.tick(++tick);
        require(runtime.tick(network).invalid_vehicles==0,"real runtime became invalid");
    }
    void connect_sidewalk(double gap=0,transport::RoadProfile profile=transport::RoadProfile::Local,
        bool bridge=false) {
        const double side=(a&1U)?1.:-1.;
        const auto first=world(-40,side*(14.05+gap)),last=world(50,side*(14.05+gap));
        roads={};
        transport::RoadSourceNode from{},to{};
        from.id=1;from.position={first[0],first[1]};
        to.id=2;to.position={last[0],last[1]};
        require(roads.add_node(from)&&roads.add_node(to),"road fixture nodes");
        transport::RoadSourceSegment segment{};
        segment.id=1;segment.from_node=1;segment.to_node=2;segment.profile=profile;
        if(bridge) {
            segment.grade=transport::RoadGrade::GradeSeparated;
            segment.elevation_mode=transport::RoadElevationMode::Fixed;
            segment.fixed_elevation=5;
        }
        require(roads.add_segment(segment),"road fixture sidewalk");
    }
};
} // namespace metroplex::station_pedestrian_test

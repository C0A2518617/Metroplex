#pragma once
#include "engine/graphics/rail_render.h"
#include <cmath>
#include <stdexcept>

namespace cant_fixture {
using namespace metroplex;
inline rail::RailPersistentState alignment(double mirror=1.,double rotation=0.,double grade=0.,bool straight=false) {
    rail::RailPersistentState state;
    constexpr unsigned count=300;
    for(unsigned i=0;i<=count;++i) {
        const double t=(static_cast<double>(i)-150.)*.01;
        const double x=straight?t*400.:400.*std::sin(t),z=straight?0.:mirror*400.*(1.-std::cos(t));
        state.nodes.push_back({i+1,x*std::cos(rotation)-z*std::sin(rotation),
            x*std::sin(rotation)+z*std::cos(rotation),grade*t*400.});
        if(i) {
            const auto& a=state.nodes[i-1];const auto& b=state.nodes[i];
            rail::RailEdge e;e.id=i;e.from=i;e.to=i+1;e.length=std::hypot(b.x-a.x,b.z-a.z);
            e.maximum_speed_kmh=60.;e.elevation_mode=rail::RailElevationMode::Surface;
            state.edges.push_back(e);
        }
    }
    state.next_node_id=count+2;state.next_edge_id=count+1;return state;
}
inline rail::RailNetwork network(const rail::RailPersistentState& state) {
    rail::RailNetwork result;std::string error;
    if(!result.restore_persistent_state(state,&error))throw std::runtime_error(error);
    return result;
}
struct Live {
    terrain::TerrainHeightfield terrain;
    rail::RailNetwork network;
    rail::RailVehicleRuntime runtime;
    rail::RailServiceId service=0;
    Live(double grade=0.) : terrain([]{terrain::TerrainConfig c;c.fixture=terrain::TerrainFixture::Flat;c.water_level=-100.;return c;}()),network(cant_fixture::network(alignment())) {
        (void)terrain.update_residency(0.,200.,24U);
        const auto initial=network.capture_persistent_state();
        const auto a=initial.nodes.front(),b=initial.nodes.back();
        const auto sa=network.add_station(a.x,a.z,"Cant A",terrain);
        const auto sb=network.add_station(b.x,b.z,"Cant B",terrain);
        std::vector<rail::RailEdgeId> route;for(const auto& e:initial.edges)route.push_back(e.id);
        service=network.create_service("Curve",rail::RailServiceType::Local,std::vector<rail::RailStationId>{sa,sb},route);
        const auto depot=network.add_depot(a.x,a.z,terrain,2);
        if(!sa||!sb)throw std::runtime_error("fixture stations");
        if(!service)throw std::runtime_error("fixture create service");
        if(!network.assign_depot(service,depot))throw std::runtime_error("fixture assign depot "+std::to_string(depot));
        if(!network.assign_trainsets(service,1))throw std::runtime_error("fixture assign trainset");
        if(!network.set_service_state(service,rail::RailOperatingState::Active))throw std::runtime_error("fixture activate");
        if(grade!=0.) {
            auto graded=network.capture_persistent_state();
            for(auto& n:graded.nodes)n.elevation=n.x*grade;
            for(auto& st:graded.stations)st.elevation=st.x*grade;
            for(auto& depot_state:graded.depots)depot_state.elevation=depot_state.x*grade;
            if(!network.restore_persistent_state(graded))throw std::runtime_error("grade restore");
        }
        if(!runtime.bind_service(network,service,rail::default_rail_service_motion_spec,1).success())throw std::runtime_error("fixture bind");
        auto saved=runtime.capture_persistent_state();
        saved.vehicles[0].route_index=149;saved.vehicles[0].metres_along_route_edge=2.5;
        saved.vehicles[0].status=rail::RailVehicleStatus::Running;saved.vehicles[0].speed_metres_per_second=0.;
        saved.vehicles[0].dwell_remaining_seconds=0.;saved.vehicles[0].dwelling_station_id=0;
        if(!runtime.restore_persistent_state(network,saved))throw std::runtime_error("fixture restore");
    }
};
}

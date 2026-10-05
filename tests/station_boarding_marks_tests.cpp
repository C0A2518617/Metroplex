#include "engine/graphics/rail_station_boarding_marks.h"
#include "engine/rail/rail_vehicle_runtime.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace metroplex;
namespace {
void require(bool value,const char*message){if(!value)throw std::runtime_error(message);}
struct Fixture {
    terrain::TerrainHeightfield terrain;
    rail::RailNetwork network;
    rail::RailStationId a{},b{};
    rail::RailServiceId service{};
    Fixture(double length=65.):terrain([]{terrain::TerrainConfig c;c.fixture=terrain::TerrainFixture::Flat;c.water_level=-100;return c;}()) {
        (void)terrain.update_residency(200,0,16U);
        a=network.add_station(0,0,"A",terrain,2U,rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar,0.,length);
        b=network.add_station(400,0,"B",terrain,2U,rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar,0.,length);
        const auto ap=network.station_port(a,0,1),bp=network.station_port(b,0,0);
        require(ap&&bp,"ports");
        const auto track=network.build_track({ap->x,ap->z,bp->x,bp->z},terrain);require(track.success(),"track");
        const auto as=network.station_stop(a,0),bs=network.station_stop(b,0);
        const std::array<rail::RailServiceStop,2> stops{{{a,as->node_id,0,0},{b,bs->node_id,0,0}}};
        const std::array<rail::RailEdgeId,1> route{track.edge};
        service=network.create_service("Generic",rail::RailServiceType::Local,stops,route);
        const auto depot=network.add_depot(ap->x,ap->z,terrain,4U);
        require(service&&depot&&network.assign_depot(service,depot)&&network.assign_trainsets(service,1U),"fleet");
        require(network.set_service_state(service,rail::RailOperatingState::Active),"active");
    }
    graphics::StationBoardingMarks marks(unsigned track=0)const{return graphics::station_boarding_marks(network,network.stations().front(),track);}
};
void checks() {
    for(double length:{65.,165.,205.,245.,305.}) {
        Fixture f(length);const auto marks=f.marks();require(marks.valid&&marks.car_count==3U,"generic car count must remain actual3 at every platform length");
        require(std::abs(marks.front_stop_offset-29.96)<1e-8,"front stop physical envelope");
        require(!f.marks(1).valid,"unserved platform must not advertise boarding positions");
        for(unsigned car=0;car<3;++car)for(unsigned door=0;door<4;++door){
            const double expected=(static_cast<double>(car)-1.)*(rail::generic_commuter_car_length_metres+rail::train_coupling_gap_metres)+rail::commuter_door_offsets_metres[door];
            require(std::abs(marks.door_offsets[car*4+door]-expected)<1e-9,"door marks differ from actual shared car geometry");
            require(std::abs(expected)<length*.5,"door mark outside platform");
        }
        rail::RailVehicleRuntime runtime;require(runtime.bind_service(f.network,f.service,rail::default_rail_service_motion_spec).success(),"actual runtime bind");
        require(!runtime.states().empty(),"runtime states missing");
        const auto poses=runtime.poses();require(!poses.empty()&&poses.front().valid,"actual pose");
        require(std::abs(poses.front().x)<1e-8,"actual stopped train centre differs from mark origin");
    }
    Fixture f;const auto original=f.network.capture_persistent_state();
    unsigned edit_case=0; auto restore=[&](auto edit){auto s=original;edit(s);std::string error;++edit_case;if(!f.network.restore_persistent_state(s,&error))throw std::runtime_error("edited fixture "+std::to_string(edit_case)+": "+error);};
    restore([](auto&s){s.services[0].state=rail::RailOperatingState::Suspended;});require(!f.marks().valid,"suspended service marked");
    restore([](auto&s){s.services[0].assigned_trainsets=0U;});require(!f.marks().valid,"empty fleet marked");
    restore([](auto&s){s.services[0].motion.train_length_metres=60.51;});require(!f.marks().valid,"authored/custom length inferred asgeneric");
    restore([](auto&s){s.services[0].vehicle_capacity=300;});require(!f.marks().valid,"custom capacity inferred asgeneric");
    restore([](auto&s){s.services[0].vehicle_asset={assets::make_test_asset_uuid(42),1U};});require(!f.marks().valid,"authored asset door pattern guessed");
    restore([](auto&s){auto other=s.services[0];other.id=s.next_service_id++;other.line_id=other.id;other.motion.train_length_metres=60.51;s.services.push_back(other);});
    require(!f.marks().valid,"mixed unknown stock must suppress permanent-looking markers");
    require(f.network.restore_persistent_state(original),"restore original");require(f.marks().valid,"valid marks didnot recover");
    auto station=f.network.stations().front();station.layout=rail::RailStationLayout::CentralTenCar;
    require(!graphics::station_boarding_marks(f.network,station,0).valid,"other layout marked");
    station=f.network.stations().front();station.elevation_mode=rail::RailElevationMode::Elevated;
    require(!graphics::station_boarding_marks(f.network,station,0).valid,"elevated variant marked");
    // A valid three-station service can pass the middle platform without stopping.
    (void)f.terrain.update_residency(400,0,20U);
    const auto c=f.network.add_station(800,0,"C",f.terrain,2U,rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar);
    const auto bp=f.network.station_port(f.b,0,1),cp=f.network.station_port(c,0,0);
    require(bp&&cp,"third station ports");
    const auto edge=f.network.build_track({bp->x,bp->z,cp->x,cp->z},f.terrain);require(edge.success(),"third approach");
    auto through=f.network.capture_persistent_state();const auto cs=f.network.station_stop(c,0);
    through.services[0].stops.push_back(c);through.services[0].stop_points.push_back({c,cs->node_id,0,0});
    through.services[0].route_edges.push_back(edge.edge);through.services[0].stopping_pattern={true,false,true};
    std::string error;require(f.network.restore_persistent_state(through,&error),"valid through-station route");
    require(!graphics::station_boarding_marks(f.network,f.network.stations()[1],0).valid,"passing service must not mark middle doors");
    require(f.marks().valid,"stopping terminal must keep truthful marks");

}
}
int main(){try{checks();std::cout<<"Truthful generic boarding marks passed\n";}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}

#include "engine/persistence/world_save.h"
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
namespace { void require(bool value,const char* message){if(!value)throw std::runtime_error(message);} }
int main(){try{
    using namespace metroplex;
    auto state=std::make_unique<persistence::WorldSaveState>();
    auto& transport=state->regional_transport;
    transport.connections={{1,transport::OutsideConnectionKind::Sea,{-1000,0,0},"松崎航路",true},
        {2,transport::OutsideConnectionKind::Air,{2000,400,0},"地域航空路",true}};
    transport.facilities={{3,transport::RegionalTransportKind::BusStop,{0,2,0},0,"住宅前",true},
        {4,transport::RegionalTransportKind::BusStop,{200,2,0},0,"商店街",true},
        {5,transport::RegionalTransportKind::Harbor,{-50,.4,0},1.5,"松崎港",true},
        {6,transport::RegionalTransportKind::Airfield,{400,3,0},0,"松崎飛行場",true},
        {8,transport::RegionalTransportKind::CargoPort,{-50,1.15,420},1.5,"コンテナ港",true},
        {9,transport::RegionalTransportKind::RegionalAirport,{700,3,0},0,"地方空港",true}};
    transport.facilities[1].bus_curb={42,201.5,3.25,transport::BusStopStyle::Shelter};
    transport.lines={{7,"町内線",{3,4},3,false,127.5}};
    transport.next_id=10;transport.elapsed_seconds=377.25;transport.passenger_journeys=141.5;transport.external_arrivals=14;transport.fares=.352;
    persistence::SaveError error;std::ostringstream output(std::ios::binary);
    require(persistence::write_world(output,*state,nullptr,&error),error.message.c_str());
    const auto bytes=output.str();std::istringstream input(bytes,std::ios::binary);
    auto restored=std::make_unique<persistence::WorldSaveState>();
    require(persistence::load_world(input,bytes.size(),*restored,nullptr,&error),error.message.c_str());
    require(persistence::authoritative_state_hash(*state)==persistence::authoritative_state_hash(*restored),"transport world hash roundtrip");
    const auto& saved=restored->regional_transport;
    require(saved.connections.size()==2&&saved.facilities.size()==6&&saved.lines.size()==1,"all physical transport objects survive");
    require(saved.lines[0].stops==transport.lines[0].stops&&saved.lines[0].buses==3&&!saved.lines[0].enabled,"route order, fleet and suspension survive");
    require(saved.elapsed_seconds==377.25&&saved.lines[0].passengers==127.5&&saved.fares==.352,"phase and accounting survive");
    require(saved.facilities[2].name=="松崎港"&&saved.next_id==10,"UTF-8 names and ID sequence survive");
    require(saved.facilities[4].kind==transport::RegionalTransportKind::CargoPort &&
        saved.facilities[5].kind==transport::RegionalTransportKind::RegionalAirport,
        "large terminals round-trip without changing the legacy facility kinds");
    require(saved.facilities[0].bus_curb.style==transport::BusStopStyle::LegacyShelter &&
        saved.facilities[1].bus_curb.segment==42 && saved.facilities[1].bus_curb.center_x==201.5 &&
        saved.facilities[1].bus_curb.center_z==3.25 && saved.facilities[1].bus_curb.style==transport::BusStopStyle::Shelter,
        "legacy and curb-bound bus stops both round-trip");
    state->regional_transport.lines[0].stops[0]=999;
    std::ostringstream invalid;require(!persistence::write_world(invalid,*state,nullptr,&error),"dangling stops cannot be saved");
    require(invalid.str().empty(),"invalid transport cannot partly overwrite a save");
    std::cout<<"Regional transport save tests passed\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}

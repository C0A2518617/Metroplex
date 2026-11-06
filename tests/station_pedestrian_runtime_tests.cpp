#include "engine/graphics/road_render.h"
#include "engine/rail/station_pedestrian_runtime.h"
#include "station_pedestrian_test_fixture.h"

#include <algorithm>
#include <array>
#include <iostream>
#include <limits>
#include <set>

using namespace metroplex;
using namespace station_pedestrian_test;
namespace {
void invariants() {
    Fixture fixture;fixture.connect_sidewalk();
    rail::StationPedestrianRuntime a(graphics::road_pedestrian_access_query()),b(graphics::road_pedestrian_access_query());
    const auto original=fixture.network.capture_persistent_state();
    a.synchronize(fixture.network,fixture.roads,fixture.terrain);
    b.synchronize(fixture.network,fixture.roads,fixture.terrain);
    require(a.supports_station(fixture.a),"connected supported station missing");
    const std::array<const rail::RailVehicleRuntime*,0> absent{};
    bool saw_short_stride=false;
    for(unsigned tick=0;tick<600U;++tick) {
        // Absent trains must never create boarding or alighting cycles.
        a.tick(fixture.network,absent);b.tick(fixture.network,absent);
        require(a.agents().size()==b.agents().size(),"identical fixed ticks changed count");
        std::set<std::uint64_t> identities;
        for(std::size_t i=0;i<a.agents().size();++i) {
            const auto& x=a.agents()[i];const auto& y=b.agents()[i];
            require(x==y,"fixed-tick determinism failed");
            require(x.stride_scale==.25||x.stride_scale==1.,"unbounded gait stride scale");
            require(std::abs((x.gait_metres-x.previous_gait_metres)*x.stride_scale-
                (x.travelled_metres-x.previous_travelled_metres))<1.e-8,"short-stride gait lost planted-foot distance");
            saw_short_stride|=x.walking_speed>0.&&x.stride_scale==.25;
            require(identities.insert(x.id).second,"duplicate stable pedestrian identity");
            require(x.phase!=rail::StationPedestrianPhase::Boarding&&x.phase!=rail::StationPedestrianPhase::Alighting,
                "absent train fabricated an exchange");
            const double moved=std::hypot(std::hypot(x.position.x-x.previous_position.x,x.position.z-x.previous_position.z),x.position.y-x.previous_position.y);
            require(moved<=.081,"fixed-tick motion teleported");
        }
        require(a.agents().size()<=a.config().maximum_agents,"global presentation cap failed");
    }
    require(!a.agents().empty(),"aggregate waiting produced no visible representatives");
    require(saw_short_stride,"crowded walking never selected bounded short-step gait");
    require(a.statistics().boarded==0&&a.statistics().alighted==0,"absent vehicle changed presentation exchange counters");
    const auto after=fixture.network.capture_persistent_state();
    require(after.stations.size()==original.stations.size()&&after.services.size()==original.services.size(),"authority shape mutated");
    for(std::size_t i=0;i<after.stations.size();++i)
        require(after.stations[i].waiting_passengers==original.stations[i].waiting_passengers&&
            after.stations[i].usage==original.stations[i].usage,"presentation mutated demand");
    const auto revision=a.visual_revision(),ticks=a.statistics().ticks;
    const auto agents=std::vector<rail::StationPedestrianAgent>(a.agents().begin(),a.agents().end());
    for(unsigned i=0;i<30;++i)a.synchronize(fixture.network,fixture.roads,fixture.terrain);
    require(a.visual_revision()==revision&&a.statistics().ticks==ticks,"paused synchronize advanced animation");
    for(std::size_t i=0;i<agents.size();++i)require(agents[i].position==a.agents()[i].position&&agents[i].id==a.agents()[i].id,"paused identity or motion changed");
    const auto previous_identity_epoch=a.identity_epoch();
    a.reset();require(a.identity_epoch()!=previous_identity_epoch,"reset reused passenger identity epoch");
    a.synchronize(fixture.network,fixture.roads,fixture.terrain);
    rail::StationPedestrianRuntime fresh(graphics::road_pedestrian_access_query());fresh.synchronize(fixture.network,fixture.roads,fixture.terrain);
    for(unsigned i=0;i<30;++i){a.tick(fixture.network,absent);fresh.tick(fixture.network,absent);}
    require(a.agents().size()==fresh.agents().size(),"reset did not reconstruct deterministically");
    for(std::size_t i=0;i<a.agents().size();++i)require(a.agents()[i].id==fresh.agents()[i].id&&a.agents()[i].position==fresh.agents()[i].position,"save/load presentation reset leaked old state");
    fixture.set_aggregate(0.,0.);a.synchronize(fixture.network,fixture.roads,fixture.terrain);
    a.tick(fixture.network,absent);
    require(std::any_of(a.agents().begin(),a.agents().end(),[](const auto& person){
        return person.phase==rail::StationPedestrianPhase::Exiting;
    }),"decreased aggregate waiting did not retire queued representatives through exit");
    require(a.statistics().alighted==0&&a.statistics().boarded==0,"demand retirement fabricated train exchange");
    require(fixture.network.set_service_state(fixture.service,rail::RailOperatingState::Suspended),"suspend service");
    a.tick(fixture.network,absent);
    require(a.agents().empty(),"forgotten synchronization retained stale service routes");
}
void generic_portal_and_margin() {
    const auto at_remaining=[](Fixture& fixture,double remaining) {
        auto state=fixture.runtime.capture_persistent_state();
        require(!state.vehicles.empty(),"portal fixture lacks a real vehicle");
        state.vehicles.front().dwell_remaining_seconds=remaining;
        require(fixture.runtime.restore_persistent_state(fixture.network,state),"restore bounded real dwell");
    };
    Fixture late(65,0,1,false,1,0);late.connect_sidewalk();at_remaining(late,4.75);
    rail::StationPedestrianRuntime waiting(graphics::road_pedestrian_access_query());waiting.synchronize(late.network,late.roads,late.terrain);
    const std::array<const rail::RailVehicleRuntime*,1> late_train{&late.runtime};
    waiting.tick(late.network,late_train);
    require(!waiting.agents().empty()&&waiting.agents().front().phase==rail::StationPedestrianPhase::DoorQueue,
        "boarding began without full path time plus closing margin");

    Fixture allowed(65,0,1,false,1,0);allowed.connect_sidewalk();at_remaining(allowed,5.25);
    rail::StationPedestrianRuntime boarding(graphics::road_pedestrian_access_query());boarding.synchronize(allowed.network,allowed.roads,allowed.terrain);
    const std::array<const rail::RailVehicleRuntime*,1> train{&allowed.runtime};
    double last_lateral=10.;
    for(unsigned tick=0;tick<120&&boarding.statistics().boarded==0;++tick) {
        if(tick)allowed.advance();
        boarding.tick(allowed.network,train);
        for(const auto& agent:boarding.agents())if(agent.phase==rail::StationPedestrianPhase::Boarding)
            last_lateral=std::abs(agent.position.z-rail::rail_station_track_offset(rail::RailStationLayout::LocalThreeCar,agent.track_index));
    }
    require(boarding.statistics().boarded==1&&last_lateral<1.0,
        "representative retired while still outside the opaque generic door portal");

    Fixture alight;alight.connect_sidewalk();alight.generate_demand();
    rail::StationPedestrianRuntime exiting(graphics::road_pedestrian_access_query());exiting.synchronize(alight.network,alight.roads,alight.terrain);
    const std::array<const rail::RailVehicleRuntime*,1> alighting_train{&alight.runtime};
    bool checked=false;
    for(unsigned tick=0;tick<80&&!checked;++tick) {
        alight.advance();exiting.tick(alight.network,alighting_train);
        for(const auto& agent:exiting.agents())if(agent.phase==rail::StationPedestrianPhase::Alighting&&agent.previous_travelled_metres==0.) {
            const double lateral=std::abs(agent.previous_position.z-rail::rail_station_track_offset(rail::RailStationLayout::LocalThreeCar,agent.track_index));
            require(std::abs(lateral-.90)<1.e-8,"alighter materialized on the exterior door plane");checked=true;
        }
    }
    require(checked,"real open-door alighter portal was not exercised");
}
void authored_step_pose() {
    Fixture fixture;fixture.connect_sidewalk();fixture.generate_demand();
    rail::StationPedestrianRuntime crowd(graphics::road_pedestrian_access_query());crowd.synchronize(fixture.network,fixture.roads,fixture.terrain);
    const std::array<const rail::RailVehicleRuntime*,1> train{&fixture.runtime};
    bool up=false,down=false,asymmetric=false;
    for(unsigned tick=0;tick<2400&&(!up||!down||!asymmetric);++tick) {
        fixture.advance();crowd.tick(fixture.network,train);
        for(const auto& agent:crowd.agents()) {
            for(const double rise:{agent.left_foot_raise,agent.right_foot_raise,
                agent.previous_left_foot_raise,agent.previous_right_foot_raise})
                require(std::isfinite(rise)&&rise>=0.&&rise<=.30,"stair foot placement escaped bounded finite range");
            if(!agent.step_pose) {
                require(agent.left_foot_raise==0.&&agent.right_foot_raise==0.,"step pose leaked onto ordinary walking route");
                continue;
            }
            require(agent.stride_scale==.25,"stair or adjacent approach retained a full-length walking stride");
            const auto lift=std::max(agent.left_foot_raise,agent.right_foot_raise);
            const double dy=agent.position.y-agent.previous_position.y;
            up|=dy>1.e-5&&lift>.02;down|=dy< -1.e-5&&lift>.02;
            asymmetric|=std::abs(agent.left_foot_raise-agent.right_foot_raise)>.02;
        }
    }
    require(up&&down&&asymmetric,"authored ascending/descending treads did not place each foot independently");
}
void scoped_reconciliation() {
    Fixture fixture;fixture.connect_sidewalk();
    rail::StationPedestrianRuntime crowd(graphics::road_pedestrian_access_query());crowd.synchronize(fixture.network,fixture.roads,fixture.terrain);
    for(unsigned tick=0;tick<40;++tick)crowd.tick(fixture.network,{});
    const std::vector<rail::StationPedestrianAgent> original(crowd.agents().begin(),crowd.agents().end());
    require(!original.empty(),"reconciliation fixture has no stable people");
    const auto revision=crowd.visual_revision();
    const auto rebuilds=crowd.statistics().slot_rebuilds;
    require(rebuilds==fixture.network.stations().size(),"initial synchronization missed queue path batches");
    const std::array<building::ParcelFootprint,1> distant{{{20000,20000,10,10,0}}};
    crowd.synchronize(fixture.network,fixture.roads,fixture.terrain,1,{},distant);
    require(crowd.agents().size()==original.size()&&std::equal(original.begin(),original.end(),crowd.agents().begin()),
        "far-away building edit reset a locally unchanged walking cohort");
    require(crowd.visual_revision()==revision,"unchanged local routes triggered a visual revision");
    require(crowd.statistics().slot_rebuilds==rebuilds,"far-away building edit rebuilt unchanged queue paths");
    transport::RoadSourceNode from{},to{};
    from.id=100;from.position={20000,20000};to.id=101;to.position={20100,20000};
    require(fixture.roads.add_node(from)&&fixture.roads.add_node(to),"distant road nodes");
    transport::RoadSourceSegment road{};road.id=100;road.from_node=from.id;road.to_node=to.id;
    require(fixture.roads.add_segment(road),"distant road segment");
    crowd.synchronize(fixture.network,fixture.roads,fixture.terrain,1,{},distant);
    require(crowd.statistics().slot_rebuilds==rebuilds&&crowd.visual_revision()==revision,
        "distant road topology edit rebuilt unchanged queue paths");
    require(crowd.agents().size()==original.size()&&std::equal(original.begin(),original.end(),crowd.agents().begin()),
        "distant road topology edit reset stable people");
    const std::array<building::ParcelFootprint,1> local{{{11.4,10.8,2,2,0}}};
    crowd.synchronize(fixture.network,fixture.roads,fixture.terrain,2,{},local);
    require(!crowd.supports_station(fixture.a)&&crowd.agents().empty()&&crowd.visual_revision()>revision,
        "local access obstruction retained stale walking agents");
    require(crowd.statistics().slot_rebuilds==rebuilds+1U,
        "local obstruction did not rebuild exactly the affected station");
}
void limits_and_fallback() {
    rail::StationPedestrianRuntimeConfig config;
    config.maximum_agents=std::numeric_limits<std::size_t>::max();
    config.maximum_stations=std::numeric_limits<std::size_t>::max();
    config.maximum_agents_per_station=std::numeric_limits<std::size_t>::max();
    config.walking_speed_metres_per_second=std::numeric_limits<double>::quiet_NaN();
    rail::StationPedestrianRuntime bounded(graphics::road_pedestrian_access_query(),config);
    require(bounded.config().maximum_agents==4096&&bounded.config().maximum_stations==128&&bounded.config().maximum_agents_per_station==256,"hard cap validation failed");
    require(std::isfinite(bounded.config().walking_speed_metres_per_second),"malformed speed accepted");
    Fixture fixture;
    rail::StationPedestrianRuntime suppressed(graphics::road_pedestrian_access_query());
    suppressed.synchronize(fixture.network,fixture.roads,fixture.terrain);
    const auto empty_revision=suppressed.visual_revision();
    for(unsigned tick=0;tick<60;++tick)suppressed.tick(fixture.network,{});
    require(suppressed.statistics().ticks==60&&suppressed.visual_revision()==empty_revision,
        "stable empty presentation caused unnecessary overlay rebuilds");
    require(suppressed.agents().empty(),"default invented disconnected external arrivals");
    config={};config.allow_unconnected_waiting_fallback=true;config.maximum_agents=9;config.maximum_agents_per_station=5;
    rail::StationPedestrianRuntime fallback(graphics::road_pedestrian_access_query(),config);fallback.synchronize(fixture.network,fixture.roads,fixture.terrain);
    for(unsigned i=0;i<300;++i)fallback.tick(fixture.network,{});
    require(!fallback.agents().empty()&&fallback.agents().size()<=9,"explicit fallback cap failed");
    for(const auto& person:fallback.agents())require(person.fallback_waiting&&person.travelled_metres==0.&&person.phase==rail::StationPedestrianPhase::DoorQueue,"fallback invented journeys");
    require(fallback.statistics().boarded==0&&fallback.statistics().alighted==0,"fallback invented exchange");
}
}
int main(){try{invariants();generic_portal_and_margin();authored_step_pose();scoped_reconciliation();limits_and_fallback();std::cout<<"Station pedestrian deterministic runtime tests passed\n";}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}

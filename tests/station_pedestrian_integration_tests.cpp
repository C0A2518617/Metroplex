#include "engine/graphics/road_render.h"
#include "engine/rail/station_pedestrian_runtime.h"
#include "engine/rail/station_pedestrian_routes.h"
#include "engine/graphics/station_pedestrian_render.h"
#include "engine/rail/station_boarding_marks.h"
#include "engine/persistence/world_save.h"
#include "station_pedestrian_test_fixture.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <tuple>

using namespace metroplex;
using namespace station_pedestrian_test;
namespace {
using Phase=rail::StationPedestrianPhase;
std::vector<rail::StationPedestrianAgent> copy_agents(const rail::StationPedestrianRuntime& crowd) {
    return {crowd.agents().begin(),crowd.agents().end()};
}
bool same(const rail::StationPedestrianAgent& a,const rail::StationPedestrianAgent& b) {
    return a==b;
}
void readonly_tick(Fixture& f,rail::StationPedestrianRuntime& crowd) {
    const auto hash=f.network.state_hash(),road=f.roads.state_hash();
    const auto aggregate=f.network.capture_persistent_state();
    const auto demand=f.network.demand();
    const auto states=f.runtime.capture_persistent_state();
    const std::array<const rail::RailVehicleRuntime*,1> views{&f.runtime};
    crowd.tick(f.network,views);
    require(f.network.state_hash()==hash&&f.roads.state_hash()==road,"presentation changed aggregate authority");
    require(demand.fare_per_hour==f.network.demand().fare_per_hour&&demand.served==f.network.demand().served&&
        demand.denied==f.network.demand().denied,"presentation changed fares or journeys");
    for(std::size_t i=0;i<aggregate.stations.size();++i)
        require(aggregate.stations[i].waiting_passengers==f.network.stations()[i].waiting_passengers&&
            aggregate.stations[i].usage==f.network.stations()[i].usage,"presentation changed passenger aggregate fields");
    const auto after=f.runtime.capture_persistent_state();
    require(after.vehicles.size()==states.vehicles.size(),"presentation changed train count");
    for(std::size_t i=0;i<states.vehicles.size();++i)
        require(after.vehicles[i].fixed_ticks_elapsed==states.vehicles[i].fixed_ticks_elapsed&&
            after.vehicles[i].dwell_remaining_seconds==states.vehicles[i].dwell_remaining_seconds,
            "presentation advanced or changed train runtime");
}
void access_cases() {
    Fixture f;rail::StationPedestrianRuntime crowd(graphics::road_pedestrian_access_query());
    crowd.synchronize(f.network,f.roads,f.terrain);
    for(unsigned i=0;i<100;++i)readonly_tick(f,crowd);
    require(crowd.agents().empty(),"disconnected station spawned people");
    require(!crowd.supports_station(f.a),"disconnected station claims support");
    for(auto [gap,profile,bridge]:std::array{
        std::tuple{8.,transport::RoadProfile::Local,false},
        std::tuple{0.,transport::RoadProfile::HighCapacity,false},
        std::tuple{0.,transport::RoadProfile::Local,true}}) {
        f.connect_sidewalk(gap,profile,bridge);crowd.synchronize(f.network,f.roads,f.terrain);
        for(unsigned i=0;i<20;++i)readonly_tick(f,crowd);
        require(!crowd.supports_station(f.a)&&crowd.agents().empty(),"unsafe road connection accepted");
    }
    f.connect_sidewalk();crowd.synchronize(f.network,f.roads,f.terrain);
    require(crowd.supports_station(f.a),"real touching surface sidewalk rejected");
    for(unsigned i=0;i<10;++i){f.advance();readonly_tick(f,crowd);}
    require(!crowd.agents().empty(),"connected aggregate station has no representatives");
    const auto route=rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),f.network.stations().front(),f.angle,
        f.network.stations().front().elevation,&f.roads,&f.terrain);
    require(route.sidewalk.connected(),"route did not retain connected sidewalk provenance");
    for(const auto& p:route.sidewalk.path.points) {
        require(std::abs(p.z)>7,"external route starts on road centre or track");
    }
    require(f.roads.update_segment_profile(1,transport::RoadProfile::HighCapacity),"change to highway");
    crowd.synchronize(f.network,f.roads,f.terrain);
    require(!crowd.supports_station(f.a)&&crowd.agents().empty(),"road profile edit left a stale sidewalk");
    require(f.roads.update_segment_profile(1,transport::RoadProfile::Local),"restore local street");
    crowd.synchronize(f.network,f.roads,f.terrain);
    require(crowd.supports_station(f.a),"restored sidewalk did not reconnect");
    const std::array<building::ParcelFootprint,1> obstruction{{{11.4,10.8,2,2,0}}};
    crowd.synchronize(f.network,f.roads,f.terrain,1,{},obstruction);
    require(!crowd.supports_station(f.a),"known building obstruction accepted");
    crowd.synchronize(f.network,f.roads,f.terrain,2);
    require(crowd.supports_station(f.a),"cleared obstruction did not reconnect");
    const auto old=crowd.statistics().invalidations;
    require(f.roads.remove_segment(1),"remove road");crowd.synchronize(f.network,f.roads,f.terrain);
    require(crowd.agents().empty()&&!crowd.supports_station(f.a)&&
        crowd.statistics().invalidations>old,"removed access left stale pedestrians");
    const auto decorated=graphics::build_rail_service_train_visuals(f.network,f.runtime,&f.terrain,&f.bounds);
    const auto suppressed=graphics::build_rail_service_train_visuals(f.network,f.runtime,&f.terrain,&f.bounds,0,1,&crowd);
    const auto passengers=[](const auto& mesh){return std::count_if(mesh.vertices.begin(),mesh.vertices.end(),
        [](const auto& v){return (v.asset_material&graphics::rail_station_passenger_marker)!=0;});};
    require(passengers(decorated)>0,"legacy suppression control has no decorative crowd");
    require(passengers(suppressed)==0,"blocked managed station retained legacy procedural people");
    rail::RailNetwork legacy;
    const auto old_station=legacy.add_station(0,0,"Legacy",f.terrain,2,
        rail::RailElevationMode::Surface,{},rail::RailStationLayout::LegacyCompact);
    require(old_station!=0,"unsupported layout fixture");
    auto state=legacy.capture_persistent_state();state.stations.front().usage=200;
    state.stations.front().waiting_passengers=40;require(legacy.restore_persistent_state(state),"unsupported demand");
    rail::RailVehicleRuntime empty_trains;rail::StationPedestrianRuntime unsupported(graphics::road_pedestrian_access_query());
    unsupported.synchronize(legacy,f.roads,f.terrain);
    const auto before=graphics::build_rail_service_train_visuals(legacy,empty_trains,&f.terrain);
    const auto after=graphics::build_rail_service_train_visuals(legacy,empty_trains,&f.terrain,nullptr,0,1,&unsupported);
    require(passengers(before)>0&&passengers(before)==passengers(after)&&before.indices==after.indices&&
        before.vertices.size()==after.vertices.size(),"unsupported station lost existing crowd compatibility");
    std::cout<<"Access passed: no road, gap, highway, bridge, valid sidewalk and removed access\n";
}
void cadence_and_caps() {
    Fixture f;f.connect_sidewalk();f.generate_demand();
    rail::StationPedestrianRuntime single(graphics::road_pedestrian_access_query()),batch(graphics::road_pedestrian_access_query());
    rail::StationPedestrianRuntimeConfig tiny_config;tiny_config.maximum_agents=5;
    tiny_config.maximum_agents_per_station=5;
    rail::StationPedestrianRuntime tiny(graphics::road_pedestrian_access_query(),tiny_config);
    for(auto* crowd:{&single,&batch,&tiny})crowd->synchronize(f.network,f.roads,f.terrain);
    const std::array<const rail::RailVehicleRuntime*,1> views{&f.runtime};
    for(unsigned group=0;group<30;++group) {
        for(unsigned speed_tick=0;speed_tick<5;++speed_tick) {
            f.advance();const auto hash=f.network.state_hash();
            single.tick(f.network,views);batch.tick(f.network,views);tiny.tick(f.network,views);
            require(hash==f.network.state_hash(),"capped overflow changed aggregate counts");
            require(tiny.agents().size()<=5,"presentation cap exceeded");
            const auto mesh=graphics::build_station_pedestrian_mesh(single,1,&f.bounds,graphics::CorridorRenderLod::Far);
            require(mesh.vertices.empty(),"far render created actors");
        }
        // One presentation frame for five simulation ticks has the same
        // physical result as five frames with one tick each.
        const auto mesh=graphics::build_station_pedestrian_mesh(batch,.4,&f.bounds,graphics::CorridorRenderLod::Medium);
        (void)mesh;
        require(single.agents().size()==batch.agents().size(),"speed/render cadence changed population");
        for(std::size_t i=0;i<single.agents().size();++i)
            require(same(single.agents()[i],batch.agents()[i]),"speed/render cadence changed fixed-tick motion");
    }
    require(single.agents().size()>tiny.agents().size(),"cap fixture did not exercise overflow");
    std::cout<<"Fixed-tick cadence/5x batch, render independence and tiny-cap aggregate equivalence passed\n";
}
void real_exchange(double length,double angle,unsigned parity) {
    Fixture f(length,angle,parity);f.connect_sidewalk();f.generate_demand();
    rail::StationPedestrianRuntime crowd(graphics::road_pedestrian_access_query());crowd.synchronize(f.network,f.roads,f.terrain);
    require(crowd.supports_station(f.a),"rotated/parity station connection failed");
    std::map<std::uint64_t,rail::StationPedestrianAgent> previous;
    std::set<Phase> phases;
    bool moved=false,saw_alight=false,saw_board=false,saw_fully_open=false;
    std::uint64_t first_alight_tick=0,first_board_tick=0;
    for(unsigned step=0;step<2000;++step) {
        f.advance();readonly_tick(f,crowd);
        const auto& train=f.runtime.states().front();const auto& pose=f.runtime.poses().front();
        const auto doors=rail::rail_door_state(f.network,train,pose,f.runtime.visual_dwell_seconds(f.network,0));
        for(const auto& person:crowd.agents()) {
            require(person.id!=0,"unstable zero pedestrian ID");
            require(std::isfinite(person.position.x)&&std::isfinite(person.position.y)&&
                std::isfinite(person.position.z),"nonfinite pedestrian position");
            phases.insert(person.phase);
            if(auto old=previous.find(person.id);old!=previous.end()) {
                const auto& last=old->second;
                require(person.appearance_seed==last.appearance_seed,"appearance changed for stable ID");
                const double distance=std::hypot(std::hypot(person.position.x-last.position.x,
                    person.position.z-last.position.z),person.position.y-last.position.y);
                require(distance<=.15,"stable pedestrian teleported farther than a fixed tick");
                moved|=distance>.0001;
            }
            if(person.phase==Phase::Alighting||person.phase==Phase::Boarding) {
                require(pose.valid&&pose.dwelling&&train.dwelling_station_id==person.station_id,
                    "exchange not associated with actual stopped vehicle");
                require(doors.opening>=.98,"person crossed before real door fully open");
                const double along=person.position.x*std::cos(f.angle)+person.position.z*std::sin(f.angle);
                const double across=-person.position.x*std::sin(f.angle)+person.position.z*std::cos(f.angle);
                if(std::abs(across)<4.50) {
                    const auto marks=rail::station_boarding_marks(f.network,f.network.stations().front(),person.track_index);
                    require(marks.valid&&person.door_index<marks.door_offsets.size()&&
                        std::abs(along-marks.door_offsets[person.door_index])<.012,
                        "crossing person is not aligned with actual shared three-car door");
                    require(std::abs(person.position.y-f.network.stations().front().elevation-
                        rail::rail_station_boarding_height)<.012,"actual door crossing is off sill height");
                }
                saw_fully_open=true;
                if(person.phase==Phase::Alighting){saw_alight=true;if(!first_alight_tick)first_alight_tick=f.tick;}
                else{saw_board=true;if(!first_board_tick)first_board_tick=f.tick;}
            }
        }
        previous.clear();for(const auto& person:crowd.agents())previous.emplace(person.id,person);
        if(step>1000&&saw_board&&crowd.statistics().boarded>0&&crowd.statistics().alighted>0)break;
    }
    require(moved&&saw_alight&&saw_board&&saw_fully_open,"actual three-car exchange phases missing");
    require(first_alight_tick<first_board_tick,"boarding began before alighting phase");
    require(crowd.statistics().boarded>0&&crowd.statistics().alighted>0,"exchange did not complete");
    // Pausing is omission of fixed ticks. Synchronizing and rendering many
    // frames (including different LODs) must not turn wall time into motion.
    const auto paused=copy_agents(crowd);const auto ticks=crowd.statistics().ticks;
    for(unsigned frame=0;frame<20;++frame) {
        crowd.synchronize(f.network,f.roads,f.terrain);
        for(auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Medium,graphics::CorridorRenderLod::Far}) {
            const auto hash=f.network.state_hash();
            graphics::StationPedestrianRenderStats stats;
            const auto mesh=graphics::build_station_pedestrian_mesh(crowd,frame/20.,&f.bounds,lod,&stats);
            require(f.network.state_hash()==hash,"render changed authority");
            require(mesh.structural_values.size()==mesh.vertices.size(),"render semantic count");
            require(lod!=graphics::CorridorRenderLod::Far||mesh.vertices.empty(),"far LOD emitted individual people");
        }
    }
    require(crowd.statistics().ticks==ticks&&crowd.agents().size()==paused.size(),"pause advanced crowd");
    for(std::size_t i=0;i<paused.size();++i)require(same(paused[i],crowd.agents()[i]),"pause or render changed stable agents");
    const auto invalidations=crowd.statistics().invalidations;
    require(f.network.set_service_state(f.service,rail::RailOperatingState::Suspended),"suspend service");
    crowd.synchronize(f.network,f.roads,f.terrain);
    require(crowd.statistics().invalidations>invalidations,"service suspension did not invalidate doors");
    for(const auto& person:crowd.agents())require(person.phase!=Phase::Boarding&&person.phase!=Phase::Alighting,
        "suspended service retained stale exchange");
    std::cout<<"Real exchange length="<<length<<" angle="<<angle<<" parity="<<parity
        <<" first_alight_tick="<<first_alight_tick<<" first_board_tick="<<first_board_tick<<" passed\n";
}
void reset_roundtrip() {
    Fixture f;f.connect_sidewalk();rail::StationPedestrianRuntime crowd(graphics::road_pedestrian_access_query());
    crowd.synchronize(f.network,f.roads,f.terrain);
    for(unsigned i=0;i<80;++i){f.advance();readonly_tick(f,crowd);}
    require(!crowd.agents().empty(),"save fixture has no agents");
    auto world=std::make_unique<persistence::WorldSaveState>();world->rail=f.network.capture_persistent_state();
    const auto path=std::filesystem::temp_directory_path()/("pedestrian-save-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".save");
    struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove(p,e);}}cleanup{path};
    persistence::SaveError error;
    require(persistence::save_world(path,*world,nullptr,&error),"save failed: "+error.message);
    auto loaded=std::make_unique<persistence::WorldSaveState>();
    require(persistence::load_world(path,*loaded,nullptr,&error),"load failed: "+error.message);
    require(persistence::authoritative_state_hash(*world)==persistence::authoritative_state_hash(*loaded),
        "ephemeral pedestrians altered saved authority");
    crowd.reset();require(crowd.agents().empty()&&crowd.station_status().empty(),"reset retained ephemeral agents/routes");
    require(f.network.restore_persistent_state(loaded->rail),"restore saved network");
    const auto hash=f.network.state_hash();crowd.synchronize(f.network,f.roads,f.terrain);
    readonly_tick(f,crowd);require(f.network.state_hash()==hash,"load reconstruction changed aggregates");
    std::cout<<"Real disk save/load passed: aggregate authority preserved, ephemeral crowd reset/rebuilt\n";
}
void complete_sidewalk_journey(bool normal_ground_placement=false) {
    Fixture f;f.connect_sidewalk(normal_ground_placement?1.70:0.);f.generate_demand();
    const auto routes=rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),f.network.stations().front(),f.angle,
        f.network.stations().front().elevation,&f.roads,&f.terrain,{}, {},&f.network);
    require(routes.sidewalk.connected()&&routes.sidewalk.ground_approach==normal_ground_placement,
        "full journey approach provenance mismatch");
    if(normal_ground_placement)require(std::abs(routes.sidewalk.ground_approach_metres-1.70)<1.e-6,
        "normal placement terrain gap was fabricated");
    rail::StationPedestrianRuntime crowd(graphics::road_pedestrian_access_query());crowd.synchronize(f.network,f.roads,f.terrain);
    const std::array<Phase,5> stages{Phase::Sidewalk,Phase::TicketGate,Phase::ToPlatform,Phase::DoorQueue,Phase::Boarding};
    std::map<std::uint64_t,std::array<std::uint64_t,5>> seen;
    std::set<std::uint64_t> previous;
    for(unsigned step=0;step<12000;++step) {
        f.advance();readonly_tick(f,crowd);
        std::set<std::uint64_t> current;
        for(const auto& person:crowd.agents()) {
            current.insert(person.id);
            if(person.phase==Phase::Sidewalk)seen.try_emplace(person.id);
            if(auto entry=seen.find(person.id);entry!=seen.end())for(std::size_t i=0;i<stages.size();++i)
                if(person.phase==stages[i]&&entry->second[i]==0)entry->second[i]=f.tick;
        }
        for(auto id:previous)if(!current.contains(id)) {
            const auto entry=seen.find(id);if(entry==seen.end())continue;
            if(std::all_of(entry->second.begin(),entry->second.end(),[](auto tick){return tick>0;})) {
                const auto& times=entry->second;
                for(std::size_t i=1;i<times.size();++i)require(times[i]>times[i-1],"one person's route phases out of order");
                std::cout<<"Complete stable-ID journey normal_ground_placement="<<normal_ground_placement
                    <<" id="<<id<<" sidewalk="<<times[0]<<" gate="<<times[1]
                    <<" stairs_bridge="<<times[2]<<" door_queue="<<times[3]<<" boarding="<<times[4]
                    <<" disappeared_inside_train="<<f.tick<<" (20 Hz ticks)\n";
                return;
            }
        }
        previous=std::move(current);
    }
    std::cerr<<"Full journey diagnostic:";
    for(const auto& [id,times]:seen)if(times[0]) {
        std::cerr<<" id="<<id<<" ticks=";for(auto time:times)std::cerr<<time<<',';
        auto person=std::find_if(crowd.agents().begin(),crowd.agents().end(),[id](const auto& a){return a.id==id;});
        if(person!=crowd.agents().end())std::cerr<<" phase="<<unsigned(person->phase)<<" pos="<<person->position.x<<','<<person->position.y<<','<<person->position.z;
    }
    std::cerr<<'\n';
    for(const auto& person:crowd.agents())std::cerr<<"Remaining id="<<person.id<<" phase="<<unsigned(person.phase)
        <<" door="<<person.door_index<<" pos="<<person.position.x<<','<<person.position.y<<','<<person.position.z
        <<" travelled="<<person.travelled_metres<<'\n';
    require(false,"no sidewalk-spawned stable ID completed gate, stairs, queue and actual boarding within ten simulation minutes");
}
void structural_edits() {
    Fixture f;f.connect_sidewalk();rail::StationPedestrianRuntime crowd(graphics::road_pedestrian_access_query());
    crowd.synchronize(f.network,f.roads,f.terrain);readonly_tick(f,crowd);
    const auto signature=[&]{auto s=std::find_if(crowd.station_status().begin(),crowd.station_status().end(),
        [&](const auto& value){return value.station_id==f.a;});require(s!=crowd.station_status().end(),"edited station status missing");return s->route_signature;};
    auto old=signature();
    require(f.network.set_service_state(f.service,rail::RailOperatingState::Suspended)&&
        f.network.assign_trainsets(f.service,0),"withdraw trains before civil extension");
    require(f.runtime.unbind_service(f.service),"unbind withdrawn service");
    crowd.synchronize(f.network,f.roads,f.terrain);
    const auto extension=f.network.extend_station(f.a,305);
    require(extension.success(),"runtime 3-to15 extension: "+extension.error);
    require(f.network.assign_trainsets(f.service,1)&&
        f.network.set_service_state(f.service,rail::RailOperatingState::Active),"resume service after extension");
    require(f.runtime.bind_service(f.network,f.service,rail::default_rail_service_motion_spec).success(),
        "rebind extended physical route");
    crowd.synchronize(f.network,f.roads,f.terrain);
    require(signature()!=old&&crowd.supports_station(f.a),"extension did not rebuild usable pedestrian routes");
    for(auto kind:{rail::RailStationModuleKind::Shop,rail::RailStationModuleKind::ElevatorSet}) {
        old=signature();const auto slot=kind==rail::RailStationModuleKind::Shop?rail::rail_station_shop_slot:rail::rail_station_elevator_slot;
        const auto installed=f.network.add_station_module(f.a,kind,slot);require(installed.success(),"runtime module install");
        crowd.synchronize(f.network,f.roads,f.terrain);
        require(signature()!=old,"installed physical module failed route invalidation");
        readonly_tick(f,crowd);
        old=signature();require(f.network.remove_station_module(f.a,installed.module_id).success(),"runtime module remove");
        crowd.synchronize(f.network,f.roads,f.terrain);
        require(signature()!=old&&crowd.supports_station(f.a),"removed module failed route recovery");
    }
    auto unknown=rail::default_rail_service_motion_spec;unknown.train_length_metres=40;
    require(f.network.set_service_formation(f.service,unknown,160),"change formation");
    crowd.synchronize(f.network,f.roads,f.terrain);readonly_tick(f,crowd);
    require(!crowd.supports_station(f.a)&&crowd.agents().empty(),"unknown formation used stale three-car doors");
    std::cout<<"Structural edit invalidation passed: 3-to15 extension, shop/lift install/remove, unknown formation\n";
}
}
int main() {
    try {
        access_cases();
        cadence_and_caps();
        real_exchange(65,0,1);real_exchange(305,.63,2);
        reset_roundtrip();
        structural_edits();
        complete_sidewalk_journey();
        complete_sidewalk_journey(true);
        std::cout<<"Station pedestrian integration tests passed\n";
    }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}

#include "engine/graphics/rail_station_information.h"
#include "engine/ui/font.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace metroplex;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
struct Fixture {
    terrain::TerrainHeightfield terrain;
    rail::RailNetwork network;
    rail::RailVehicleRuntime runtime;
    std::array<rail::RailStationId,3U> ids{};
    rail::RailServiceId service{};
    Fixture(double length=65.0) : terrain([] { terrain::TerrainConfig c;
        c.fixture=terrain::TerrainFixture::Flat;c.water_level=-100;return c; }()) {
        (void)terrain.update_residency(500,0,24U);
        for(unsigned i=0;i<3U;++i) ids[i]=network.add_station(i*500.,0.,
            i==0U?"西口":i==1U?"中央":"東口",terrain,2U,rail::RailElevationMode::Surface,{},
            rail::RailStationLayout::LocalThreeCar,0.,length);
        std::array<rail::RailServiceStop,3U> stops{};
        std::vector<rail::RailEdgeId> route;
        for(unsigned i=0;i<3U;++i) {
            const auto stop=network.station_stop(ids[i],0U);require(stop.has_value(),"stop missing");
            stops[i]={ids[i],stop->node_id,0U,0U};
            if(i==0U)continue;
            const auto a=network.station_port(ids[i-1U],0U,1U),b=network.station_port(ids[i],0U,0U);
            require(a&&b,"ports missing");
            rail::RailTrackPlacementRequest request{};
            request.start_x=a->x;request.start_z=a->z;request.end_x=b->x;request.end_z=b->z;
            const auto edge=network.build_track(request,terrain);require(edge.success(),"approach build");
            route.push_back(edge.edge);
        }
        service=network.create_service("中央線",rail::RailServiceType::Local,stops,route);
        const auto port=network.station_port(ids[0],0,1);
        const auto depot=network.add_depot(port->x,port->z,terrain,4U);
        require(service&&depot&&network.assign_depot(service,depot)&&network.assign_trainsets(service,1U),"fleet");
        require(network.set_service_state(service,rail::RailOperatingState::Active),"active");
        require(runtime.bind_service(network,service,rail::default_rail_service_motion_spec).success(),"bind");
    }
    graphics::RailStationInformationSnapshot snapshot() const {
        const auto anchors=graphics::rail_station_information_anchors(network);
        const std::array<const rail::RailVehicleRuntime*,1U> runtimes{&runtime};
        return graphics::build_rail_station_information(network,runtimes,anchors);
    }
};
const graphics::RailStationInformationBoard& board(const graphics::RailStationInformationSnapshot& snapshot,
    rail::RailStationId station,unsigned platform=0U) {
    const auto found=std::find_if(snapshot.boards.begin(),snapshot.boards.end(),[&](const auto& b) {
        return b.anchor.station_id==station&&b.anchor.platform==platform;
    });require(found!=snapshot.boards.end(),"board missing");return *found;
}
void passenger_orientation_cases() {
    Fixture f;
    auto b=board(f.snapshot(),f.ids[0]);
    require(b.anchor.width<=2.151,"departure board remains too wide for platform");
    require(graphics::station_information_body_bottom-.08>=2.20,
        "transverse departure housing obstructs hall exit headroom");
    const double pole=rail::rail_station_platform_offset(f.network.stations().front().layout,0U,2U);
    require(std::abs(b.anchor.lateral-pole)>=.30,
        "display reading axis remains directly behind platform posts");
    // Capture coordinates are the look target, not the eye. Check the actual
    // RoadCamera eye in the ordinary passing aisle against the readable inset.
    const double side=pole<0?-1.:1.,viewer_lateral=pole-side*.65;
    graphics::RoadCamera camera;camera.center_x=b.anchor.x;
    camera.center_y=b.anchor.z+viewer_lateral;camera.world_height=6.;
    camera.pitch=1.38;camera.yaw=-std::numbers::pi*.5;camera.allow_horizon=true;
    const auto eye=camera.eye_position();const double viewer_along=eye[0]-b.anchor.x;
    for(double post:graphics::rail_station_information_roof_posts(f.network.stations().front())) {
        if(post<=b.anchor.along || post>=viewer_along)continue;
        const double t=(viewer_along-post)/(viewer_along-b.anchor.along);
        const double inset_half=(b.anchor.width-.16)*.5;
        const double edge_a=viewer_lateral+(b.anchor.lateral-inset_half-viewer_lateral)*t;
        const double edge_b=viewer_lateral+(b.anchor.lateral+inset_half-viewer_lateral)*t;
        require(std::max(edge_a,edge_b)<pole-.09 || std::min(edge_a,edge_b)>pole+.09,
            "foreground column blocks passenger sightline to departure content");
    }
    b.approach.enabled=false;
    graphics::RailStationInformationSnapshot isolated;isolated.boards.push_back(b);
    for(double heading:{0.,.63,1.57}) {
        isolated.boards[0].anchor.heading=heading;
        const auto& a=isolated.boards[0].anchor;
        const auto mesh=graphics::build_rail_station_information_mesh(isolated);
        double extent_along=0,extent_lateral=0;unsigned vertices=0;
        for(const auto& v:mesh.vertices) {
            if(!(v.asset_material&graphics::rail_station_sign_structure_marker))continue;
            require(v.position[1]>=a.elevation+graphics::station_information_panel_bottom-.001 &&
                v.position[1]<=a.elevation+graphics::station_information_panel_top+.001,
                "departure content escapes raised inset");
            const double dx=v.position[0]-a.x,dz=v.position[2]-a.z;
            const double along=dx*std::cos(heading)+dz*std::sin(heading)-a.along;
            const double lateral=-dx*std::sin(heading)+dz*std::cos(heading)-a.lateral;
            extent_along=std::max(extent_along,std::abs(along));
            extent_lateral=std::max(extent_lateral,std::abs(lateral));++vertices;
        }
        require(vertices>0&&extent_along<.201&&extent_lateral>.70&&extent_lateral<.74,
            "departure display does not face platform passengers at rotated headings");
    }
}
void prediction_cases() {
    Fixture f;
    const auto initial=f.snapshot();
    const auto& departure=board(initial,f.ids[0]);
    const auto& arrival=board(initial,f.ids[1]);
    require(departure.row_count==1U&&departure.rows[0].dwelling,"current dwell missing");
    require(departure.rows[0].time_kind==graphics::RailStationInformationTime::DepartureEstimate&&
        departure.rows[0].time.starts_with("DEP ~"),"dwell not clearly departure estimate");
    require(departure.rows[0].estimated_seconds==20,"departure does not use authoritative dwell");
    require(arrival.row_count==1U&&arrival.rows[0].time.starts_with("ARR ~"),"arrival mislabeled as departure");
    require(arrival.rows[0].estimated_seconds>20&&arrival.rows[0].track=="1"&&
        arrival.rows[0].destination=="東口","route/platform/destination not authoritative");
    require(board(initial,f.ids[0],1U).status==graphics::RailStationInformationStatus::NoService,
        "unserved platform invented service");
    const auto saved=f.runtime.capture_persistent_state();
    for(unsigned i=0;i<120;++i)(void)f.runtime.tick(f.network);
    const auto advanced=f.snapshot();
    require(board(advanced,f.ids[0]).rows[0].estimated_seconds<20,"simulation tick did not advance board");
    require(f.runtime.restore_persistent_state(f.network,saved),"runtime restore");
    require(board(f.snapshot(),f.ids[0]).rows[0].time==departure.rows[0].time,"load did not restore authoritative countdown");
    auto held=saved;held.vehicles.front().status=rail::RailVehicleStatus::SignalHeld;
    require(f.runtime.restore_persistent_state(f.network,held),"held restore");
    const auto signal=f.snapshot();
    require(board(signal,f.ids[1]).rows[0].estimated_seconds<0&&
        board(signal,f.ids[1]).rows[0].time=="ARR --","signal hold invented arrival clock");
    require(board(signal,f.ids[0]).rows[0].estimated_seconds<0&&
        board(signal,f.ids[0]).rows[0].time=="DEP --","signal hold invented departure clock");
    auto reversal_held=saved;reversal_held.vehicles.front().terminal_stop_serviced=true;
    require(f.runtime.restore_persistent_state(f.network,reversal_held),"blocked reversal restore");
    require(board(f.snapshot(),f.ids[0]).rows[0].time=="DEP --","blocked reversal invented departure countdown");
    require(f.runtime.restore_persistent_state(f.network,saved),"restore after held");
    bool terminal=false;
    for(unsigned tick=0;tick<20000U&&!terminal;++tick) {
        (void)f.runtime.tick(f.network);
        terminal=f.runtime.poses().front().dwelling&&f.runtime.states().front().dwelling_station_id==f.ids.back();
    }
    require(terminal,"terminal not reached");
    const auto terminal_snapshot=f.snapshot();
    require(board(terminal_snapshot,f.ids.back()).rows[0].time.starts_with("DEP ~")&&
        board(terminal_snapshot,f.ids.back()).rows[0].destination=="西口","terminal departure failed to reverse destination");
    require(f.runtime.restore_persistent_state(f.network,saved),"restore after terminal");
    const auto original=f.network.capture_persistent_state();
    auto edit=original;edit.services.front().state=rail::RailOperatingState::Suspended;
    require(f.network.restore_persistent_state(edit),"suspend edit");
    require(board(f.snapshot(),f.ids[0]).status==graphics::RailStationInformationStatus::Suspended,"suspended branch");
    edit=original;edit.services.front().assigned_trainsets=0U;
    require(f.network.restore_persistent_state(edit),"zero fleet edit");
    require(board(f.snapshot(),f.ids[0]).status==graphics::RailStationInformationStatus::Unavailable,"unavailable branch");
    require(f.network.restore_persistent_state(original),"restore graph");
    f.runtime.clear();
    require(board(f.snapshot(),f.ids[0]).status==graphics::RailStationInformationStatus::Unavailable,"missing runtime invents ETA");
    require(f.runtime.bind_service(f.network,f.service,rail::default_rail_service_motion_spec).success(),"rebind");
    edit=original;edit.services.front().stopping_pattern={true,false,true};
    require(f.network.restore_persistent_state(edit),"pattern edit");
    require(f.runtime.station_timeline(f.network,0U).empty(),"stale pre-tick plan supplied predictions");
    require(board(f.snapshot(),f.ids[0]).status==graphics::RailStationInformationStatus::Unavailable,"stale plan not unavailable");
    require(board(f.snapshot(),f.ids[1]).status==graphics::RailStationInformationStatus::NoService,"passing train on stopping board");
    (void)f.runtime.tick(f.network);
    require(!f.runtime.station_timeline(f.network,0U).empty(),"updated plan did not recover");
}
void bounded_and_cache_cases() {
    Fixture f;
    auto state=f.network.capture_persistent_state();
    const std::string long_name="新中央国際空港連絡特別快速乗換案内東口南口北口終着駅";
    state.services[0].name=long_name+long_name;
    state.services[0].display_name=long_name;
    state.stations.back().name=long_name+long_name;
    require(f.network.restore_persistent_state(state),"long label restore");
    const auto snapshot=f.snapshot();
    require(ui::utf8_to_codepoints(snapshot.boards.front().line_name).size()<=24U,"line text unbounded");
    require(ui::utf8_to_codepoints(board(snapshot,f.ids[0]).rows[0].type).size()<=10U,"type text unbounded");
    require(ui::utf8_to_codepoints(board(snapshot,f.ids[0]).rows[0].destination).size()<=24U,"destination text unbounded");
    const auto mesh=graphics::build_rail_station_information_mesh(snapshot);
    require(!mesh.vertices.empty()&&mesh.vertices.size()==mesh.structural_values.size(),"overlay absent/invalid");
    for(auto index:mesh.indices)require(index<mesh.vertices.size(),"overlay index outside mesh");
    for(const auto& v:mesh.vertices)for(float coordinate:v.position)require(std::isfinite(coordinate),"overlay nonfinite");
    auto anchors=graphics::rail_station_information_anchors(f.network);
    anchors.resize(graphics::maximum_station_information_boards+7U,anchors.front());
    const std::array<const rail::RailVehicleRuntime*,1U> runtimes{&f.runtime};
    const auto bounded=graphics::build_rail_station_information(f.network,runtimes,anchors);
    require(bounded.truncated&&bounded.boards.size()==graphics::maximum_station_information_boards,"snapshot board bound");
    graphics::RailStationInformationCache cache;
    require(cache.update(f.network,runtimes,0U,1U),"first cache update missing");
    const auto first=cache.refresh_count();
    for(unsigned frame=0;frame<100U;++frame)require(!cache.update(f.network,runtimes,0U,1U),"paused frame rebuilt overlay");
    require(!cache.update(f.network,runtimes,19U,1U),"subsecond frame rebuilt overlay");
    require(cache.refresh_count()==first,"cache hit did work");
    require(cache.update(f.network,runtimes,20U,1U),"coarse boundary did not refresh");
    require(cache.update(f.network,runtimes,80U,1U),"speed jump did not refresh");
    require(cache.update(f.network,runtimes,0U,1U),"backwards restored tick did not refresh");
    require(cache.update(f.network,runtimes,0U,2U),"content edit did not refresh paused board");
    cache.invalidate();require(cache.update(f.network,runtimes,0U,2U),"same-tick world replacement did not refresh");
    require(cache.update(f.network,runtimes,0U,2U,nullptr,nullptr,graphics::CorridorRenderLod::Far),"LOD clear missing");
    require(cache.mesh().vertices.empty()&&cache.snapshot().boards.empty(),"far overlay not culled");
    graphics::RoadRenderBounds bounds{-31.,-31.,1100.,31.};
    require(cache.update(f.network,runtimes,0U,2U,nullptr,&bounds),"bounds seed missing");
    bounds.minimum_x+=.01;bounds.maximum_x+=.01;
    require(!cache.update(f.network,runtimes,0U,2U,nullptr,&bounds),"small pan rebuilt live overlay");
}
void two_row_cases() {
    Fixture f;
    require(f.network.assign_trainsets(f.service,2U),"two train allocation");
    require(f.runtime.bind_service(f.network,f.service,rail::default_rail_service_motion_spec).success(),"two train binding");
    const auto snapshot=f.snapshot();
    const auto& departure=board(snapshot,f.ids.front());
    require(departure.row_count==2U,"two physical trains did not produce two rows");
    require(departure.rows[0].dwelling&&departure.rows[0].trainset_index==0U&&
        !departure.rows[1].dwelling&&departure.rows[1].trainset_index==1U,"two rows not current/next ordered");
    require(departure.rows[0].train_id!=departure.rows[1].train_id&&
        departure.rows[0].time.starts_with("DEP ~")&&departure.rows[1].time.starts_with("ARR ~"),
        "distinct train identities or arrival/departure columns lost");
}
void accelerated_refresh_cases() {
    Fixture f;
    const std::array<const rail::RailVehicleRuntime*,1U> runtimes{&f.runtime};
    graphics::RailStationInformationCache cache;
    const auto update=[&](std::uint64_t tick,std::uint64_t milliseconds,std::uint64_t revision=1U) {
        return cache.update(f.network,runtimes,tick,revision,nullptr,nullptr,
            graphics::CorridorRenderLod::Near,milliseconds);
    };
    require(update(0U,0U),"presentation initial refresh");
    for(std::uint64_t frame=1;frame<15U;++frame)
        require(!update(frame*100U,frame*16U),"100x simulation refreshed faster than4Hz");
    require(update(1500U,250U),"presentation refresh boundary missing");
    require(!update(1600U,251U),"fast simulation escaped second presentation bound");
    require(update(1600U,252U,2U),"pause/speed or static content did not bypass cap");
    require(!update(1600U,500U,2U),"paused countdown changed with presentation clock");
    require(update(1501U,501U,2U),"backwards simulation did not bypass presentation cap");
    cache.invalidate();require(update(1501U,502U,2U),"same-tick load did not bypass presentation cap");
    require(f.runtime.bind_service(f.network,f.service,rail::default_rail_service_motion_spec).success(),"clock test rebind");
    require(update(1501U,503U,2U),"binding revision did not bypass presentation cap");
}
void legacy_track_cases() {
    terrain::TerrainConfig config;config.fixture=terrain::TerrainFixture::Flat;config.water_level=-100.;
    terrain::TerrainHeightfield terrain(config);(void)terrain.update_residency(500.,0.,24U);
    rail::RailNetwork network;
    rail::RailTrackPlacementRequest request{};request.end_x=1000.;
    const auto edge=network.build_track(request,terrain);require(edge.success(),"legacy track");
    const auto a=network.add_station(0.,0.,"Legacy A",terrain),b=network.add_station(1000.,0.,"Legacy B",terrain);
    const std::array<rail::RailStationId,2U> stops{a,b};
    const std::array<rail::RailEdgeId,1U> route{edge.edge};
    const auto service=network.create_service("Legacy",rail::RailServiceType::Local,stops,route);
    const auto depot=network.add_depot(0.,0.,terrain,4U);
    require(service&&depot&&network.assign_depot(service,depot)&&network.assign_trainsets(service,2U)&&
        network.set_service_state(service,rail::RailOperatingState::Active),"legacy service");
    rail::RailVehicleRuntime runtime;
    require(runtime.bind_service(network,service,rail::default_rail_service_motion_spec).success(),"legacy runtime");
    for(std::size_t vehicle=0;vehicle<2U;++vehicle) {
        const auto timeline=runtime.station_timeline(network,vehicle);require(!timeline.empty(),"legacy timeline");
        for(const auto& row:timeline)require(row.track_index&&*row.track_index==(runtime.states()[vehicle].trainset_index&1U),
            "legacy timeline used compatibility track0 instead of physical parity");
    }
    std::array<graphics::RailStationInformationAnchor,2U> anchors{};
    anchors[0].station_id=a;anchors[1].station_id=a;anchors[1].platform=1U;
    const std::array<const rail::RailVehicleRuntime*,1U> runtimes{&runtime};
    const auto snapshot=graphics::build_rail_station_information(network,runtimes,anchors);
    require(board(snapshot,a,0U).rows[0].track=="1","physical track0 missing");
    require(board(snapshot,a,1U).row_count==1U&&board(snapshot,a,1U).rows[0].track=="2"&&
        board(snapshot,a,1U).rows[0].trainset_index==1U,"legacy board claimed wrong physical platform");
}
void directional_mark_cases() {
    for(double length:{65.,165.,205.,245.,305.}) {
        Fixture f(length);
        const auto marks=graphics::station_boarding_marks(f.network,f.network.stations().front(),0U);
        require(marks.valid&&marks.car_count==3U,"platform capacity fabricated formation count");
        for(unsigned car=0;car<3U;++car)for(unsigned door=0;door<4U;++door) {
            const auto& mark=marks.doors[car*4U+door];
            require(mark.positive_car==3U-car&&mark.positive_door==4U-door&&
                mark.negative_car==car+1U&&mark.negative_door==door+1U,"reversal numbers wrong");
            require(std::abs(mark.offset-marks.door_offsets[car*4U+door])<1.e-9,"number detached from actual door");
        }
        const auto& first=marks.doors.front();const auto& last=marks.doors.back();
        require(first.negative_car==1U&&first.negative_door==1U&&last.positive_car==1U&&last.positive_door==1U,
            "leading car/door not1 after reversal");
        auto state=f.network.capture_persistent_state();
        auto other=state.services.front();other.id=state.next_service_id++;other.line_id=other.id;
        other.vehicle_asset={assets::make_test_asset_uuid(20U),1U};state.services.push_back(other);
        require(f.network.restore_persistent_state(state),"mixed formation edit");
        require(!graphics::station_boarding_marks(f.network,f.network.stations().front(),0U).valid,
            "mixed unknown authored doors numbered");
    }
}
}
int main() { try { passenger_orientation_cases();prediction_cases();bounded_and_cache_cases();two_row_cases();accelerated_refresh_cases();legacy_track_cases();directional_mark_cases();
    std::cout<<"Live station information and directional boarding marks passed\n";
} catch(const std::exception& error) { std::cerr<<error.what()<<'\n';return 1; } }

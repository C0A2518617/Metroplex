#include "engine/graphics/rail_station_information.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace metroplex;
namespace {
void require(bool value,const char* message) {if(!value) throw std::runtime_error(message);}
using Status=graphics::RailStationApproachStatus;
struct Fixture {
    terrain::TerrainHeightfield terrain;
    rail::RailNetwork network;
    rail::RailVehicleRuntime runtime;
    std::array<rail::RailStationId,3U> ids{};
    rail::RailServiceId service{};
    Fixture(double length=65.0, bool through=false, bool omit_middle=false, unsigned track=0U) : terrain([] { terrain::TerrainConfig c;
        c.fixture=terrain::TerrainFixture::Flat;c.water_level=-100;return c; }()) {
        (void)terrain.update_residency(500,0,24U);
        for(unsigned i=0;i<3U;++i) ids[i]=network.add_station(i*500.,0.,
            i==0U?"西口":i==1U?"中央":"東口",terrain,2U,rail::RailElevationMode::Surface,{},
            rail::RailStationLayout::LocalThreeCar,0.,length);
        std::array<rail::RailServiceStop,3U> stops{};
        std::vector<rail::RailEdgeId> route;
        for(unsigned i=0;i<3U;++i) {
            const auto stop=network.station_stop(ids[i],track);require(stop.has_value(),"stop missing");
            stops[i]={ids[i],stop->node_id,0U,track};
            if(i==0U)continue;
            const auto a=network.station_port(ids[i-1U],track,1U),b=network.station_port(ids[i],track,0U);
            require(a&&b,"ports missing");
            rail::RailTrackPlacementRequest request{};
            request.start_x=a->x;request.start_z=a->z;request.end_x=b->x;request.end_z=b->z;
            const auto edge=network.build_track(request,terrain);require(edge.success(),"approach build");
            route.push_back(edge.edge);
        }
        const std::vector<rail::RailServiceStop> chosen=omit_middle?
            std::vector<rail::RailServiceStop>{stops.front(),stops.back()}:
            std::vector<rail::RailServiceStop>(stops.begin(),stops.end());
        service=network.create_service("中央線",rail::RailServiceType::Local,chosen,route);
        const auto port=network.station_port(ids[0],track,1);
        const auto depot=network.add_depot(port->x,port->z,terrain,4U);
        require(service!=0U,"fixture service");require(depot!=0U,"fixture depot");
        require(network.assign_depot(service,depot),"fixture depot assignment");
        require(network.assign_trainsets(service,1U),"fixture trainset assignment");
        require(network.set_service_state(service,rail::RailOperatingState::Active),"active");
        if(through&&!omit_middle) {
            auto state=network.capture_persistent_state();state.services.front().stopping_pattern={true,false,true};
            require(network.restore_persistent_state(state),"through pattern");
        }
        require(runtime.bind_service(network,service,rail::default_rail_service_motion_spec).success(),"bind");
    }
    graphics::RailStationInformationSnapshot snapshot(std::uint64_t tick=0U) const {
        const auto anchors=graphics::rail_station_information_anchors(network);
        const std::array<const rail::RailVehicleRuntime*,1U> runtimes{&runtime};
        return graphics::build_rail_station_information(network,runtimes,anchors,tick);
    }
};
const graphics::RailStationApproachIndicator& approach(const graphics::RailStationInformationSnapshot& snapshot,
    rail::RailStationId station,unsigned platform=0U) {
    const auto found=std::find_if(snapshot.boards.begin(),snapshot.boards.end(),[&](const auto& board) {
        return board.anchor.station_id==station&&board.anchor.platform==platform;
    });require(found!=snapshot.boards.end(),"board missing");return found->approach;
}
void tick_until(Fixture& f,const auto& predicate,const char* message) {
    for(unsigned tick=0;tick<20000U;++tick) {
        if(predicate())return;
        (void)f.runtime.tick(f.network);
    }
    require(false,message);
}
void actual_stopping_cycle() {
    Fixture f;
    require(approach(f.snapshot(),f.ids.front()).status==Status::Quiet,"initial terminal dwelling claims arrival");
    tick_until(f,[&]{return !f.runtime.poses().front().dwelling;},"initial departure");
    require(approach(f.snapshot(),f.ids.front()).status==Status::Quiet,"departing initial terminal claims arrival");
    tick_until(f,[&]{return approach(f.snapshot(),f.ids[1]).status==Status::Stopping;},"incoming stopping train absent");
    const auto incoming=f.snapshot();const auto& shown=approach(incoming,f.ids[1]);
    require(shown.label=="列車接近"&&shown.lit&&shown.distance_metres>0.&&
        shown.distance_metres<=graphics::station_approach_distance_metres,"stopping warning lacks physical evidence");
    require(shown.track_index==0U&&approach(incoming,f.ids[1],1U).status==Status::Quiet,"warning leaked onto wrong platform");
    require(approach(incoming,f.ids.back()).status==Status::Quiet,"warned past an intermediate stop");
    require(incoming.approach_queries==1U,"query repeated per platform");
    const auto saved=f.runtime.capture_persistent_state();
    auto held=saved;held.vehicles.front().status=rail::RailVehicleStatus::SignalHeld;
    require(f.runtime.restore_persistent_state(f.network,held),"held restore");
    require(approach(f.snapshot(),f.ids[1]).status==Status::Stopping,"physically approaching held train lost warning");
    const auto timeline=f.runtime.station_timeline(f.network,0U);
    require(std::any_of(timeline.begin(),timeline.end(),[&](const auto& row){return row.station_id==f.ids[1]&&!row.eta_seconds;}),
        "held runtime ETA unexpectedly known");
    require(f.runtime.restore_persistent_state(f.network,saved),"incoming restore");
    require(std::abs(approach(f.snapshot(),f.ids[1]).distance_metres-shown.distance_metres)<1e-8,"save/load changed approach distance");
    tick_until(f,[&]{return f.runtime.poses().front().dwelling&&f.runtime.states().front().dwelling_station_id==f.ids[1];},"middle dwell");
    require(approach(f.snapshot(),f.ids[1]).status==Status::Quiet,"dwelling train still approaching");
    tick_until(f,[&]{return f.runtime.poses().front().dwelling&&f.runtime.states().front().dwelling_station_id==f.ids.back();},"terminal dwell");
    require(!f.runtime.states().front().travelling_forward,"runtime did not reverse");
    require(approach(f.snapshot(),f.ids.back()).status==Status::Quiet,"reversed terminal dwell claims approach");
    tick_until(f,[&]{return !f.runtime.poses().front().dwelling;},"terminal departure");
    require(approach(f.snapshot(),f.ids.back()).status==Status::Quiet,"reversed terminal departure claims approach");
    tick_until(f,[&]{return approach(f.snapshot(),f.ids[1]).status==Status::Stopping;},"return approach absent");
    require(approach(f.snapshot(),f.ids[1]).distance_metres>0.,"return distance sign incorrect");
}
void through_cases() {
    for(const bool omit_middle:{false,true}) {
        Fixture f(65.,true,omit_middle,1U);
        tick_until(f,[&]{return approach(f.snapshot(),f.ids[1],1U).status==Status::Through;},"through approach absent");
        const auto shown=approach(f.snapshot(),f.ids[1],1U);
        require(shown.label=="通過列車"&&shown.track_index==1U,"through warning mislabeled");
        const auto snapshot=f.snapshot();
        const auto board=std::find_if(snapshot.boards.begin(),snapshot.boards.end(),[&](const auto& value) {
            return value.anchor.station_id==f.ids[1]&&value.anchor.platform==1U;
        });
        require(board!=snapshot.boards.end()&&board->row_count==0U,"through train invented passenger departure");
        require(approach(snapshot,f.ids[1],0U).status==Status::Quiet,"through train leaked track");
        tick_until(f,[&]{const auto snap=f.snapshot();const auto& a=approach(snap,f.ids[1],1U);
            return a.status==Status::Through&&a.distance_metres< -1.;},"through warning ended at platform center");
        require(!f.runtime.poses().front().dwelling,"through train stopped at skipped station");
        // Controlled interruption of an actual through run: persist a
        // reversal/terminal-hold flag while the formation still overlaps the
        // skipped platform. Restore validates the retained physical route.
        const auto overlap=f.runtime.capture_persistent_state();
        auto reversing=overlap;reversing.vehicles.front().travelling_forward=false;
        reversing.vehicles.front().terminal_stop_serviced=true;
        reversing.vehicles.front().status=rail::RailVehicleStatus::SignalHeld;
        reversing.vehicles.front().speed_metres_per_second=0.;
        require(f.runtime.restore_persistent_state(f.network,reversing),"overlapping reversal restore");
        const auto reversal=approach(f.snapshot(),f.ids[1],1U);
        require(reversal.status==Status::Through&&reversal.distance_metres>0.,
            "terminal reversal suppressed physically overlapping through platform");
        reversing.vehicles.front().dwell_remaining_seconds=20.;
        reversing.vehicles.front().status=rail::RailVehicleStatus::Dwelling;
        reversing.vehicles.front().dwelling_station_id=f.ids.back();
        reversing.vehicles.front().dwelling_x=f.runtime.poses().front().x;
        reversing.vehicles.front().dwelling_z=f.runtime.poses().front().z;
        reversing.vehicles.front().dwelling_elevation=f.runtime.poses().front().elevation;
        require(f.runtime.restore_persistent_state(f.network,reversing),"overlapping dwell restore");
        require(approach(f.snapshot(),f.ids[1],1U).status==Status::Through,
            "terminal dwell suppressed physically overlapping through platform");
        require(f.runtime.restore_persistent_state(f.network,overlap),"restore uninterrupted through run");
        tick_until(f,[&]{return approach(f.snapshot(),f.ids[1],1U).status==Status::Quiet;},"through warning never cleared");
        require(f.runtime.poses().front().x>560.,"through warning cleared before tail left platform");
        auto cleared=f.runtime.capture_persistent_state();
        cleared.vehicles.front().travelling_forward=false;cleared.vehicles.front().terminal_stop_serviced=true;
        require(f.runtime.restore_persistent_state(f.network,cleared),"cleared reversal restore");
        require(approach(f.snapshot(),f.ids[1],1U).status==Status::Quiet,
            "stationary reversed train warned beyond physical tail clearance");
    }
}
void unavailable_cases() {
    Fixture f;
    tick_until(f,[&]{return approach(f.snapshot(),f.ids[1]).status==Status::Stopping;},"unavailable fixture approach");
    const auto original=f.network.capture_persistent_state();
    for(const auto state:{rail::RailOperatingState::Suspended,rail::RailOperatingState::Disconnected,
        rail::RailOperatingState::DepotUnavailable}) {
        auto edit=original;edit.services.front().state=state;
        require(f.network.restore_persistent_state(edit),"inactive edit");
        require(approach(f.snapshot(),f.ids[1]).status==Status::Quiet,"inactive service warned");
    }
    auto edit=original;edit.services.front().assigned_trainsets=0U;
    require(f.network.restore_persistent_state(edit),"zero fleet edit");
    require(approach(f.snapshot(),f.ids[1]).label.empty(),"zero fleet warned");
    edit=original;edit.services.clear();
    require(f.network.restore_persistent_state(edit),"cancelled service edit");
    require(approach(f.snapshot(),f.ids[1]).status==Status::Quiet,"deleted service warned");
    edit=original;edit.services.front().stopping_pattern={true,false,true};
    require(f.network.restore_persistent_state(edit),"route pattern edit");
    require(approach(f.snapshot(),f.ids[1]).status==Status::Quiet,"stale runtime supplied approach");
    require(f.network.restore_persistent_state(original),"restore service");
    f.runtime.clear();
    require(approach(f.snapshot(),f.ids[1]).status==Status::Quiet,"empty runtime warned");
}
void fleet_and_legacy_cases() {
    Fixture f;
    require(f.network.assign_trainsets(f.service,2U),"two fleet edit");
    require(f.runtime.bind_service(f.network,f.service,rail::default_rail_service_motion_spec).success(),"two fleet bind");
    tick_until(f,[&]{return !f.runtime.station_approaches(f.network,1U,f.ids,300.).empty();},"second train approach absent");
    const auto incoming=f.runtime.station_approaches(f.network,1U,f.ids,300.);
    require(f.network.assign_trainsets(f.service,1U),"partial fleet edit");
    require(f.runtime.station_approaches(f.network,1U,f.ids,300.).empty(),"stale cancelled train warned before synchronization");
    require(f.network.assign_trainsets(f.service,2U),"fleet restore");
    require(f.runtime.remove_trainset(f.network,f.service,0U),"sparse fleet remove");
    require(f.runtime.states().size()==1U&&f.runtime.states().front().trainset_index==1U,"sparse identity renumbered");
    const auto sparse=f.runtime.station_approaches(f.network,0U,f.ids,300.);
    require(!sparse.empty()&&sparse.front().station_id==incoming.front().station_id,"valid sparse fleet suppressed");
    require(f.runtime.station_approaches(f.network,0U,f.ids,std::numeric_limits<double>::quiet_NaN()).empty(),"nonfinite range accepted");
    require(f.runtime.station_approaches(f.network,999U,f.ids,300.).empty(),"out of bounds vehicle accepted");

    terrain::TerrainConfig config;config.fixture=terrain::TerrainFixture::Flat;config.water_level=-100.;
    terrain::TerrainHeightfield terrain(config);(void)terrain.update_residency(500.,0.,24U);
    rail::RailNetwork network;
    rail::RailTrackPlacementRequest request{};request.end_x=1000.;
    const auto edge=network.build_track(request,terrain);require(edge.success(),"legacy track");
    const auto a=network.add_station(0.,0.,"Legacy A",terrain,2U,rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar);
    const auto b=network.add_station(1000.,0.,"Legacy B",terrain,2U,rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar);
    const std::array<rail::RailStationId,2U> stops{a,b};const std::array<rail::RailEdgeId,1U> route{edge.edge};
    const auto service=network.create_service("Legacy",rail::RailServiceType::Local,stops,route);
    const auto depot=network.add_depot(0.,0.,terrain,4U);
    require(service&&depot&&network.assign_depot(service,depot)&&network.assign_trainsets(service,2U)&&
        network.set_service_state(service,rail::RailOperatingState::Active),"legacy service");
    rail::RailVehicleRuntime runtime;
    require(runtime.bind_service(network,service,rail::default_rail_service_motion_spec).success(),"legacy bind");
    std::array<bool,2U> seen{};
    for(unsigned tick=0;tick<20000U&&!(seen[0]&&seen[1]);++tick) {
        for(std::size_t vehicle=0;vehicle<2U;++vehicle) {
            const auto approaches=runtime.station_approaches(network,vehicle,stops,300.);
            for(const auto& encounter:approaches) {
                require(encounter.track_index==(runtime.states()[vehicle].trainset_index&1U),"legacy physical parity wrong");
                require(encounter.stopping&&encounter.distance_metres>0.,"legacy terminal departure invented approach");
                seen[vehicle]=true;
            }
        }
        (void)runtime.tick(network);
    }
    require(seen[0]&&seen[1],"legacy centreline encounters missing");
}
void cache_and_geometry_cases() {
    Fixture f;
    tick_until(f,[&]{return approach(f.snapshot(),f.ids[1]).status==Status::Stopping;},"cache fixture approach");
    const std::array<const rail::RailVehicleRuntime*,1U> runtimes{&f.runtime};
    graphics::RailStationInformationCache cache;
    require(cache.update(f.network,runtimes,0U,1U),"first cache update");
    require(approach(cache.snapshot(),f.ids[1]).lit,"even simulation blink phase");
    const auto first=cache.refresh_count();
    for(unsigned frame=0;frame<300U;++frame)require(!cache.update(f.network,runtimes,0U,1U,nullptr,nullptr,
        graphics::CorridorRenderLod::Near,frame*100U),"paused or solar clock advanced blink");
    require(cache.refresh_count()==first,"paused cache rebuilt");
    require(!cache.update(f.network,runtimes,19U,1U),"approach rebuild at frame rate");
    require(cache.update(f.network,runtimes,20U,1U)&&!approach(cache.snapshot(),f.ids[1]).lit,"odd blink phase");
    const auto off=cache.mesh().vertices.size();
    require(cache.update(f.network,runtimes,40U,1U)&&approach(cache.snapshot(),f.ids[1]).lit,"next bright phase");
    require(cache.mesh().vertices.size()>off,"amber LED face absent");
    require(cache.update(f.network,runtimes,0U,1U)&&approach(cache.snapshot(),f.ids[1]).lit,"backward load did not reset phase");
    cache.invalidate();require(cache.update(f.network,runtimes,0U,1U),"same tick invalidation ignored");
    require(cache.update(f.network,runtimes,100U,1U,nullptr,nullptr,graphics::CorridorRenderLod::Near,1000U),"speed seed");
    require(!cache.update(f.network,runtimes,1000U,1U,nullptr,nullptr,graphics::CorridorRenderLod::Near,1100U),"speed escaped presentation cap");
    require(cache.update(f.network,runtimes,1000U,1U,nullptr,nullptr,graphics::CorridorRenderLod::Near,1250U),"speed coarse refresh missing");
    auto original=f.network.capture_persistent_state();auto edit=original;
    edit.services.front().state=rail::RailOperatingState::Suspended;
    require(f.network.restore_persistent_state(edit),"suspend cache edit");
    require(cache.update(f.network,runtimes,1000U,2U,nullptr,nullptr,graphics::CorridorRenderLod::Near,1251U),"service revision did not bypass cap");
    require(approach(cache.snapshot(),f.ids[1]).status==Status::Quiet,"stale amber after suspension");
    require(cache.update(f.network,runtimes,1000U,2U,nullptr,nullptr,graphics::CorridorRenderLod::Far),"Far clear ignored");
    require(cache.mesh().vertices.empty()&&cache.snapshot().boards.empty(),"Far retained approach detail");
    require(f.network.restore_persistent_state(original),"restore cache graph");
    const auto hash=f.network.state_hash();
    const auto snapshot=f.snapshot(0U);
    const auto mesh=graphics::build_rail_station_information_mesh(snapshot);
    require(f.network.state_hash()==hash,"approach renderer mutated simulation");
    require(mesh.vertices.size()==mesh.structural_values.size(),"semantic count mismatch");
    for(auto index:mesh.indices)require(index<mesh.vertices.size(),"bad dynamic triangle index");
    const auto& display=approach(snapshot,f.ids[1]);unsigned pixels=0U;
    for(const auto& vertex:mesh.vertices) {
        for(float p:vertex.position)require(std::isfinite(p),"nonfinite dynamic geometry");
        const double u=vertex.position[0]-display.anchor.x-display.anchor.along;
        const double v=vertex.position[2]-display.anchor.z-display.anchor.lateral;
        const double y=vertex.position[1]-display.anchor.elevation;
        if(std::abs(u)>.19||std::abs(v)>.60||y<2.3||y>2.93)continue;
        require(std::abs(std::abs(u)-graphics::station_approach_face_depth)<.006 ||
            std::abs(std::abs(u)-graphics::station_approach_text_depth)<.006,
            "approach faces do not face passengers along the platform");
        require(y>=graphics::station_approach_panel_bottom-.002&&y<=graphics::station_approach_panel_top+.002,
            "dynamic face outside dedicated enclosure");
        if(vertex.asset_material&graphics::rail_name_text_marker) {
            ++pixels;require(vertex.color[0]>.9F&&vertex.color[1]>.4F&&vertex.color[2]<.2F,"warning is not amber");
        }
    }
    require(pixels>0U&&pixels<16000U,"LED pixel mesh missing or excessive");
    for(double length:{65.,165.,205.,245.,305.}) {
        Fixture geometry(length);
        const auto& station=geometry.network.stations().front();
        const auto local=graphics::rail_station_approach_anchor(station,0U);
        const auto large=graphics::rail_station_information_anchor(station,0U);
        require(local.valid&&!graphics::local_station_access::in_roof_well(local.along,.60),"indicator in stair well");
        require(std::abs(local.along-graphics::rail_station_local_hanging_guide_along(station))>local.width*.5+.139,"indicator intersects transverse guide");
        require(std::abs(local.along-large.along)>(local.width+large.width)*.5+.39,"two boards intersect");
        std::array<std::size_t,3U> sizes{};unsigned ordinal=0U;
        for(const auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Medium,graphics::CorridorRenderLod::Far}) {
            graphics::RoadRenderMesh housing;
            graphics::append_station_approach_housing({housing,0.,0.,0.,.63},station,0U,lod);
            sizes[ordinal++]=housing.vertices.size();
            for(const auto& v:housing.vertices)require(v.position[1]>=2.359F,"housing violates headroom");
            require(housing.vertices.size()<300U,"case mesh budget exceeded");
        }
        require(sizes[0]>sizes[1]&&sizes[1]>0U&&sizes[2]==0U,"case LOD regression");
        auto renamed=station;renamed.name="改名された駅";
        require(graphics::rail_station_approach_anchor(renamed,0U).along==local.along,"rename moved case");
    }
}
}
int main() {try {
    actual_stopping_cycle();through_cases();unavailable_cases();fleet_and_legacy_cases();cache_and_geometry_cases();
    std::cout<<"Live physical train approach, through clearance, blink/cache and case geometry passed\n";
} catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}}

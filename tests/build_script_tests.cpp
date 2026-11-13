#include "engine/app/build_script.h"
#include "engine/corridor/corridor_save.h"
#include "engine/transport/road_corridor_request.h"

#include <cmath>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void rejects(const std::string& source) {
    const auto demo = metroplex::app::read_build_script("../../scripts/build_scripts/mv_growth_demo.txt");
    require(demo.size() == 8 && demo.front().at == 0 && demo.back().at == 11,
        "MV growth demo parsing");
    std::istringstream input(source);
    try { (void)metroplex::app::parse_build_script(input); }
    catch (const std::runtime_error&) { return; }
    throw std::runtime_error("invalid build-script command was accepted");
}
}

int main() try {
    for(const auto* name:{"WaterIntakePump","WellPump","SewageOutfall","SewageLiftStation","DistrictPark","DisasterPark"}) {
        std::istringstream facility(std::string{"0 facility "}+name+" 10 20\n");
        require(metroplex::app::parse_build_script(facility).size()==1,"water facility script kind");
    }
    std::istringstream civic("0 civic Education 40 60 -1.5 archetype=major\n");
    const auto civic_steps = metroplex::app::parse_build_script(civic);
    const auto& school = std::get<metroplex::ui::PlaceCivicCommand>(civic_steps.front().payload);
    require(school.archetype == metroplex::civic::CivicFacilityArchetype::Major &&
        school.rotation == -1.5, "civic archetype and rotation");
    rejects("0 civic Fire 0 0 archetype=giant\n");
    std::istringstream input(
        "origin 100 -20\n"
        "0 bus_stop 5 6\n"
        "1 harbor -1 2 -1.5\n"
        "2 airfield 8 30 3.141592653589793\n"
        "3 bus_line 7 12 15 # actual saved stop ids\n");
    const auto steps = metroplex::app::parse_build_script(input);
    require(steps.size() == 4 && steps[0].kind == "bus_stop" &&
        steps[0].x == 105 && steps[0].z == -14,"bus stop origin");
    require(steps[1].kind == "harbor" && steps[1].x == 99 && steps[1].z == -18 &&
        steps[1].rotation == -1.5,"harbor position and rotation");
    require(steps[2].kind == "airfield" && steps[2].x == 108 && steps[2].z == 10 &&
        std::abs(steps[2].rotation - 3.141592653589793) < 1e-12,"airfield position and rotation");
    require(steps[3].kind == "bus_line" && steps[3].stops == std::vector<std::uint64_t>{7,12,15},
        "bus line stop order");
    std::istringstream roads("0 road 1 2 3 4 corridor=Japanese4Lane elevation=fixed:18\n");
    const auto road_steps = metroplex::app::parse_build_script(roads);
    const auto& road = std::get<metroplex::ui::BuildRoadCommand>(road_steps[0].payload);
    require(road.corridor.has_value() && road.corridor->asset_id ==
        metroplex::corridor::built_in_corridor_asset_id(metroplex::corridor::BuiltInCorridorPreset::Japanese4Lane) &&
        road.request.elevation_mode == metroplex::transport::RoadElevationMode::Fixed &&
        road.request.fixed_elevation == 18, "road corridor and elevation");
    std::istringstream ramp_script("0 road 0 0 120 0 elevation=fixed:10:17\n");
    const auto ramp_steps = metroplex::app::parse_build_script(ramp_script);
    const auto& ramp = std::get<metroplex::ui::BuildRoadCommand>(ramp_steps.front().payload).request;
    require(ramp.linear_vertical_profile && ramp.fixed_elevation == 10 &&
        ramp.fixed_elevation_end == 17, "road ramp endpoints");
    rejects("0 road 0 0 1 1 elevation=fixed:10:nan\n");
    rejects("0 road 0 0 1 1 elevation=fixed:10:17:2\n");
    std::istringstream one_way_script("0 road -500 -165 -300 -165 corridor=JapaneseOneLane\n");
    const auto one_way_steps = metroplex::app::parse_build_script(one_way_script);
    auto scripted = std::get<metroplex::ui::BuildRoadCommand>(one_way_steps.front().payload);
    const auto& runtime = metroplex::corridor::built_in_runtime_corridor(
        metroplex::corridor::BuiltInCorridorPreset::JapaneseOneLane);
    metroplex::transport::RoadPlacementRequest player_request;
    player_request.points = scripted.request.points;
    metroplex::transport::apply_corridor_to_road_request(player_request, &runtime);
    metroplex::transport::apply_corridor_to_road_request(scripted.request, &runtime);
    require(scripted.request.directionality == metroplex::transport::RoadDirectionality::OneWay &&
        scripted.request.directionality == player_request.directionality &&
        scripted.request.profile == player_request.profile &&
        scripted.request.construction_width == player_request.construction_width &&
        scripted.request.capacity == player_request.capacity &&
        scripted.request.free_flow_cost == player_request.free_flow_cost,
        "scripted corridor request differs from player request");
    metroplex::transport::RoadNetworkSource source;
    const auto edit = metroplex::transport::place_road(source, scripted.request);
    require(edit.success && !edit.created_segments.empty(), "scripted one-way road placement failed");
    require(source.find_segment(edit.created_segments.front())->directionality ==
        metroplex::transport::RoadDirectionality::OneWay, "scripted road was not one-way");
    metroplex::corridor::CorridorRuntimeState corridors;
    require(corridors.apply_road_edit(source, edit, scripted.corridor), "corridor binding failed");
    const auto graph = metroplex::transport::RoadNetwork::compile_with_corridors(source, corridors.bindings());
    require(graph.edges().size() == 1U, "one-way routing graph failed");
    rejects("0 road 0 0 1 1 corridor=unknown\n");
    rejects("0 road 0 0 1 1 elevation=fixed:nan\n");
    rejects("0 road 0 0 1 1 local corridor=Highway\n");
    rejects("0 bus_stop 1\n");
    rejects("0 bus_stop 1 2 extra\n");
    rejects("0 harbor 1 2\n");
    rejects("0 airfield 1 2 nan\n");
    rejects("0 bus_line 1\n");
    rejects("0 bus_line 1 0\n");
    rejects("0 bus_line 1 -2\n");
    rejects("0 bus_line 1 2x\n");
    rejects("1 bus_stop 0 0\n0 bus_line 1 2\n");
    std::string too_many="0 bus_line";
    for (unsigned id=1; id<=129U; ++id) too_many += " " + std::to_string(id);
    rejects(too_many + "\n");
    std::cout << "regional build-script parsing passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

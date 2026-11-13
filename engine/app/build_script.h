#pragma once
#include "engine/ui/player_ui.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace metroplex::app {
struct BuildScriptStep {
    double at = 0, x = 0, z = 0, x2 = 0, z2 = 0, seconds = 0, rotation = 0;
    double radius = 0, depth = 0; // terrain_lower only
    unsigned lanes = 1;
    std::string mode = "ground", layout = "local", result, reason;
    std::string line, kind;
    std::vector<std::uint64_t> stops;
    ui::PlayerCommandPayload payload{};
    std::uint64_t frame = 0;
    bool executed = false;
};
inline std::vector<BuildScriptStep> parse_build_script(std::istream& file) {
    std::vector<BuildScriptStep> steps;
    std::string line; unsigned line_number = 0; double ox = 0, oz = 0;
    while (std::getline(file, line)) {
        ++line_number;
        if (line_number == 1 && line.starts_with("\xef\xbb\xbf")) line.erase(0, 3);
        if (const auto comment = line.find('#'); comment != std::string::npos) line.resize(comment);
        const auto first = line.find_first_not_of(" \t\r");
        if (first == std::string::npos) continue;
        line = line.substr(first, line.find_last_not_of(" \t\r") - first + 1);
        std::istringstream in(line); std::string first_token; in >> first_token;
        const auto bad = [&] { throw std::runtime_error("invalid build script line " + std::to_string(line_number)); };
        if (first_token == "origin") {
            if (!(in >> ox >> oz) || !std::isfinite(ox) || !std::isfinite(oz)) bad();
        } else {
            BuildScriptStep s; s.line = line;
            try { std::size_t end = 0; s.at = std::stod(first_token, &end); if (end != first_token.size()) bad(); }
            catch (const std::exception&) { bad(); }
            if (!std::isfinite(s.at) || s.at < 0 || (!steps.empty() && s.at < steps.back().at) || !(in >> s.kind)) bad();
            const auto point = [&](double& x, double& z) { if (!(in >> x >> z)) bad(); x += ox; z += oz; if (!std::isfinite(x) || !std::isfinite(z)) bad(); };
            if (s.kind == "rail") {
                point(s.x,s.z); point(s.x2,s.z2);
                std::string token;
                bool have_lanes = false, have_mode = false;
                while (in >> token) {
                    if (token == "lanes=1" || token == "lanes=2" || token == "lanes=4") {
                        if (have_lanes) bad();
                        s.lanes = static_cast<unsigned>(token.back() - '0'); have_lanes = true;
                    } else if (token == "ground" || token == "elevated" || token == "bridge" || token == "tunnel") {
                        if (have_mode) bad();
                        s.mode = token; have_mode = true;
                    } else bad();
                }
            } else if (s.kind == "station" || s.kind == "depot") {
                point(s.x,s.z);
                if (s.kind == "station" && (!(in >> s.layout) ||
                    (s.layout != "local" && s.layout != "island" && s.layout != "central"))) bad();
                in >> std::ws;
                if (!in.eof() && (!(in >> s.rotation) || !std::isfinite(s.rotation))) bad();
            } else if (s.kind == "rail_demolish" || s.kind == "demolish_building") {
                point(s.x,s.z);
            } else if (s.kind == "bus_stop") {
                point(s.x,s.z);
            } else if (s.kind == "harbor" || s.kind == "airfield" ||
                    s.kind == "cargo_port" || s.kind == "regional_airport") {
                point(s.x,s.z);
                if (!(in >> s.rotation) || !std::isfinite(s.rotation)) bad();
            } else if (s.kind == "bus_line") {
                std::string token;
                while (in >> token) {
                    std::uint64_t id = 0;
                    const auto parsed = std::from_chars(token.data(),token.data()+token.size(),id);
                    if (parsed.ec != std::errc{} || parsed.ptr != token.data()+token.size() || id == 0 ||
                        s.stops.size() >= 128U) bad();
                    s.stops.push_back(id);
                }
                if (s.stops.size() < 2U) bad();
            } else if (s.kind == "road" || s.kind == "roadcurve") {
                double x1,z1,x2,z2; point(x1,z1); point(x2,z2);
                ui::BuildRoadCommand c; c.request.points = {{x1,z1},{x2,z2}};
                if (s.kind == "roadcurve") {
                    double x3,z3; point(x3,z3);
                    c.request.points.clear();
                    // Quadratic gesture sampled into the same placement request as the road tool.
                    for (int i=0; i<=24; ++i) {
                        const double t=i/24.0, u=1.0-t;
                        c.request.points.push_back({u*u*x1+2*u*t*x2+t*t*x3, u*u*z1+2*u*t*z2+t*t*z3});
                    }
                }
                std::string token;
                bool have_profile = false, have_corridor = false, have_elevation = false;
                while (in >> token) {
                    if (token == "local" || token == "collector" || token == "arterial") {
                        if (have_profile || have_corridor) bad();
                        have_profile = true;
                        if (token == "collector") c.request.profile = transport::RoadProfile::Collector;
                        else if (token == "arterial") c.request.profile = transport::RoadProfile::Arterial;
                    } else if (token.starts_with("corridor=")) {
                        if (have_profile || have_corridor) bad();
                        have_corridor = true;
                        using P = corridor::BuiltInCorridorPreset;
                        const std::pair<const char*, P> presets[] = {
                            {"Japanese2Lane", P::Japanese2Lane}, {"Japanese2LaneMarked", P::Japanese2LaneMarked},
                            {"JapaneseOneLane", P::JapaneseOneLane}, {"Japanese4Lane", P::Japanese4Lane},
                            {"Japanese6Lane", P::Japanese6Lane}, {"Japanese8Lane", P::Japanese8Lane},
                            {"Highway", P::Highway}};
                        bool found = false;
                        for (const auto& [name, preset] : presets) {
                            if (token.substr(9) == name) {
                                const auto& definition = corridor::built_in_corridor_definition(preset);
                                c.corridor = corridor::CorridorAssetReference{definition.asset_id, definition.revision};
                                found = true; break;
                            }
                        }
                        if (!found) bad();
                    } else if (token == "elevation=terrain") {
                        if (have_elevation) bad();
                        have_elevation = true;
                    } else if (token.starts_with("elevation=fixed:")) {
                        if (have_elevation) bad();
                        have_elevation = true;
                        const auto value = token.substr(16);
                        try {
                            std::size_t end = 0;
                            c.request.fixed_elevation = std::stod(value, &end);
                            if (!std::isfinite(c.request.fixed_elevation)) bad();
                            c.request.fixed_elevation_end = c.request.fixed_elevation;
                            if (end < value.size() && value[end] == ':') {
                                const auto end_value = value.substr(end + 1U);
                                std::size_t end_pos = 0;
                                c.request.fixed_elevation_end = std::stod(end_value, &end_pos);
                                if (end_pos != end_value.size() || !std::isfinite(c.request.fixed_elevation_end)) bad();
                                c.request.linear_vertical_profile = c.request.fixed_elevation != c.request.fixed_elevation_end;
                            } else if (end != value.size()) bad();
                        } catch (const std::exception&) { bad(); }
                        c.request.elevation_mode = transport::RoadElevationMode::Fixed;
                        c.request.grade = transport::RoadGrade::GradeSeparated;
                        c.request.connect_at_grade_intersections = false;
                    } else bad();
                }
                const auto definition=transport::road_profile_definition(c.request.profile);
                c.request.capacity=definition.capacity; c.request.free_flow_cost=definition.free_flow_cost;
                s.payload = std::move(c);
            } else if (s.kind == "roadgrid") {
                double x,z,spacing; int cols,rows; point(x,z);
                if (!(in >> cols >> rows >> spacing) || cols < 1 || rows < 1 || cols + rows > 62 || !std::isfinite(spacing) || spacing <= 0) bad();
                ui::BuildRoadGridCommand c;
                for (int i=0; i<=cols; ++i) { transport::RoadPlacementRequest r; r.points={{x+i*spacing,z},{x+i*spacing,z+rows*spacing}}; c.requests.push_back(std::move(r)); }
                for (int i=0; i<=rows; ++i) { transport::RoadPlacementRequest r; r.points={{x,z+i*spacing},{x+cols*spacing,z+i*spacing}}; c.requests.push_back(std::move(r)); }
                s.payload = std::move(c);
            } else if (s.kind == "zone" || s.kind == "zone_frontage") {
                double x1,z1,x2,z2; point(x1,z1); point(x2,z2); std::string type; if (!(in >> type)) bad();
                ui::ApplyZoneCommand c; c.area={std::min(x1,x2),std::min(z1,z2),std::max(x1,x2),std::max(z1,z2)};
                if (type == "commercial") c.type=land_use::ZoningDesignationType::Commercial;
                else if (type == "industrial") c.type=land_use::ZoningDesignationType::Industrial;
                else if (type != "residential") bad();
                in >> std::ws; if (!in.eof() && !(in >> c.density)) bad(); s.payload=std::move(c);
            } else if (s.kind == "facility") {
                std::string kind; if (!(in >> kind)) bad(); ui::PlaceUtilityFacilityCommand c; point(c.x,c.z);
                const std::pair<const char*, ui::UtilityFacilityKind> kinds[] = {
#define BS_KIND(name) {#name, ui::UtilityFacilityKind::name}
                    BS_KIND(WaterPlant), BS_KIND(WaterIntakePump), BS_KIND(WellPump), BS_KIND(SewageOutfall), BS_KIND(SewageLiftStation), BS_KIND(SewagePlant), BS_KIND(OilPowerPlant), BS_KIND(Landfill), BS_KIND(WasteIncinerator), BS_KIND(RecyclingCenter), BS_KIND(PocketPark), BS_KIND(StationPlaza), BS_KIND(MegaSolar), BS_KIND(WindTurbine), BS_KIND(LargeWindTurbine), BS_KIND(NuclearPowerPlant), BS_KIND(RadioMast), BS_KIND(TelecomTower), BS_KIND(ServerFarm),
                    BS_KIND(WaterTowerSmall), BS_KIND(WaterTowerMedium), BS_KIND(WaterTowerLarge), BS_KIND(SewagePlantCompact),
                    BS_KIND(DistrictPark), BS_KIND(DisasterPark)
#undef BS_KIND
                };
                bool found=false; for (const auto& entry : kinds) if (kind==entry.first) { c.kind=entry.second; found=true; break; } if (!found) bad();
                in >> std::ws; if (!in.eof() && (!(in >> c.rotation) || !std::isfinite(c.rotation))) bad(); s.payload=c;
            } else if (s.kind == "civic") {
                std::string kind; if (!(in >> kind)) bad(); ui::PlaceCivicCommand c; point(c.x,c.z); c.capacity=500.0;
                if (kind=="Police") c.service=civic::CivicServiceType::Police;
                else if (kind=="Medical") c.service=civic::CivicServiceType::Healthcare;
                else if (kind=="Education") c.service=civic::CivicServiceType::Education;
                else if (kind!="Fire") bad();
                std::string option;
                bool have_archetype = false, have_rotation = false;
                while (in >> option) {
                    if (option.starts_with("archetype=") && !have_archetype) {
                        const auto size = std::string_view(option).substr(10);
                        if (size == "small") c.archetype = civic::CivicFacilityArchetype::Small;
                        else if (size == "major") c.archetype = civic::CivicFacilityArchetype::Major;
                        else if (size != "standard") bad();
                        have_archetype = true;
                    } else if (!have_rotation) {
                        std::istringstream angle(option);
                        if (!(angle >> c.rotation) || !angle.eof() || !std::isfinite(c.rotation)) bad();
                        have_rotation = true;
                    } else bad();
                }
                s.payload=c;
            } else if (s.kind == "demolish_road") { point(s.x,s.z); }
            else if (s.kind == "terrain_lower" || s.kind == "terrain_raise" || s.kind == "terrain_level") {
                // Test aid: lower the terrain by up to `depth` metres within `radius` (the brush path,
                // so the deferred hydrology / water flush runs exactly as for a player edit).
                point(s.x,s.z);
                if (!(in >> s.radius >> s.depth) || !(s.radius > 0) ||
                    (s.kind != "terrain_level" && !(s.depth > 0)) || !std::isfinite(s.radius) || !std::isfinite(s.depth)) bad();
            }
            else if (s.kind == "speed") { unsigned speed; if (!(in >> speed) || speed > 255 || speed == 0 || !ui::valid_simulation_speed(static_cast<ui::SimulationSpeed>(speed))) bad(); s.payload=ui::SetSimulationSpeedCommand{static_cast<ui::SimulationSpeed>(speed)}; }
            else bad();
            in.clear(); in >> std::ws; if (!in.eof()) bad(); steps.push_back(std::move(s));
            continue;
        }
        in >> std::ws; if (!in.eof()) bad();
    }
    if (file.bad()) throw std::runtime_error("cannot read perf build script");
    if (steps.empty()) throw std::runtime_error("perf build script contains no steps");
    return steps;
}
inline std::vector<BuildScriptStep> read_build_script(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot open perf build script");
    return parse_build_script(file);
}
}

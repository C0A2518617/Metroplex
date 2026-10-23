#include "engine/graphics/rail_render.h"
#include "engine/graphics/rail_station_static_equipment.h"
#include "engine/graphics/rail_station_approach_indicator.h"
#include "engine/graphics/rail_station_information_anchor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <iterator>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace metroplex;

namespace {
void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

terrain::TerrainHeightfield flat_terrain() {
    terrain::TerrainConfig config{};
    config.fixture = terrain::TerrainFixture::Flat;
    config.water_level = -100.0;
    config.amplitude = 0.0;
    config.sample_spacing = 4.0;
    terrain::TerrainHeightfield terrain(config);
    (void)terrain.update_residency(0.0, 0.0, 8U);
    return terrain;
}

void restore(rail::RailNetwork& network, const rail::RailPersistentState& state) {
    std::string error;
    require(network.restore_persistent_state(state, &error), "restore failed: " + error);
}

std::vector<std::array<float, 3>> structure(const graphics::RoadRenderMesh& mesh) {
    std::vector<std::array<float, 3>> result;
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
        const auto& v = mesh.vertices[i];
        if (mesh.structural_values[i] == graphics::rail_station_visual_code &&
            !(v.asset_material & graphics::rail_name_text_marker))
            result.push_back({v.position[0], v.position[1], v.position[2]});
    }
    return result;
}

void require_same_mesh(const graphics::RoadRenderMesh& first,
    const graphics::RoadRenderMesh& second) {
    require(first.indices == second.indices, "visual time changed indices");
    require(first.structural_values == second.structural_values, "visual time changed semantics");
    require(first.vertices.size() == second.vertices.size(), "visual time changed vertex count");
    for (std::size_t i = 0; i < first.vertices.size(); ++i) {
        const auto& a = first.vertices[i];
        const auto& b = second.vertices[i];
        require(std::equal(std::begin(a.position), std::end(a.position), std::begin(b.position)) &&
            std::equal(std::begin(a.color), std::end(a.color), std::begin(b.color)) &&
            std::equal(std::begin(a.road_coordinates), std::end(a.road_coordinates), std::begin(b.road_coordinates)) &&
            a.road_profile == b.road_profile && a.road_flags == b.road_flags &&
            a.asset_material == b.asset_material, "visual time changed static station vertex");
    }
}

struct DetailCounts { std::size_t equipment = 0, signs = 0, text = 0; };

DetailCounts check_geometry(const graphics::RoadRenderMesh& mesh,
    const rail::RailStation& station, double heading, graphics::CorridorRenderLod lod) {
    require(!mesh.vertices.empty(), "empty station mesh");
    require(mesh.structural_values.size() == mesh.vertices.size(), "semantic count mismatch");
    require(mesh.indices.size() % 3U == 0U, "incomplete triangle");
    for (const auto index : mesh.indices) require(index < mesh.vertices.size(), "invalid vertex index");
    const auto site = rail::rail_station_site_layout(station, heading);
    const auto spec = rail::rail_station_layout_spec(station.layout);
    const bool civic = rail::rail_station_has_civic_concourse(station);
    const bool paid_local = station.layout == rail::RailStationLayout::LocalThreeCar && !civic &&
        station.elevation_mode == rail::RailElevationMode::Surface && !station.document_revision.bound();
    const double canopy = std::min(spec.platform_length - 4., spec.platform_length * (civic ? .72 : .62));
    std::vector<double> roof_posts;
    const auto add_roof_segment = [&](double first, double last, unsigned minimum) {
        const unsigned bays = std::max(minimum, static_cast<unsigned>(std::ceil((last - first) / 9.)));
        for (unsigned bay = 0; bay < bays; ++bay) {
            const double u = first + (last - first) * (bay + .5) / bays;
            if (!civic || u <= -8.9 || u >= 2.6) roof_posts.push_back(u);
        }
    };
    if (paid_local) {
        add_roof_segment(-canopy * .5, -17.85, 1U);
        add_roof_segment(-5.00, canopy * .5, 1U);
    } else add_roof_segment(-canopy * .5, canopy * .5, 2U);
    constexpr auto detail_mask = graphics::rail_station_equipment_marker |
        graphics::rail_station_sign_structure_marker;
    // Separate the new, explicitly owned equipment from the unchanged old
    // budget. Match the small approach housing to its exact shared emitter,
    // including position/material/colour, rather than exempting a broad region.
    graphics::RoadRenderMesh approach_reference;
    if(paid_local)for(unsigned platform=0;platform<station.platforms;++platform)
        graphics::append_station_approach_housing({approach_reference,station.x,
            station.elevation+(graphics::rail_station_boarding_height-.08),station.z,heading},
            station,platform,lod);
    const std::size_t approach_per_platform=lod==graphics::CorridorRenderLod::Near?152U:
        lod==graphics::CorridorRenderLod::Medium?56U:0U;
    require(approach_reference.vertices.size()<=approach_per_platform*station.platforms,
        "new approach housing exceeded its separately scoped fixed-size budget");
    std::size_t new_equipment=0,new_approach=0;
    const auto matches_approach=[&](const graphics::RoadRenderVertex& vertex) {
        return std::any_of(approach_reference.vertices.begin(),approach_reference.vertices.end(),
            [&](const auto& other) {
                return std::equal(std::begin(vertex.position),std::end(vertex.position),std::begin(other.position))&&
                    std::equal(std::begin(vertex.color),std::end(vertex.color),std::begin(other.color))&&
                    vertex.road_flags==other.road_flags&&vertex.asset_material==
                        (other.asset_material|graphics::rail_station_platform_furniture_marker);
            });
    };
    DetailCounts counts;
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
        const auto& v = mesh.vertices[i];
        for (const auto value : v.position) require(std::isfinite(value), "nonfinite position");
        for (const auto value : v.color) require(std::isfinite(value), "nonfinite color");
        if (mesh.structural_values[i] != graphics::rail_station_visual_code) continue;
        if (v.asset_material & graphics::rail_name_text_marker) ++counts.text;
        else {
            counts.equipment += (v.asset_material & graphics::rail_station_equipment_marker) != 0;
            counts.signs += (v.asset_material & graphics::rail_station_sign_structure_marker) != 0;
            if(v.asset_material&graphics::station_static_equipment::marker)
                new_equipment+=((v.asset_material&graphics::rail_station_equipment_marker)!=0)+
                    ((v.asset_material&graphics::rail_station_sign_structure_marker)!=0);
            else if((v.asset_material&graphics::rail_station_sign_structure_marker)&&matches_approach(v))
                ++new_approach;
        }
        if (!(v.asset_material & detail_mask)) continue;
        require(rail::rail_station_site_contains_point(site, v.position[0], v.position[2], .002),
            "station equipment escaped topology-owned protected footprint");
    }
    // Check complete triangle bounds: checking only corners misses a broad
    // panel crossing a track while its vertices lie on opposite platforms.
    for (std::size_t t = 0; t < mesh.indices.size(); t += 3U) {
        const std::array indices{mesh.indices[t], mesh.indices[t + 1U], mesh.indices[t + 2U]};
        if (mesh.structural_values[indices[0]] != graphics::rail_station_visual_code) continue;
        if (!(mesh.vertices[indices[0]].asset_material & detail_mask)) continue;
        std::array<double, 3> low{1e9, 1e9, 1e9}, high{-1e9, -1e9, -1e9};
        for (const auto index : indices) {
            const auto& v = mesh.vertices[index];
            const double dx = v.position[0] - station.x, dz = v.position[2] - station.z;
            const std::array point{dx * std::cos(heading) + dz * std::sin(heading),
                double(v.position[1]) - station.elevation,
                -dx * std::sin(heading) + dz * std::cos(heading)};
            for (std::size_t axis = 0; axis < 3U; ++axis) {
                low[axis] = std::min(low[axis], point[axis]);
                high[axis] = std::max(high[axis], point[axis]);
            }
        }
        // The platform stair/lift well is an open vertical route, including
        // in civic three-car fixtures. Close fittings and suspended signs
        // must not bridge it just because they clear the running tracks.
        if (rail::rail_station_has_civic_concourse(station) && high[0] > -8.899 &&
            low[0] < 2.599 && high[1] > graphics::rail_station_boarding_surface_height(station.layout) + .001 && low[1] < 5.739) {
            for (unsigned platform = 0; platform < spec.platforms; ++platform) {
                const double offset = rail::rail_station_platform_offset(station.layout, platform);
                require(!(high[2] > offset - .849 && low[2] < offset + .849),
                    "equipment/sign triangle blocks civic platform stair/lift well");
            }
        }
        if (paid_local && high[0] > -17.599 && low[0] < -5.601 &&
            high[1] > graphics::rail_station_boarding_surface_height(station.layout) + .001 && low[1] < 8.319) {
            for (double side : {-1., 1.}) {
                const double stair = side * 5.87;
                const double deck=graphics::rail_station_boarding_surface_height(station.layout);
                const double first_riser=(6.12-deck)/28.;
                // Only the supported header over the bottom step may enter
                // this formerly all-height exclusion. Its underside retains
                // over 2.10 m above that actual tread, not just above deck.
                // Full triangle/body SAT remains in station_paid_access_tests.
                const bool overhead_access_header=
                    (mesh.vertices[indices[0]].asset_material&graphics::rail_station_access_marker)&&
                    low[0]>-5.65&&high[0]<-5.54&&
                    low[1]>=deck+first_riser+2.10+.02&&high[1]<deck+2.65;
                require(overhead_access_header||!(high[2] > stair - .599 && low[2] < stair + .599),
                    "equipment/sign triangle blocks the paid footbridge stair/headroom");
            }
        }
        // Suspended display bodies must occupy a clear bay: a knee brace
        // through a readable face is a geometry defect, even off the tracks.
        const double deck=graphics::rail_station_boarding_surface_height(station.layout)-.08;
        if ((mesh.vertices[indices[0]].asset_material & graphics::rail_station_sign_structure_marker) &&
            low[1]>=deck+2.349 && high[1]<=deck+3.001) {
            for(unsigned platform=0;platform<spec.platforms;++platform) {
                const double offset=rail::rail_station_platform_offset(station.layout,platform);
                if(high[2]<offset-.18 || low[2]>offset+.18)continue;
                for(const double post:roof_posts) {
                    require(!(high[0]>post-.30 && low[0]<post+.30),
                        "suspended display body intersects support/brace bay");
                }
            }
        }
        // LegacyCompact retains its historical narrow, ground-level deck;
        // the modern formation clearance contract applies to modern layouts.
        if (station.layout == rail::RailStationLayout::LegacyCompact ||
            high[0] < -spec.platform_length * .5 || low[0] > spec.platform_length * .5 ||
            high[1] < .23 || low[1] > 5.08) continue;
        for (unsigned track = 0; track < spec.tracks; ++track) {
            const double center = rail::rail_station_track_offset(station.layout, track);
            require(!(high[2] > center - 1.499 && low[2] < center + 1.499),
                "equipment/sign triangle intersects train envelope on track " + std::to_string(track));
        }
    }
    if(counts.signs>0) {
        const bool modern=station.layout!=rail::RailStationLayout::LegacyCompact;
        const double board_along=civic?graphics::rail_station_civic_nameboard_along(station):
            (station.layout==rail::RailStationLayout::LocalThreeCar?std::max(9.35,canopy*.18):canopy*.18);
        const double base=graphics::rail_station_boarding_surface_height(station.layout)-.08;
        for(unsigned platform=0;platform<spec.platforms;++platform) {
            const double offset=rail::rail_station_platform_offset(station.layout,platform);
            const double board_offset=rail::rail_station_platform_half_width(station.layout)<=1.5?.75:1.;
            const bool island=station.layout==rail::RailStationLayout::CentralTenCar;
            const double board_lateral=island?offset:offset+(modern&&!civic?(offset<0?-board_offset:board_offset):(offset<0?board_offset:-board_offset));
            unsigned left=0,right=0,center=0;
            for(std::size_t i=0;i<mesh.vertices.size();++i) {
                if(mesh.structural_values[i]!=graphics::rail_station_visual_code)continue;
                const auto& v=mesh.vertices[i];
                if(!(v.asset_material & graphics::rail_station_platform_furniture_marker))continue;
                const double dx=v.position[0]-station.x,dz=v.position[2]-station.z;
                const double along=dx*std::cos(heading)+dz*std::sin(heading)-board_along;
                const double lateral=-dx*std::sin(heading)+dz*std::cos(heading)-board_lateral;
                const double y=v.position[1]-station.elevation;
                if(std::abs(along)<1.66 && std::abs(lateral)<.13 && y>base+.019 && y<base+2.45) {
                    const double from_center=lateral+board_lateral-offset;
                    require(island?rail::rail_station_platform_half_width(station.layout)-.13>=1.20:
                        std::abs(from_center)>=.60-.001,
                        "nameboard intrudes into central 1.20 m pedestrian clearway");
                    if(y<base+1.44) {
                        const double tactile=std::max(.45,rail::rail_station_platform_half_width(station.layout)-.45);
                        const double half_strip=modern?.15:.055;
                        require(std::abs(std::abs(from_center)-tactile)>half_strip+.001,
                            "nameboard support stands on tactile band");
                    }
                }
                if(std::abs(lateral)>.071 || y<base+.019 || y>base+1.44)continue;
                if(std::abs(along+1.35)<.05)++left;
                if(std::abs(along-1.35)<.05)++right;
                if(std::abs(along)<.10)++center;
            }
            require(left==4 && right==4,"station nameboard must have exactly two grounded side supports");
            require(center==0,"obsolete central T-post remains below station nameboard");
        }
    }
    // The original roof/sign allowance remains unchanged for non-photo stations.
    // Local photo equipment adds two supported cable runs and bounded end gear;
    // account for those actual repeated modules rather than a global cap increase.
    std::size_t equipment_budget=4096U;
    if (paid_local) {
        const double length=rail::rail_station_spec(station).platform_length;
        const auto bays=static_cast<std::size_t>(std::ceil((length-1.2)/6.0));
        const auto drains=static_cast<std::size_t>(std::ceil(length/24.0));
        equipment_budget+=2U*(100U*bays+8U*(bays+1U)+72U*drains+270U)+168U;
        // The existing roof fittings also repeat once the original65m is extended.
        equipment_budget+=static_cast<std::size_t>(std::max(0.0,std::ceil((length-65.0)/9.0)))*128U;
    }
    if(station.layout==rail::RailStationLayout::CentralTenCar) {
        // Central photo fittings repeat along both island platforms. Bound
        // the actual six-metre modules separately from fixed hall equipment.
        equipment_budget+=spec.platforms*static_cast<std::size_t>(std::ceil(spec.platform_length/6.))*384U;
    }
    const auto new_layout=graphics::station_static_equipment::layout(station);
    const auto nameplates=static_cast<std::size_t>(std::count_if(new_layout.begin(),new_layout.end(),[](const auto& item) {
        return item.kind==graphics::station_static_equipment::Kind::VerticalNameplate;
    }));
    // 1,906 reused vending vertices plus ticket/poster/EXIT shells; each pillar
    // adds at most112 non-text band/plate vertices. Font runs remain independent.
    require(new_equipment<=(paid_local || station.layout==rail::RailStationLayout::CentralTenCar?2200U:0U)+112U*nameplates,
        "new static equipment exceeded its independent per-module budget");
    require(new_approach==approach_reference.vertices.size(),
        "approach reference does not match all actual rendered housing vertices");
    const auto legacy_detail=counts.equipment+counts.signs-new_equipment-new_approach;
    require(legacy_detail<=equipment_budget,
        "legacy structural detail exceeded unchanged scoped module budget: "+std::to_string(legacy_detail)+
        " > "+std::to_string(equipment_budget));
    return counts;
}

void geometry_cases(const terrain::TerrainHeightfield& terrain) {
    for (const auto [layout, civic] : {
            std::pair{rail::RailStationLayout::LocalThreeCar, false},
            std::pair{rail::RailStationLayout::CentralTenCar, false},
            std::pair{rail::RailStationLayout::LocalThreeCar, true},
            std::pair{rail::RailStationLayout::CorridorThreeCar, true},
            std::pair{rail::RailStationLayout::LegacyCompact, true}}) {
        for (const double heading : {0.0, .63, std::numbers::pi * .5}) {
            for (const auto id : {1U, 2U}) {
                rail::RailNetwork network;
                auto state = network.capture_persistent_state();
                state.next_station_id = id;
                restore(network, state);
                require(network.add_station(24, 16, "Plain", terrain, 2U,
                    rail::RailElevationMode::Surface, {}, layout, heading) == id, "station creation");
                state = network.capture_persistent_state();
                state.stations.front().civic_concourse = civic;
                restore(network, state);
                const double effective_heading = network.station_heading_radians(id);
                std::array<DetailCounts, 3> counts{};
                std::size_t lod_index = 0;
                for (const auto lod : {graphics::CorridorRenderLod::Near,
                        graphics::CorridorRenderLod::Medium, graphics::CorridorRenderLod::Far}) {
                    const auto hash = network.state_hash();
                    const auto mesh = graphics::build_rail_mesh(network, 0, &terrain, nullptr, nullptr, lod);
                    counts[lod_index++] = check_geometry(mesh, network.stations().front(), effective_heading,lod);
                    const auto repeated = graphics::build_rail_mesh(network, 86'401.25, &terrain, nullptr, nullptr, lod);
                    require_same_mesh(mesh, repeated);
                    require(network.state_hash() == hash, "render mutated network state");
                    state.stations.front().name = "Renamed Central";
                    restore(network, state);
                    const auto renamed = graphics::build_rail_mesh(network, 0, &terrain, nullptr, nullptr, lod);
                    require(structure(mesh) == structure(renamed), "station rename changed physical structure");
                    state.stations.front().name = "Plain";
                    restore(network, state);
                }
                require(counts[0].equipment > counts[1].equipment && counts[1].equipment > 0,
                    "Near fittings or Medium housed lights missing");
                require(counts[0].signs > 0 && counts[1].signs > 0, "service/name sign structure missing");
                require(counts[1].text == 0, "Medium LOD retained lettering");
                require(counts[2].equipment == 0 && counts[2].signs == 0 && counts[2].text == 0,
                    "Far LOD retained close-detail equipment");
                std::cout << "layout=" << int(layout) << " civic=" << civic << " heading=" << heading << " id=" << id
                    << " near equipment=" << counts[0].equipment << " signs=" << counts[0].signs
                    << " text=" << counts[0].text << " medium equipment=" << counts[1].equipment << '\n';
            }
        }
    }
}

void require_no_service(const graphics::RailStationServiceGuide& guide) {
    require(!guide.active && guide.line_name == "NO SERVICE", "inactive platform claimed a service");
    require(guide.adjacent_stop.empty() && guide.interval_label.empty(), "inactive platform invented service detail");
}

// Build physical stop topology and approach tracks. Saved timing outputs are
// changed below because this is a renderer test, not a timetable simulation.
void service_cases(const terrain::TerrainHeightfield& terrain, rail::RailStationLayout layout) {
    rail::RailNetwork network;
    std::array<rail::RailStationId, 5> ids{};
    const std::array<std::string, 5> names{"West", "Skip West", "Middle", "Skip East", "East"};
    for (std::size_t i = 0; i < ids.size(); ++i) {
        ids[i] = network.add_station((double(i) - 2.) * 320., 0, names[i], terrain, 2U,
            rail::RailElevationMode::Surface, {}, layout);
        require(ids[i] != 0, "service fixture station creation");
    }
    require_no_service(graphics::rail_station_service_guide(network, network.stations()[2], 0U));
    const auto spec = rail::rail_station_layout_spec(layout);
    for (unsigned track = 0; track < spec.tracks; ++track) {
        for (std::size_t i = 1; i < ids.size(); ++i) {
            const auto start = network.station_port(ids[i - 1], track, 1U);
            const auto end = network.station_port(ids[i], track, 0U);
            require(start && end, "service fixture station ports");
            rail::RailTrackPlacementRequest request{};
            request.start_x = start->x; request.start_z = start->z;
            request.end_x = end->x; request.end_z = end->z;
            require(network.build_track(request, terrain).success(), "service fixture approach track");
        }
    }
    const auto base = network.capture_persistent_state();
    for (unsigned track = 0; track < spec.tracks; ++track) {
        restore(network, base);
        std::vector<rail::RailServiceStop> stops;
        for (const auto id : ids) {
            const auto stop = network.station_stop(id, track);
            require(stop.has_value(), "service fixture physical stop");
            stops.push_back({id, stop->node_id, 0U, track});
        }
        std::vector<rail::RailEdgeId> route;
        for (std::size_t i = 1; i < stops.size(); ++i) {
            const auto leg = network.route_between_stops(stops[i - 1], stops[i]);
            require(!leg.empty(), "service fixture disconnected leg");
            route.insert(route.end(), leg.begin(), leg.end());
        }
        const auto service_id = network.create_service("Real Line", rail::RailServiceType::Local, stops, route);
        require(service_id != 0, "service fixture line creation");
        auto state = network.capture_persistent_state();
        auto& service = state.services.front();
        service.state = rail::RailOperatingState::Active;
        service.assigned_trainsets = 1U;
        service.headway_minutes = 8.01;
        service.color_r = .15; service.color_g = .55; service.color_b = .85;
        service.stopping_pattern = {true, false, true, false, true};
        restore(network, state);
        const unsigned platform = layout == rail::RailStationLayout::CentralTenCar ? track / 2U : track;
        const auto guide = [&]() { return graphics::rail_station_service_guide(network, network.stations()[2], platform); };
        auto shown = guide();
        require(shown.active && shown.line_name == "Real Line", "active line name not shown");
        require(shown.adjacent_stop == "< West   |   East >", "adjacency did not skip non-stopping stations");
        require(shown.interval_label == "~ 9 MIN INTERVAL", "headway did not round up");
        require(std::abs(shown.color[0] - .15F) < 1e-6 && std::abs(shown.color[1] - .55F) < 1e-6 &&
            std::abs(shown.color[2] - .85F) < 1e-6, "line color ignored");
        require_no_service(graphics::rail_station_service_guide(network, network.stations()[2], 1U - platform));
        require_no_service(graphics::rail_station_service_guide(network, network.stations()[2], 99U));
        require_no_service(graphics::rail_station_service_guide(network, network.stations()[1], platform));
        require(graphics::rail_station_service_guide(network, network.stations().front(), platform).adjacent_stop == "Middle >",
            "terminus invented a preceding stop");
        require(graphics::rail_station_service_guide(network, network.stations().back(), platform).adjacent_stop == "< Middle",
            "terminus invented a following stop");
        for (const auto inactive : {rail::RailOperatingState::Suspended, rail::RailOperatingState::Disconnected,
                rail::RailOperatingState::DepotUnavailable}) {
            service.state = inactive;
            restore(network, state);
            require_no_service(guide());
        }
        service.state = rail::RailOperatingState::Active;
        service.assigned_trainsets = 0;
        restore(network, state);
        require_no_service(guide());
        service.assigned_trainsets = 1;
        for (const auto [headway, expected] : std::array<std::pair<double, const char*>, 8>{{
                {.0001, "~ 1 MIN INTERVAL"}, {8.0, "~ 8 MIN INTERVAL"}, {999.01, "~ 999 MIN INTERVAL"},
                {1e300, "~ 999 MIN INTERVAL"}, {0., "INTERVAL --"}, {-1., "INTERVAL --"},
                {std::numeric_limits<double>::infinity(), "INTERVAL --"},
                {std::numeric_limits<double>::quiet_NaN(), "INTERVAL --"}}}) {
            service.headway_minutes = headway;
            restore(network, state);
            require(guide().interval_label == expected, "headway bounds/nonfinite handling failed");
        }
        service.headway_minutes = 12.;
        service.name.clear();
        restore(network, state);
        require(guide().line_name == "SERVICE", "unnamed line lost safe fallback");
        service.name = "Real Line";
        restore(network, state);
        const auto before = graphics::build_rail_mesh(network, 0., &terrain);
        service.name = "Changed Line";
        service.color_r = .70;
        service.headway_minutes = 4.;
        state.stations.front().name = "Renamed West";
        restore(network, state);
        shown = guide();
        require(shown.line_name == "Changed Line" && shown.interval_label == "~ 4 MIN INTERVAL" &&
            shown.adjacent_stop == "< Renamed West   |   East >" && std::abs(shown.color[0] - .70F) < 1e-6,
            "guide did not follow real service/station changes");
        const auto after = graphics::build_rail_mesh(network, 0., &terrain);
        require(structure(before) == structure(after), "service update changed physical station structure");
        require_same_mesh(after, graphics::build_rail_mesh(network, 9000., &terrain));
    }
}
} // namespace

int main() {
    try {
        const auto terrain = flat_terrain();
        geometry_cases(terrain);
        service_cases(terrain, rail::RailStationLayout::LocalThreeCar);
        service_cases(terrain, rail::RailStationLayout::CentralTenCar);
        std::cout << "Station equipment and truthful service guide tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

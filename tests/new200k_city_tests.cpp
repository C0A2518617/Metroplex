#include "engine/app/population_city_fixture.h"
#include "engine/app/level_crossing_detection.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/new200k_region.h"
#include "engine/terrain/water_geography.h"
#include "engine/graphics/metro_view.h"
#include "engine/graphics/rail_render.h"
#include "engine/graphics/parcel_ground_plan.h"
#include "engine/corridor/corridor_registry.h"
#include <cmath>
#include <iostream>
#include <queue>
#include <unordered_set>

namespace {
bool live_crossing_topology() {
    using namespace metroplex;
    transport::RoadNetworkSource roads;
    if(!roads.add_node({1,{0,-20},{}}) || !roads.add_node({2,{0,20},{}}) ||
       !roads.add_node({3,{4,-20},{}}) || !roads.add_node({4,{4,0},{}}) ||
       !roads.add_node({5,{4,20},{}}) ||
       !roads.add_segment({1,1,2,transport::RoadProfile::Collector}) ||
       !roads.add_segment({2,3,4,transport::RoadProfile::Local}) ||
       !roads.add_segment({3,4,5,transport::RoadProfile::Local}))return false;
    rail::RailPersistentState track;track.nodes={{1,-40,0,0},{2,40,0,0}};
    rail::RailEdge edge;edge.id=1;edge.from=1;edge.to=2;edge.length=80;
    track.edges.push_back(edge);track.next_node_id=3;track.next_edge_id=2;
    rail::RailNetwork rails;if(!rails.restore_persistent_state(track))return false;
    const auto first_signature=app::level_crossing_rail_geometry_signature(rails);
    const auto sites=app::discover_level_crossings(roads,rails);
    if(sites.size()!=1 || std::abs(sites.front().x)>.001 || std::abs(sites.front().z)>.001)return false;
    std::vector<app::PopulationCityLevelCrossingGateState> gates;std::vector<double> timers;
    const std::array train{app::LevelCrossingTrainObservation{-10,0,0,100,0,false,true}};
    if(!app::reconcile_level_crossing_gates(sites,train,gates,timers) || !gates.front().warning ||
       gates.front().closure!=1.)return false;
    const auto mapped=app::map_level_crossing_controls(roads,gates);
    if(mapped.size()!=3 || std::any_of(mapped.begin(),mapped.end(),[](const auto& item){
        return !item.control.blocked || item.gate_index!=0;
    }))return false;
    gates.front().closure=.4;gates.front().warning=false;timers.front()=.3;
    if(app::reconcile_level_crossing_gates(sites,{},gates,timers) || gates.front().closure!=.4 || timers.front()!=.3)return false;
    for(auto& node:track.nodes)node.z=8.;
    if(!rails.restore_persistent_state(track) || first_signature==app::level_crossing_rail_geometry_signature(rails))return false;
    const auto moved=app::discover_level_crossings(roads,rails);
    if(moved.size()!=1 || std::abs(moved.front().z-8.)>.001 ||
       !app::reconcile_level_crossing_gates(moved,{},gates,timers) || gates.front().closure!=0.)return false;
    const auto moved_controls=app::map_level_crossing_controls(roads,gates);
    const auto road_control=std::find_if(moved_controls.begin(),moved_controls.end(),[](const auto& item){return item.control.segment==1;});
    if(road_control==moved_controls.end() || std::abs(road_control->control.station_metres-28.)>.001)return false;
    track.edges.front().elevation_mode=rail::RailElevationMode::Bridge;
    if(!rails.restore_persistent_state(track) || !app::discover_level_crossings(roads,rails).empty())return false;
    track.edges.front().elevation_mode=rail::RailElevationMode::Surface;
    if(!rails.restore_persistent_state(track) || !roads.remove_segment(1) ||
       !roads.remove_segment(2) || !roads.remove_segment(3))return false;
    const auto removed=app::discover_level_crossings(roads,rails);
    return removed.empty() && app::reconcile_level_crossing_gates(removed,{},gates,timers) && gates.empty() && timers.empty();
}
}

int main() {
    using namespace metroplex;
    if(!live_crossing_topology()) {std::cerr<<"Live crossing topology lifecycle failed\n";return 43;}
    // A frozen or signal-held formation must not open a crossing under its
    // tail. A stopped train away from it must not start an approach warning.
    if (!app::level_crossing_requires_warning(0, 0, 50, 0, 0, 100, 0, false, false) ||
        !app::level_crossing_requires_warning(0, 0, 50, 0, 0, 100, 0, false, true) ||
        !app::level_crossing_requires_warning(0, 0, -50, 0, 0, 100, 0, false, true) ||
        !app::level_crossing_requires_warning(0, 0, 50, 0, 0, 100, 0, true, false) ||
        app::level_crossing_requires_warning(0, 0, -100, 0, 0, 100, 0, true, false) ||
        !app::level_crossing_requires_warning(0, 0, -200, 0, 0, 100, 20, false, false) ||
        app::level_crossing_requires_warning(0, 0, 121, 0, 0, 100, 20, false, false) ||
        app::level_crossing_requires_warning(0, 0, 50, 40, 0, 100, 20, false, false) ||
        !app::level_crossing_requires_warning(0, 0, 0, 50, 1.5707963F, 100, 0, false, true)) {
        std::cerr << "Crossing occupancy detection failed\n"; return 15;
    }
    const auto config=app::new200k_city_config();
    auto invalid=config;invalid.chunk_count=0;
    try { (void)app::make_population_city_blueprint(invalid);return 14; }
    catch(const std::invalid_argument&) {}
    if (config.blocks_x * config.block_spacing != terrain::new200k_extent ||
        config.blocks_z * config.block_spacing != terrain::new200k_depth) return 33;
    const auto city=app::make_population_city_blueprint(config);
    // The reported bend at (705, 631) changes from a raised Local sidewalk
    // to a flush Japanese one-lane shoulder. Both walking corners must stay
    // between the clipped mouths; otherwise a rounded boundary doubles back
    // into the adjacent segment and leaves pointed/overlapping pavement.
    graphics::RoadCorridorRuntimeMap bend_bindings;
    bend_bindings[429U] = &corridor::built_in_runtime_corridor(
        corridor::BuiltInCorridorPreset::JapaneseOneLane);
    for (const auto lod : {graphics::CorridorRenderLod::Near,
        graphics::CorridorRenderLod::Medium, graphics::CorridorRenderLod::Far}) {
        const auto bend = graphics::build_road_junction_geometry(city.roads,
            *city.roads.find_node(411U), nullptr, &bend_bindings, lod);
        if (bend.approaches.size() != 2U || bend.sidewalk_corner_patches != 2U) return 40;
        std::size_t walking_vertices = 0U;
        for (const auto index : bend.mesh.indices) {
            const auto& vertex = bend.mesh.vertices[index];
            const auto element = (vertex.road_flags >> graphics::road_render_element_shift) & 255U;
            if (element != static_cast<std::uint32_t>(corridor::CorridorElementType::Sidewalk) &&
                element != graphics::road_render_pedestrian_shoulder_element) continue;
            ++walking_vertices;
            for (const auto& approach : bend.approaches) {
                const auto along = (vertex.position[0] - approach.cutback.center.x) *
                    approach.outward_direction.x +
                    (vertex.position[2] - approach.cutback.center.y) * approach.outward_direction.y;
                if (along > .002) {
                    std::cerr << "Mixed-width bend walking surface folds past its mouth\n";
                    return 41;
                }
            }
        }
        if (walking_vertices == 0U) return 42;
    }
    // Reported New200K T at (1184, 587.6): a 0.6 m residual terminal
    // previously emitted a fourth crossing and a semicircular sidewalk cap.
    const auto* residual = city.roads.find_segment(406U);
    const auto* residual_junction = city.roads.find_node(327U);
    if (!residual || !residual_junction ||
        !graphics::road_is_embedded_dead_end(city.roads, *residual) ||
        !graphics::build_road_segment_mesh(city.roads, *residual).indices.empty() ||
        graphics::build_road_junction_geometry(city.roads, *residual_junction).approaches.size() != 3U)
        return 38;
    // A real 31.7 m dead end in the same neighbourhood remains visible.
    if (graphics::road_is_embedded_dead_end(city.roads, *city.roads.find_segment(409U)) ||
        graphics::build_road_segment_mesh(city.roads, *city.roads.find_segment(409U)).indices.empty())
        return 39;
    const auto settlement=app::make_city_settlement(city);
    std::uint64_t dwellings=0U, residents=0U;
    std::size_t detached=0U, expansion_flats=0U;
    for (std::size_t i=0;i<city.parcels.size();++i) {
        const auto& parcel=city.parcels[i];
        const auto& entry=settlement.parcels[i];
        if (!parcel.buildable || parcel.formation.land_use!=building::BuildingUse::Residential) continue;
        if (entry.dwelling_units!=app::new200k_dwelling_units(parcel) ||
            entry.capacity!=entry.dwelling_units*3U || entry.occupied>entry.capacity) return 34;
        const auto& f=parcel.formation.footprint;
        if (parcel.planned_floor_count<=3U && f.width<=10.5 && f.depth<=13.1) {
            if (entry.dwelling_units!=1U || entry.occupied>3U) return 35;
            ++detached;
        }
        if (f.center_x>1280.0 && parcel.planned_floor_count>=4U) ++expansion_flats;
        dwellings+=entry.dwelling_units; residents+=entry.occupied;
    }
    if (residents!=200'000U || settlement.residents!=residents ||
        dwellings*3U<residents || detached<4500U || expansion_flats<1000U) {
        std::cerr<<"Physical housing/population mismatch: dwellings="<<dwellings
            <<" residents="<<residents<<" detached="<<detached<<" expansion="<<expansion_flats<<'\n';return 36;
    }
    // The demographic household estimate differs from population/3. Every
    // actual region must have enough physical homes for its initial families.
    world::ChunkWorld initial_world({0U, config.chunk_count, config.seed});
    std::vector<std::uint64_t> region_residents(config.chunk_count), region_dwellings(config.chunk_count);
    for (std::size_t i=0;i<city.parcels.size();++i) {
        const auto& parcel=city.parcels[i];
        if (!parcel.buildable || parcel.formation.land_use!=building::BuildingUse::Residential) continue;
        region_residents[parcel.chunk_index]+=settlement.parcels[i].occupied;
        region_dwellings[parcel.chunk_index]+=settlement.parcels[i].dwelling_units;
    }
    std::uint64_t demographic_households=0U;
    for (std::size_t i=0;i<region_residents.size();++i) {
        initial_world.set_chunk_population(initial_world.chunks()[i].coord(),region_residents[i]);
        const auto households=initial_world.chunks()[i].aggregate().households;
        demographic_households+=households;
        if (households>region_dwellings[i]) {
            std::cerr<<"Initial physical homes do not meet demographic household demand in region "<<i<<'\n';return 37;
        }
    }
    std::cout<<"Initial demographic households="<<demographic_households<<'\n';
    std::cout<<"Physical housing: dwellings="<<dwellings<<" residents="<<residents
        <<" detached="<<detached<<" expansion flats="<<expansion_flats<<'\n';
    std::cout<<"Generated New200K: buildings="<<city.metrics.buildable_parcels
        <<" roads="<<city.roads.segments().size()<<" nodes="<<city.roads.nodes().size()<<'\n';
    std::string error;
    if(!app::validate_population_city_blueprint(city,&error)) {
        for(const auto& n:city.roads.nodes())if(n.connected_segments.size()>4)
            std::cerr<<"junction "<<n.position.x<<','<<n.position.y<<" degree="<<n.connected_segments.size()<<'\n';
        std::cerr<<error<<"\nroad="<<city.metrics.building_road_clearance_violations
            <<" rail="<<city.metrics.building_rail_clearance_violations
            <<" overlap="<<city.metrics.building_building_overlap_violations
            <<" stationRoad="<<city.metrics.station_public_realm_road_violations
            <<" railBuffer="<<city.metrics.road_rail_buffer_violations<<'\n';return 1;
    }
    std::unordered_set<transport::RoadSourceNodeId> visited;
    std::queue<transport::RoadSourceNodeId> pending;
    pending.push(city.roads.nodes().front().id);
    while(!pending.empty()) {
        const auto id=pending.front();pending.pop();
        if(!visited.insert(id).second)continue;
        for(auto segment_id:city.roads.find_node(id)->connected_segments) {
            const auto* segment=city.roads.find_segment(segment_id);
            pending.push(segment->from_node==id?segment->to_node:segment->from_node);
        }
    }
    if(visited.size()!=city.roads.nodes().size()) {
        for(const auto& road_node:city.roads.nodes())
            if(!visited.contains(road_node.id))std::cerr<<"unreachable "<<road_node.position.x<<','<<road_node.position.y<<'\n';
        std::cerr<<"Disconnected roads: "<<visited.size()<<'/'<<city.roads.nodes().size()<<'\n';return 2;
    }
    if(city.metrics.buildable_parcels<4500||city.metrics.diagonal_road_segments==0||
        city.metrics.rail_crossings!=4||city.metrics.high_rise_parcels==0) {
        std::cerr<<"Insufficient city: buildings="<<city.metrics.buildable_parcels<<" diagonals="
            <<city.metrics.diagonal_road_segments<<" crossings="<<city.metrics.rail_crossings<<'\n';return 3;
    }
    const auto repeated=app::make_population_city_blueprint(config);
    std::size_t shallow_rail_houses=0,shallow_rail_parking=0;
    for(const auto& parcel:city.parcels) {
        if(!parcel.street_infill)continue;
        const auto& f=parcel.formation.footprint;
        if(f.depth>6.61 || f.width>6.41 || std::abs(f.center_z-652.0)>44.0 ||
            !city.roads.find_segment(parcel.formation.road_id)) {
            std::cerr<<"Railside infill lost its shallow, road-connected footprint\n";return 26;
        }
        if(parcel.buildable)++shallow_rail_houses;
        else if(parcel.open_space==app::OpenSpaceType::ParkingLot)++shallow_rail_parking;
    }
    if(shallow_rail_houses<5 || shallow_rail_parking<5) {
        std::cerr<<"Rail-facing gaps lack mixed shallow land uses: houses="<<shallow_rail_houses
            <<" parking="<<shallow_rail_parking<<'\n';return 27;
    }
    std::cout<<"Railside infill: houses="<<shallow_rail_houses<<" parking="<<shallow_rail_parking<<'\n';
    if(repeated.roads.state_hash()!=city.roads.state_hash()||repeated.parcels.size()!=city.parcels.size())return 4;
    for(std::size_t i=0;i<city.parcels.size();++i) {
        const auto& a=city.parcels[i];const auto& b=repeated.parcels[i];
        if(a.formation.footprint.center_x!=b.formation.footprint.center_x||
            a.formation.footprint.center_z!=b.formation.footprint.center_z||a.planned_floor_count!=b.planned_floor_count)return 5;
    }
    terrain::TerrainConfig tc;tc.fixture=terrain::TerrainFixture::RiverValley;
    tc.generator_version=terrain::terrain_generator_new200k_version;tc.water_level=-1;
    terrain::TerrainHeightfield ground(tc);
    // Exercise the same junction construction as playable startup, including
    // short/oblique street intersections which a blueprint-only check misses.
    for(const auto& node:city.roads.nodes()) {
        const auto junction=graphics::build_road_junction_geometry(city.roads,node,&ground);
        for(const auto index:junction.mesh.indices)
            if(index>=junction.mesh.vertices.size())return 13;
    }
    // Playable startup binds this arm to a 4.2 m shared street with flush pedestrian margins.
    // Both corner sidewalks must survive and taper into that narrower mouth.
    const graphics::RoadCorridorRuntimeMap narrow_bend_bindings{{457U,
        &corridor::built_in_runtime_corridor(corridor::BuiltInCorridorPreset::JapaneseOneLane)}};
    for (const auto lod : {graphics::CorridorRenderLod::Near, graphics::CorridorRenderLod::Far}) {
        const auto bend = graphics::build_road_junction_geometry(city.roads,
            *city.roads.find_node(152U), &ground, &narrow_bend_bindings, lod);
        if (bend.sidewalk_corner_patches != 2U) return 40;
        double sidewalk_area = 0.0, outer_sidewalk_area = 0.0;
        for (std::size_t i=0; i+2<bend.mesh.indices.size(); i+=3) {
            const auto& a=bend.mesh.vertices[bend.mesh.indices[i]];
            const auto& b=bend.mesh.vertices[bend.mesh.indices[i+1]];
            const auto& c=bend.mesh.vertices[bend.mesh.indices[i+2]];
            if (((a.road_flags >> graphics::road_render_element_shift)&255U)!=
                    static_cast<unsigned>(corridor::CorridorElementType::Sidewalk) ||
                (a.road_flags & graphics::RoadRenderCurbFace)) continue;
            const double area = std::abs((b.position[0]-a.position[0])*(c.position[2]-a.position[2])-
                (b.position[2]-a.position[2])*(c.position[0]-a.position[0]))*.5;
            sidewalk_area += area;
            const double x=(a.position[0]+b.position[0]+c.position[0])/3.0;
            const double z=(a.position[2]+b.position[2]+c.position[2])/3.0;
            if (-10.0*(z-692.0)-25.0*(x-1230.0)<0.0) outer_sidewalk_area += area;
        }
        if (sidewalk_area < 1.0 || outer_sidewalk_area < .5) return 41;
    }
    const double x=terrain::new200k_river_x(410);
    const auto water=terrain::classify_water_sample(ground,x,410,ground.sample_generated_height(x,410),0,0,0);
    const auto dry=terrain::classify_water_sample(ground,700,410,ground.sample_generated_height(700,410),0,0,0);
    if(!water.water||water.type!=terrain::WaterBodyType::River||dry.water)return 6;
    terrain::TerrainHeightfield restored;
    if(!restored.restore_persistent_state(ground.capture_persistent_state())||restored.sample_generated_height(x,410)!=ground.sample_generated_height(x,410))return 7;
    const auto rails=app::make_population_city_rail_fixture(city,ground);
    // Ordinary three-car stations retain standard 65 m platforms and no
    // population-based civic enlargement, including the central station.
    if(rails.stations.size()<3)return 19;
    for(std::size_t i=0;i<3;++i) {
        const auto& stop=rails.stations[i];
        const auto spec=rail::rail_station_layout_spec(stop.layout);
        if(stop.layout!=rail::RailStationLayout::CorridorThreeCar ||
            spec.platform_length!=65.0 || spec.maximum_cars!=3 ||
            stop.passenger_capacity!=2400.0)return 20;
    }
    rail::RailNetwork rail_network;
    if(!rail_network.restore_persistent_state(rails,&error)||!rail_network.validate_invariants())return 21;
    std::size_t low_houses=0,compact_houses=0;
    double occupied_area=0;
    std::array<std::size_t,64> coverage{};
    std::vector<std::vector<std::size_t>> house_cells(config.blocks_x * config.blocks_z);
    for(std::size_t i=0;i<city.parcels.size();++i) {
        const auto& p=city.parcels[i];if(!p.buildable)continue;
        const auto& f=p.formation.footprint;occupied_area+=f.width*f.depth;
        const auto tile_x=std::min(7U,static_cast<unsigned>(f.center_x/160));
        const auto tile_z=std::min(7U,static_cast<unsigned>(f.center_z/160));
        ++coverage[tile_z*8+tile_x];
        if(p.formation.land_use==building::BuildingUse::Residential&&p.planned_floor_count<=3) {
            ++low_houses;if(f.width<=10.5&&f.depth<=13.1)++compact_houses;
        }
        const int cx=static_cast<int>(f.center_x/32),cz=static_cast<int>(f.center_z/32);
        auto enlarged=f;enlarged.width+=.4;enlarged.depth+=.4;
        for(int z=std::max(0,cz-2);z<=std::min(static_cast<int>(config.blocks_z)-1,cz+2);++z)
            for(int column=std::max(0,cx-2);column<=std::min(static_cast<int>(config.blocks_x)-1,cx+2);++column)
                for(const auto other:house_cells[static_cast<std::size_t>(z*config.blocks_x+column)])
                    if(building::parcel_footprints_overlap(enlarged,city.parcels[other].formation.footprint)) {
                        std::cerr<<"Dense houses touch or lack 20 cm clearance\n";return 22;
                    }
        house_cells[static_cast<std::size_t>(cz*config.blocks_x+cx)].push_back(i);
    }
    // Density must reach the residential interiors, not only a station cluster.
    std::size_t populated_east_tiles=0;
    for(unsigned z=0;z<7;++z)for(unsigned column=3;column<8;++column)
        if(coverage[z*8+column]>=25)++populated_east_tiles;
    if(low_houses*100<city.metrics.buildable_parcels*65 || compact_houses*100<low_houses*80 ||
        occupied_area<1280.0*1280.0*.22 || populated_east_tiles<30) {
        std::cerr<<"Insufficient interior density: houses="<<low_houses<<" compact="<<compact_houses
            <<" area="<<occupied_area<<" populated tiles="<<populated_east_tiles<<'\n';return 23;
    }
    std::cout<<"Dense neighbourhoods: low houses="<<low_houses<<" compact="<<compact_houses
        <<" parcel area="<<occupied_area<<" / 1638400, populated eastern tiles="<<populated_east_tiles<<'\n';
    bool bridge=false;
    for(const auto& edge:rails.edges)bridge=bridge||edge.elevation_mode==rail::RailElevationMode::Bridge;
    if(!bridge)return 8;
    const auto backdrop=graphics::build_metro_resident_landscape(ground,{0,0,1280,1280},{640,640},true);
    if(backdrop.authored_river_segments==0)return 10;
    // The northern ridge must not be interpolated across the flat city by a
    // coarse fallback triangle when detailed terrain residency moves away.
    for(const auto point:std::array<std::array<double,2>,4>{{{780,250},{1000,950},{580,850},{185,345}}}) {
        bool covered=false;
        for(std::size_t i=0;i<backdrop.core_index_count;i+=3) {
            const auto& a=backdrop.terrain.vertices[backdrop.terrain.indices[i]].position;
            const auto& b=backdrop.terrain.vertices[backdrop.terrain.indices[i+1]].position;
            const auto& c=backdrop.terrain.vertices[backdrop.terrain.indices[i+2]].position;
            const double denominator=(b[2]-c[2])*(a[0]-c[0])+(c[0]-b[0])*(a[2]-c[2]);
            if(std::abs(denominator)<1.e-9)continue;
            const double u=((b[2]-c[2])*(point[0]-c[0])+(c[0]-b[0])*(point[1]-c[2]))/denominator;
            const double v=((c[2]-a[2])*(point[0]-c[0])+(a[0]-c[0])*(point[1]-c[2]))/denominator;
            if(u<0||v<0||u+v>1)continue;
            if(std::abs(u*a[1]+v*b[1]+(1-u-v)*c[1])>.1)return 11;
            covered=true;
        }
        if(!covered)return 12;
    }
    // Exercise the complete production landscape. Detailed shared parking
    // meshes exceed the old 1M-index fixture cap before the rail boundary is
    // emitted; that artificial truncation must not replace the safety checks.
    const auto landscape_budget=app::population_city_landscape_budget(config.target_population);
    const auto landscape=app::build_population_city_landscape_mesh(city,&ground,false,
        landscape_budget.vertices,landscape_budget.indices);
    {
        // A controlled piece of the same New200K railway reserve gives exact
        // witnesses for the visible defect: gravel must reach a rotated house
        // and driveway edge, without paving over either or the nearby street.
        namespace pg=graphics::parcel_ground;
        app::PopulationCityBlueprint edge_city;
        edge_city.config=config;
        // This witness covers the original station district, not the entire
        // expanded region; keep its deliberately bounded geometry budget.
        edge_city.config.blocks_x=edge_city.config.blocks_z=40U;
        if(!edge_city.roads.add_node({1U,{780,671},{}}) ||
            !edge_city.roads.add_node({2U,{900,683},{}}) ||
            !edge_city.roads.add_segment({1U,1U,2U,transport::RoadProfile::Local}))return 29;
        app::CityParcelBlueprint house;
        house.formation.footprint={815,660.8,6,8,.31};
        edge_city.parcels.push_back(house);
        app::CityParcelBlueprint parking;
        parking.buildable=false;
        parking.open_space=app::OpenSpaceType::ParkingLot;
        parking.formation.footprint={848,670.5,6,5.6,std::atan2(12.,120.)};
        parking.formation.road_id=1U;
        edge_city.parcels.push_back(parking);
        const auto edges=app::build_population_city_landscape_mesh(edge_city,&ground,false,500000,1000000);
        if(edges.metrics.truncated || edges.public_ground_polygons.empty() ||
            edges.driveway_accesses.size()!=1) {
            std::cerr<<"Railside edge fixture lacks its ground or road-connected parking apron\n";return 29;
        }
        const auto road=pg::corners({840,677,std::hypot(120.,12.),6.5,std::atan2(12.,120.)});
        const auto house_boundary=pg::corners(house.formation.footprint);
        for(const auto& polygon:edges.public_ground_polygons) {
            if(pg::area(pg::intersect(polygon,house_boundary))>1.e-5 ||
                pg::area(pg::intersect(polygon,road))>1.e-5) {
                std::cerr<<"Rail maintenance ground intrudes into a house or street\n";return 30;
            }
            for(const auto& reserved:edges.public_ground_footprints) {
                if(pg::area(pg::intersect(polygon,pg::corners(reserved)))>1.e-5) {
                    std::cerr<<"Rail maintenance ground covers reserved parking, driveway or station paving\n";return 31;
                }
            }
        }
        const auto covered=[&](pg::Point point) {
            return std::any_of(edges.public_ground_polygons.begin(),edges.public_ground_polygons.end(),
                [&](const auto& polygon){return pg::contains(polygon,point);});
        };
        const auto local_point=[](const building::ParcelFootprint& f,double x,double z) {
            return pg::Point{f.center_x+x*std::cos(f.rotation)-z*std::sin(f.rotation),
                f.center_z+x*std::sin(f.rotation)+z*std::cos(f.rotation)};
        };
        // Five centimetres outside each real edge must be covered. Rejecting
        // a whole 2 m cell cannot satisfy these rotated-boundary witnesses.
        for(const auto point:std::array<pg::Point,4>{{
            local_point(house.formation.footprint,3.05,0),
            local_point(house.formation.footprint,-3.05,0),
            local_point(house.formation.footprint,0,4.05),
            local_point(house.formation.footprint,0,-4.05)}}) {
            if(!covered(point)) {
                std::cerr<<"Stair-step lawn remnant remains beside the rotated house\n";return 32;
            }
        }
        bool apron_checked=false;
        for(const auto& apron:edges.public_ground_footprints) {
            if(std::hypot(apron.center_x-848,apron.center_z-674)>2 ||
                apron.depth>=2 || apron.width<5)continue;
            for(double side:{-1.,1.}) {
                if(!covered(local_point(apron,side*(apron.width*.5+.05),0))) {
                    std::cerr<<"Lawn gap remains beside the parking driveway\n";return 33;
                }
            }
            apron_checked=true;
        }
        if(!apron_checked) {std::cerr<<"Parking driveway coverage was not exercised\n";return 34;}
    }
    const auto cycle_vertices=std::count_if(landscape.mesh.vertices.begin(),landscape.mesh.vertices.end(),
        [](const auto& vertex){return (vertex.asset_material & graphics::rail_station_cycle_marker)!=0;});
    if(cycle_vertices==0) {std::cerr<<"Station remnants lack connected cycle courts\n";return 28;}
    std::size_t dry_rail_fence_vertices=0;
    for (const auto& vertex:landscape.mesh.vertices) {
        if (std::abs(vertex.color[0]-.16F)>1e-5F ||
            std::abs(vertex.color[1]-.20F)>1e-5F ||
            std::abs(vertex.color[2]-.18F)>1e-5F) continue;
        const auto surface=ground.sample_landscape_surface(vertex.position[0],vertex.position[2]);
        if (surface.authored.water && surface.height<surface.authored.water_surface) {
            std::cerr<<"Rail boundary fence extends into the river\n";return 24;
        }
        ++dry_rail_fence_vertices;
    }
    if (dry_rail_fence_vertices==0) return 25;
    if(landscape.metrics.truncated||landscape.mesh.vertices.empty()||landscape.metrics.shared_residential_courts!=0)return 9;
    // Every striped arm face must wind outwards. Reversed thickness axes
    // made closed booms invisible to the renderer's back-face culling.
    const auto crossing_points=app::population_city_rail_crossings(city,&ground);
    for (const auto closure : {0.0, 1.0}) {
        const std::array<app::PopulationCityLevelCrossingGateState,1> gates{{
            {crossing_points.front(), closure, closure > 0.0}}};
        const auto mesh=app::build_population_city_level_crossing_gates(gates,0.0);
        if(mesh.structural_values.size()!=mesh.vertices.size() ||
            !std::all_of(mesh.structural_values.begin(),mesh.structural_values.end(),
                [](const auto material) {return material==254U;})) return 18;
        for (std::size_t stripe=0;stripe<10;++stripe) {
            const std::size_t first_vertex=40+stripe*8;
            const std::size_t first_index=180+stripe*36;
            if(mesh.vertices.size()<first_vertex+8||mesh.indices.size()<first_index+36)return 16;
            std::array<double,3> center{};
            for(std::size_t v=0;v<8;++v)
                for(std::size_t axis=0;axis<3;++axis)
                    center[axis]+=mesh.vertices[first_vertex+v].position[axis]/8.0;
            for(std::size_t t=0;t<36;t+=3) {
                const auto& a=mesh.vertices[mesh.indices[first_index+t]].position;
                const auto& b=mesh.vertices[mesh.indices[first_index+t+1]].position;
                const auto& c=mesh.vertices[mesh.indices[first_index+t+2]].position;
                const std::array<double,3> normal{{
                    (b[1]-a[1])*(c[2]-a[2])-(b[2]-a[2])*(c[1]-a[1]),
                    (b[2]-a[2])*(c[0]-a[0])-(b[0]-a[0])*(c[2]-a[2]),
                    (b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0])}};
                double outward=0;
                for(std::size_t axis=0;axis<3;++axis)
                    outward+=normal[axis]*((a[axis]+b[axis]+c[axis])/3.0-center[axis]);
                if(outward<=0) {std::cerr<<"Crossing arm has reversed face winding\n";return 17;}
            }
        }
    }
    std::cout<<"New200K: buildings="<<city.metrics.buildable_parcels<<" roads="<<city.roads.segments().size()
        <<" connected_nodes="<<visited.size()<<" high_rises="<<city.metrics.high_rise_parcels<<'\n';
}

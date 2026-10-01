#include "engine/app/population_city_fixture.h"
#include "engine/app/level_crossing_detection.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/new200k_region.h"
#include "engine/terrain/water_geography.h"
#include "engine/graphics/metro_view.h"
#include <cmath>
#include <iostream>
#include <queue>
#include <unordered_set>

int main() {
    using namespace metroplex;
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
    const auto city=app::make_population_city_blueprint(config);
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
    std::array<std::vector<std::size_t>,1600> house_cells;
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
        for(int z=std::max(0,cz-2);z<=std::min(39,cz+2);++z)
            for(int column=std::max(0,cx-2);column<=std::min(39,cx+2);++column)
                for(const auto other:house_cells[static_cast<std::size_t>(z*40+column)])
                    if(building::parcel_footprints_overlap(enlarged,city.parcels[other].formation.footprint)) {
                        std::cerr<<"Dense houses touch or lack 20 cm clearance\n";return 22;
                    }
        house_cells[static_cast<std::size_t>(cz*40+cx)].push_back(i);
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
    const auto landscape=app::build_population_city_landscape_mesh(city,&ground,false,500000,1000000);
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

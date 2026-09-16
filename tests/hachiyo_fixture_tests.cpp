#include "engine/app/population_city_fixture.h"
#include "engine/graphics/metro_view.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/hachiyo_region.h"
#include "engine/terrain/terrain_material.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <queue>
#include <unordered_map>

int main() {
    using namespace metroplex;
    if (!graphics::metro_draw_buildings(graphics::MetroZoomBand::City, false) ||
        graphics::metro_draw_buildings(graphics::MetroZoomBand::City, true)) return 10;
    const auto config = app::hachiyo_city_config();
    // Compare the spatially bounded query against the previous full scan,
    // including rotated, oversized, off-map and near-endpoint footprints.
    for (const auto c : {config,app::shinkyo_city_config(),app::PopulationCityConfig{}}) {
        const double w=c.blocks_x*c.block_spacing,d=c.blocks_z*c.block_spacing;
        const auto samples=std::max<std::size_t>(16,c.blocks_x*4);
        const auto rail_z=[&](double x) { const double t=std::clamp(x/w,0.0,1.0);
            return d*(.30+t*.40)+std::sin(t*3.14159265358979323846)*c.block_spacing*.42; };
        for (unsigned i=0;i<4000;++i) {
            const double x=(static_cast<double>((i*7919U)%5000)/4000-.125)*w;
            building::ParcelFootprint f{x,rail_z(x)+static_cast<double>(int(i%97)-48),
                i%23==0 ? w*1.5 : 1.+i%53,1.+i%37,static_cast<double>(i%31)*.217};
            const double clearance=static_cast<double>(i%11)*.37;
            bool expected=false;
            double px=0,pz=rail_z(0);
            for (std::size_t s=1;s<=samples;++s) {
                const double nx=w*static_cast<double>(s)/samples,nz=rail_z(nx);
                if (building::parcel_footprint_intersects_segment(f,px,pz,nx,nz,4.+clearance)) {expected=true;break;}
                px=nx;pz=nz;
            }
            if (app::population_city_rail_intersects_footprint(c,f,clearance)!=expected) return 24;
        }
    }
    auto city = app::make_population_city_blueprint(config);
    std::string error;
    if (!app::validate_population_city_blueprint(city, &error)) {
        std::cerr << error << '\n'; return 1;
    }
    const auto settlement = app::make_city_settlement(city);
    const auto repeat = app::make_city_settlement(city);
    if (settlement.residents != 80'000'000U || repeat.residents != settlement.residents) return 2;
    std::array<std::uint64_t, 8> people{}, buildings{}, towers{};
    for (std::size_t i = 0; i < city.parcels.size(); ++i) {
        const auto& p = city.parcels[i];
        const auto& s = settlement.parcels[i];
        if (s.occupied > s.capacity || s.occupied != repeat.parcels[i].occupied || s.capacity != repeat.parcels[i].capacity) return 3;
        if (!p.buildable) continue;
        if (p.formation.municipality < 1 || p.formation.municipality > 8) return 4;
        const auto index = p.formation.municipality - 1;
        ++buildings[index];
        towers[index] += p.planned_floor_count >= 10;
        if (p.formation.land_use == building::BuildingUse::Residential) people[index] += s.occupied;
        const auto& f = p.formation.footprint;
        if (!terrain::hachiyo_buildable_land(f.center_x,f.center_z,std::hypot(f.width,f.depth)*.5)) return 5;
    }
    // Real road connectivity between each city's nearest access node.
    std::unordered_map<std::uint64_t, std::vector<std::uint64_t>> adjacency;
    for (const auto& road : city.roads.segments()) {
        adjacency[road.from_node].push_back(road.to_node);
        adjacency[road.to_node].push_back(road.from_node);
    }
    std::array<std::uint64_t, 8> access{};
    for (std::size_t i = 0; i < access.size(); ++i) {
        const auto& c = app::hachiyo_city_centers()[i];
        double best = std::numeric_limits<double>::max();
        for (const auto& node : city.roads.nodes()) {
            const auto d = std::hypot(node.position.x - c.x * config.blocks_x * config.block_spacing,
                node.position.y - c.z * config.blocks_z * config.block_spacing);
            if (d < best) { best = d; access[i] = node.id; }
        }
        if (people[i] < 1'000'000U || buildings[i] < 100U || towers[i] == 0) return 6;
        std::cout << c.name << ": people=" << people[i] << " buildings=" << buildings[i] << " towers=" << towers[i] << '\n';
    }
    std::unordered_map<std::uint64_t, bool> seen;
    std::queue<std::uint64_t> queue;
    queue.push(access[0]); seen[access[0]] = true;
    while (!queue.empty()) {
        const auto node = queue.front(); queue.pop();
        for (const auto next : adjacency[node]) if (!seen[next]) { seen[next] = true; queue.push(next); }
    }
    for (const auto node : access) if (!seen[node]) { std::cerr << "disconnected city\n"; return 7; }
    const auto civic = app::reserve_city_civic_sites(city);
    if (civic.empty() || !app::validate_population_city_blueprint(city, &error)) return 8;
    const auto old = app::shinkyo_city_config();
    terrain::TerrainConfig geography{};
    geography.generator_version=terrain::terrain_generator_hachiyo_version;
    geography.fixture=terrain::TerrainFixture::RiverValley;
    geography.water_level=terrain::hachiyo_water_level;
    terrain::TerrainHeightfield region(geography), restored;
    if (terrain::hachiyo_settled_ground(-1,3072) || terrain::hachiyo_settled_ground(3840,6144)) return 22;
    for (double z=350;z<6500;z+=73) for (double x=660;x<6800;x+=97) {
        const double h=terrain::hachiyo_height(x,z);
        if (std::abs(x-terrain::hachiyo_river_x(z))>=86 && terrain::hachiyo_coast_x(z)-x>=50 && h!=0.0) return 23;
    }
    for (std::size_t i=0;i<terrain::hachiyo_settlements.size();++i) {
        const auto& c=terrain::hachiyo_settlements[i];
        const auto& fixture_center=app::hachiyo_city_centers()[i];
        if (c[0]!=fixture_center.x || c[1]!=fixture_center.z ||
            c[2]!=fixture_center.radius_x || c[3]!=fixture_center.radius_z) return 20;
        if (region.sample_authored_surface(c[0]*terrain::hachiyo_width,c[1]*terrain::hachiyo_depth).land_cover!=
            terrain::TerrainLandCover::OpenLand) return 21;
    }
    if (!restored.restore_persistent_state(region.capture_persistent_state(),&error)) return 11;
    for (double z=300;z<6000;z+=250) {
        const auto x=terrain::hachiyo_river_x(z);
        if (!region.sample_authored_surface(x,z).water || region.sample_generated_height(x,z)>=-2) return 12;
        if (region.sample_render_height(x,z)!=restored.sample_render_height(x,z)) return 13;
    }
    const auto rail_state=app::make_population_city_rail_fixture(city,region);
    rail::RailNetwork rail_network;
    if (!rail_network.restore_persistent_state(rail_state,&error)) { std::cerr<<error; return 14; }
    if (std::count_if(rail_state.edges.begin(),rail_state.edges.end(),[](const auto& edge) {
        return edge.elevation_mode==rail::RailElevationMode::Bridge;
    })!=1) return 15;
    if (app::make_population_city_rail_service_plan(city,rail_network,
        app::PopulationCityRailServicePattern::Urban).stops.size()!=4) return 16;
    if (region.authored_waterways().size()!=1) return 17;
    const auto overview=graphics::build_metro_overview(region,nullptr,nullptr,graphics::MetroZoomBand::City);
    std::size_t checked_land=0;
    for (std::size_t i=0;i<overview.core_vertex_count;++i) {
        // V5 has no signed-shore metadata; zero is a beach, not "unavailable".
        if (overview.terrain.vertices[i].shore_distance >= 0.0F) return 24;
        const auto& p=overview.terrain.vertices[i].position;
        if (std::abs(p[0]-3840)<100 && std::abs(p[2]-3072)<100) {
            bool wet=false; terrain::WaterBodyType type{}; float proximity=0,curvature=0;
            terrain::unpack_terrain_visual(overview.terrain_visual[i],wet,type,proximity,curvature);
            if (wet) return 18;
            ++checked_land;
        }
    }
    if (checked_land<10 || overview.core_vertex_count>300'000) return 19;
    if (old.enable_megaregion || old.blocks_x != 80 || old.blocks_z != 72 || old.target_population != 11'800'000U) return 9;
    std::cout << "Hachiyo: residents=" << settlement.residents << " buildings=" << city.metrics.buildable_parcels
        << " roads=" << city.roads.segments().size() << " civic=" << civic.size() << '\n';
}

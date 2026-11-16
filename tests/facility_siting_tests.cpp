#include "engine/placement/facility_siting.h"
#include "engine/game/water_facility_choice.h"
#include "engine/terrain/terrain_footprint.h"
#include "engine/terrain/terrain_heightfield.h"

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace metroplex;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
}
int main() {
    try {
        require(tenk_gate::water_facility_choice(600,2500)==tenk_gate::WaterFacilityChoice::Source,
            "source bottleneck selects source facility");
        require(tenk_gate::water_facility_choice(2500,600)==tenk_gate::WaterFacilityChoice::Treatment,
            "treatment bottleneck selects treatment facility");
        require(tenk_gate::water_facility_choice(600,600)==tenk_gate::WaterFacilityChoice::Source,
            "equal capacities select source facility");
        transport::RoadNetworkSource roads;
        require(roads.add_node({1,{0,0}}) && roads.add_node({2,{100,0}}) &&
            roads.add_segment({1,1,2,transport::RoadProfile::Local}), "road fixture");
        placement::PlacementRequest request{};
        request.width=30; request.depth=10; request.road_connection_radius=3;
        terrain::TerrainConfig config{};
        config.fixture=terrain::TerrainFixture::Flat; config.sample_spacing=1;
        terrain::TerrainHeightfield flat(config);
        const auto check=[&](const placement::PlacementObstacle& f) -> placement::FacilitySitingCheck {
            auto extrema=terrain::sample_footprint_render_height_extrema(flat,{f.x,f.z,f.width,f.depth,f.rotation});
            return extrema && extrema->relief()<=2.5 ? placement::FacilitySitingCheck{"",extrema->relief()} :
                placement::FacilitySitingCheck{"TerrainUneven"};
        };
        const placement::FacilitySitingBounds bounds{-50,-50,150,50};
        const auto site=placement::find_facility_site(request,roads,{},bounds,{50,0},{},check);
        require(site.site.has_value() && site.site->road_connected, "flat connected site");
        const std::array<placement::PlacementObstacle,1> blocked{{{50,0,500,500,0}}};
        const auto failure=placement::find_facility_site(request,roads,blocked,bounds,{50,0},{},check);
        require(!failure.site && failure.rejected.contains("Collision") && failure.rejected.at("Collision")>0,
            "blocked sites report collision histogram");
        const double road_half=transport::road_corridor_type(transport::RoadProfile::Local).total_width*0.5;
        const double z=road_half+15.0+0.5;
        const auto rotated=placement::find_facility_site(request,roads,{},
            {-50,z-0.01,150,z+0.01},{50,z},{},check);
        require(rotated.site && std::abs(rotated.site->footprint.rotation-1.5707963267948966)<1e-9,
            "rotated footprint fits restricted strip");
        config.sample_spacing=0.5;
        terrain::TerrainHeightfield fine(config);
        require(terrain::terrain_supports_facility(fine,{0,0,300,240,0}) &&
            terrain::terrain_supports_facility(flat,{0,0,300,240,0}),
            "large flat footprint succeeds on both 0.5 m and 1 m lattices");
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
    return 0;
}

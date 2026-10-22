#include "engine/terrain/road_elevation.h"
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace metroplex;
void require(bool value) { if (!value) throw std::runtime_error("road ray broad phase changed an exact hit"); }
int main() {
 try {
    terrain::TerrainConfig config{};
    config.fixture=terrain::TerrainFixture::Flat; config.water_level=-100;
    terrain::TerrainHeightfield ground(config);
    (void)ground.update_residency(0,0,8);
    transport::RoadNetworkSource roads;
    require(roads.add_node({1,{-40,0},{}})); require(roads.add_node({2,{40,0},{}}));
    require(roads.add_node({3,{-40,30},{}})); require(roads.add_node({4,{40,30},{}}));
    auto segment=transport::RoadSourceSegment{1,1,2};
    segment.elevation_mode=transport::RoadElevationMode::Fixed;
    segment.fixed_elevation=8; segment.fixed_elevation_end=28;segment.linear_vertical_profile=true;
    require(roads.add_segment(segment));
    segment.id=2;segment.fixed_elevation=38;segment.fixed_elevation_end=38;
    segment.linear_vertical_profile=false;
    require(roads.add_segment(segment)); // Deck above the ramp; retain nearest/tie order.
    segment.id=3;segment.from_node=3;segment.to_node=4;segment.fixed_elevation=12;
    segment.curve=transport::RoadCubicBezier{{-40,30},{-90,180},{90,180},{40,30}};
    require(roads.add_segment(segment)); // Entire crest lies outside endpoint bounds.
    segment.id=4;segment.curve.reset();segment.geometry={{-40,30},{-20,-70},{20,-70},{40,30}};
    segment.elevation_mode=transport::RoadElevationMode::FollowTerrain;
    require(roads.add_segment(segment));
    terrain::RoadTerrainDependencyIndex reference;
    reference.rebuild(ground,roads);
    require(reference.validate());
    std::size_t checks=0,hits=0;
    for(double margin : {0.0,.75,3.0})
    for(double x : {-90.,-40.,-39.,-20.,0.,20.,39.,40.,90.})
    for(double z : {-75.,-70.,-5.,0.,5.,30.,60.,90.,120.,145.,180.})
    for(const auto& direction : std::array<std::array<double,3>,4>{{{0,-1,0},{.2,-1,.1},{-.6,-.4,-.8},{1,0,0}}}) {
        const double origin[]{x,70,z};
        // Complete cached profiles bypass the new broad phase and retain the
        // exhaustive ribbon/triangle reference, including elevated and curved roads.
        const auto expected=terrain::find_road_surface_ray(ground,roads,origin,direction.data(),margin,&reference);
        const auto actual=terrain::find_road_surface_ray(ground,roads,origin,direction.data(),margin);
        require(bool(expected)==bool(actual)); ++checks;
        if(!expected)continue;
        ++hits;
        require(expected->segment_id==actual->segment_id && expected->snapped_to_node==actual->snapped_to_node);
        require(std::abs(expected->ray_distance-actual->ray_distance)<1.e-8);
        require(std::abs(expected->elevation-actual->elevation)<1.e-8);
        require(std::abs(expected->position.x-actual->position.x)<1.e-8 && std::abs(expected->position.y-actual->position.y)<1.e-8);
    }
    const double invalid[]{std::numeric_limits<double>::quiet_NaN(),0,0},down[]{0,-1,0};
    require(!terrain::find_road_surface_ray(ground,roads,invalid,down));
    require(checks==1188 && hits>30);
    std::cout << checks << " exhaustive/candidate ray comparisons, " << hits << " exact hits passed\n";
    return 0;
 } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}

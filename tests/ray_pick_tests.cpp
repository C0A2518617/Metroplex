#include "engine/terrain/ray_pick.h"
#include "engine/terrain/road_elevation.h"

#include <array>
#include <cmath>
#include <iostream>
#include <optional>
#include <stdexcept>

using namespace metroplex;
using Point = std::array<double, 3>;
void require(bool value) { if (!value) throw std::runtime_error("ray pick failed"); }
bool near(double a, double b) { return std::abs(a - b) < 1.0e-8; }

void road_case(double height, double target_z, bool underground) {
    terrain::TerrainConfig config{};
    config.fixture = terrain::TerrainFixture::Flat; config.water_level = -100;
    terrain::TerrainHeightfield ground(config);
    (void)ground.update_residency(0, 0, 8);
    transport::RoadNetworkSource roads;
    require(roads.add_node({1, {-20, target_z}, {}}));
    require(roads.add_node({2, {20, target_z}, {}}));
    require(roads.add_node({3, {-20, 0}, {}}));
    require(roads.add_node({4, {20, 0}, {}}));
    auto target = transport::RoadSourceSegment{1, 1, 2};
    target.elevation_mode = transport::RoadElevationMode::Fixed;
    target.fixed_elevation = height;
    require(roads.add_segment(target));
    auto neighbor = transport::RoadSourceSegment{2, 3, 4};
    neighbor.elevation_mode = transport::RoadElevationMode::Fixed;
    neighbor.fixed_elevation = underground ? height : 0;
    require(roads.add_segment(neighbor));
    const double origin[]{0, 12, -12}, direction[]{0, -1, 1};
    const auto hit = terrain::pick_demolition_road_ray(ground, roads, origin, direction, 0.8, underground);
    require(hit && *hit == 1);
    const auto wrong_view = terrain::pick_demolition_road_ray(ground, roads, origin, direction, 0.8, !underground);
    require(!wrong_view || *wrong_view != 1);
}

int main() {
    try {
        const double origin[]{0, 12, -12}, direction[]{0, -1, 1};
        auto elevated = terrain::closest_ray_segment(origin, direction, Point{-5,6,-6}, Point{5,6,-6});
        auto underground = terrain::closest_ray_segment(origin, direction, Point{-5,-6,6}, Point{5,-6,6});
        require(elevated && underground && near(elevated->distance, 0) && near(underground->distance, 0));
        require(near(elevated->segment_fraction, .5) && elevated->ray_distance < underground->ray_distance);
        auto ground_neighbor = terrain::closest_ray_segment(origin, direction, Point{-5,6,0}, Point{5,6,0});
        require(ground_neighbor && terrain::better_ray_pick(*elevated, ground_neighbor, 5.0));
        require(!terrain::closest_ray_segment(origin, direction, Point{-5,20,-20}, Point{5,20,-20}));
        const double o[]{0,0,0}, d[]{1,0,0};
        auto parallel = terrain::closest_ray_segment(o,d,Point{-2,2,0},Point{5,2,0});
        require(parallel && near(parallel->distance,2) && near(parallel->ray_distance,0));
        auto endpoint = terrain::closest_ray_segment(o,d,Point{5,2,0},Point{5,4,0});
        require(endpoint && near(endpoint->distance,2) && near(endpoint->segment_fraction,0));
        require(!terrain::better_ray_pick(*endpoint, std::nullopt, 1));
        std::optional<terrain::RaySegmentClosest> best = terrain::RaySegmentClosest{.5, 10, .5};
        require(terrain::better_ray_pick({.7, 5, .5}, best, 1));
        require(!terrain::better_ray_pick({.4, 15, .5}, best, 1));
        require(terrain::better_ray_pick({.1, 15, .5}, best, 1));
        road_case(6, -6, false);
        // The structural tunnel threshold includes lining and clearance; -8
        // ensures this fixture is classified as a tunnel on flat terrain.
        road_case(-8, 8, true);
        std::cout << "ray and demolition road picks passed\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}

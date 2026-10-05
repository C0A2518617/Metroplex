#include "engine/rail/rail_network.h"
#include "engine/graphics/rail_render.h"
#include "engine/placement/placement_solver.h"
#include "engine/building/zoned_parcel_bridge.h"
#include "engine/land_use/zoning_placement.h"
#include "engine/transport/road_corridor.h"
#include "engine/terrain/terrain_heightfield.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <numbers>
#include <utility>
#include <vector>

using namespace metroplex;
#define CHECK(condition) do { if (!(condition)) { \
    std::cerr << "station site check failed at " << __LINE__ << ": " << #condition << '\n'; return 1; \
} } while (false)

namespace {
bool near(double a, double b) { return std::abs(a - b) < 1.0e-6; }
std::array<double, 2> transform(double x, double z, double heading, double along, double lateral) {
    return {x + std::cos(heading) * along - std::sin(heading) * lateral,
        z + std::sin(heading) * along + std::cos(heading) * lateral};
}
std::vector<std::array<float, 3>> structure(const graphics::RoadRenderMesh& mesh) {
    std::vector<std::array<float, 3>> result;
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
        const auto& v = mesh.vertices[i];
        if (mesh.structural_values[i] == graphics::rail_station_visual_code &&
            (v.asset_material & graphics::rail_name_text_marker) == 0U)
            result.push_back({v.position[0], v.position[1], v.position[2]});
    }
    return result;
}
}

int main() {
    terrain::TerrainConfig config{};
    config.fixture = terrain::TerrainFixture::Flat;
    config.water_level = -100.0;
    config.amplitude = 0.0;
    terrain::TerrainHeightfield terrain(config);
    (void)terrain.update_residency(64.0, 64.0, 8U);

    // Both local hall sides, rotation, all LODs, and capacity-scaled civic
    // details must fit the exact components consumed by placement and zoning.
    for (const auto [layout, civic] : {
            std::pair{rail::RailStationLayout::LocalThreeCar, false},
            std::pair{rail::RailStationLayout::CentralTenCar, false},
            std::pair{rail::RailStationLayout::CorridorThreeCar, true},
            std::pair{rail::RailStationLayout::LocalThreeCar, true},
            std::pair{rail::RailStationLayout::LegacyCompact, true}}) {
        for (const double angle : {0.0, 0.63, std::numbers::pi / 2.0, -1.1}) {
            for (const auto id : {1U, 2U}) {
                rail::RailNetwork network;
                auto state = network.capture_persistent_state();
                state.next_station_id = id;
                CHECK(network.restore_persistent_state(state));
                CHECK(network.add_station(64.0, 64.0, "Plain", terrain, 2U,
                    rail::RailElevationMode::Surface, {}, layout, angle) == id);
                state = network.capture_persistent_state();
                state.stations.front().civic_concourse = civic;
                state.stations.front().passenger_capacity = 9600.0;
                CHECK(network.restore_persistent_state(state));
                // Legacy topology intentionally derives its heading from
                // approach tracks rather than the modern authored transform.
                const double effective_heading = network.station_heading_radians(id);
                const auto site = rail::rail_station_site_layout(network.stations().front(), effective_heading);
                if (layout == rail::RailStationLayout::LocalThreeCar && !civic) {
                    CHECK(near(site.footprint.width, 75.0) && near(site.footprint.depth, 22.0));
                } else {
                    CHECK(site.reservation_count == 5U);
                    CHECK(network.station_contains_point(id, site.street_plaza.center_x, site.street_plaza.center_z));
                }
                for (const auto lod : {graphics::CorridorRenderLod::Near,
                        graphics::CorridorRenderLod::Medium, graphics::CorridorRenderLod::Far}) {
                    const auto mesh = graphics::build_rail_mesh(network, 0.0, &terrain, nullptr, nullptr, lod);
                    CHECK(!mesh.vertices.empty());
                    std::size_t station_vertices = 0U;
                    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
                        if (mesh.structural_values[i] != graphics::rail_station_visual_code) continue;
                        const auto& v = mesh.vertices[i];
                        if (!rail::rail_station_site_contains_point(site, v.position[0], v.position[2], 0.001)) {
                            std::cerr << "outside layout=" << static_cast<int>(layout) << " angle=" << angle
                                << " id=" << id << " lod=" << static_cast<int>(lod)
                                << " point=" << v.position[0] << ',' << v.position[2] << '\n';
                            return 1;
                        }
                        ++station_vertices;
                    }
                    CHECK(station_vertices > 0U);
                    // Adding Central to a local label must not add a civic
                    // complex; removing it from a fixture must not remove one.
                    state.stations.front().name = "Renamed Central";
                    CHECK(network.restore_persistent_state(state));
                    const auto renamed = graphics::build_rail_mesh(network, 0.0, &terrain, nullptr, nullptr, lod);
                    CHECK(structure(mesh) == structure(renamed));
                    state.stations.front().name = "Plain";
                    CHECK(network.restore_persistent_state(state));
                }
            }
        }
    }
    // The explicit central helper supports mirrored civic sites, independent
    // of the current UI's chosen side, and retains a recoverable track anchor.
    for (const double angle : {0.0, 0.63, -1.1}) for (const double side : {-1.0, 1.0}) {
        const auto site = rail::central_station_site_layout(64.0, 64.0, angle, side, 1.35);
        const auto relative = rail::central_station_site_layout(0.0, 0.0, angle, side, 1.35);
        CHECK(near(site.footprint.center_x - relative.footprint.center_x, 64.0));
        CHECK(near(site.footprint.center_z - relative.footprint.center_z, 64.0));
        CHECK(near(site.footprint.width, 220.0));
        CHECK(near(site.footprint.depth, 57.85));
        for (const auto& part : site.protected_footprints())
            for (const double u : {-0.5, 0.5}) for (const double v : {-0.5, 0.5}) {
                const auto corner = transform(part.center_x, part.center_z, angle, u * part.width, v * part.depth);
                CHECK(rail::rail_station_site_contains_point(site, corner[0], corner[1], 0.001));
            }
        const auto plaza_point = transform(64.0, 64.0, angle, 0.0, side * 33.0);
        CHECK(rail::rail_station_site_contains_point(site, plaza_point[0], plaza_point[1]));
        // Outside the actual forecourt the long railway-side strip stays free.
        const auto free_point = transform(64.0, 64.0, angle, 75.0, side * 33.0);
        CHECK(!rail::rail_station_site_contains_point(site, free_point[0], free_point[1]));
        std::vector<placement::PlacementObstacle> obstacles;
        for (const auto& part : site.protected_footprints())
            obstacles.push_back({part.center_x, part.center_z, part.width, part.depth, part.rotation});
        placement::PlacementRequest request{};
        request.x = plaza_point[0]; request.z = plaza_point[1];
        request.width = request.depth = 1.0;
        request.rotation = angle;
        request.align_to_road = request.require_road_connection = false;
        const auto collision = placement::solve(request, {}, obstacles, {false, true});
        CHECK(!collision.valid && collision.failure == placement::PlacementFailure::Collision);
        request.x = free_point[0]; request.z = free_point[1];
        CHECK(placement::solve(request, {}, obstacles, {false, true}).valid);
    }
    // Actual zoning-to-parcel generation must reject a forecourt even though
    // it is outside the old 220 x 38 operational rectangle and the rail edges.
    for (const double angle : {0.0, 0.63}) {
        rail::RailNetwork network;
        CHECK(network.add_station(64.0, 64.0, "Plain", terrain, 2U,
            rail::RailElevationMode::Surface, {}, rail::RailStationLayout::CentralTenCar, angle) != 0U);
        const auto site = rail::rail_station_site_layout(network.stations().front(), angle);
        const double half_road = transport::road_corridor_type(transport::RoadProfile::Local).total_width * 0.5;
        const auto first = transform(64.0, 64.0, angle, -22.0, 35.75 + half_road + 2.0);
        const auto second = transform(64.0, 64.0, angle, 22.0, 35.75 + half_road + 2.0);
        transport::RoadNetworkSource roads;
        CHECK(roads.add_node({1U, {first[0], first[1]}, {}}));
        CHECK(roads.add_node({2U, {second[0], second[1]}, {}}));
        CHECK(roads.add_segment({1U, 1U, 2U, transport::RoadProfile::Local,
            transport::RoadDirectionality::TwoWay, 128.0, 1.0, {}}));
        world::ChunkWorld world({0U, 3U, 0x517EU});
        land_use::ZoningSystem zoning(world);
        const auto cells = land_use::build_roadside_zoning_grid(roads,
            (first[0] + second[0]) * 0.5, (first[1] + second[1]) * 0.5,
            {.cell_size = 1.0, .frontage_depth = 10.0, .query_radius = 40.0, .maximum_cells = 4096U});
        CHECK(!cells.empty());
        CHECK(!zoning.paint_rectangles(cells, land_use::ZoningDesignationType::Residential, 1).empty());
        const auto unprotected = building::build_zoned_parcel_formation(world, zoning, roads);
        bool would_cover_plaza = false;
        for (const auto& chunk : unprotected) for (const auto& parcel : chunk.candidates)
            would_cover_plaza |= building::parcel_footprints_overlap(parcel.footprint, site.street_plaza);
        CHECK(would_cover_plaza);
        building::ZonedParcelBridgeMetrics metrics{};
        const auto protected_parcels = building::build_zoned_parcel_formation(world, zoning, roads,
            {.rail = &network}, &metrics);
        CHECK(metrics.rail_blocked_parcels > 0U);
        CHECK(metrics.formed_parcels > 0U);
        for (const auto& chunk : protected_parcels) for (const auto& parcel : chunk.candidates)
            for (const auto& part : site.protected_footprints())
                CHECK(!building::parcel_footprints_overlap(parcel.footprint, part));
    }
    std::cout << "station site reservation checks passed\n";
}

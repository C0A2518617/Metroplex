#include "engine/graphics/road_render.h"
#include "engine/graphics/rail_station_static_equipment.h"
#include "engine/rail/station_pedestrian_routes.h"
#include "station_geometry_probe.h"
#include "station_pedestrian_test_fixture.h"

#include <iostream>
#include <numbers>

using namespace metroplex;
namespace {
using namespace station_geometry_test;
namespace equipment = graphics::station_static_equipment;

graphics::RoadRenderMesh equipment_mesh(const graphics::RoadRenderMesh& source) {
    graphics::RoadRenderMesh result;
    std::vector<std::uint32_t> mapped(source.vertices.size(), UINT32_MAX);
    for (std::size_t i = 0; i < source.indices.size(); i += 3) {
        const auto first = source.indices[i];
        if (source.structural_values[first] != graphics::rail_station_visual_code ||
            !(source.vertices[first].asset_material & equipment::marker)) continue;
        for (unsigned corner = 0; corner < 3; ++corner) {
            const auto old = source.indices[i + corner];
            if (mapped[old] == UINT32_MAX) {
                mapped[old] = static_cast<std::uint32_t>(result.vertices.size());
                result.vertices.push_back(source.vertices[old]);
                result.structural_values.push_back(source.structural_values[old]);
            }
            result.indices.push_back(mapped[old]);
        }
    }
    return result;
}

Point local(rail::StationPedestrianPoint point, const rail::RailStation& station,
    double heading) {
    const double x = point.x - station.x, z = point.z - station.z;
    return {x * std::cos(heading) + z * std::sin(heading),
        point.y - station.elevation, -x * std::sin(heading) + z * std::cos(heading)};
}

bool inside(const Point& point, const rail::station_static_equipment::Item& item, double tolerance = .003) {
    const auto box = item.footprint();
    const double x = point[0] - box.center_x, z = point[2] - box.center_z;
    const double c = std::cos(box.rotation), s = std::sin(box.rotation);
    return std::abs(x * c + z * s) <= box.width * .5 + tolerance &&
        std::abs(-x * s + z * c) <= box.depth * .5 + tolerance &&
        point[1] >= item.bottom - tolerance && point[1] <= item.top + tolerance;
}

void clear_equipment(const MeshProbe& probe, const Box& box, const char* purpose) {
    for (const auto index : probe.candidates(box)) {
        const auto& triangle = probe.triangles[index];
        if (!(triangle.markers & equipment::marker) ||
            !triangle.intersects(box)) continue;
        throw std::runtime_error(context + ": " + purpose +
            " intersects equipment triangle " + std::to_string(index) +
            " near " + std::to_string((box.low[0] + box.high[0]) * .5) + "," +
            std::to_string((box.low[1] + box.high[1]) * .5) + "," +
            std::to_string((box.low[2] + box.high[2]) * .5));
    }
}

std::size_t clear_path(const MeshProbe& probe, const rail::StationPedestrianPath& path,
    const rail::RailStation& station, double heading) {
    require(path.valid(), "new equipment removed a previously authored pedestrian path");
    std::size_t samples = 0;
    for (std::size_t segment = 0; segment < path.kinds.size(); ++segment) {
        const auto a = local(path.points[segment], station, heading);
        const auto b = local(path.points[segment + 1], station, heading);
        const double run = std::hypot(b[0] - a[0], b[2] - a[2]);
        const double length = std::sqrt(dot(minus(b, a), minus(b, a)));
        const unsigned steps = std::max(1U, static_cast<unsigned>(std::ceil(length / .10)));
        const double along = run > 1.e-7 ? std::abs((b[0] - a[0]) / run) : 1.;
        const double across = run > 1.e-7 ? std::abs((b[2] - a[2]) / run) : 0.;
        // These are the measured extrema of the ten shared citizen appearances
        // across actual gait meshes. Test the full motion envelope against
        // actual equipment triangles, not only the navigation capsule/metadata.
        const double half_u = along * .525 + across * .347;
        const double half_v = along * .347 + across * .525;
        for (unsigned step = 0; step <= steps; ++step) {
            const double t = double(step) / steps;
            const Point p{std::lerp(a[0], b[0], t), std::lerp(a[1], b[1], t),
                std::lerp(a[2], b[2], t)};
            clear_equipment(probe, {{p[0] - half_u, p[1] + .045, p[2] - half_v},
                {p[0] + half_u, p[1] + 1.858, p[2] + half_v}}, "walking appearance envelope");
            clear_equipment(probe, {{p[0] - .23, p[1] + .045, p[2] - .23},
                {p[0] + .23, p[1] + 2.10, p[2] + .23}}, "required walking headroom");
            ++samples;
        }
    }
    return samples;
}

void test_case(double length, double angle, unsigned parity, unsigned modules,
    graphics::CorridorRenderLod lod) {
    station_pedestrian_test::Fixture fixture(length, angle, parity);
    if (modules & 1U) require(fixture.network.add_station_module(fixture.a,
        rail::RailStationModuleKind::Shop, rail::rail_station_shop_slot).success(), "shop fixture");
    if (modules & 2U) require(fixture.network.add_station_module(fixture.a,
        rail::RailStationModuleKind::ElevatorSet, rail::rail_station_elevator_slot).success(), "lift fixture");
    fixture.connect_sidewalk();
    const auto& station = fixture.network.stations().front();
    context = "equipment clearance length=" + std::to_string(length) + " angle=" +
        std::to_string(angle) + " parity=" + std::to_string(parity) + " modules=" +
        std::to_string(modules) + " lod=" + std::to_string(int(lod));
    const auto items = rail::station_static_equipment::layout(station);
    require(!items.empty(), "stock station has no authored equipment");
    const auto routes = rail::make_station_pedestrian_routes(graphics::road_pedestrian_access_query(),station, angle, station.elevation,
        &fixture.roads, &fixture.terrain, {}, {}, &fixture.network);
    require(routes.sidewalk.connected(), "new equipment blocked normal sidewalk access");
    const auto& definition = routes.definition;
    require(rail::validate_station_pedestrian_routes(definition), "invalid equipment-aware route definition");
    require(definition.revision >= 2U, "equipment-aware route definition kept stale revision");
    for (const auto& item : items) {
        const auto box = item.footprint();
        require(std::isfinite(item.bottom) && std::isfinite(item.top) && item.top > item.bottom &&
            box.width > 0. && box.depth > 0., "equipment bounds are invalid");
        const auto center = rail::station_pedestrian_world_point(
            {box.center_x, 0., box.center_z}, routes.transform);
        const auto found = std::find_if(routes.obstacles.begin(), routes.obstacles.end(), [&](const auto& obstacle) {
            const auto& actual = obstacle.footprint;
            return std::abs(actual.center_x - center.x) < 1.e-6 &&
                std::abs(actual.center_z - center.z) < 1.e-6 &&
                std::abs(actual.width - box.width) < 1.e-6 &&
                std::abs(actual.depth - box.depth) < 1.e-6 &&
                std::abs(std::remainder(actual.rotation - angle - box.rotation, 2. * std::numbers::pi)) < 1.e-6 &&
                std::abs(obstacle.minimum_height - station.elevation - item.bottom) < 1.e-6 &&
                std::abs(obstacle.maximum_height - station.elevation - item.top) < 1.e-6;
        });
        require(found != routes.obstacles.end(), "rendered equipment missing shared physical obstacle metadata");
    }

    const auto before = fixture.network.state_hash();
    const auto mesh = graphics::build_rail_mesh(fixture.network, 0., &fixture.terrain,
        &fixture.bounds, nullptr, lod, false);
    require(fixture.network.state_hash() == before, "equipment rendering mutated station state");
    // Preserve source positions, indices, materials and triangles; spatially
    // index only this change's equipment. The existing full-station route test
    // separately checks all architecture, stairs, floors and older furniture.
    const MeshProbe probe(equipment_mesh(mesh), station, angle);
    // Equipment must fit the original station even with installed add-ons.
    // It cannot borrow a shop/lift reservation or make empty future slots land.
    auto base_station = station;
    base_station.modules.clear();
    const auto base_site = rail::rail_station_site_layout(base_station, angle);
    std::size_t equipment_triangles = 0;
    for (const auto& triangle : probe.triangles) {
        if (!(triangle.markers & equipment::marker)) continue;
        ++equipment_triangles;
        for (const auto& point : triangle.p) {
            require(std::any_of(items.begin(), items.end(), [&](const auto& item) { return inside(point, item); }),
                "equipment triangle escaped the author-owned physical bounds");
        }
        // Vertices plus barycentric interior samples catch both projection
        // overhangs and panels spanning an unreserved gap in a component union.
        for (unsigned a = 0; a <= 4; ++a) for (unsigned b = 0; b <= 4 - a; ++b) {
            const double wa = a / 4., wb = b / 4., wc = 1. - wa - wb;
            const auto world = rail::station_pedestrian_world_point({
                triangle.p[0][0] * wa + triangle.p[1][0] * wb + triangle.p[2][0] * wc,
                0., triangle.p[0][2] * wa + triangle.p[1][2] * wb + triangle.p[2][2] * wc}, routes.transform);
            require(rail::rail_station_site_contains_point(base_site, world.x, world.z, .003),
                "equipment expanded the station land reservation");
        }
    }
    if (lod != graphics::CorridorRenderLod::Far)
        require(equipment_triangles > 0, "new equipment has no source triangles");

    std::size_t samples = 0, queue_slots = 0;
    for (const auto& region : definition.queue_regions) {
        samples += clear_path(probe, rail::resolve_station_pedestrian_path(definition, routes.transform,
            definition.sidewalk_ports.front(), region.platform_node), station, angle);
        samples += clear_path(probe, rail::resolve_station_pedestrian_path(definition, routes.transform,
            region.platform_node, definition.sidewalk_ports.front()), station, angle);
        const double pitch = rail::generic_commuter_car_length_metres + rail::train_coupling_gap_metres;
        for (unsigned car = 0; car < 3; ++car) for (const double offset : rail::commuter_door_offsets_metres) {
            const double door = (double(car) - 1.) * pitch + offset;
            for (unsigned slot = 0; slot < 3; ++slot) {
                rail::StationPedestrianPoint point;
                if (!rail::station_pedestrian_queue_point(definition, region.track_index, door, slot, point)) continue;
                ++queue_slots;
                samples += clear_path(probe, rail::station_pedestrian_inbound_path(routes,
                    region.track_index, door, slot), station, angle);
                samples += clear_path(probe, rail::station_pedestrian_outbound_path(routes,
                    region.track_index, door, slot), station, angle);
                clear_equipment(probe, {{point.x - .35, point.y + .045, point.z - .35},
                    {point.x + .35, point.y + 2.10, point.z + .35}}, "waiting appearance envelope");
            }
        }
        // Equipment at a far platform end must also be excluded from the
        // reusable queue authoring contract, even while this service has only
        // three cars. This never claims an imaginary extended train exists.
        for (double door = region.first_along; door <= region.last_along; door += .25) {
            rail::StationPedestrianPoint point;
            if (!rail::station_pedestrian_queue_point(definition, region.track_index, door, 0, point)) continue;
            rail::StationPedestrianPath connector;
            connector.points = {
                rail::station_pedestrian_world_point({point.x, point.y, region.aisle_lateral}, routes.transform),
                rail::station_pedestrian_world_point(point, routes.transform)};
            connector.kinds = {rail::StationPedestrianEdgeKind::Walk};
            samples += clear_path(probe, connector, station, angle);
        }
    }
    require(queue_slots > 0, "equipment removed all safe boarding queues");
    std::cout << context << " equipment_triangles=" << equipment_triangles <<
        " queue_slots=" << queue_slots << " actual_triangle_clearance_samples=" << samples << '\n';
}
} // namespace

int main(int argc, char** argv) {
    try {
        const bool quick = argc > 1 && std::string(argv[1]) == "--quick";
        for (double length : {65., 165., 205., 245., 305.}) {
            if (quick && length != 65.) continue;
            for (double angle : {0., .63}) for (unsigned parity : {1U, 2U})
                for (unsigned modules : {0U, 1U, 2U, 3U}) {
                    if (quick && (angle != 0. || parity != 1U || modules != 3U)) continue;
                    for (auto lod : {graphics::CorridorRenderLod::Near,
                            graphics::CorridorRenderLod::Medium, graphics::CorridorRenderLod::Far})
                        test_case(length, angle, parity, modules, lod);
                }
        }
        std::cout << "Shared equipment bounds, original site reservation and pedestrian actual-triangle clearance passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

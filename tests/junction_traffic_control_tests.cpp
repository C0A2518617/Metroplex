#include "engine/graphics/junction_traffic_control.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>

namespace {
using namespace metroplex;
#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "line " << __LINE__ << ": " << #expression << '\n'; return 1; \
} } while (false)

bool near(double a, double b) { return std::abs(a - b) < 1.e-6; }
}

int main() {
    using graphics::JunctionVehicleAspect;
    // Sample complete cycles and the boundaries. Opposing traffic stages can
    // never be permissive together, and pedestrian entries have exclusive use.
    for (const std::uint64_t node : {0U, 1U, 37U, 1000U}) {
        for (int sample = -8000; sample < 16000; ++sample) {
            const auto time = static_cast<double>(sample) * .01;
            const auto a = graphics::junction_vehicle_aspect(node, true, time);
            const auto b = graphics::junction_vehicle_aspect(node, false, time);
            CHECK(a == JunctionVehicleAspect::Red || b == JunctionVehicleAspect::Red);
            if (graphics::junction_pedestrian_can_enter(node, time)) {
                CHECK(a == JunctionVehicleAspect::Red);
                CHECK(b == JunctionVehicleAspect::Red);
            }
            CHECK(graphics::junction_vehicle_aspect(node, true, time + 80.) == a);
        }
    }
    CHECK(graphics::junction_vehicle_aspect(0U, true, 23.999) == JunctionVehicleAspect::Green);
    CHECK(graphics::junction_vehicle_aspect(0U, true, 24.) == JunctionVehicleAspect::Amber);
    CHECK(graphics::junction_vehicle_aspect(0U, true, 27.) == JunctionVehicleAspect::Red);
    CHECK(graphics::junction_vehicle_aspect(0U, false, 29.) == JunctionVehicleAspect::Green);
    CHECK(graphics::junction_pedestrian_can_enter(0U, 58.));
    CHECK(!graphics::junction_pedestrian_can_enter(0U, 66.));
    CHECK(std::isfinite(graphics::junction_signal_cycle_position(3U,
        std::numeric_limits<double>::quiet_NaN())));

    transport::RoadNetworkSource source;
    CHECK(source.add_node({1U, {0., 0.}, {}}));
    constexpr double rotation = .37;
    for (unsigned i = 0; i < 4; ++i) {
        const auto angle = rotation + std::numbers::pi * .5 * i;
        const transport::RoadGeometryPoint end{std::cos(angle) * 120., std::sin(angle) * 120.};
        CHECK(source.add_node({i + 2U, {end.x, end.y}, {}}));
        CHECK(source.add_segment({i + 101U, 1U, i + 2U, transport::RoadProfile::Collector,
            transport::RoadDirectionality::TwoWay, 256., 1., {{0., 0.}, end}}));
    }
    const auto* node = source.find_node(1U);
    CHECK(node != nullptr);
    const auto geometry = graphics::build_road_junction_geometry(source, *node);
    const auto controls = graphics::build_road_junction_traffic_control(source, *node);
    CHECK(controls.control == graphics::RoadJunctionControl::SignalizedPresentation);
    CHECK(controls.approaches.size() == 4U);
    CHECK(controls.movements.size() == geometry.movements.size());
    CHECK(controls.lane_endpoints.size() == geometry.lane_endpoints.size());
    const auto lightweight = graphics::build_road_junction_geometry(source, *node, nullptr,
        nullptr, graphics::CorridorRenderLod::Far, true);
    CHECK(lightweight.mesh.vertices.empty());
    CHECK(lightweight.mesh.indices.empty());
    unsigned priority_count = 0;
    for (const auto& approach : controls.approaches) {
        const auto* painted = graphics::find_junction_traffic_approach(
            controls, approach.segment_id, true);
        CHECK(painted != nullptr);
        CHECK(approach.supports_crosswalk && approach.pedestrian_crossing);
        CHECK(approach.stop_distance_from_node > approach.crosswalk_distance_from_node);
        CHECK(approach.crosswalk_distance_from_node > approach.cutback.distance);
        CHECK(near(std::hypot(approach.outward_direction.x, approach.outward_direction.y), 1.));
        const transport::RoadGeometryPoint delta{
            approach.stop_line_center.x - approach.crosswalk_center.x,
            approach.stop_line_center.y - approach.crosswalk_center.y};
        CHECK(delta.x * approach.outward_direction.x + delta.y * approach.outward_direction.y > 1.);
        const auto& rendered = *std::find_if(geometry.approaches.begin(), geometry.approaches.end(),
            [&](const auto& value) { return value.segment_id == approach.segment_id; });
        CHECK(rendered.priority == approach.priority);
        CHECK(near(rendered.stop_line_center.x, approach.stop_line_center.x));
        CHECK(near(rendered.stop_line_center.y, approach.stop_line_center.y));
        CHECK(near(rendered.crosswalk_first.x, approach.crosswalk_first.x));
        CHECK(near(rendered.crosswalk_second.y, approach.crosswalk_second.y));
        priority_count += approach.priority ? 1U : 0U;
    }
    CHECK(priority_count == 2U);
    unsigned lenses = 0;
    for (const auto& vertex : geometry.mesh.vertices) {
        if ((vertex.asset_material & 0xffff0000U) != graphics::junction_signal_material_marker) continue;
        CHECK((vertex.road_flags & graphics::RoadRenderTrafficSignal) != 0U);
        CHECK(vertex.road_coordinates[0] == graphics::junction_signal_offset(node->id));
        CHECK((vertex.asset_material & 255U) <= 4U);
        ++lenses;
    }
    CHECK(lenses == 4U * (3U * 21U + 2U * 8U));
    std::cout << "junction traffic control tests passed\n";
    return 0;
}

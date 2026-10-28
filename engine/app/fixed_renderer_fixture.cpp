#include "engine/app/fixed_renderer_fixture.h"
#include <array>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

std::string_view fixed_road_density_name(FixedRoadDensity density) noexcept {
    switch (density) {
    case FixedRoadDensity::Empty: return "empty";
    case FixedRoadDensity::Small: return "small";
    case FixedRoadDensity::Dense: return "dense";
    }
    return "dense";
}

metroplex::transport::RoadNetworkSource make_camera_world_surface_fixture(FixedRoadDensity density) {
    using namespace metroplex::transport;
    RoadNetworkSource source;
    if (density == FixedRoadDensity::Empty) return source;
    RoadSourceNodeId next_node = 1U;
    RoadSegmentId next_segment = 1U;
    const auto add_node = [&](double x, double z) {
        const auto id = next_node++;
        if (!source.add_node({id, {x, z}, {}})) throw std::runtime_error("fixed renderer road node rejected");
        return id;
    };
    const auto add_segment = [&](RoadSourceNodeId from, RoadSourceNodeId to, RoadProfile profile,
                                 RoadGrade grade = RoadGrade::AtGrade,
                                 std::vector<RoadGeometryPoint> geometry = {}) {
        const double capacity = profile == RoadProfile::HighCapacity ? 768.0 :
            profile == RoadProfile::Arterial ? 384.0 : profile == RoadProfile::Collector ? 224.0 : 128.0;
        const double cost = profile == RoadProfile::HighCapacity ? 0.72 :
            profile == RoadProfile::Arterial ? 0.95 : profile == RoadProfile::Collector ? 1.15 : 1.45;
        RoadSourceSegment segment{next_segment++, from, to, profile, RoadDirectionality::TwoWay,
            capacity, cost, std::move(geometry)};
        segment.grade = grade;
        if (!source.add_segment(std::move(segment))) throw std::runtime_error("fixed renderer road segment rejected");
        return next_segment - 1U;
    };

    // A compact east-bank street grid gives Close and Block real roads while
    // keeping the fixed camera on a dry arterial intersection. Its 32 m block
    // cadence matches the benchmark-only parcel district below.
    constexpr std::array<double, 4> local_x{64.0, 80.0, 96.0, 112.0};
    constexpr std::array<double, 5> local_z{4.0, 12.0, 20.0, 28.0, 36.0};
    std::array<std::array<RoadSourceNodeId, local_x.size()>, local_z.size()> local_nodes{};
    for (std::size_t z = 0U; z < local_z.size(); ++z) {
        for (std::size_t x = 0U; x < local_x.size(); ++x) {
            local_nodes[z][x] = add_node(local_x[x], local_z[z]);
        }
    }
    for (std::size_t z = 0U; z < local_z.size(); ++z) {
        const auto profile = z == 1U ? RoadProfile::Arterial :
            z == 0U || z == 3U ? RoadProfile::Collector : RoadProfile::Local;
        for (std::size_t x = 0U; x + 1U < local_x.size(); ++x) {
            (void)add_segment(local_nodes[z][x], local_nodes[z][x + 1U], profile);
        }
    }
    for (std::size_t x = 0U; x < local_x.size(); ++x) {
        const auto profile = x == 1U ? RoadProfile::Arterial :
            x == 2U ? RoadProfile::Collector : RoadProfile::Local;
        for (std::size_t z = 0U; z + 1U < local_z.size(); ++z) {
            (void)add_segment(local_nodes[z][x], local_nodes[z + 1U][x], profile);
        }
    }

    // Make the shoreline crossing an actual raised bridge in the detailed
    // bands instead of laying an at-grade ribbon under the benchmark river.
    const auto bridge_west = add_node(20.0, 12.0);
    RoadSourceSegment bridge{next_segment++, bridge_west, local_nodes[1U][0U], RoadProfile::HighCapacity,
        RoadDirectionality::TwoWay, 768.0, 0.72, {}};
    bridge.grade = RoadGrade::GradeSeparated;
    bridge.elevation_mode = RoadElevationMode::Fixed;
    bridge.fixed_elevation = 6.0;
    if (!source.add_segment(std::move(bridge))) throw std::runtime_error("fixed renderer bridge rejected");

    if (density == FixedRoadDensity::Small) {
        std::string error;
        if (!source.validate(&error)) throw std::runtime_error("small fixed renderer road fixture invalid: " + error);
        return source;
    }

    // City and Metropolitan keep the single low-draw overview overlay, but
    // it now receives topology at the scale visible in those bands. Interior
    // points also seed a readable, corridor-shaped urban footprint.
    const auto add_corridor = [&](std::vector<RoadWorldPosition> points, RoadProfile profile,
                                  RoadGrade grade = RoadGrade::AtGrade) {
        if (points.size() < 2U) return;
        const auto from = add_node(points.front().x, points.front().y);
        const auto to = add_node(points.back().x, points.back().y);
        std::vector<RoadGeometryPoint> interior;
        interior.reserve(points.size() - 2U);
        for (std::size_t index = 1U; index + 1U < points.size(); ++index) {
            interior.push_back({points[index].x, points[index].y});
        }
        (void)add_segment(from, to, profile, grade, std::move(interior));
    };
    // A sparse kilometre-scale grid keeps the District capture readable
    // without turning the detailed renderer into a building-by-building City
    // view. Each corridor remains one source segment and one low-cost render
    // page; its points also seed the aggregate urban footprint farther out.
    add_corridor({{-1800.0, -600.0}, {-1200.0, -600.0}, {-600.0, -600.0},
        {0.0, -600.0}, {600.0, -600.0}, {1200.0, -600.0}, {1800.0, -600.0}},
        RoadProfile::Arterial);
    add_corridor({{-1800.0, 0.0}, {-1200.0, 0.0}, {-600.0, 0.0},
        {0.0, 0.0}, {600.0, 0.0}, {1200.0, 0.0}, {1800.0, 0.0}},
        RoadProfile::HighCapacity, RoadGrade::GradeSeparated);
    add_corridor({{-1800.0, 600.0}, {-1200.0, 600.0}, {-600.0, 600.0},
        {0.0, 600.0}, {600.0, 600.0}, {1200.0, 600.0}, {1800.0, 600.0}},
        RoadProfile::Collector);
    add_corridor({{-1800.0, 1200.0}, {-1200.0, 1200.0}, {-600.0, 1200.0},
        {0.0, 1200.0}, {600.0, 1200.0}, {1200.0, 1200.0}, {1800.0, 1200.0}},
        RoadProfile::Arterial);
    add_corridor({{-1800.0, -300.0}, {-1200.0, -300.0}, {-600.0, -300.0},
        {0.0, -300.0}, {600.0, -300.0}, {1200.0, -300.0}, {1800.0, -300.0}},
        RoadProfile::Collector);
    add_corridor({{-1800.0, 300.0}, {-1200.0, 300.0}, {-600.0, 300.0},
        {0.0, 300.0}, {600.0, 300.0}, {1200.0, 300.0}, {1800.0, 300.0}},
        RoadProfile::Arterial);
    add_corridor({{-1800.0, 900.0}, {-1200.0, 900.0}, {-600.0, 900.0},
        {0.0, 900.0}, {600.0, 900.0}, {1200.0, 900.0}, {1800.0, 900.0}},
        RoadProfile::Collector);
    add_corridor({{-1800.0, 1500.0}, {-1200.0, 1500.0}, {-600.0, 1500.0},
        {0.0, 1500.0}, {600.0, 1500.0}, {1200.0, 1500.0}, {1800.0, 1500.0}},
        RoadProfile::Arterial);
    add_corridor({{-1200.0, -1000.0}, {-1200.0, -400.0}, {-1200.0, 200.0},
        {-1200.0, 800.0}, {-1200.0, 1400.0}, {-1200.0, 1800.0}},
        RoadProfile::Arterial);
    add_corridor({{-400.0, -1000.0}, {-400.0, -400.0}, {-400.0, 200.0},
        {-400.0, 800.0}, {-400.0, 1400.0}, {-400.0, 1800.0}},
        RoadProfile::Collector);
    add_corridor({{400.0, -1000.0}, {400.0, -400.0}, {400.0, 200.0},
        {400.0, 800.0}, {400.0, 1400.0}, {400.0, 1800.0}},
        RoadProfile::HighCapacity, RoadGrade::GradeSeparated);
    add_corridor({{1200.0, -1000.0}, {1200.0, -400.0}, {1200.0, 200.0},
        {1200.0, 800.0}, {1200.0, 1400.0}, {1200.0, 1800.0}},
        RoadProfile::Arterial);
    add_corridor({{-1600.0, -1000.0}, {-1600.0, -400.0}, {-1600.0, 200.0},
        {-1600.0, 800.0}, {-1600.0, 1400.0}, {-1600.0, 1800.0}},
        RoadProfile::Collector);
    add_corridor({{-800.0, -1000.0}, {-800.0, -400.0}, {-800.0, 200.0},
        {-800.0, 800.0}, {-800.0, 1400.0}, {-800.0, 1800.0}},
        RoadProfile::Arterial);
    add_corridor({{800.0, -1000.0}, {800.0, -400.0}, {800.0, 200.0},
        {800.0, 800.0}, {800.0, 1400.0}, {800.0, 1800.0}},
        RoadProfile::Collector);
    add_corridor({{1600.0, -1000.0}, {1600.0, -400.0}, {1600.0, 200.0},
        {1600.0, 800.0}, {1600.0, 1400.0}, {1600.0, 1800.0}},
        RoadProfile::Arterial);
    add_corridor({{1200.0, -3500.0}, {4000.0, -3500.0}, {7000.0, -3500.0},
        {10000.0, -3500.0}, {13000.0, -3500.0}, {16000.0, -3500.0},
        {19000.0, -3500.0}, {22000.0, -3500.0}}, RoadProfile::HighCapacity, RoadGrade::GradeSeparated);
    add_corridor({{-16000.0, 4500.0}, {-14000.0, 4500.0}, {-12000.0, 4500.0},
        {-10000.0, 4500.0}, {-8000.0, 4500.0}, {-6000.0, 4500.0},
        {-4000.0, 4500.0}, {-1800.0, 4500.0}}, RoadProfile::Arterial);
    add_corridor({{5200.0, -14000.0}, {5200.0, -9000.0}, {5200.0, -4000.0},
        {5200.0, 1000.0}, {5200.0, 6500.0}, {5200.0, 12000.0},
        {5200.0, 19000.0}, {5200.0, 27000.0}}, RoadProfile::HighCapacity, RoadGrade::GradeSeparated);
    add_corridor({{-7200.0, -10000.0}, {-7200.0, -5000.0}, {-7200.0, 0.0},
        {-7200.0, 5000.0}, {-7200.0, 11000.0}, {-7200.0, 18000.0}}, RoadProfile::Arterial);
    add_corridor({{1600.0, 17000.0}, {5000.0, 17000.0}, {8000.0, 17000.0},
        {11000.0, 17000.0}, {14000.0, 17000.0}, {18000.0, 17000.0},
        {22000.0, 17000.0}}, RoadProfile::HighCapacity, RoadGrade::GradeSeparated);
    add_corridor({{-18000.0, -10000.0}, {-18000.0, -4000.0}, {-18000.0, 2000.0},
        {-18000.0, 8000.0}, {-18000.0, 15000.0}, {-18000.0, 21000.0},
        {-18000.0, 27000.0}}, RoadProfile::HighCapacity, RoadGrade::GradeSeparated);
    add_corridor({{-10000.0, 1200.0}, {-8000.0, 1200.0}, {-6500.0, 1200.0},
        {-5000.0, 1200.0}, {-3600.0, 1200.0}, {-2400.0, 1200.0},
        {-1200.0, 1200.0}}, RoadProfile::Arterial);

    std::string error;
    if (!source.validate(&error)) throw std::runtime_error("fixed renderer road fixture invalid: " + error);
    return source;
}

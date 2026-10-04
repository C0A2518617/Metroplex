#pragma once
#include "engine/transport/road_network_source.h"
#include <array>
#include <cmath>
#include <initializer_list>
#include <optional>
#include <stdexcept>

namespace metroplex::app {
// One deterministic world, independent cells. Captures use the shipping road
// cache, junction builder, material and furniture paths, with no mock meshes.
inline transport::RoadNetworkSource make_road_visual_fixture() {
    using namespace transport;
    RoadNetworkSource roads;
    RoadSourceNodeId node_id = 1;
    RoadSegmentId segment_id = 1;
    const auto node = [&](double x, double z) {
        const auto id = node_id++;
        if (!roads.add_node({id, {x,z}, {}})) throw std::runtime_error("road matrix node rejected");
        return id;
    };
    const auto edge = [&](RoadSourceNodeId a, RoadSourceNodeId b,
                          std::optional<RoadCubicBezier> curve = std::nullopt) {
        RoadSourceSegment segment{segment_id++, a, b, RoadProfile::Collector};
        segment.curve = curve;
        if (!roads.add_segment(segment)) throw std::runtime_error("road matrix edge rejected");
    };
    edge(node(-45,0), node(45,0)); // straight / end caps
    const auto spokes = [&](double x,double z, std::initializer_list<double> angles) {
        const auto center = node(x,z);
        for (double angle : angles) edge(center,node(x+45*std::cos(angle),z+45*std::sin(angle)));
    };
    constexpr double pi = 3.14159265358979323846;
    spokes(160,0,{0,pi*.5,pi,pi*1.5}); // cross
    spokes(320,0,{0,pi,pi*.5}); // T
    spokes(480,0,{0,pi,pi/6}); // acute 30-degree branch / ト
    spokes(0,180,{0,pi*.5}); // right-angle bend
    edge(node(115,180),node(205,180),RoadCubicBezier{{115,180},{130,125},{190,125},{205,180}});
    spokes(320,180,{pi*.5,pi*7/6,pi*11/6}); // Y
    spokes(480,180,{0,pi*.4,pi*.8,pi*1.2,pi*1.6}); // five arms
    std::string error;
    if (!roads.validate(&error)) throw std::runtime_error("road matrix invalid: " + error);
    return roads;
}
}

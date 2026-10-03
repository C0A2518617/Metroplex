#include "engine/graphics/junction_traffic_control.h"

#include <utility>

namespace metroplex::graphics {

RoadJunctionTrafficControl build_road_junction_traffic_control(
    const transport::RoadNetworkSource& source, const transport::RoadSourceNode& node,
    const RoadCorridorRuntimeMap* corridor_bindings) {
    auto geometry = build_road_junction_geometry(source, node, nullptr,
        corridor_bindings, CorridorRenderLod::Far, true);
    RoadJunctionTrafficControl result;
    result.node_id = node.id;
    result.center = {node.position.x, node.position.y};
    result.control = geometry.control;
    result.approaches = std::move(geometry.approaches);
    result.lane_endpoints = std::move(geometry.lane_endpoints);
    result.movements = std::move(geometry.movements);
    return result;
}

} // namespace metroplex::graphics

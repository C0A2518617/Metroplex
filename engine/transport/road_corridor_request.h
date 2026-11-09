#pragma once

#include "engine/transport/road_corridor.h"
#include "engine/transport/road_editing.h"

namespace metroplex::transport {

inline void apply_corridor_to_road_request(RoadPlacementRequest& request,
    const corridor::RuntimeCorridorType* runtime) {
    if (runtime == nullptr) return;
    request.construction_width = runtime->total_width;
    request.capacity = runtime->nominal_direction_capacity;
    request.free_flow_cost = runtime->free_flow_cost;
    const auto forward = road_corridor_direction(*runtime, corridor::CorridorDirection::Forward);
    const auto backward = road_corridor_direction(*runtime, corridor::CorridorDirection::Backward);
    request.directionality = forward.routable() && backward.routable() ?
        RoadDirectionality::TwoWay : RoadDirectionality::OneWay;
    request.profile = runtime->total_width >= 24.0 ? RoadProfile::HighCapacity :
        runtime->total_width >= 16.0 ? RoadProfile::Arterial :
        runtime->total_width >= 10.0 ? RoadProfile::Collector : RoadProfile::Local;
}

} // namespace metroplex::transport

#pragma once

#include "engine/transport/road_geometry.h"
#include "engine/transport/road_network_source.h"
#include <algorithm>
#include <cmath>
#include <optional>

namespace metroplex::ui {
struct RoadFocusTarget { double x=0, z=0, view_height=80; };

// Resolve live geometry at click time: old news may refer to a removed road.
inline std::optional<RoadFocusTarget> road_focus_target(
    const transport::RoadNetworkSource& roads, transport::RoadSegmentId id) {
    const auto* segment=roads.find_segment(id);
    if(!segment)return std::nullopt;
    const auto* from=roads.find_node(segment->from_node);
    const auto* to=roads.find_node(segment->to_node);
    if(!from||!to)return std::nullopt;
    const auto points=transport::segment_centerline(*segment,from->position,to->position);
    if(points.empty())return std::nullopt;
    const auto length=transport::polyline_length(points);
    double remaining=length*.5;
    RoadFocusTarget result{points.front().x,points.front().y,std::clamp(length*1.8,80.0,600.0)};
    for(std::size_t i=1;i<points.size();++i) {
        const auto dx=points[i].x-points[i-1].x,dz=points[i].y-points[i-1].y;
        const auto step=std::hypot(dx,dz);
        if(step>0&&remaining<=step) {
            result.x=points[i-1].x+dx*remaining/step;
            result.z=points[i-1].y+dz*remaining/step;
            break;
        }
        remaining-=step;
    }
    return result;
}
}

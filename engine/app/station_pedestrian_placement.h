#pragma once
#include "engine/rail/rail_network.h"
#include "engine/transport/road_corridor.h"
#include "engine/transport/road_network.h"
#include "engine/transport/road_geometry.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace metroplex::app {
// New-placement presentation only: a 180-degree choice keeps the selected
// track axis, but points the parity-dependent public entrance toward the road.
// Existing stations are never passed here or silently moved/rotated.
[[nodiscard]] inline double station_entrance_facing_road_heading(
    const rail::RailStation& candidate, double heading,
    const transport::RoadNetworkSource& roads,
    std::span<const transport::RoadSegmentCorridorBinding> bindings = {}) {
    if (!rail::rail_station_supports_modules(candidate) || !std::isfinite(heading)) return heading;
    double nearest=std::numeric_limits<double>::infinity(),road_x=0.,road_z=0.;
    for(const auto& road:roads.segments()) {
        if(road.grade!=transport::RoadGrade::AtGrade)continue;
        const auto binding=std::find_if(bindings.begin(),bindings.end(),[&](const auto& item) {
            return item.segment_id==road.id;
        });
        const auto* definition=binding==bindings.end()?&transport::road_corridor_type(road.profile):binding->runtime;
        if(!definition || definition->domain!=corridor::CorridorDomain::Road ||
            std::none_of(definition->bands.begin(),definition->bands.end(),[](const auto& band) {
                return band.type==corridor::CorridorElementType::Sidewalk &&
                    (band.allowed_modes&corridor::mode_mask(corridor::CorridorMode::Pedestrian)) &&
                    band.maximum_offset-band.minimum_offset>=.60;
            }))continue;
        const auto* a=roads.find_node(road.from_node);const auto* b=roads.find_node(road.to_node);
        if(!a||!b)continue;
        const auto line=transport::segment_centerline(road,a->position,b->position);
        for(std::size_t i=1;i<line.size();++i) {
            const double dx=line[i].x-line[i-1].x,dz=line[i].y-line[i-1].y;
            const double square=dx*dx+dz*dz;if(square<1.e-12)continue;
            const double t=std::clamp(((candidate.x-line[i-1].x)*dx+
                (candidate.z-line[i-1].y)*dz)/square,0.,1.);
            const double x=line[i-1].x+t*dx,z=line[i-1].y+t*dz;
            const double distance=(candidate.x-x)*(candidate.x-x)+(candidate.z-z)*(candidate.z-z);
            if(distance<nearest){nearest=distance;road_x=x;road_z=z;}
        }
    }
    if(!std::isfinite(nearest))return heading;
    const double side=(candidate.id&1U)?1.:-1.;
    const double toward=(-std::sin(heading)*(road_x-candidate.x)+
        std::cos(heading)*(road_z-candidate.z))*side;
    return toward<-.05?std::remainder(heading+std::numbers::pi,2.*std::numbers::pi):heading;
}
} // namespace metroplex::app

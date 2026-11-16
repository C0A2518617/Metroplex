#pragma once

#include "engine/placement/placement_solver.h"
#include "engine/transport/road_corridor.h"
#include "engine/transport/road_geometry.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace metroplex::placement {

struct FacilitySitingBounds { double min_x, min_z, max_x, max_z; };
struct FacilitySitingPoint { double x, z; };
struct FacilitySitingResult {
    std::optional<PlacementResult> site;
    std::map<std::string, std::size_t> rejected;
};

// The callback applies caller-specific road/rail/terrain rules and returns
// either a rejection reason or the footprint's terrain relief in metres.
struct FacilitySitingCheck { std::string reason; double relief = 0.0; };
using FacilitySitingValidator = std::function<FacilitySitingCheck(const PlacementObstacle&)>;

inline FacilitySitingResult find_facility_site(PlacementRequest request,
    const transport::RoadNetworkSource& roads, std::span<const PlacementObstacle> obstacles,
    FacilitySitingBounds bounds, FacilitySitingPoint demand,
    std::span<const FacilitySitingPoint> same_kind, const FacilitySitingValidator& validate) {
    FacilitySitingResult result;
    double best = -std::numeric_limits<double>::infinity();
    if (!std::isfinite(request.width) || !std::isfinite(request.depth) ||
        request.width <= 0.0 || request.depth <= 0.0) {
        ++result.rejected["InvalidFootprint"];
        return result;
    }
    // Dimension-scaled samples on both sides of every existing road cover
    // block interiors, boundaries and the outside strip without a world grid.
    const double step = std::max(8.0, std::min(request.width, request.depth) / 4.0);
    constexpr double half_pi = 1.57079632679489661923;
    // Scores are in metres: demand and access costs, a capped same-kind
    // separation benefit, and a penalty per metre of terrain relief.
    constexpr double demand_weight = 1.0, road_weight = 8.0;
    constexpr double separation_weight = 0.5, separation_cap = 512.0, relief_weight = 40.0;
    request.align_to_road = false;
    request.snap_to_road = false;
    request.require_road_connection = true;
    for (const auto& segment : roads.segments()) {
        if (segment.grade != transport::RoadGrade::AtGrade) continue;
        const auto* from = roads.find_node(segment.from_node);
        const auto* to = roads.find_node(segment.to_node);
        if (!from || !to) continue;
        const auto line = transport::segment_centerline(segment, from->position, to->position);
        const double road_half = transport::road_corridor_type(segment.profile).total_width * 0.5;
        for (std::size_t i = 1; i < line.size(); ++i) {
            const double dx = line[i].x-line[i-1].x, dz = line[i].y-line[i-1].y;
            const double length = std::hypot(dx,dz);
            if (length <= 1e-9) continue;
            const double nx=-dz/length, nz=dx/length;
            const auto count = static_cast<std::size_t>(std::ceil(length/step));
            for (std::size_t j=0; j<=count; ++j) {
                const double t=static_cast<double>(j)/static_cast<double>(count);
                for (int turn=0; turn<2; ++turn) {
                    request.rotation=turn*half_pi;
                    const double c=std::cos(request.rotation), s=std::sin(request.rotation);
                    const double extent=(std::abs(nx*c+nz*s)*request.width +
                        std::abs(-nx*s+nz*c)*request.depth)*0.5;
                    // Two offsets sample the legal connection band, including
                    // a near-edge option for short driveways.
                    for (double setback : {0.5, 2.0}) for (int side : {-1,1}) {
                        request.x=line[i-1].x+t*dx+side*nx*(road_half+extent+setback);
                        request.z=line[i-1].y+t*dz+side*nz*(road_half+extent+setback);
                        if (request.x<bounds.min_x || request.x>bounds.max_x ||
                            request.z<bounds.min_z || request.z>bounds.max_z) continue;
                        auto candidate=solve(request,roads,obstacles);
                        if (!candidate.valid) { ++result.rejected[std::string(candidate.reason)]; continue; }
                        double separation=separation_cap;
                        for (const auto& point : same_kind)
                            separation=std::min(separation,std::hypot(point.x-request.x,point.z-request.z));
                        const double upper_bound=-demand_weight*std::hypot(request.x-demand.x,request.z-demand.z)
                            -road_weight*candidate.road_distance+separation_weight*separation;
                        // Relief is non-negative. Once a valid site exists, a
                        // candidate whose best possible score is lower cannot win.
                        if (upper_bound<=best) continue;
                        const auto check=validate(candidate.footprint);
                        if (!check.reason.empty()) { ++result.rejected[check.reason]; continue; }
                        const double score=upper_bound-relief_weight*std::max(0.0,check.relief);
                        if (score>best) { best=score; result.site=candidate; }
                    }
                }
            }
        }
    }
    if (!result.site && result.rejected.empty()) ++result.rejected["NoCandidates"];
    return result;
}

} // namespace metroplex::placement

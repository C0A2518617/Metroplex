#include "engine/placement/placement_solver.h"

#include "engine/transport/road_corridor.h"
#include "engine/transport/road_geometry.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace metroplex::placement {
namespace {

constexpr double pi = 3.14159265358979323846;

double wrapped_angle(double angle) noexcept {
    while (angle > pi) angle -= 2.0 * pi;
    while (angle < -pi) angle += 2.0 * pi;
    return angle;
}

struct SegmentProjection {
    double x = 0.0;
    double z = 0.0;
    double distance = std::numeric_limits<double>::infinity();
};

SegmentProjection project_to_segment(double x, double z, double ax, double az, double bx, double bz) noexcept {
    const auto dx = bx - ax;
    const auto dz = bz - az;
    const auto length_squared = dx * dx + dz * dz;
    if (length_squared <= 1.0e-12) return {ax, az, std::hypot(x - ax, z - az)};
    const auto t = std::clamp(((x - ax) * dx + (z - az) * dz) / length_squared, 0.0, 1.0);
    const auto projected_x = ax + t * dx;
    const auto projected_z = az + t * dz;
    return {projected_x, projected_z, std::hypot(x - projected_x, z - projected_z)};
}

bool overlaps(const PlacementObstacle& left, const PlacementObstacle& right) noexcept {
    if (!right.boundary.empty()) return land_use::area_intersects_oriented_rect(
        right.boundary, {left.x, left.z}, left.width, left.depth, left.rotation);
    const auto left_x_x = std::cos(left.rotation);
    const auto left_x_z = std::sin(left.rotation);
    const auto left_z_x = -left_x_z;
    const auto left_z_z = left_x_x;
    const auto right_x_x = std::cos(right.rotation);
    const auto right_x_z = std::sin(right.rotation);
    const auto right_z_x = -right_x_z;
    const auto right_z_z = right_x_x;
    const auto delta_x = right.x - left.x;
    const auto delta_z = right.z - left.z;
    constexpr double contact_epsilon = 1.0e-8;
    const auto separated = [&](double axis_x, double axis_z) {
        const auto center_distance = std::abs(delta_x * axis_x + delta_z * axis_z);
        const auto left_radius = std::abs(axis_x * left_x_x + axis_z * left_x_z) * left.width * 0.5 +
            std::abs(axis_x * left_z_x + axis_z * left_z_z) * left.depth * 0.5;
        const auto right_radius = std::abs(axis_x * right_x_x + axis_z * right_x_z) * right.width * 0.5 +
            std::abs(axis_x * right_z_x + axis_z * right_z_z) * right.depth * 0.5;
        return center_distance >= left_radius + right_radius - contact_epsilon;
    };
    return !separated(left_x_x, left_x_z) && !separated(left_z_x, left_z_z) &&
        !separated(right_x_x, right_x_z) && !separated(right_z_x, right_z_z);
}

struct RoadCandidate {
    transport::RoadSegmentId id = 0;
    bool found = false;
    double edge_distance = std::numeric_limits<double>::infinity();
    double center_distance = std::numeric_limits<double>::infinity();
    double snap_movement = std::numeric_limits<double>::infinity();
    double angle = 0.0;
    double projected_x = 0.0;
    double projected_z = 0.0;
    double normal_x = 0.0;
    double normal_z = 1.0;
    double perpendicular_extent = 0.0;
    double road_half_width = 0.0;
    double side = 1.0;
};

} // namespace

PlacementResult solve(const PlacementRequest& request, const transport::RoadNetworkSource& roads,
    std::span<const PlacementObstacle> obstacles, PlacementRules rules) {
    PlacementResult result{};
    result.footprint = {request.x, request.z, request.width, request.depth, request.rotation};
    if (!std::isfinite(request.x) || !std::isfinite(request.z) ||
        !std::isfinite(request.rotation) ||
        !std::isfinite(request.width) || !std::isfinite(request.depth) ||
        !std::isfinite(request.road_connection_radius) || !std::isfinite(request.road_setback) ||
        !std::isfinite(request.road_snap_radius) || request.road_connection_radius < 0.0 ||
        !std::isfinite(request.construction_cost) || !std::isfinite(request.capacity) ||
        !std::isfinite(request.service_coverage) ||
        request.road_setback < 0.0 || request.road_snap_radius < 0.0 ||
        request.width <= 0.0 || request.depth <= 0.0 || request.construction_cost < 0.0 ||
        request.capacity < 0.0) {
        result.failure = PlacementFailure::InvalidLocation;
        result.reason = "InvalidFootprint";
        return result;
    }

    RoadCandidate nearest{};
    RoadCandidate snap_target{};
    for (const auto& segment : roads.segments()) {
        if (segment.grade != transport::RoadGrade::AtGrade) continue;
        const auto* from = roads.find_node(segment.from_node);
        const auto* to = roads.find_node(segment.to_node);
        if (from == nullptr || to == nullptr) continue;
        const auto centerline = transport::segment_centerline(segment, from->position, to->position);
        const auto road_half_width = transport::road_corridor_type(segment.profile).total_width * 0.5;
        for (std::size_t index = 1U; index < centerline.size(); ++index) {
            const auto& a = centerline[index - 1U];
            const auto& b = centerline[index];
            const auto dx = b.x - a.x;
            const auto dz = b.y - a.y;
            if (dx * dx + dz * dz <= 1.0e-12) continue;
            const auto projection = project_to_segment(request.x, request.z, a.x, a.y, b.x, b.y);
            const auto road_angle = std::atan2(dz, dx);
            const auto footprint_angle = request.align_to_road ?
                wrapped_angle(road_angle + request.rotation) : request.rotation;
            const auto normal_x = -std::sin(road_angle);
            const auto normal_z = std::cos(road_angle);
            const auto local_x_x = std::cos(footprint_angle);
            const auto local_x_z = std::sin(footprint_angle);
            const auto local_z_x = -local_x_z;
            const auto local_z_z = local_x_x;
            const auto perpendicular_extent =
                std::abs(normal_x * local_x_x + normal_z * local_x_z) * request.width * 0.5 +
                std::abs(normal_x * local_z_x + normal_z * local_z_z) * request.depth * 0.5;
            const auto edge_distance = std::max(0.0,
                projection.distance - perpendicular_extent - road_half_width);
            const auto desired_center_distance = perpendicular_extent + road_half_width + request.road_setback;
            const auto snap_movement = std::abs(projection.distance - desired_center_distance);
            const auto signed_side = (request.x - projection.x) * normal_x +
                (request.z - projection.z) * normal_z;
            const RoadCandidate candidate{segment.id, true, edge_distance, projection.distance, snap_movement,
                road_angle, projection.x, projection.z, normal_x, normal_z, perpendicular_extent,
                road_half_width, signed_side < 0.0 ? -1.0 : 1.0};
            if (!nearest.found || edge_distance < nearest.edge_distance - 1.0e-9 ||
                (std::abs(edge_distance - nearest.edge_distance) <= 1.0e-9 &&
                    projection.distance < nearest.center_distance)) nearest = candidate;
            if (!snap_target.found || snap_movement < snap_target.snap_movement) snap_target = candidate;
        }
    }

    const auto can_snap = request.snap_to_road && snap_target.found &&
        snap_target.snap_movement <= request.road_snap_radius;
    const auto& selected = can_snap ? snap_target : nearest;
    result.road_id = selected.id;
    result.aligned_to_road = request.align_to_road && selected.found;
    const double frontage_turn = request.face_road && selected.side > 0.0 ? pi : 0.0;
    result.aligned_rotation = result.aligned_to_road ?
        wrapped_angle(selected.angle + frontage_turn + request.rotation) : request.rotation;
    result.footprint.rotation = result.aligned_rotation;
    if (can_snap) {
        const auto center_offset = snap_target.perpendicular_extent + snap_target.road_half_width +
            request.road_setback;
        result.footprint.x = snap_target.projected_x + snap_target.normal_x * snap_target.side * center_offset;
        result.footprint.z = snap_target.projected_z + snap_target.normal_z * snap_target.side * center_offset;
        result.road_distance = request.road_setback;
        result.snapped_to_road = true;
    } else {
        result.road_distance = nearest.edge_distance;
    }
    result.road_connected = result.road_distance <= request.road_connection_radius;
    result.coverage = result.road_connected ? std::clamp(request.service_coverage, 0.0, 1.0) : 0.0;
    if (rules.require_road_connection && request.require_road_connection && !result.road_connected) {
        result.failure = PlacementFailure::NotConnected;
        result.reason = "NotConnected";
        return result;
    }
    if (rules.reject_obstacle_collisions) {
        for (const auto& obstacle : obstacles) {
            if (overlaps(result.footprint, obstacle)) {
                result.failure = PlacementFailure::Collision;
                result.reason = "Collision";
                return result;
            }
        }
    }
    result.valid = true;
    result.failure = PlacementFailure::None;
    result.reason = "Ready";
    return result;
}

} // namespace metroplex::placement

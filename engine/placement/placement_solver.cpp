#include "engine/placement/placement_solver.h"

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

double distance_to_segment(double x, double z, double ax, double az, double bx, double bz) noexcept {
    const auto dx = bx - ax;
    const auto dz = bz - az;
    const auto length_squared = dx * dx + dz * dz;
    if (length_squared <= 1.0e-12) return std::hypot(x - ax, z - az);
    const auto t = std::clamp(((x - ax) * dx + (z - az) * dz) / length_squared, 0.0, 1.0);
    return std::hypot(x - (ax + t * dx), z - (az + t * dz));
}

bool overlaps(const PlacementObstacle& left, const PlacementObstacle& right) noexcept {
    const auto left_half_width = std::hypot(left.width, left.depth) * 0.5;
    const auto right_half_width = std::hypot(right.width, right.depth) * 0.5;
    return std::hypot(left.x - right.x, left.z - right.z) < left_half_width + right_half_width;
}

} // namespace

PlacementResult solve(const PlacementRequest& request, const transport::RoadNetworkSource& roads,
    std::span<const PlacementObstacle> obstacles) {
    PlacementResult result{};
    result.footprint = {request.x, request.z, request.width, request.depth, request.rotation};
    if (!std::isfinite(request.x) || !std::isfinite(request.z) ||
        !std::isfinite(request.width) || !std::isfinite(request.depth) ||
        request.width <= 0.0 || request.depth <= 0.0 || request.construction_cost < 0.0 ||
        request.capacity < 0.0) {
        result.failure = PlacementFailure::InvalidLocation;
        result.reason = "InvalidFootprint";
        return result;
    }

    double best_distance = std::numeric_limits<double>::infinity();
    double best_angle = request.rotation;
    for (const auto& segment : roads.segments()) {
        const auto* from = roads.find_node(segment.from_node);
        const auto* to = roads.find_node(segment.to_node);
        if (from == nullptr || to == nullptr) continue;
        const auto center_distance = distance_to_segment(request.x, request.z,
            from->position.x, from->position.y, to->position.x, to->position.y);
        const auto road_angle = std::atan2(to->position.y - from->position.y,
            to->position.x - from->position.x);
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
        const auto edge_distance = std::max(0.0, center_distance - perpendicular_extent);
        if (edge_distance < best_distance) {
            best_distance = edge_distance;
            best_angle = road_angle;
        }
    }
    result.road_distance = best_distance;
    result.aligned_rotation = request.align_to_road && std::isfinite(best_distance) ?
        wrapped_angle(best_angle + request.rotation) : request.rotation;
    result.footprint.rotation = result.aligned_rotation;
    result.road_connected = best_distance <= request.road_connection_radius;
    result.coverage = result.road_connected ? std::clamp(request.service_coverage, 0.0, 1.0) : 0.0;
    if (request.require_road_connection && !result.road_connected) {
        result.failure = PlacementFailure::NotConnected;
        result.reason = "NotConnected";
        return result;
    }
    for (const auto& obstacle : obstacles) {
        if (overlaps(result.footprint, obstacle)) {
            result.failure = PlacementFailure::Collision;
            result.reason = "Collision";
            return result;
        }
    }
    result.valid = true;
    result.failure = PlacementFailure::None;
    result.reason = "Ready";
    return result;
}

} // namespace metroplex::placement

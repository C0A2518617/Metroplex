#include "engine/transport/road_preview.h"

#include <algorithm>
#include <cmath>

namespace metroplex::transport {
namespace {

const char* failure_name(RoadEditFailure failure) noexcept {
    switch (failure) {
    case RoadEditFailure::InfrastructureConflict: return "InfrastructureConflict";
    case RoadEditFailure::CapacityConstraint: return "CapacityConstraint";
    case RoadEditFailure::InsufficientFunds: return "InsufficientFunds";
    case RoadEditFailure::InvalidGeometry: return "InvalidGeometry";
    case RoadEditFailure::None: return "Ready";
    }
    return "InvalidGeometry";
}

RoadSourceSegment make_preview_segment(const RoadPlacementRequest& request) {
    return {1U, 1U, 2U, request.profile, request.directionality, request.capacity,
        request.free_flow_cost, {}, request.grade, request.curve, request.elevation_mode,
        request.fixed_elevation, request.linear_vertical_profile, request.fixed_elevation_end};
}

} // namespace

RoadPlacementPreview evaluate_road_preview(const RoadNetworkSource& source,
    const RoadPlacementRequest& request, const terrain::TerrainHeightfield* terrain,
    const RoadGeometryConfig& config) {
    RoadPlacementPreview result{};
    result.request = request;
    result.edit = preview_road(source, request, config);
    if (!result.edit.success) {
        result.edit.failure = road_edit_failure_from_error(result.edit.error);
        if (result.edit.failure == RoadEditFailure::None) result.edit.failure = RoadEditFailure::InvalidGeometry;
    }

    if (result.edit.snapped_points.size() >= 2U) {
        result.request.points = result.edit.snapped_points;
        if (result.request.curve.has_value()) {
            result.request.curve->p0 = {result.edit.snapped_points.front().x, result.edit.snapped_points.front().y};
            result.request.curve->p3 = {result.edit.snapped_points.back().x, result.edit.snapped_points.back().y};
        }
    }

    if (result.request.points.size() >= 2U) {
        const auto& from = result.request.points.front();
        const auto& to = result.request.points.back();
        const auto dx = to.x - from.x;
        const auto dy = to.y - from.y;
        result.distance = std::hypot(dx, dy);
        result.angle_degrees = std::atan2(dy, dx) * 180.0 / 3.14159265358979323846;
        if (result.angle_degrees < 0.0) result.angle_degrees += 360.0;
    }

    bool terrain_valid = true;
    if (terrain != nullptr && result.request.points.size() >= 2U) {
        RoadNetworkSource preview_source;
        preview_source.add_node({1U, result.request.points.front(), {}});
        preview_source.add_node({2U, result.request.points.back(), {}});
        const auto segment = make_preview_segment(result.request);
        preview_source.add_segment(segment);
        result.terrain = terrain::evaluate_road_construction(
            *terrain, preview_source, *preview_source.find_segment(segment.id));
        terrain_valid = result.terrain.classification != terrain::RoadConstructionClass::Invalid;
        result.mean_grade = result.terrain.mean_grade;
        result.maximum_grade = result.terrain.max_grade;
    }

    result.valid = result.edit.success && terrain_valid;
    if (!result.valid) {
        result.reason = !terrain_valid ? "InvalidGeometry" :
            result.edit.error.empty() ? "InvalidLocation" : failure_name(result.edit.failure);
    } else {
        result.reason = "Ready";
    }
    return result;
}

} // namespace metroplex::transport

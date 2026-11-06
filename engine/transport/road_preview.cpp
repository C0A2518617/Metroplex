#include "engine/transport/road_preview.h"
#include "engine/transport/network_grade.h"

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
    std::vector<RoadGeometryPoint> interior;
    if (!request.curve && request.points.size()>2)
        for (std::size_t i=1;i+1<request.points.size();++i)
            interior.push_back({request.points[i].x,request.points[i].y});
    return {1U, 1U, 2U, request.profile, request.directionality, request.capacity,
        request.free_flow_cost, std::move(interior), request.grade, request.curve, request.elevation_mode,
        request.fixed_elevation, request.linear_vertical_profile, request.fixed_elevation_end};
}

} // namespace

template <typename RoadSource>
RoadPlacementPreview evaluate_road_preview_impl(RoadSource& source,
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
            result.request.curve = result.edit.snapped_curve;
        }
    }

    if (result.request.points.size() >= 2U) {
        const auto& from = result.request.points.front();
        const auto& to = result.request.points.back();
        const auto dx = to.x - from.x;
        const auto dy = to.y - from.y;
        result.distance = std::hypot(dx, dy);
        if (!result.edit.snapped_points.empty()) {
            result.distance=0;
            for(std::size_t i=1;i<result.edit.snapped_points.size();++i)
                result.distance+=std::hypot(result.edit.snapped_points[i].x-result.edit.snapped_points[i-1].x,
                    result.edit.snapped_points[i].y-result.edit.snapped_points[i-1].y);
        }
        result.angle_degrees = std::atan2(dy, dx) * 180.0 / 3.14159265358979323846;
        if (result.angle_degrees < 0.0) result.angle_degrees += 360.0;
    }

    bool terrain_valid = true;
    bool slope_too_steep = false;
    bool clearance_valid = true;
    if (terrain != nullptr && result.edit.success && result.request.points.size() >= 2U) {
        RoadNetworkSource preview_source;
        preview_source.add_node({1U, result.request.points.front(), {}});
        preview_source.add_node({2U, result.request.points.back(), {}});
        const auto segment = make_preview_segment(result.request);
        preview_source.add_segment(segment);
        const bool endpoint_grade_mode = result.request.elevation_mode ==
            RoadElevationMode::Fixed && result.request.linear_vertical_profile;
        terrain::RoadConstructionConfig construction_config{};
        // The internal C2 profile intentionally becomes steeper in its short
        // transition curves. Keep that geometry diagnostic, but do not reject
        // it before applying the Cities-style endpoint-average rule below.
        if (endpoint_grade_mode) construction_config.steep_grade = 1.0;
        result.terrain = terrain::evaluate_road_construction(
            *terrain, preview_source, *preview_source.find_segment(segment.id),
            construction_config);
        const auto elevation = terrain::build_road_elevation_profile(
            *terrain, preview_source, *preview_source.find_segment(segment.id));
        const auto alignment = terrain::build_road_infrastructure_alignment(
            *terrain, preview_source, *preview_source.find_segment(segment.id), elevation,
            construction_config);
        result.infrastructure_cost = estimate_infrastructure_cost(alignment);
        if (alignment.complete) {
            const auto shares_endpoint = [&](const RoadSourceSegment& existing) {
                const auto* existing_from = source.find_node(existing.from_node);
                const auto* existing_to = source.find_node(existing.to_node);
                if (existing_from == nullptr || existing_to == nullptr) return false;
                const auto near = [](RoadWorldPosition a, RoadWorldPosition b) {
                    return std::hypot(a.x - b.x, a.y - b.y) <= 1.0e-6;
                };
                return near(result.request.points.front(), existing_from->position) ||
                    near(result.request.points.front(), existing_to->position) ||
                    near(result.request.points.back(), existing_from->position) ||
                    near(result.request.points.back(), existing_to->position);
            };
            auto minimum = result.request.points.front();
            auto maximum = minimum;
            for (const auto point : result.request.points) {
                minimum.x = std::min(minimum.x, point.x);
                minimum.y = std::min(minimum.y, point.y);
                maximum.x = std::max(maximum.x, point.x);
                maximum.y = std::max(maximum.y, point.y);
            }
            const auto margin = alignment.cross_section.width + 1.0;
            const auto candidates = source.segments_in_bounds(
                {minimum.x - margin, minimum.y - margin},
                {maximum.x + margin, maximum.y + margin});
            for (const auto existing_id : candidates) {
                const auto* existing = source.find_segment(existing_id);
                if (existing == nullptr || shares_endpoint(*existing)) continue;
                const auto existing_elevation = terrain::build_road_elevation_profile(
                    *terrain, source, *existing);
                const auto existing_alignment = terrain::build_road_infrastructure_alignment(
                    *terrain, source, *existing, existing_elevation, construction_config);
                const auto clearance = evaluate_infrastructure_clearance(
                    alignment, existing_alignment);
                if (clearance.intersects_in_plan && !clearance.clearance_satisfied) {
                    clearance_valid = false;
                    result.edit.failure = RoadEditFailure::InfrastructureConflict;
                    result.edit.error = clearance.reason;
                    break;
                }
            }
        }
        const auto endpoint_average_grade = endpoint_grade_mode &&
            result.terrain.horizontal_length > 1.0e-12 ?
            std::abs(result.request.fixed_elevation_end -
                result.request.fixed_elevation) / result.terrain.horizontal_length :
            result.terrain.mean_grade;
        slope_too_steep = endpoint_grade_mode ? endpoint_average_grade >
            network_maximum_average_grade + 1.0e-9 :
            result.terrain.classification == terrain::RoadConstructionClass::RequiresIntervention;
        terrain_valid = result.terrain.classification != terrain::RoadConstructionClass::Invalid &&
            !slope_too_steep;
        if (result.terrain.horizontal_length > 1.0e-12) {
            result.distance = result.terrain.horizontal_length;
        }
        result.mean_grade = endpoint_average_grade;
        // This is the construction-guide grade presented to the player. The
        // diagnostic still retains the denser profile's instantaneous maximum.
        result.maximum_grade = endpoint_grade_mode ? endpoint_average_grade :
            result.terrain.max_grade;
    }

    result.valid = result.edit.success && terrain_valid && clearance_valid;
    if (!result.valid) {
        result.reason = !clearance_valid ? "InsufficientVerticalClearance" :
            !terrain_valid && (slope_too_steep || result.terrain.classification ==
            terrain::RoadConstructionClass::RequiresIntervention) ? "SlopeTooSteep" :
            !terrain_valid ? "InvalidGeometry" :
            result.edit.error.empty() ? "InvalidLocation" : failure_name(result.edit.failure);
        if (!result.edit.success && result.edit.error.starts_with("Road"))
            result.reason=result.edit.error;
    } else {
        result.reason = "Ready";
    }
    return result;
}

RoadPlacementPreview evaluate_road_preview(RoadNetworkSource& source,
    const RoadPlacementRequest& request, const terrain::TerrainHeightfield* terrain,
    const RoadGeometryConfig& config) {
    return evaluate_road_preview_impl(source, request, terrain, config);
}

RoadPlacementPreview evaluate_road_preview(const RoadNetworkSource& source,
    const RoadPlacementRequest& request, const terrain::TerrainHeightfield* terrain,
    const RoadGeometryConfig& config) {
    return evaluate_road_preview_impl(source, request, terrain, config);
}

const RoadPlacementPreview& RoadPlacementPreviewCache::evaluate(RoadNetworkSource& source,
    const RoadPlacementRequest& request, const terrain::TerrainHeightfield* terrain,
    const RoadGeometryConfig& config) {
    const auto road_stamp = source.committed_change_stamp();
    const auto terrain_revision = terrain != nullptr ? terrain->render_revision() : 0U;
    if (source_ != &source || terrain_ != terrain || road_stamp_ != road_stamp ||
        terrain_revision_ != terrain_revision || !(request_ == request) || !(config_ == config)) {
        result_ = evaluate_road_preview(source, request, terrain, config);
        source_ = &source;
        terrain_ = terrain;
        road_stamp_ = source.committed_change_stamp();
        terrain_revision_ = terrain != nullptr ? terrain->render_revision() : 0U;
        request_ = request;
        config_ = config;
    }
    return result_;
}

} // namespace metroplex::transport

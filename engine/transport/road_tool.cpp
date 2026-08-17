#include "engine/transport/road_tool.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace metroplex::transport {

void RoadPlacementTool::cycle_profile() noexcept {
    profile_ = profile_ == RoadProfile::Local ? RoadProfile::Collector :
        profile_ == RoadProfile::Collector ? RoadProfile::Arterial :
        profile_ == RoadProfile::Arterial ? RoadProfile::HighCapacity : RoadProfile::Local;
}
void RoadPlacementTool::toggle_one_way() noexcept {
    directionality_ = directionality_ == RoadDirectionality::TwoWay ? RoadDirectionality::OneWay : RoadDirectionality::TwoWay;
}
void RoadPlacementTool::toggle_grade() noexcept {
    grade_ = grade_ == RoadGrade::AtGrade ? RoadGrade::GradeSeparated : RoadGrade::AtGrade;
}
void RoadPlacementTool::toggle_mode() noexcept {
    mode_ = mode_ == RoadToolMode::Straight ? RoadToolMode::Curve :
        mode_ == RoadToolMode::Curve ? RoadToolMode::Freeform : RoadToolMode::Straight;
}
void RoadPlacementTool::begin(RoadWorldPosition position) noexcept { start_ = position; cursor_ = position; }
void RoadPlacementTool::move(RoadWorldPosition position) noexcept { cursor_ = position; }
void RoadPlacementTool::cancel() noexcept { start_.reset(); }

RoadPlacementRequest RoadPlacementTool::preview_request() const {
    RoadPlacementRequest request{};
    if (!start_) return request;
    auto endpoint = cursor_;
    if (snap_.grid && snap_.grid_size > 0.0) {
        endpoint.x = std::round(endpoint.x / snap_.grid_size) * snap_.grid_size;
        endpoint.y = std::round(endpoint.y / snap_.grid_size) * snap_.grid_size;
    }
    const auto snapped_dx = endpoint.x - start_->x;
    const auto snapped_dy = endpoint.y - start_->y;
    auto length = std::hypot(snapped_dx, snapped_dy);
    if (snap_.angle && length > 1.0e-9) {
        const auto angle_step = 15.0 * 3.14159265358979323846 / 180.0;
        const auto angle = std::atan2(snapped_dy, snapped_dx);
        const auto snapped_angle = std::round(angle / angle_step) * angle_step;
        endpoint.x = start_->x + std::cos(snapped_angle) * length;
        endpoint.y = start_->y + std::sin(snapped_angle) * length;
    }
    if (snap_.length && snap_.length_step > 0.0) {
        const auto length_dx = endpoint.x - start_->x;
        const auto length_dy = endpoint.y - start_->y;
        length = std::hypot(length_dx, length_dy);
        if (length > 1.0e-9) {
            const auto quantized = std::max(snap_.length_step,
                std::round(length / snap_.length_step) * snap_.length_step);
            endpoint.x = start_->x + length_dx / length * quantized;
            endpoint.y = start_->y + length_dy / length * quantized;
        }
    }
    request.points = {*start_, endpoint};
    request.profile = profile_;
    request.directionality = directionality_;
    request.grade = grade_;
    const auto definition = road_profile_definition(profile_);
    request.capacity = definition.capacity;
    request.free_flow_cost = definition.free_flow_cost;
    request.connect_at_grade_intersections = grade_ == RoadGrade::AtGrade;
    request.elevation_mode = elevation_mode_;
    request.fixed_elevation = fixed_elevation_;
    request.linear_vertical_profile = linear_vertical_profile_;
    request.fixed_elevation_end = fixed_elevation_end_;
    request.snap_to_nodes = snap_.node;
    request.snap_to_segments = snap_.segment;
    if (mode_ == RoadToolMode::Curve || mode_ == RoadToolMode::Freeform) {
        const double curve_dx = endpoint.x - start_->x;
        const double curve_dy = endpoint.y - start_->y;
        const double bend = mode_ == RoadToolMode::Freeform ? 0.30 : 0.18;
        request.curve = RoadCubicBezier{{start_->x, start_->y},
            {start_->x + curve_dx * 0.33 - curve_dy * bend, start_->y + curve_dy * 0.33 + curve_dx * bend},
            {start_->x + curve_dx * 0.66 - curve_dy * bend, start_->y + curve_dy * 0.66 + curve_dx * bend},
            {endpoint.x, endpoint.y}};
    }
    return request;
}

RoadPlacementRequest RoadPlacementTool::parallel_request() const {
    auto request = preview_request();
    if (!parallel_ || request.points.size() < 2U) return request;
    const auto dx = request.points.back().x - request.points.front().x;
    const auto dy = request.points.back().y - request.points.front().y;
    const auto length = std::hypot(dx, dy);
    if (length <= 1.0e-9) return request;
    constexpr double offset = 1.5;
    const auto ox = -dy / length * offset;
    const auto oy = dx / length * offset;
    for (auto& point : request.points) { point.x += ox; point.y += oy; }
    if (request.curve.has_value()) {
        request.curve->p0.x += ox; request.curve->p0.y += oy;
        request.curve->p1.x += ox; request.curve->p1.y += oy;
        request.curve->p2.x += ox; request.curve->p2.y += oy;
        request.curve->p3.x += ox; request.curve->p3.y += oy;
    }
    return request;
}

RoadToolCommit RoadPlacementTool::commit(RoadNetworkSource& source, RoadWorldPosition position) {
    if (!start_) { begin(position); return {}; }
    cursor_ = position;
    auto request = preview_request();
    auto edit = place_road(source, request);
    const bool dirty = edit.success;
    if (edit.success) start_.reset();
    return {std::move(edit), dirty};
}

} // namespace metroplex::transport

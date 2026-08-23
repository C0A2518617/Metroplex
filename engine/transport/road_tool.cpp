#include "engine/transport/road_tool.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace metroplex::transport {
namespace {

RoadWorldPosition snap_from(RoadWorldPosition origin, RoadWorldPosition endpoint,
    const RoadSnapSettings& snap) noexcept {
    if (!snap.enabled) return endpoint;
    if (snap.grid && snap.grid_size > 0.0) {
        endpoint.x = std::round(endpoint.x / snap.grid_size) * snap.grid_size;
        endpoint.y = std::round(endpoint.y / snap.grid_size) * snap.grid_size;
    }
    auto dx = endpoint.x - origin.x;
    auto dy = endpoint.y - origin.y;
    auto length = std::hypot(dx, dy);
    if ((snap.guideline || snap.orthogonal) && length > 1.0e-9) {
        const auto degrees = snap.orthogonal ? 90.0 : 15.0;
        const auto angle_step = degrees * 3.14159265358979323846 / 180.0;
        const auto angle = std::atan2(dy, dx);
        const auto snapped_angle = std::round(angle / angle_step) * angle_step;
        endpoint.x = origin.x + std::cos(snapped_angle) * length;
        endpoint.y = origin.y + std::sin(snapped_angle) * length;
    }
    if (snap.length && snap.length_step > 0.0) {
        dx = endpoint.x - origin.x;
        dy = endpoint.y - origin.y;
        length = std::hypot(dx, dy);
        if (length > 1.0e-9) {
            const auto quantized = std::max(snap.length_step,
                std::round(length / snap.length_step) * snap.length_step);
            endpoint.x = origin.x + dx / length * quantized;
            endpoint.y = origin.y + dy / length * quantized;
        }
    }
    return endpoint;
}

} // namespace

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
        mode_ == RoadToolMode::Curve ? RoadToolMode::Freeform :
        mode_ == RoadToolMode::Freeform ? RoadToolMode::Grid : RoadToolMode::Straight;
    curve_anchor_.reset();
    grid_width_anchor_.reset();
}
void RoadPlacementTool::set_mode(RoadToolMode mode) noexcept {
    if (mode_ == mode) return;
    mode_ = mode;
    curve_anchor_.reset();
    grid_width_anchor_.reset();
}
void RoadPlacementTool::set_grid_spacing(double spacing) noexcept {
    if (std::isfinite(spacing)) grid_config_.block_spacing = std::clamp(spacing, 8.0, 128.0);
}
void RoadPlacementTool::begin(RoadWorldPosition position) noexcept {
    start_ = position;
    curve_anchor_.reset();
    grid_width_anchor_.reset();
    cursor_ = position;
}
void RoadPlacementTool::move(RoadWorldPosition position) noexcept { cursor_ = position; }
void RoadPlacementTool::cancel() noexcept {
    start_.reset();
    curve_anchor_.reset();
    grid_width_anchor_.reset();
}

bool RoadPlacementTool::cancel_step() noexcept {
    if (mode_ == RoadToolMode::Grid && grid_width_anchor_) {
        cursor_ = *grid_width_anchor_;
        grid_width_anchor_.reset();
        return true;
    }
    if (mode_ == RoadToolMode::Curve && curve_anchor_) {
        cursor_ = *curve_anchor_;
        curve_anchor_.reset();
        return true;
    }
    if (!start_) return false;
    cancel();
    return true;
}

bool RoadPlacementTool::accept_click(RoadWorldPosition position) noexcept {
    if (!start_) {
        begin(position);
        return false;
    }
    cursor_ = position;
    if (mode_ == RoadToolMode::Curve && !curve_anchor_) {
        curve_anchor_ = snap_.enabled && (snap_.node || snap_.segment) && magnetic_target_ ?
            *magnetic_target_ : snap_from(*start_, cursor_, snap_);
        cursor_ = *curve_anchor_;
        return false;
    }
    if (mode_ == RoadToolMode::Grid && !grid_width_anchor_) {
        grid_width_anchor_ = snap_.enabled && (snap_.node || snap_.segment) && magnetic_target_ ?
            *magnetic_target_ : snap_from(*start_, cursor_, snap_);
        cursor_ = *grid_width_anchor_;
        return false;
    }
    return true;
}

RoadPlacementRequest RoadPlacementTool::preview_request() const {
    RoadPlacementRequest request{};
    if (!start_) return request;
    const auto snap_origin = mode_ == RoadToolMode::Curve && curve_anchor_ ? *curve_anchor_ :
        mode_ == RoadToolMode::Grid && grid_width_anchor_ ? *grid_width_anchor_ : *start_;
    const auto endpoint = snap_.enabled && (snap_.node || snap_.segment) && magnetic_target_ ?
        *magnetic_target_ : snap_from(snap_origin, cursor_, snap_);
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
    request.snap_to_nodes = snap_.enabled && snap_.node;
    request.snap_to_segments = snap_.enabled && snap_.segment;
    if (mode_ == RoadToolMode::Curve && curve_anchor_) {
        // Exact cubic representation of a quadratic Bezier whose control point
        // is the second click. This makes the start tangent follow p0->control
        // and lets the third click place the landing point.
        const auto control = *curve_anchor_;
        request.curve = RoadCubicBezier{{start_->x, start_->y},
            {start_->x + (control.x - start_->x) * (2.0 / 3.0),
                start_->y + (control.y - start_->y) * (2.0 / 3.0)},
            {endpoint.x + (control.x - endpoint.x) * (2.0 / 3.0),
                endpoint.y + (control.y - endpoint.y) * (2.0 / 3.0)},
            {endpoint.x, endpoint.y}};
    } else if (mode_ == RoadToolMode::Freeform) {
        const double curve_dx = endpoint.x - start_->x;
        const double curve_dy = endpoint.y - start_->y;
        constexpr double bend = 0.30;
        request.curve = RoadCubicBezier{{start_->x, start_->y},
            {start_->x + curve_dx * 0.33 - curve_dy * bend, start_->y + curve_dy * 0.33 + curve_dx * bend},
            {start_->x + curve_dx * 0.66 - curve_dy * bend, start_->y + curve_dy * 0.66 + curve_dx * bend},
            {endpoint.x, endpoint.y}};
    }
    return request;
}

RoadGridLayout RoadPlacementTool::grid_layout() const {
    if (mode_ != RoadToolMode::Grid || !start_ || !grid_width_anchor_) {
        RoadGridLayout empty{};
        empty.error = "GridWidthNotSet";
        return empty;
    }
    // The third stage is already constrained to the baseline normal. Applying
    // the ordinary 15-degree guide first would change the requested depth and
    // make a visually 64 m rectangle become 64.77 m, adding a tiny extra row.
    auto depth_snap = snap_;
    depth_snap.guideline = false;
    depth_snap.orthogonal = false;
    auto depth_cursor = snap_from(*start_, cursor_, depth_snap);
    auto road_template = preview_request();
    road_template.curve.reset();
    return build_road_grid(*start_, *grid_width_anchor_, depth_cursor,
        road_template, grid_config_);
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
    if (!accept_click(position)) return {};
    if (mode_ == RoadToolMode::Grid) {
        const auto layout = grid_layout();
        RoadEditResult combined{};
        if (!layout.valid) {
            combined.failure = RoadEditFailure::InvalidGeometry;
            combined.error = layout.error;
            return {std::move(combined), false};
        }
        auto staged = source;
        for (const auto& request : layout.roads) {
            auto edit = place_road(staged, request);
            if (!edit.success) return {std::move(edit), false};
            combined.created_nodes.insert(combined.created_nodes.end(),
                edit.created_nodes.begin(), edit.created_nodes.end());
            combined.removed_nodes.insert(combined.removed_nodes.end(),
                edit.removed_nodes.begin(), edit.removed_nodes.end());
            combined.created_segments.insert(combined.created_segments.end(),
                edit.created_segments.begin(), edit.created_segments.end());
            combined.removed_segments.insert(combined.removed_segments.end(),
                edit.removed_segments.begin(), edit.removed_segments.end());
            combined.replaced_segments.insert(combined.replaced_segments.end(),
                edit.replaced_segments.begin(), edit.replaced_segments.end());
            combined.placed_segments.insert(combined.placed_segments.end(),
                edit.placed_segments.begin(), edit.placed_segments.end());
            combined.replacement_map.insert(combined.replacement_map.end(),
                edit.replacement_map.begin(), edit.replacement_map.end());
            combined.intersection_points.insert(combined.intersection_points.end(),
                edit.intersection_points.begin(), edit.intersection_points.end());
            combined.intersection_count += edit.intersection_count;
        }
        source = std::move(staged);
        combined.success = true;
        combined.error.clear();
        cancel();
        return {std::move(combined), true};
    }
    auto request = preview_request();
    auto edit = place_road(source, request);
    const bool dirty = edit.success;
    if (edit.success) cancel();
    return {std::move(edit), dirty};
}

} // namespace metroplex::transport

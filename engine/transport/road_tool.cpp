#include "engine/transport/road_tool.h"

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
void RoadPlacementTool::toggle_mode() noexcept { mode_ = mode_ == RoadToolMode::Straight ? RoadToolMode::Curve : RoadToolMode::Straight; }
void RoadPlacementTool::begin(RoadWorldPosition position) noexcept { start_ = position; cursor_ = position; }
void RoadPlacementTool::move(RoadWorldPosition position) noexcept { cursor_ = position; }
void RoadPlacementTool::cancel() noexcept { start_.reset(); }

RoadPlacementRequest RoadPlacementTool::preview_request() const {
    RoadPlacementRequest request{};
    if (!start_) return request;
    request.points = {*start_, cursor_};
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
    if (mode_ == RoadToolMode::Curve) {
        const double dx = cursor_.x - start_->x;
        const double dy = cursor_.y - start_->y;
        const double bend = 0.18;
        request.curve = RoadCubicBezier{{start_->x, start_->y},
            {start_->x + dx * 0.33 - dy * bend, start_->y + dy * 0.33 + dx * bend},
            {start_->x + dx * 0.66 - dy * bend, start_->y + dy * 0.66 + dx * bend},
            {cursor_.x, cursor_.y}};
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

#include "engine/transport/road_tool.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace metroplex::transport {
namespace {

RoadWorldPosition snap_from(RoadWorldPosition origin, RoadWorldPosition endpoint,
    const RoadSnapSettings& snap,
    std::optional<RoadWorldPosition> origin_direction = std::nullopt) noexcept {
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
        const auto reference_angle = snap.orthogonal && origin_direction ?
            std::atan2(origin_direction->y, origin_direction->x) : 0.0;
        const auto angle = std::atan2(dy, dx) - reference_angle;
        const auto snapped_angle = reference_angle + std::round(angle / angle_step) * angle_step;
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

double distance(RoadWorldPosition a, RoadWorldPosition b) noexcept {
    return std::hypot(a.x - b.x, a.y - b.y);
}

RoadWorldPosition project_segment(RoadWorldPosition point, RoadWorldPosition a,
    RoadWorldPosition b, bool clamp_to_segment = true) noexcept {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double length_squared = dx * dx + dy * dy;
    if (length_squared <= 1.0e-12) return a;
    double t = ((point.x - a.x) * dx + (point.y - a.y) * dy) / length_squared;
    if (clamp_to_segment) t = std::clamp(t, 0.0, 1.0);
    return {a.x + dx * t, a.y + dy * t};
}

double snap_priority(RoadSnapKind kind) noexcept {
    switch (kind) {
    case RoadSnapKind::Node: return -0.34;
    case RoadSnapKind::Centerline: return -0.24;
    case RoadSnapKind::Continuation: return -0.16;
    case RoadSnapKind::Perpendicular: return -0.12;
    case RoadSnapKind::Direction: return -0.05;
    case RoadSnapKind::Coordinate: return -0.02;
    default: return 0.0;
    }
}

} // namespace

std::optional<RoadSnapSolution> RoadSnapSolver::solve(const RoadNetworkSource& source,
    RoadWorldPosition cursor, std::optional<RoadWorldPosition> origin,
    const RoadSnapSettings& settings, double capture_radius,
    std::optional<RoadWorldPosition> origin_direction, RoadSegmentId preferred_segment) {
    if (!settings.enabled || !std::isfinite(capture_radius) || capture_radius <= 0.0) {
        reset();
        return std::nullopt;
    }

    capture_radius = std::clamp(capture_radius, 0.5, 24.0);
    std::vector<RoadSnapSolution> candidates;
    candidates.reserve(32);
    const auto follows_origin_axes = [&](RoadWorldPosition position) {
        if (!settings.orthogonal || !origin || !origin_direction) return true;
        const auto dx = position.x - origin->x, dy = position.y - origin->y;
        const auto length = std::hypot(dx, dy);
        if (length <= 1.0e-9) return false;
        const auto direction_length = std::hypot(origin_direction->x, origin_direction->y);
        if (direction_length <= 1.0e-9) return true;
        const auto along = (dx * origin_direction->x + dy * origin_direction->y) / direction_length;
        const auto across = (-dx * origin_direction->y + dy * origin_direction->x) / direction_length;
        return std::min(std::abs(along), std::abs(across)) <= 1.0e-6;
    };
    const auto add = [&](RoadSnapSolution candidate) {
        if (!follows_origin_axes(candidate.position)) return;
        candidate.distance = distance(cursor, candidate.position);
        if (candidate.distance > capture_radius || !std::isfinite(candidate.distance)) return;
        candidate.score = candidate.distance / capture_radius + snap_priority(candidate.kind);
        candidates.push_back(candidate);
    };

    if (origin && (settings.grid || settings.guideline || settings.orthogonal || settings.length)) {
        const auto position = snap_from(*origin, cursor, settings, origin_direction);
        add({position, settings.guideline || settings.orthogonal ? RoadSnapKind::Direction :
            RoadSnapKind::Coordinate});
    }

    const RoadWorldPosition minimum{cursor.x - capture_radius, cursor.y - capture_radius};
    const RoadWorldPosition maximum{cursor.x + capture_radius, cursor.y + capture_radius};
    if (settings.node) {
        for (const auto node_id : source.nodes_in_bounds(minimum, maximum)) {
            if (const auto* node = source.find_node(node_id)) {
                // Preserve the tangent of the road at the locked start. At an
                // intersection choose the incident segment closest to the cursor.
                RoadWorldPosition direction{};
                RoadSegmentId tangent_segment = 0;
                double nearest = std::numeric_limits<double>::infinity();
                bool found_preferred = false;
                constexpr double margin = 0.01;
                for (const auto id : source.segments_in_bounds(
                        {node->position.x - margin, node->position.y - margin},
                        {node->position.x + margin, node->position.y + margin})) {
                    const auto* segment = source.find_segment(id);
                    if (!segment || (segment->from_node != node_id && segment->to_node != node_id)) continue;
                    const auto* from = source.find_node(segment->from_node);
                    const auto* to = source.find_node(segment->to_node);
                    if (!from || !to) continue;
                    const auto path = segment_centerline(*segment, from->position, to->position);
                    if (path.size() < 2U) continue;
                    const auto& a = segment->from_node == node_id ? path[0] : path[path.size()-2U];
                    const auto& b = segment->from_node == node_id ? path[1] : path.back();
                    const auto dx = b.x - a.x, dy = b.y - a.y;
                    const auto length = std::hypot(dx, dy);
                    if (length <= 1.0e-9) continue;
                    const auto d = distance(cursor, project_segment(cursor, {a.x, a.y}, {b.x, b.y}));
                    if (id == preferred_segment || (!found_preferred && d < nearest)) {
                        found_preferred = id == preferred_segment;
                        nearest = d;
                        direction = {dx / length, dy / length};
                        tangent_segment = id;
                    }
                }
                add({node->position, RoadSnapKind::Node, node_id, tangent_segment, direction});
            }
        }
    }

    if (settings.segment || settings.guideline) {
        for (const auto segment_id : source.segments_in_bounds(minimum, maximum)) {
            const auto* segment = source.find_segment(segment_id);
            if (!segment) continue;
            const auto* from = source.find_node(segment->from_node);
            const auto* to = source.find_node(segment->to_node);
            if (!from || !to) continue;
            const auto centerline = segment_centerline(*segment, from->position, to->position);
            for (std::size_t index = 1; index < centerline.size(); ++index) {
                const RoadWorldPosition a{centerline[index - 1].x, centerline[index - 1].y};
                const RoadWorldPosition b{centerline[index].x, centerline[index].y};
                const double dx = b.x - a.x;
                const double dy = b.y - a.y;
                const double length = std::hypot(dx, dy);
                if (length <= 1.0e-9) continue;
                if (settings.segment) {
                    auto projected = project_segment(cursor, a, b);
                    add({projected, RoadSnapKind::Centerline, 0, segment_id,
                        {dx / length, dy / length}});
                }
                if (settings.guideline && origin) {
                    const RoadWorldPosition perpendicular{-dy / length, dx / length};
                    const double along = (cursor.x - origin->x) * perpendicular.x +
                        (cursor.y - origin->y) * perpendicular.y;
                    const RoadWorldPosition projected{origin->x + perpendicular.x * along,
                        origin->y + perpendicular.y * along};
                    add({projected, RoadSnapKind::Perpendicular, 0, segment_id, perpendicular});
                }
            }

            if (settings.guideline) {
                const auto continuation = [&](const RoadSourceNode& endpoint,
                    const RoadSourceNode& inward) {
                    if (source.node_degree(endpoint.id) > 1U) return;
                    const double dx = endpoint.position.x - inward.position.x;
                    const double dy = endpoint.position.y - inward.position.y;
                    const double length = std::hypot(dx, dy);
                    if (length <= 1.0e-9) return;
                    const RoadWorldPosition direction{dx / length, dy / length};
                    const double along = (cursor.x - endpoint.position.x) * direction.x +
                        (cursor.y - endpoint.position.y) * direction.y;
                    if (along < 0.0) return;
                    add({{endpoint.position.x + direction.x * along,
                              endpoint.position.y + direction.y * along},
                        RoadSnapKind::Continuation, endpoint.id, segment_id, direction});
                };
                continuation(*from, *to);
                continuation(*to, *from);
            }
        }
    }

    if (candidates.empty()) {
        previous_.reset();
        previous_topology_version_ = source.topology_version();
        return std::nullopt;
    }
    auto winner = *std::min_element(candidates.begin(), candidates.end(),
        [](const auto& a, const auto& b) { return a.score < b.score; });

    // A modest release radius stops endpoint/centerline targets flickering as
    // the cursor crosses their score boundary. A different ray-hit road at the
    // same junction must still update the tangent before the start is locked.
    const bool changed_junction_tangent = previous_ && preferred_segment != 0 &&
        previous_->kind == RoadSnapKind::Node && winner.kind == RoadSnapKind::Node &&
        previous_->node_id == winner.node_id && winner.segment_id == preferred_segment &&
        previous_->segment_id != preferred_segment;
    if (previous_ && previous_topology_version_ == source.topology_version() &&
        !changed_junction_tangent &&
        follows_origin_axes(previous_->position) &&
        distance(cursor, previous_->position) <= capture_radius * 1.35 &&
        previous_->score <= winner.score + 0.10) {
        winner = *previous_;
        winner.distance = distance(cursor, winner.position);
        winner.score = winner.distance / capture_radius + snap_priority(winner.kind);
    }
    previous_ = winner;
    previous_topology_version_ = source.topology_version();
    return winner;
}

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
    cancel();
}
void RoadPlacementTool::set_mode(RoadToolMode mode) noexcept {
    if (mode_ == mode) return;
    mode_ = mode;
    cancel();
}
void RoadPlacementTool::set_grid_spacing(double spacing) noexcept {
    if (std::isfinite(spacing)) grid_config_.block_spacing = std::clamp(spacing, 8.0, 192.0);
}
void RoadPlacementTool::begin(RoadWorldPosition position) noexcept {
    start_ = position;
    start_direction_.reset();
    if (snap_solution_ && (snap_solution_->kind == RoadSnapKind::Node ||
            snap_solution_->kind == RoadSnapKind::Centerline) &&
        distance(position, snap_solution_->position) < 1.0e-6 &&
        std::hypot(snap_solution_->guide_direction.x, snap_solution_->guide_direction.y) > 1.0e-9)
        start_direction_ = snap_solution_->guide_direction;
    curve_anchor_.reset();
    grid_width_anchor_.reset();
    cursor_ = position;
}
void RoadPlacementTool::move(RoadWorldPosition position) noexcept { cursor_ = position; }
void RoadPlacementTool::cancel() noexcept {
    start_.reset();
    start_direction_.reset();
    curve_anchor_.reset();
    grid_width_anchor_.reset();
    snap_solution_.reset();
    magnetic_target_.reset();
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
            *magnetic_target_ : snap_from(*start_, cursor_, snap_, start_direction_);
        cursor_ = *curve_anchor_;
        return false;
    }
    if (mode_ == RoadToolMode::Grid && !grid_width_anchor_) {
        grid_width_anchor_ = snap_.enabled && (snap_.node || snap_.segment) && magnetic_target_ ?
            *magnetic_target_ : snap_from(*start_, cursor_, snap_, start_direction_);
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
        *magnetic_target_ : snap_from(snap_origin, cursor_, snap_,
            snap_origin.x == start_->x && snap_origin.y == start_->y ? start_direction_ : std::nullopt);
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

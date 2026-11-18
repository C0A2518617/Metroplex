#pragma once

#include "engine/corridor/corridor_save.h"
#include "engine/transport/road_corridor.h"
#include "engine/transport/road_preview.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace metroplex::transport {

struct RoadUpgradePlan {
    RoadSegmentId segment = 0;
    corridor::CorridorAssetReference target{};
    RoadPlacementPreview preview{};
    double cost = 0.0;
    std::uint64_t topology_version = 0U;
    std::uint64_t cost_capacity_version = 0U;
    std::optional<corridor::CorridorAssetReference> source_corridor;
};

namespace road_upgrade_detail {

using Point = RoadGeometryPoint;

inline double cross(Point a, Point b, Point p) noexcept {
    return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
}

inline std::array<Point, 4> strip(Point a, Point b, double left, double right) {
    const auto length = std::hypot(b.x - a.x, b.y - a.y);
    if (length <= 1.0e-12) return {{a, a, a, a}};
    const auto nx = -(b.y - a.y) / length;
    const auto nz = (b.x - a.x) / length;
    return {{{a.x + nx * left, a.y + nz * left}, {b.x + nx * left, b.y + nz * left},
        {b.x + nx * right, b.y + nz * right}, {a.x + nx * right, a.y + nz * right}}};
}

inline std::vector<Point> intersection(std::span<const Point> subject,
    const std::array<Point, 4>& clip) {
    std::vector<Point> polygon(subject.begin(), subject.end());
    const auto orientation = cross(clip[0], clip[1], clip[2]) < 0.0 ? -1.0 : 1.0;
    for (std::size_t edge = 0U; edge < clip.size() && !polygon.empty(); ++edge) {
        std::vector<Point> output;
        const auto a = clip[edge], b = clip[(edge + 1U) % clip.size()];
        auto previous = polygon.back();
        auto previous_side = orientation * cross(a, b, previous);
        for (const auto current : polygon) {
            const auto current_side = orientation * cross(a, b, current);
            if ((previous_side >= 0.0) != (current_side >= 0.0)) {
                const auto denom = previous_side - current_side;
                const auto t = std::abs(denom) > 1.0e-12 ? previous_side / denom : 0.5;
                output.push_back({std::lerp(previous.x, current.x, t), std::lerp(previous.y, current.y, t)});
            }
            if (current_side >= 0.0) output.push_back(current);
            previous = current;
            previous_side = current_side;
        }
        polygon = std::move(output);
    }
    return polygon;
}

inline double fraction(Point p, Point a, Point b) noexcept {
    const auto dx = b.x - a.x, dz = b.y - a.y;
    return std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dz) /
        std::max(1.0e-12, dx * dx + dz * dz), 0.0, 1.0);
}

inline double height(const RoadSourceSegment& road, double along, double total,
    Point p, const terrain::TerrainHeightfield* terrain) {
    if (road.elevation_mode == RoadElevationMode::FollowTerrain)
        return terrain ? static_cast<double>(terrain->sample_render_height(p.x, p.y)) : 0.0;
    return road.fixed_elevation + (road.linear_vertical_profile ?
        (road.fixed_elevation_end - road.fixed_elevation) *
            road_vertical_profile_blend(along / std::max(total, 1.0e-9)) : 0.0);
}

inline double width(const RoadSourceSegment& road, const corridor::CorridorRuntimeState& corridors) {
    if (const auto* reference = corridors.find_reference(road.id)) {
        if (const auto* runtime = corridors.registry().find_runtime(
                reference->corridor.asset_id, reference->corridor.revision)) return runtime->total_width;
    }
    return road_corridor_type(road.profile).total_width;
}

// Test only the newly occupied side strips. Shared-node mouths are rebuilt by
// the junction renderer; unrelated ribbons must never be silently overlapped.
inline bool widening_hits_road(const RoadNetworkSource& roads,
    const corridor::CorridorRuntimeState& corridors, const RoadSourceSegment& source,
    std::span<const Point> source_points, double old_width, double new_width,
    const terrain::TerrainHeightfield* terrain) {
    if (new_width <= old_width + 1.0e-6 || source_points.size() < 2U) return false;
    double maximum_width = road_corridor_type(RoadProfile::HighCapacity).total_width;
    for (const auto& runtime : corridors.registry().runtime_types())
        if (runtime.domain == corridor::CorridorDomain::Road)
            maximum_width = std::max(maximum_width, runtime.total_width);
    auto minimum = source_points.front(), maximum = minimum;
    for (const auto p : source_points) {
        minimum.x = std::min(minimum.x, p.x); minimum.y = std::min(minimum.y, p.y);
        maximum.x = std::max(maximum.x, p.x); maximum.y = std::max(maximum.y, p.y);
    }
    const auto padding = (new_width + maximum_width) * 0.5;
    const auto candidates = roads.segments_in_bounds({minimum.x - padding, minimum.y - padding},
        {maximum.x + padding, maximum.y + padding});
    const auto source_length = polyline_length(source_points);
    for (const auto candidate : candidates) {
        const auto* other = roads.find_segment(candidate);
        if (!other || other->id == source.id || other->from_node == source.from_node ||
            other->from_node == source.to_node || other->to_node == source.from_node ||
            other->to_node == source.to_node) continue;
        const auto* from = roads.find_node(other->from_node);
        const auto* to = roads.find_node(other->to_node);
        if (!from || !to) continue;
        const auto other_points = segment_centerline(*other, from->position, to->position);
        const auto other_length = polyline_length(other_points);
        const auto other_half = width(*other, corridors) * 0.5;
        double source_along = 0.0;
        for (std::size_t i = 1U; i < source_points.size(); ++i) {
            const auto a = source_points[i - 1U], b = source_points[i];
            const auto length = std::hypot(b.x - a.x, b.y - a.y);
            if (length < 1.0e-8) continue;
            double other_along = 0.0;
            for (std::size_t j = 1U; j < other_points.size(); ++j) {
                const auto c = other_points[j - 1U], d = other_points[j];
                const auto piece_length = std::hypot(d.x - c.x, d.y - c.y);
                if (piece_length < 1.0e-8) continue;
                const auto separation = (new_width + other_half * 2.0) * 0.5;
                if (std::max(a.x, b.x) + separation < std::min(c.x, d.x) ||
                    std::min(a.x, b.x) - separation > std::max(c.x, d.x) ||
                    std::max(a.y, b.y) + separation < std::min(c.y, d.y) ||
                    std::min(a.y, b.y) - separation > std::max(c.y, d.y)) {
                    other_along += piece_length;
                    continue;
                }
                const auto occupied = strip(c, d, -other_half, other_half);
                for (double side : {-1.0, 1.0}) {
                    auto overlap = intersection(strip(a, b, side * old_width * 0.5,
                        side * new_width * 0.5), occupied);
                    if (overlap.size() < 3U) continue;
                    double twice_area = 0.0;
                    Point center{};
                    for (std::size_t k = 0U; k < overlap.size(); ++k) {
                        twice_area += cross(overlap[0], overlap[k], overlap[(k + 1U) % overlap.size()]);
                        center.x += overlap[k].x; center.y += overlap[k].y;
                    }
                    if (std::abs(twice_area) < 1.0e-6) continue; // edge contact is legal
                    center.x /= static_cast<double>(overlap.size());
                    center.y /= static_cast<double>(overlap.size());
                    overlap.push_back(center);
                    auto minimum_height_difference = std::numeric_limits<double>::infinity();
                    auto maximum_height_difference = -std::numeric_limits<double>::infinity();
                    for (const auto p : overlap) {
                        // A bend's old neighbouring ribbon may already occupy
                        // part of this piece's outer strip. Do not count it twice.
                        auto old_distance = std::numeric_limits<double>::infinity();
                        for (std::size_t k = 1U; k < source_points.size(); ++k) {
                            const auto t = fraction(p, source_points[k - 1U], source_points[k]);
                            old_distance = std::min(old_distance, std::hypot(
                                p.x - std::lerp(source_points[k - 1U].x, source_points[k].x, t),
                                p.y - std::lerp(source_points[k - 1U].y, source_points[k].y, t)));
                        }
                        if (old_distance <= old_width * 0.5 + 1.0e-6) continue;
                        const auto delta = height(source, source_along + fraction(p, a, b) * length,
                            source_length, p, terrain) - height(*other,
                            other_along + fraction(p, c, d) * piece_length, other_length, p, terrain);
                        minimum_height_difference = std::min(minimum_height_difference, delta);
                        maximum_height_difference = std::max(maximum_height_difference, delta);
                    }
                    // The difference may cross zero midway along a ramp even
                    // when its endpoints lie on opposite sides of the deck.
                    if (minimum_height_difference < 0.75 && maximum_height_difference > -0.75) return true;
                }
                other_along += piece_length;
            }
            source_along += length;
        }
    }
    return false;
}

} // namespace road_upgrade_detail

// Replacement keeps the centreline, endpoints, elevation and stable ID. The
// caller checks occupied land and finances against this same footprint.
inline RoadUpgradePlan plan_road_upgrade(const RoadNetworkSource& roads,
    const corridor::CorridorRuntimeState& corridors, RoadSegmentId id,
    RoadProfile profile, std::optional<corridor::CorridorAssetReference> custom = {},
    const terrain::TerrainHeightfield* terrain = nullptr) {
    RoadUpgradePlan plan{};
    plan.segment = id;
    plan.preview.reason = "SelectUpgradeTarget";
    const auto* segment = roads.find_segment(id);
    if (!segment) return plan;
    const auto* from = roads.find_node(segment->from_node);
    const auto* to = roads.find_node(segment->to_node);
    if (!from || !to) return plan;
    plan.topology_version = roads.topology_version();
    plan.cost_capacity_version = roads.cost_capacity_version();
    const auto& builtin = road_corridor_definition(profile);
    plan.target = custom.value_or(corridor::CorridorAssetReference{builtin.asset_id, builtin.revision});
    const auto* target = custom ? corridors.registry().find_runtime(
        custom->asset_id, custom->revision) : &road_corridor_type(profile);
    if (!target || target->domain != corridor::CorridorDomain::Road ||
        target->nominal_direction_capacity <= 0.0) {
        plan.preview.reason = "InvalidUpgradeTarget"; return plan;
    }
    auto& request = plan.preview.request;
    const auto points = segment_centerline(*segment, from->position, to->position);
    for (const auto& point : points) request.points.push_back({point.x, point.y});
    request.profile = profile;
    request.curve = segment->curve;
    request.grade = segment->grade;
    request.elevation_mode = segment->elevation_mode;
    request.fixed_elevation = segment->fixed_elevation;
    request.fixed_elevation_end = segment->fixed_elevation_end;
    request.linear_vertical_profile = segment->linear_vertical_profile;
    request.directionality = road_corridor_direction(*target,
        corridor::CorridorDirection::Backward).routable() ?
            RoadDirectionality::TwoWay : RoadDirectionality::OneWay;
    request.capacity = target->nominal_direction_capacity;
    request.free_flow_cost = target->free_flow_cost;
    plan.preview.distance = polyline_length(points);
    const auto* previous = corridors.find_reference(id);
    if (previous) plan.source_corridor = previous->corridor;
    if ((previous && previous->corridor == plan.target) ||
        (!previous && !custom && segment->profile == profile)) {
        plan.preview.reason = "AlreadyUpgradeTarget";
        return plan;
    }
    const auto* old = previous ? corridors.registry().find_runtime(
        previous->corridor.asset_id, previous->corridor.revision) : &road_corridor_type(segment->profile);
    if (road_upgrade_detail::widening_hits_road(roads, corridors, *segment, points,
            old ? old->total_width : road_corridor_type(segment->profile).total_width,
            target->total_width, terrain)) {
        plan.preview.reason = "RoadOccupied";
        return plan;
    }
    const auto old_price = old ? old->construction_rules.capital_cost_per_reference_length : 20.0;
    const auto new_price = target->construction_rules.capital_cost_per_reference_length;
    // Charge new capacity plus resurfacing; downsizing never mints cash.
    plan.cost = corridor::road_construction_cost(plan.preview.distance,
        std::max(0.0, new_price - old_price) + 0.20 * new_price);
    plan.preview.valid = plan.preview.distance > 0.0;
    plan.preview.reason = plan.preview.valid ? "UpgradeReady" : "InvalidUpgradeTarget";
    return plan;
}

inline bool apply_road_upgrade(RoadNetworkSource& roads,
    corridor::CorridorRuntimeState& corridors, const RoadUpgradePlan& plan,
    std::string* error = nullptr) {
    const auto fail = [error](const std::string& reason) {
        if (error) *error = reason;
        return false;
    };
    if (!plan.preview.valid || !roads.find_segment(plan.segment))
        return fail(plan.preview.reason);
    const auto* previous = corridors.find_reference(plan.segment);
    const auto source_corridor = previous ?
        std::optional<corridor::CorridorAssetReference>(previous->corridor) : std::nullopt;
    if (roads.topology_version() != plan.topology_version ||
        roads.cost_capacity_version() != plan.cost_capacity_version || source_corridor != plan.source_corridor)
        return fail("UpgradeTargetChanged");
    // Retain the previous bindings before changing source attributes. Register
    // the selected built-in as well: a small city's runtime registry can hold
    // only its local street, not an arterial that has never been placed yet.
    const auto saved = corridors.capture(roads);
    RoadSourceEditTransaction transaction(roads);
    const auto& request = plan.preview.request;
    if (error) error->clear();
    const auto bind_target = [&]() {
        if (corridors.find_definition(plan.target))
            return corridors.bind_segment(roads, plan.segment, plan.target, error);
        if (const auto* builtin = corridor::built_in_corridor_registry().find_definition(
                plan.target.asset_id, plan.target.revision))
            return corridors.bind_segment(roads, plan.segment, *builtin, error);
        return fail("InvalidUpgradeTarget");
    };
    if (!roads.update_segment_profile(plan.segment, request.profile) ||
        !roads.update_segment_capacity(plan.segment, request.capacity) ||
        !roads.update_segment_free_flow_cost(plan.segment, request.free_flow_cost) ||
        !roads.update_segment_directionality(plan.segment, request.directionality) ||
        !bind_target()) {
        const std::string failure = error && !error->empty() ? *error : "InvalidUpgradeTarget";
        transaction.rollback();
        (void)corridors.restore(saved, roads);
        return fail(failure);
    }
    transaction.commit();
    return true;
}

} // namespace metroplex::transport

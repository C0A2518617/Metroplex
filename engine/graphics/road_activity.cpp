#include "engine/graphics/road_activity.h"

#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/road_geometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace metroplex::graphics {
namespace {

constexpr double surface_offset = 0.095;
constexpr std::size_t maximum_supported_route_legs = 16U;

std::uint64_t splitmix64(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

double smooth_unit(double value) noexcept {
    value = std::clamp(value, 0.0, 1.0);
    return value * value * (3.0 - 2.0 * value);
}

double inverse_smooth_range(double value, double start, double end) noexcept {
    if (!std::isfinite(value)) return 0.0;
    if (end <= start) return value <= start ? 1.0 : 0.0;
    return 1.0 - smooth_unit((value - start) / (end - start));
}

double smooth_range(double value, double start, double end) noexcept {
    if (!std::isfinite(value)) return 0.0;
    if (end <= start) return value >= end ? 1.0 : 0.0;
    return smooth_unit((value - start) / (end - start));
}

void append_prism(RoadRenderMesh& mesh, double x, double z, double y,
    double heading, double length, double width, double height,
    const std::array<float, 4>& color, std::uint8_t visual_code,
    std::uint32_t lighting_profile = 0U, std::uint32_t lighting_metadata = 0U,
    float road_lateral = 0.0F, float road_distance = 0.0F) {
    const auto cosine = std::cos(heading);
    const auto sine = std::sin(heading);
    const auto half_length = length * 0.5;
    const auto half_width = width * 0.5;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (std::uint32_t upper = 0U; upper < 2U; ++upper) {
        for (std::uint32_t corner = 0U; corner < 4U; ++corner) {
            const auto local_x = (corner == 0U || corner == 3U) ? -half_length : half_length;
            const auto local_z = corner < 2U ? -half_width : half_width;
            RoadRenderVertex vertex{};
            vertex.position[0] = static_cast<float>(x + local_x * cosine - local_z * sine);
            vertex.position[1] = static_cast<float>(y + static_cast<double>(upper) * height);
            vertex.position[2] = static_cast<float>(z + local_x * sine + local_z * cosine);
            std::copy(color.begin(), color.end(), vertex.color);
            // Road activity shares the basic pipeline with roads. Keep
            // road_profile zero so vehicle paint is not replaced by asphalt;
            // the compact profile code in road_flags is consumed only by the
            // actor street-light branch in basic.hlsl.
            vertex.road_flags = lighting_profile;
            vertex.asset_material = lighting_metadata;
            vertex.road_coordinates[0] = road_lateral;
            vertex.road_coordinates[1] = road_distance;
            mesh.vertices.push_back(vertex);
            mesh.structural_values.push_back(visual_code);
        }
    }
    constexpr std::uint32_t faces[]{0,1,2,0,2,3,4,6,5,4,7,6,0,4,5,0,5,1,
        1,5,6,1,6,2,2,6,7,2,7,3,3,7,4,3,4,0};
    for (const auto index : faces) mesh.indices.push_back(base + index);
}

struct PathSample {
    transport::RoadGeometryPoint point{};
    transport::RoadGeometryPoint tangent{1.0, 0.0};
    double normalized_distance = 0.0;
};

bool sample_path(std::span<const transport::RoadGeometryPoint> points,
    std::span<const double> cumulative, double distance, PathSample& output) noexcept {
    if (points.size() < 2U || cumulative.size() != points.size() || cumulative.back() <= 0.0)
        return false;
    distance = std::clamp(distance, 0.0, cumulative.back());
    auto upper = std::lower_bound(cumulative.begin(), cumulative.end(), distance);
    std::size_t right = upper == cumulative.end() ? points.size() - 1U :
        static_cast<std::size_t>(upper - cumulative.begin());
    if (right == 0U) right = 1U;
    const auto left = right - 1U;
    const auto span = cumulative[right] - cumulative[left];
    const auto t = span <= 1.0e-9 ? 0.0 : (distance - cumulative[left]) / span;
    output.point = {points[left].x + (points[right].x - points[left].x) * t,
        points[left].y + (points[right].y - points[left].y) * t};
    output.tangent = {points[right].x - points[left].x, points[right].y - points[left].y};
    const auto tangent_length = std::hypot(output.tangent.x, output.tangent.y);
    if (tangent_length <= 1.0e-9) return false;
    output.tangent.x /= tangent_length;
    output.tangent.y /= tangent_length;
    output.normalized_distance = distance / cumulative.back();
    return true;
}

std::vector<double> cumulative_lengths(
    std::span<const transport::RoadGeometryPoint> points) {
    std::vector<double> result(points.size(), 0.0);
    for (std::size_t index = 1U; index < points.size(); ++index) {
        result[index] = result[index - 1U] + std::hypot(
            points[index].x - points[index - 1U].x,
            points[index].y - points[index - 1U].y);
    }
    return result;
}

double visual_elevation(const transport::RoadSourceSegment& segment,
    const PathSample& sample, const terrain::TerrainHeightfield* terrain) noexcept {
    if (segment.elevation_mode == transport::RoadElevationMode::FollowTerrain) {
        return (terrain == nullptr ? 0.0 : terrain->sample_render_height(
            sample.point.x, sample.point.y)) + surface_offset;
    }
    const auto t = segment.linear_vertical_profile ? sample.normalized_distance :
        transport::road_vertical_profile_blend(sample.normalized_distance);
    return segment.fixed_elevation +
        (segment.fixed_elevation_end - segment.fixed_elevation) * t + surface_offset;
}

bool valid_bounds(const RoadRenderBounds* bounds) noexcept {
    return bounds != nullptr && bounds->minimum_x <= bounds->maximum_x &&
        bounds->minimum_y <= bounds->maximum_y;
}

bool within_bounds(const transport::RoadGeometryPoint& point,
    const RoadRenderBounds* bounds) noexcept {
    return !valid_bounds(bounds) ||
        (point.x >= bounds->minimum_x && point.x <= bounds->maximum_x &&
            point.y >= bounds->minimum_y && point.y <= bounds->maximum_y);
}

double boundary_alpha(const transport::RoadGeometryPoint& point,
    const RoadRenderBounds* bounds, double fade_distance) noexcept {
    if (!valid_bounds(bounds) || fade_distance <= 0.0) return 1.0;
    const auto edge_distance = std::min({point.x - bounds->minimum_x,
        bounds->maximum_x - point.x, point.y - bounds->minimum_y,
        bounds->maximum_y - point.y});
    return smooth_unit(edge_distance / fade_distance);
}

double profile_width(transport::RoadProfile profile) noexcept {
    switch (profile) {
    case transport::RoadProfile::HighCapacity: return 18.0;
    case transport::RoadProfile::Arterial: return 13.0;
    case transport::RoadProfile::Collector: return 10.0;
    case transport::RoadProfile::Local: return 7.0;
    }
    return 7.0;
}

struct RouteLeg {
    transport::RoadSegmentId segment = 0U;
    bool reverse = false;
    double length = 0.0;
};

struct AnalyticalRoute {
    std::array<RouteLeg, maximum_supported_route_legs> legs{};
    std::size_t count = 0U;
    double length = 0.0;
    bool closed = false;
};

bool append_route_leg(AnalyticalRoute& route, const transport::RoadNetworkSource& source,
    const transport::RoadSourceSegment& segment, bool reverse) {
    const auto* from = source.find_node(segment.from_node);
    const auto* to = source.find_node(segment.to_node);
    if (from == nullptr || to == nullptr || route.count >= route.legs.size()) return false;
    const auto points = transport::segment_centerline(segment, from->position, to->position);
    const auto cumulative = cumulative_lengths(points);
    if (cumulative.empty() || cumulative.back() < 0.5) return false;
    route.legs[route.count++] = {segment.id, reverse, cumulative.back()};
    route.length += cumulative.back();
    return true;
}

AnalyticalRoute build_route(const transport::RoadNetworkSource& source,
    const transport::RoadSourceSegment& origin, bool reverse, std::uint64_t stable_id,
    std::size_t maximum_legs) {
    AnalyticalRoute route{};
    maximum_legs = std::clamp(maximum_legs, std::size_t{2U}, maximum_supported_route_legs);
    if (reverse && origin.directionality != transport::RoadDirectionality::TwoWay) reverse = false;
    if (!append_route_leg(route, source, origin, reverse)) return route;
    const auto start_node = reverse ? origin.to_node : origin.from_node;
    auto current_node = reverse ? origin.from_node : origin.to_node;
    auto previous_segment = origin.id;

    while (route.count < maximum_legs) {
        if (current_node == start_node && route.count > 1U) {
            route.closed = true;
            break;
        }
        const auto* node = source.find_node(current_node);
        if (node == nullptr) break;
        struct Continuation { const transport::RoadSourceSegment* segment = nullptr; bool reverse = false; };
        std::vector<Continuation> candidates;
        candidates.reserve(node->connected_segments.size());
        for (const auto id : node->connected_segments) {
            if (id == previous_segment) continue;
            const auto* segment = source.find_segment(id);
            if (segment == nullptr) continue;
            if (segment->from_node == current_node) candidates.push_back({segment, false});
            else if (segment->to_node == current_node &&
                segment->directionality == transport::RoadDirectionality::TwoWay)
                candidates.push_back({segment, true});
        }
        std::sort(candidates.begin(), candidates.end(), [](const auto& left, const auto& right) {
            return left.segment->id != right.segment->id ?
                left.segment->id < right.segment->id : left.reverse < right.reverse;
        });
        if (candidates.empty()) {
            // A two-way cul-de-sac has a physical U-turn rather than an actor
            // vanishing at the node. One-way dead ends retain endpoint fading.
            const auto* previous = source.find_segment(previous_segment);
            if (previous == nullptr ||
                previous->directionality != transport::RoadDirectionality::TwoWay) break;
            const bool turn_reverse = previous->to_node == current_node;
            if (!append_route_leg(route, source, *previous, turn_reverse)) break;
            current_node = turn_reverse ? previous->from_node : previous->to_node;
            continue;
        }
        const auto choice = static_cast<std::size_t>(splitmix64(stable_id ^
            (static_cast<std::uint64_t>(route.count) * 0xD6E8FEB86659FD93ULL) ^ current_node) %
            candidates.size());
        const auto selected = candidates[choice];
        if (!append_route_leg(route, source, *selected.segment, selected.reverse)) break;
        previous_segment = selected.segment->id;
        current_node = selected.reverse ? selected.segment->from_node : selected.segment->to_node;
    }
    if (current_node == start_node && route.count > 1U) route.closed = true;
    return route;
}

struct RoutePose {
    PathSample sample{};
    const transport::RoadSourceSegment* segment = nullptr;
    bool reverse = false;
    bool turning = false;
    double endpoint_alpha = 1.0;
    double segment_distance = 0.0;
    double segment_length = 0.0;
};

bool sample_route_leg(const transport::RoadNetworkSource& source, const RouteLeg& leg,
    double travel_distance, RoutePose& output) {
    output.segment = source.find_segment(leg.segment);
    if (output.segment == nullptr) return false;
    const auto* from = source.find_node(output.segment->from_node);
    const auto* to = source.find_node(output.segment->to_node);
    if (from == nullptr || to == nullptr) return false;
    const auto points = transport::segment_centerline(*output.segment,
        from->position, to->position);
    const auto cumulative = cumulative_lengths(points);
    const auto local_distance = leg.reverse ? leg.length - travel_distance : travel_distance;
    if (!sample_path(points, cumulative, local_distance, output.sample)) return false;
    output.reverse = leg.reverse;
    output.turning = false;
    output.segment_distance = local_distance;
    output.segment_length = leg.length;
    if (leg.reverse) {
        output.sample.tangent.x = -output.sample.tangent.x;
        output.sample.tangent.y = -output.sample.tangent.y;
    }
    return true;
}

bool sample_turn_connector(const transport::RoadNetworkSource& source,
    const RouteLeg& incoming, const RouteLeg& outgoing, double radius,
    double progress, RoutePose& output) {
    RoutePose start{};
    RoutePose finish{};
    if (!sample_route_leg(source, incoming, incoming.length - radius, start) ||
        !sample_route_leg(source, outgoing, radius, finish)) return false;

    const auto incoming_node = incoming.reverse ? start.segment->from_node :
        start.segment->to_node;
    const auto outgoing_node = outgoing.reverse ? finish.segment->to_node :
        finish.segment->from_node;
    const auto* node = source.find_node(incoming_node);
    if (node == nullptr || incoming_node != outgoing_node) return false;

    progress = std::clamp(progress, 0.0, 1.0);
    const auto inverse = 1.0 - progress;
    const auto control = node->position;
    const transport::RoadGeometryPoint curve_point{
        inverse * inverse * start.sample.point.x +
            2.0 * inverse * progress * control.x +
            progress * progress * finish.sample.point.x,
        inverse * inverse * start.sample.point.y +
            2.0 * inverse * progress * control.y +
            progress * progress * finish.sample.point.y};
    transport::RoadGeometryPoint curve_tangent{
        2.0 * inverse * (control.x - start.sample.point.x) +
            2.0 * progress * (finish.sample.point.x - control.x),
        2.0 * inverse * (control.y - start.sample.point.y) +
            2.0 * progress * (finish.sample.point.y - control.y)};
    const auto tangent_length = std::hypot(curve_tangent.x, curve_tangent.y);
    if (tangent_length <= 1.0e-9) return false;
    curve_tangent.x /= tangent_length;
    curve_tangent.y /= tangent_length;

    output = progress < 0.5 ? start : finish;
    output.sample.point = curve_point;
    output.sample.tangent = curve_tangent;
    output.turning = std::abs(start.sample.tangent.x * finish.sample.tangent.y -
        start.sample.tangent.y * finish.sample.tangent.x) > 0.025;
    return true;
}

bool sample_route(const transport::RoadNetworkSource& source, const AnalyticalRoute& route,
    double distance, RoutePose& output) {
    if (route.count == 0U || route.length <= 0.0) return false;
    distance = std::fmod(std::max(0.0, distance), route.length);
    if (!route.closed) {
        constexpr double endpoint_fade_m = 9.0;
        output.endpoint_alpha = smooth_unit(std::min(distance, route.length - distance) /
            endpoint_fade_m);
    }
    for (std::size_t index = 0U; index < route.count; ++index) {
        const auto& leg = route.legs[index];
        if (distance > leg.length && index + 1U < route.count) {
            distance -= leg.length;
            continue;
        }
        if (!sample_route_leg(source, leg, distance, output)) return false;

        // Segment centre-lines meet at one mathematical point. Rendering a
        // four-metre car on those raw samples makes its full body rotate in a
        // single frame and leaves it sideways across a zebra crossing. Replace
        // a bounded portion of adjacent legs with a quadratic lane connector.
        // Route time and aggregate traffic remain untouched.
        const bool has_previous = index > 0U || route.closed;
        const bool has_next = index + 1U < route.count || route.closed;
        auto connector_radius = [&](const RouteLeg& first, const RouteLeg& second) {
            const auto* first_segment = source.find_segment(first.segment);
            const auto* second_segment = source.find_segment(second.segment);
            if (first_segment == nullptr || second_segment == nullptr) return 0.0;
            const auto road_scale = std::max(profile_width(first_segment->profile),
                profile_width(second_segment->profile));
            return std::min({std::clamp(road_scale * 0.42, 4.0, 9.0),
                first.length * 0.24, second.length * 0.24});
        };
        if (has_previous && distance < leg.length) {
            const auto previous_index = index == 0U ? route.count - 1U : index - 1U;
            const auto& previous = route.legs[previous_index];
            const auto radius = connector_radius(previous, leg);
            if (radius > 0.5 && distance < radius &&
                sample_turn_connector(source, previous, leg, radius,
                    (radius + distance) / (radius * 2.0), output)) return true;
        }
        if (has_next) {
            const auto next_index = index + 1U == route.count ? 0U : index + 1U;
            const auto& next = route.legs[next_index];
            const auto radius = connector_radius(leg, next);
            if (radius > 0.5 && distance > leg.length - radius &&
                sample_turn_connector(source, leg, next, radius,
                    (distance - (leg.length - radius)) / (radius * 2.0), output)) return true;
        }
        return true;
    }
    return false;
}

struct ActorCandidate {
    std::uint64_t stable_id = 0U;
    std::uint64_t priority = 0U;
    transport::RoadSegmentId origin_segment = 0U;
    RoutePose pose{};
    double alpha = 1.0;
    bool pedestrian = false;
    bool freight = false;
    // Presentation-only vehicle family.  Keeping this on the analytical
    // candidate means silhouettes vary deterministically without changing
    // transport state or adding per-vehicle simulation data.
    std::uint8_t vehicle_style = 0U;
    std::array<float, 4> color{};
};

enum class VehicleVisualStyle : std::uint8_t {
    Kei = 0U,
    Sedan,
    Hatchback,
    Wagon,
    Van,
    Truck,
};

struct VehicleDimensions {
    double length = 4.2;
    double width = 1.78;
    double body_height = 0.62;
    double cabin_length = 2.22;
    double cabin_height = 0.55;
};

VehicleVisualStyle vehicle_style(const ActorCandidate& actor) noexcept {
    const auto max_style = actor.freight ? VehicleVisualStyle::Truck :
        VehicleVisualStyle::Wagon;
    return static_cast<VehicleVisualStyle>(std::min<std::uint8_t>(
        actor.vehicle_style, static_cast<std::uint8_t>(max_style)));
}

VehicleDimensions vehicle_dimensions(const ActorCandidate& actor) noexcept {
    switch (vehicle_style(actor)) {
    case VehicleVisualStyle::Kei: return {3.15, 1.48, 0.50, 1.72, 0.58};
    case VehicleVisualStyle::Hatchback: return {3.95, 1.72, 0.58, 2.08, 0.62};
    case VehicleVisualStyle::Wagon: return {4.55, 1.80, 0.60, 2.70, 0.58};
    case VehicleVisualStyle::Van: return {5.05, 1.90, 0.62, 3.10, 0.98};
    case VehicleVisualStyle::Truck: return {6.20, 2.25, 0.62, 1.85, 1.50};
    case VehicleVisualStyle::Sedan:
    default: return {4.20, 1.78, 0.62, 2.22, 0.55};
    }
}

std::uint32_t road_lighting_metadata(const ActorCandidate& actor) noexcept {
    if (actor.pose.segment == nullptr || actor.pose.segment_length <= 4.0) return 0U;
    const auto encode_half_metres = [](double distance) noexcept {
        return static_cast<std::uint32_t>(std::clamp(
            std::llround(distance * 2.0), 0LL, 0x7fffLL));
    };
    return 0x80000000U |
        ((static_cast<std::uint32_t>(actor.pose.segment->id) & 1U) << 30U) |
        (encode_half_metres(actor.pose.segment_length - 1.0) << 15U) |
        encode_half_metres(1.0);
}

struct VehicleFootprint {
    double x = 0.0;
    double z = 0.0;
    double elevation = 0.0;
    double axis_x = 1.0;
    double axis_z = 0.0;
    double half_length = 0.0;
    double half_width = 0.0;
};

VehicleFootprint vehicle_footprint(const ActorCandidate& actor,
    const terrain::TerrainHeightfield* terrain, bool padded) noexcept {
    const auto& sample = actor.pose.sample;
    const auto& segment = *actor.pose.segment;
    const auto road_half_width = profile_width(segment.profile) * 0.5;
    const auto lane_offset = std::min(road_half_width * 0.36, 3.25);
    // Right-hand traffic is always to the right of the actor's direction.
    // The former reverse-specific sign put both directions on the same
    // physical lane and was the largest source of apparent interpenetration.
    const auto lateral = -lane_offset;
    const auto normal_x = -sample.tangent.y;
    const auto normal_z = sample.tangent.x;
    const auto dimensions = vehicle_dimensions(actor);
    return {sample.point.x + normal_x * lateral,
        sample.point.y + normal_z * lateral,
        visual_elevation(segment, sample, terrain),
        sample.tangent.x, sample.tangent.y,
        dimensions.length * 0.5 + (padded ? 1.15 : 0.0),
        dimensions.width * 0.5 + (padded ? 0.12 : 0.0)};
}

bool overlaps(const VehicleFootprint& left, const VehicleFootprint& right) noexcept {
    // Roads that cross on separate decks may overlap in XZ without sharing
    // road space.
    if (std::abs(left.elevation - right.elevation) > 2.8) return false;
    const auto dx = right.x - left.x;
    const auto dz = right.z - left.z;
    const auto left_normal_x = -left.axis_z;
    const auto left_normal_z = left.axis_x;
    const auto right_normal_x = -right.axis_z;
    const auto right_normal_z = right.axis_x;
    const auto separated = [&](double axis_x, double axis_z) noexcept {
        const auto centre_distance = std::abs(dx * axis_x + dz * axis_z);
        const auto left_radius = left.half_length *
            std::abs(left.axis_x * axis_x + left.axis_z * axis_z) +
            left.half_width * std::abs(left_normal_x * axis_x + left_normal_z * axis_z);
        const auto right_radius = right.half_length *
            std::abs(right.axis_x * axis_x + right.axis_z * axis_z) +
            right.half_width * std::abs(right_normal_x * axis_x + right_normal_z * axis_z);
        return centre_distance >= left_radius + right_radius;
    };
    return !separated(left.axis_x, left.axis_z) &&
        !separated(left_normal_x, left_normal_z) &&
        !separated(right.axis_x, right.axis_z) &&
        !separated(right_normal_x, right_normal_z);
}

void append_actor(RoadRenderMesh& mesh, const ActorCandidate& actor,
    const terrain::TerrainHeightfield* terrain) {
    const auto& sample = actor.pose.sample;
    const auto& segment = *actor.pose.segment;
    const auto road_half_width = profile_width(segment.profile) * 0.5;
    const auto lane_offset = std::min(road_half_width * 0.36, 3.25);
    auto color = actor.color;
    color[3] = static_cast<float>(std::clamp(actor.alpha, 0.0, 1.0));
    if (actor.pedestrian) {
        const auto pedestrian_offset = std::max(road_half_width - 0.95, lane_offset + 1.5);
        const auto side = ((actor.stable_id >> 7U) & 1U) == 0U ? -1.0 : 1.0;
        const auto x = sample.point.x - sample.tangent.y * pedestrian_offset * side;
        const auto z = sample.point.y + sample.tangent.x * pedestrian_offset * side;
        const auto elevation = visual_elevation(segment, sample, terrain) + 0.14;
        const auto heading = std::atan2(sample.tangent.y, sample.tangent.x);
        const auto normal_x = -sample.tangent.y;
        const auto normal_z = sample.tangent.x;
        const auto original_side = actor.pose.reverse ? -side : side;
        const auto road_lateral = static_cast<float>(std::clamp(
            original_side * pedestrian_offset / road_half_width, -1.25, 1.25));
        const auto lighting_profile = road_visual_profile_code(segment.profile);
        const auto lighting_metadata = road_lighting_metadata(actor);
        const auto append_person_part = [&](double longitudinal, double lateral,
            double base_y, double length, double width, double height,
            const std::array<float, 4>& part_color) {
            append_prism(mesh,
                x + sample.tangent.x * longitudinal + normal_x * lateral,
                z + sample.tangent.y * longitudinal + normal_z * lateral,
                base_y, heading, length, width, height, part_color,
                road_activity_actor_visual_code, lighting_profile, lighting_metadata,
                road_lateral, static_cast<float>(actor.pose.segment_distance));
        };
        // A readable human silhouette costs only four small boxes and avoids
        // the old metre-and-a-half coloured bollard: separate legs, torso,
        // head and a darker lower garment remain identifiable from above.
        const std::array<float, 4> trousers{0.12F, 0.15F, 0.19F, color[3]};
        append_person_part(0.0, -0.075, elevation, 0.18, 0.115, 0.70, trousers);
        append_person_part(0.0, 0.075, elevation, 0.18, 0.115, 0.70, trousers);
        append_person_part(0.0, 0.0, elevation + 0.66, 0.30, 0.28, 0.68, color);
        std::array<float, 4> head{0.72F, 0.55F, 0.42F, color[3]};
        append_person_part(0.0, 0.0, elevation + 1.34, 0.26, 0.25, 0.27, head);
        return;
    }

    const auto normal_x = -sample.tangent.y;
    const auto normal_z = sample.tangent.x;
    const auto lateral = -lane_offset;
    const auto x = sample.point.x + normal_x * lateral;
    const auto z = sample.point.y + normal_z * lateral;
    const auto heading = std::atan2(sample.tangent.y, sample.tangent.x);
    const auto elevation = visual_elevation(segment, sample, terrain);
    const auto style = vehicle_style(actor);
    const auto dimensions = vehicle_dimensions(actor);
    const auto vehicle_length = dimensions.length;
    const auto vehicle_width = dimensions.width;
    const auto lighting_profile = road_visual_profile_code(segment.profile);
    const auto lighting_metadata = road_lighting_metadata(actor);
    const auto road_lateral = static_cast<float>((actor.pose.reverse ?
        lane_offset : -lane_offset) / road_half_width);
    const auto append_vehicle_part = [&](double longitudinal, double side,
        double base_y, double length, double width, double height,
        const std::array<float, 4>& part_color) {
        append_prism(mesh,
            x + sample.tangent.x * longitudinal + normal_x * side,
            z + sample.tangent.y * longitudinal + normal_z * side,
            base_y, heading, length, width, height, part_color,
            road_activity_actor_visual_code, lighting_profile, lighting_metadata,
            road_lateral, static_cast<float>(actor.pose.segment_distance));
    };
    const std::array<float, 4> tyre{0.035F, 0.042F, 0.046F, color[3]};
    const std::array<float, 4> glass{0.035F, 0.105F, 0.145F, color[3]};
    const std::array<float, 4> bumper{0.22F, 0.24F, 0.25F, color[3]};
    auto roof = color;
    roof[0] *= 0.76F; roof[1] *= 0.80F; roof[2] *= 0.86F;
    if (style == VehicleVisualStyle::Truck) {
        auto cargo = color;
        cargo[0] = std::clamp(cargo[0] * 0.72F + 0.19F, 0.0F, 1.0F);
        cargo[1] = std::clamp(cargo[1] * 0.72F + 0.19F, 0.0F, 1.0F);
        cargo[2] = std::clamp(cargo[2] * 0.72F + 0.19F, 0.0F, 1.0F);
        append_vehicle_part(0.0, 0.0, elevation + 0.24, vehicle_length,
            vehicle_width * 0.90, 0.38, bumper);
        append_vehicle_part(-1.15, 0.0, elevation + 0.56, 3.75,
            vehicle_width, 1.72, cargo);
        append_vehicle_part(1.95, 0.0, elevation + 0.54, 1.85,
            vehicle_width * 0.94, 1.50, color);
        append_vehicle_part(2.89, 0.0, elevation + 1.02, 0.055,
            vehicle_width * 0.74, 0.62, glass);
        for (const auto axle : {-2.05, 1.82}) {
            for (const auto wheel_side : {-1.0, 1.0})
                append_vehicle_part(axle, wheel_side * vehicle_width * 0.49,
                    elevation + 0.10, 0.68, 0.20, 0.52, tyre);
        }
    } else if (style == VehicleVisualStyle::Van) {
        // Japanese delivery vans have a tall, nearly vertical cabin and a
        // short bonnet.  The offset dark glazing makes this distinct from a
        // sedan even at the small scale used by the representative pass.
        append_vehicle_part(-0.05, 0.0, elevation + 0.25, vehicle_length,
            vehicle_width, 0.72, color);
        append_vehicle_part(0.28, 0.0, elevation + 0.93, dimensions.cabin_length,
            vehicle_width * 0.82, dimensions.cabin_height, roof);
        append_vehicle_part(1.91, 0.0, elevation + 1.16, 0.055,
            vehicle_width * 0.68, 0.42, glass);
        append_vehicle_part(-1.57, 0.0, elevation + 1.16, 0.055,
            vehicle_width * 0.60, 0.38, glass);
        for (const auto axle : {-1.62, 1.62}) {
            for (const auto wheel_side : {-1.0, 1.0})
                append_vehicle_part(axle, wheel_side * vehicle_width * 0.49,
                    elevation + 0.08, 0.62, 0.18, 0.48, tyre);
        }
    } else {
        const auto body_height = dimensions.body_height;
        const auto cabin_center = style == VehicleVisualStyle::Hatchback ? -0.10 :
            style == VehicleVisualStyle::Kei ? -0.08 :
            style == VehicleVisualStyle::Wagon ? -0.14 : -0.16;
        const auto cabin_height = dimensions.cabin_height;
        append_vehicle_part(0.0, 0.0, elevation + 0.26, vehicle_length,
            vehicle_width, body_height, color);
        append_vehicle_part(cabin_center, 0.0, elevation + 0.26 + body_height,
            dimensions.cabin_length, vehicle_width *
                (style == VehicleVisualStyle::Kei ? 0.80 : 0.84), cabin_height, roof);
        // Explicit glazing makes front/back and cabin volume legible instead
        // of reading as two paint-coloured cuboids stacked together.
        const auto window_y = elevation + 0.26 + body_height + cabin_height * 0.18;
        append_vehicle_part(vehicle_length * 0.43, 0.0, window_y, 0.055,
            vehicle_width * 0.67, cabin_height * 0.58, glass);
        append_vehicle_part(-vehicle_length * 0.43, 0.0, window_y, 0.055,
            vehicle_width * 0.67, cabin_height * 0.58, glass);
        for (const auto window_side : {-1.0, 1.0})
            append_vehicle_part(cabin_center, window_side * vehicle_width * 0.425,
                window_y, dimensions.cabin_length * 0.68, 0.045,
                cabin_height * 0.58, glass);
        const auto axle = vehicle_length * 0.30;
        for (const auto axle_position : {-axle, axle}) {
            for (const auto wheel_side : {-1.0, 1.0})
                append_vehicle_part(axle_position, wheel_side * vehicle_width * 0.49,
                    elevation + 0.09, 0.58, 0.18, 0.46, tyre);
        }
        append_vehicle_part(vehicle_length * 0.5 - 0.06, 0.0,
            elevation + 0.28, 0.10, vehicle_width * 0.88, 0.18, bumper);
    }
    // Lamps are tiny emissive geometry rather than point lights. They remain
    // cheap, survive the close-to-flow cross-fade, and make direction readable
    // at night without introducing hundreds of shadow-casting lights.
    const auto lamp_y = elevation + (actor.freight ? 0.82 : 0.48);
    const auto lamp_lateral = vehicle_width * 0.28;
    for (const auto side : {-1.0, 1.0}) {
        const auto lamp_x_offset = normal_x * lamp_lateral * side;
        const auto lamp_z_offset = normal_z * lamp_lateral * side;
        const auto front_x = x + sample.tangent.x * vehicle_length * 0.49 + lamp_x_offset;
        const auto front_z = z + sample.tangent.y * vehicle_length * 0.49 + lamp_z_offset;
        const auto rear_x = x - sample.tangent.x * vehicle_length * 0.49 + lamp_x_offset;
        const auto rear_z = z - sample.tangent.y * vehicle_length * 0.49 + lamp_z_offset;
        const std::array<float, 4> headlamp{1.00F, 0.91F, 0.66F, color[3]};
        const std::array<float, 4> tail_lamp{0.95F, 0.05F, 0.025F, color[3]};
        append_prism(mesh, front_x, front_z, lamp_y, heading,
            0.12, 0.20, 0.13, headlamp, road_activity_lamp_visual_code);
        append_prism(mesh, rear_x, rear_z, lamp_y, heading,
            0.12, 0.20, 0.13, tail_lamp, road_activity_lamp_visual_code);
    }
}

bool append_flow_ribbon(RoadRenderMesh& mesh, const transport::RoadNetworkSource& source,
    const transport::RoadSourceSegment& segment, double alpha, double intensity,
    const terrain::TerrainHeightfield* terrain, const RoadRenderBounds* bounds,
    double fade_distance) {
    const auto* from = source.find_node(segment.from_node);
    const auto* to = source.find_node(segment.to_node);
    if (from == nullptr || to == nullptr) return false;
    const auto points = transport::segment_centerline(segment, from->position, to->position);
    const auto cumulative = cumulative_lengths(points);
    if (points.size() < 2U || cumulative.back() < 2.0) return false;
    const auto width = 0.18 + intensity * 0.48;
    const std::array<float, 3> color{1.0F,
        static_cast<float>(0.64 + intensity * 0.16),
        static_cast<float>(0.30 + intensity * 0.16)};
    bool appended = false;
    for (std::size_t index = 1U; index < points.size(); ++index) {
        const auto dx = points[index].x - points[index - 1U].x;
        const auto dz = points[index].y - points[index - 1U].y;
        const auto length = std::hypot(dx, dz);
        if (length <= 1.0e-6) continue;
        const auto nx = -dz / length * width;
        const auto nz = dx / length * width;
        PathSample left_sample{points[index - 1U], {dx / length, dz / length},
            cumulative[index - 1U] / cumulative.back()};
        PathSample right_sample{points[index], {dx / length, dz / length},
            cumulative[index] / cumulative.back()};
        const auto left_alpha = alpha * boundary_alpha(points[index - 1U], bounds, fade_distance);
        const auto right_alpha = alpha * boundary_alpha(points[index], bounds, fade_distance);
        if (left_alpha < 0.01 && right_alpha < 0.01) continue;
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        const auto left_y = visual_elevation(segment, left_sample, terrain) + 0.025;
        const auto right_y = visual_elevation(segment, right_sample, terrain) + 0.025;
        const std::array<transport::RoadGeometryPoint, 4U> positions{{
            {points[index - 1U].x - nx, points[index - 1U].y - nz},
            {points[index - 1U].x + nx, points[index - 1U].y + nz},
            {points[index].x + nx, points[index].y + nz},
            {points[index].x - nx, points[index].y - nz}}};
        for (std::size_t vertex_index = 0U; vertex_index < positions.size(); ++vertex_index) {
            RoadRenderVertex vertex{};
            vertex.position[0] = static_cast<float>(positions[vertex_index].x);
            vertex.position[1] = static_cast<float>(vertex_index < 2U ? left_y : right_y);
            vertex.position[2] = static_cast<float>(positions[vertex_index].y);
            vertex.color[0] = color[0]; vertex.color[1] = color[1]; vertex.color[2] = color[2];
            vertex.color[3] = static_cast<float>(vertex_index < 2U ? left_alpha : right_alpha);
            vertex.road_coordinates[0] = vertex_index == 0U || vertex_index == 3U ? -1.0F : 1.0F;
            vertex.road_coordinates[1] = static_cast<float>(vertex_index < 2U ?
                cumulative[index - 1U] : cumulative[index]);
            mesh.vertices.push_back(vertex);
            mesh.structural_values.push_back(road_activity_flow_visual_code);
        }
        constexpr std::uint32_t indices[]{0U,1U,2U,0U,2U,3U};
        for (const auto value : indices) mesh.indices.push_back(base + value);
        appended = true;
    }
    return appended;
}

} // namespace

RoadActivityVisibility road_activity_visibility_for_camera(double world_height) noexcept {
    return {inverse_smooth_range(world_height, road_activity_individual_fade_start_height,
                road_activity_individual_fade_end_height),
        smooth_range(world_height, road_activity_flow_fade_start_height,
            road_activity_flow_fade_end_height)};
}

RoadRenderMesh build_representative_road_activity(
    const transport::RoadNetworkSource& source,
    std::span<const transport::RoadSegmentTrafficStats> statistics,
    double visual_time_seconds, const terrain::TerrainHeightfield* terrain,
    const RoadRenderBounds* render_bounds, RoadActivityConfig config,
    RoadActivityMetrics* output_metrics) {
    RoadRenderMesh mesh;
    RoadActivityMetrics metrics{};
    config.maximum_vehicles = std::min<std::size_t>(config.maximum_vehicles, 2048U);
    config.maximum_pedestrians = std::min<std::size_t>(config.maximum_pedestrians, 2048U);
    config.maximum_flow_ribbons = std::min<std::size_t>(config.maximum_flow_ribbons, 4096U);
    config.maximum_origin_segments = std::clamp<std::size_t>(
        config.maximum_origin_segments, 1U, 8192U);
    config.maximum_route_legs = std::clamp(config.maximum_route_legs,
        std::size_t{2U}, maximum_supported_route_legs);
    config.minimum_vehicles_per_origin = std::min<std::size_t>(
        config.minimum_vehicles_per_origin, 6U);
    config.minimum_pedestrians_per_origin = std::min<std::size_t>(
        config.minimum_pedestrians_per_origin, 3U);
    config.minimum_visible_flow = std::max(0.0, config.minimum_visible_flow);
    config.origin_query_margin = std::max(0.0, config.origin_query_margin);
    config.boundary_fade_distance = std::max(0.0, config.boundary_fade_distance);
    config.individual_visibility = std::clamp(config.individual_visibility, 0.0, 1.0);
    config.flow_visibility = std::clamp(config.flow_visibility, 0.0, 1.0);

    std::unordered_map<transport::RoadSegmentId, const transport::RoadSegmentTrafficStats*> by_segment;
    by_segment.reserve(statistics.size());
    for (const auto& value : statistics) by_segment[value.segment_id] = &value;

    std::vector<transport::RoadSegmentId> origin_ids;
    if (config.individual_visibility > 0.001) {
        if (valid_bounds(render_bounds)) {
            origin_ids = source.segments_in_bounds(
                {render_bounds->minimum_x - config.origin_query_margin,
                    render_bounds->minimum_y - config.origin_query_margin},
                {render_bounds->maximum_x + config.origin_query_margin,
                    render_bounds->maximum_y + config.origin_query_margin});
        } else {
            origin_ids.reserve(source.segments().size());
            for (const auto& segment : source.segments()) origin_ids.push_back(segment.id);
        }
        // A district can contain tens of thousands of roads. Select a stable,
        // ID-unbiased origin reservoir before building routes so the presentation
        // layer has a hard CPU bound as well as a vertex bound. This selection is
        // deterministic and independent of camera iteration order.
        std::erase_if(origin_ids, [&](transport::RoadSegmentId id) {
            const auto found = by_segment.find(id);
            return found == by_segment.end() ||
                found->second->combined_flow < config.minimum_visible_flow;
        });
        std::sort(origin_ids.begin(), origin_ids.end(), [](const auto left, const auto right) {
            const auto left_priority = splitmix64(left ^ 0x4F524947494E5345ULL);
            const auto right_priority = splitmix64(right ^ 0x4F524947494E5345ULL);
            return left_priority != right_priority ? left_priority < right_priority : left < right;
        });
        if (origin_ids.size() > config.maximum_origin_segments)
            origin_ids.resize(config.maximum_origin_segments);
    }

    // Japanese traffic is dominated by white, silver, grey, and black cars.
    // Equal-probability saturated paint made the inhabited fixture read like
    // a board game as soon as its warm-up activity became visible.
    constexpr std::array<std::array<float, 4>, 8U> vehicle_colors{{
        {0.82F,0.82F,0.78F,1.0F}, {0.70F,0.72F,0.72F,1.0F},
        {0.52F,0.55F,0.56F,1.0F}, {0.11F,0.12F,0.13F,1.0F},
        {0.18F,0.20F,0.22F,1.0F}, {0.62F,0.64F,0.63F,1.0F},
        {0.48F,0.12F,0.10F,1.0F}, {0.08F,0.20F,0.34F,1.0F}}};
    constexpr std::array<std::array<float, 4>, 6U> pedestrian_colors{{
        {0.48F,0.22F,0.20F,1.0F}, {0.16F,0.31F,0.48F,1.0F},
        {0.62F,0.48F,0.22F,1.0F}, {0.20F,0.39F,0.30F,1.0F},
        {0.39F,0.27F,0.46F,1.0F}, {0.62F,0.64F,0.61F,1.0F}}};

    std::vector<ActorCandidate> vehicle_candidates;
    std::vector<ActorCandidate> pedestrian_candidates;
    if (config.individual_visibility > 0.001) {
        for (const auto segment_id : origin_ids) {
            const auto* segment = source.find_segment(segment_id);
            const auto found = by_segment.find(segment_id);
            ++metrics.considered_segments;
            if (segment == nullptr || found == by_segment.end()) continue;
            const auto& traffic = *found->second;
            const auto flow_score = std::log2(traffic.combined_flow + 1.0) * 0.72 +
                std::clamp(traffic.combined_vc, 0.0, 2.0) * 1.7;
            const auto vehicles = static_cast<std::size_t>(
                std::clamp(std::floor(flow_score),
                    static_cast<double>(config.minimum_vehicles_per_origin), 6.0));
            const auto pedestrians = segment->profile == transport::RoadProfile::HighCapacity ? 0U :
                static_cast<std::size_t>(std::clamp(std::floor(flow_score * 0.42),
                    static_cast<double>(config.minimum_pedestrians_per_origin), 3.0));
            const auto reverse_share = segment->directionality == transport::RoadDirectionality::TwoWay &&
                traffic.combined_flow > 1.0e-9 ?
                std::clamp(traffic.direction_b_flow / traffic.combined_flow, 0.0, 1.0) : 0.0;

            for (std::size_t index = 0U; index < vehicles; ++index) {
                const auto stable_id = splitmix64(segment_id ^ 0x56454849434C4500ULL ^
                    (static_cast<std::uint64_t>(index) * 0x9E3779B97F4A7C15ULL));
                const auto direction_sample = static_cast<double>((stable_id >> 16U) & 0xffffU) / 65535.0;
                const bool reverse = direction_sample < reverse_share;
                const auto route = build_route(source, *segment, reverse, stable_id,
                    config.maximum_route_legs);
                RoutePose pose{};
                const auto speed = 4.5 + 9.5 *
                    (1.0 - std::clamp(traffic.combined_vc, 0.0, 1.0));
                const auto phase = route.length *
                    (static_cast<double>(stable_id & 0xffffffU) / 16777215.0);
                if (!sample_route(source, route, visual_time_seconds * speed + phase, pose) ||
                    !within_bounds(pose.sample.point, render_bounds)) continue;
                const auto alpha = config.individual_visibility * pose.endpoint_alpha *
                    boundary_alpha(pose.sample.point, render_bounds,
                        config.boundary_fade_distance);
                if (alpha < 0.01) continue;
                const auto color_index = static_cast<std::size_t>(splitmix64(stable_id) %
                    vehicle_colors.size());
                const bool freight = ((splitmix64(stable_id ^ 0x46524549474854ULL) >> 8U) & 7U) == 0U;
                const auto style = freight ? static_cast<std::uint8_t>(
                    static_cast<std::uint8_t>(VehicleVisualStyle::Van) +
                    static_cast<std::uint8_t>(splitmix64(stable_id ^ 0x545255434BULL) & 1U)) :
                    static_cast<std::uint8_t>(splitmix64(stable_id ^ 0x4341525354594C45ULL) % 4U);
                vehicle_candidates.push_back({stable_id, splitmix64(stable_id ^ 0x5052494F52495459ULL),
                    segment_id, pose, alpha, false, freight, style, vehicle_colors[color_index]});
                if (route.count > 1U) ++metrics.multi_segment_trip_count;
            }

            for (std::size_t index = 0U; index < pedestrians; ++index) {
                const auto stable_id = splitmix64(segment_id ^ 0x5045444553545249ULL ^
                    (static_cast<std::uint64_t>(index) * 0xD6E8FEB86659FD93ULL));
                const auto route = build_route(source, *segment, false, stable_id,
                    std::min<std::size_t>(config.maximum_route_legs, 5U));
                RoutePose pose{};
                const auto walking_speed = 1.25 + static_cast<double>((stable_id >> 20U) & 7U) * 0.04;
                const auto phase = route.length *
                    (static_cast<double>(stable_id & 0xffffffU) / 16777215.0);
                if (!sample_route(source, route, visual_time_seconds * walking_speed + phase, pose) ||
                    !within_bounds(pose.sample.point, render_bounds)) continue;
                const auto alpha = config.individual_visibility * pose.endpoint_alpha *
                    boundary_alpha(pose.sample.point, render_bounds,
                        config.boundary_fade_distance);
                if (alpha < 0.01) continue;
                const auto color_index = static_cast<std::size_t>(splitmix64(stable_id) %
                    pedestrian_colors.size());
                pedestrian_candidates.push_back({stable_id,
                    splitmix64(stable_id ^ 0x5045445052494FULL), segment_id, pose, alpha,
                    true, false, 0U, pedestrian_colors[color_index]});
                if (route.count > 1U) ++metrics.multi_segment_trip_count;
            }
        }
    }

    metrics.candidate_vehicle_count = vehicle_candidates.size();
    metrics.candidate_pedestrian_count = pedestrian_candidates.size();
    const auto priority_order = [](const ActorCandidate& left, const ActorCandidate& right) {
        return left.priority != right.priority ? left.priority < right.priority :
            left.stable_id < right.stable_id;
    };
    std::sort(vehicle_candidates.begin(), vehicle_candidates.end(), priority_order);
    std::sort(pedestrian_candidates.begin(), pedestrian_candidates.end(), priority_order);
    std::vector<ActorCandidate> separated_vehicles;
    std::vector<VehicleFootprint> occupied_vehicle_space;
    separated_vehicles.reserve(std::min(config.maximum_vehicles,
        vehicle_candidates.size()));
    occupied_vehicle_space.reserve(separated_vehicles.capacity());
    for (const auto& candidate : vehicle_candidates) {
        const auto footprint = vehicle_footprint(candidate, terrain, true);
        const auto collision = std::any_of(occupied_vehicle_space.begin(),
            occupied_vehicle_space.end(), [&](const auto& occupied) {
                return overlaps(footprint, occupied);
            });
        if (collision) {
            ++metrics.collision_rejected_vehicle_count;
            continue;
        }
        separated_vehicles.push_back(candidate);
        occupied_vehicle_space.push_back(footprint);
        if (separated_vehicles.size() >= config.maximum_vehicles) break;
    }
    vehicle_candidates = std::move(separated_vehicles);
    if (pedestrian_candidates.size() > config.maximum_pedestrians)
        pedestrian_candidates.resize(config.maximum_pedestrians);
    std::unordered_set<transport::RoadSegmentId> represented;
    for (const auto& actor : vehicle_candidates) {
        append_actor(mesh, actor, terrain);
        represented.insert(actor.origin_segment);
        ++metrics.vehicle_count;
        if (actor.pose.turning) ++metrics.turning_vehicle_count;
    }
    for (const auto& actor : pedestrian_candidates) {
        append_actor(mesh, actor, terrain);
        represented.insert(actor.origin_segment);
        ++metrics.pedestrian_count;
    }

    if (config.flow_visibility > 0.001) {
        struct FlowCandidate {
            const transport::RoadSourceSegment* segment = nullptr;
            std::uint64_t priority = 0U;
            double intensity = 0.0;
        };
        std::vector<FlowCandidate> flows;
        std::vector<transport::RoadSegmentId> flow_ids;
        if (valid_bounds(render_bounds)) {
            flow_ids = source.segments_in_bounds(
                {render_bounds->minimum_x, render_bounds->minimum_y},
                {render_bounds->maximum_x, render_bounds->maximum_y});
        } else {
            for (const auto& segment : source.segments()) flow_ids.push_back(segment.id);
        }
        for (const auto id : flow_ids) {
            const auto* segment = source.find_segment(id);
            const auto found = by_segment.find(id);
            if (segment == nullptr || found == by_segment.end() ||
                found->second->combined_flow < config.minimum_visible_flow) continue;
            const auto intensity = std::clamp(std::log2(found->second->combined_flow + 1.0) / 9.0,
                0.08, 1.0);
            flows.push_back({segment, splitmix64(id ^ 0x464C4F575249424FULL), intensity});
        }
        std::sort(flows.begin(), flows.end(), [](const auto& left, const auto& right) {
            return left.priority < right.priority;
        });
        if (flows.size() > config.maximum_flow_ribbons) flows.resize(config.maximum_flow_ribbons);
        for (const auto& flow : flows) {
            const auto alpha = config.flow_visibility * (0.12 + flow.intensity * 0.42);
            if (append_flow_ribbon(mesh, source, *flow.segment, alpha, flow.intensity,
                    terrain, render_bounds, config.boundary_fade_distance)) {
                represented.insert(flow.segment->id);
                ++metrics.flow_ribbon_count;
            }
        }
    }

    metrics.represented_segments = represented.size();
    if (output_metrics != nullptr) *output_metrics = metrics;
    return mesh;
}

} // namespace metroplex::graphics

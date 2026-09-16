#include "engine/graphics/road_activity.h"
#include "engine/graphics/product_geometry.h"
#include "engine/graphics/pedestrian_geometry.h"

#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/road_geometry.h"
#include "engine/transport/road_corridor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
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
    float road_lateral = 0.0F, float road_distance = 0.0F,
    bool sculpted_vehicle = false) {
    const auto cosine = std::cos(heading);
    const auto sine = std::sin(heading);
    const auto half_length = length * 0.5;
    const auto half_width = width * 0.5;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const bool wheel = sculpted_vehicle && width < .3 && length > .35 && height > .3;
    const bool rounded_body = sculpted_vehicle && length > 1.0 && width > .6 && height > .3;
    if (wheel || rounded_body) {
        constexpr std::uint32_t sides = 16U;
        const std::uint32_t rings = wheel ? 2U : 4U;
        const auto emit = [&](double lx, double ly, double lz,
                              const std::array<float,4>& tint) {
            RoadRenderVertex v{};
            v.position[0]=static_cast<float>(x+lx*cosine-lz*sine);
            v.position[1]=static_cast<float>(y+ly);
            v.position[2]=static_cast<float>(z+lx*sine+lz*cosine);
            std::copy(tint.begin(),tint.end(),v.color);
            v.road_flags=lighting_profile;
            v.asset_material=lighting_metadata;
            v.road_coordinates[0]=road_lateral;
            v.road_coordinates[1]=road_distance;
            mesh.vertices.push_back(v);
            mesh.structural_values.push_back(visual_code);
        };
        for (std::uint32_t ring=0; ring<rings; ++ring) {
            for (std::uint32_t side=0; side<sides; ++side) {
                if (wheel) {
                    const double a=6.283185307179586*side/sides;
                    emit(std::cos(a)*height*.5,height*.5+std::sin(a)*height*.5,
                        ring==0 ? -half_width : half_width,color);
                } else {
                    const double vertical[]{0.0,.16,.78,1.0};
                    const double inset[]{.055,0.0,0.0,.10};
                    const double hx=half_length-inset[ring]*std::min(width,height);
                    const double hz=half_width-inset[ring]*std::min(width,height);
                    const double radius=std::min(hz*.32,height*.35);
                    const auto corner=side/4U;
                    const double a=(corner+(side%4U)/3.0)*1.5707963267948966;
                    const double cx=(corner==0||corner==3)?hx-radius:-hx+radius;
                    const double cz=corner<2?hz-radius:-hz+radius;
                    emit(cx+std::cos(a)*radius,vertical[ring]*height,
                        cz+std::sin(a)*radius,color);
                }
            }
        }
        for (std::uint32_t ring=0;ring+1<rings;++ring)
            for (std::uint32_t side=0;side<sides;++side) {
                const auto a=base+ring*sides+side,b=base+ring*sides+(side+1)%sides;
                if (wheel) mesh.indices.insert(mesh.indices.end(),{a,b,a+sides,b,b+sides,a+sides});
                else mesh.indices.insert(mesh.indices.end(),{a,a+sides,b,b,a+sides,b+sides});
            }
        // Fan caps close the convex shell. Separate hub discs retain a dark tyre rim.
        for (const auto ring : {0U,rings-1U}) {
            for (std::uint32_t side=1;side+1<sides;++side) {
                const auto a=base+ring*sides;
                if ((ring==0)==wheel) mesh.indices.insert(mesh.indices.end(),{a,a+side+1,a+side});
                else mesh.indices.insert(mesh.indices.end(),{a,a+side,a+side+1});
            }
        }
        if (wheel) {
            const std::array<float,4> hub{.28F,.30F,.32F,color[3]};
            for (const double end : {-1.0,1.0}) {
                const auto start=static_cast<std::uint32_t>(mesh.vertices.size());
                emit(0,height*.5,end*(half_width+.002),hub);
                for (std::uint32_t side=0;side<sides;++side) {
                    const double a=6.283185307179586*side/sides;
                    emit(std::cos(a)*height*.29,height*.5+std::sin(a)*height*.29,
                        end*(half_width+.002),hub);
                }
                for(std::uint32_t side=0;side<sides;++side) {
                    const auto a=start+1+side,b=start+1+(side+1)%sides;
                    if (end < 0.0) mesh.indices.insert(mesh.indices.end(),{start,b,a});
                    else mesh.indices.insert(mesh.indices.end(),{start,a,b});
                }
            }
        }
        return;
    }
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
    case transport::RoadProfile::Local:
        return transport::road_corridor_type(profile).total_width;
    }
    return 7.0;
}

double profile_lane_offset(transport::RoadProfile profile) noexcept {
    if (profile == transport::RoadProfile::Local) {
        for (const auto& band : transport::road_corridor_type(profile).bands) {
            if (band.type == corridor::CorridorElementType::VehicleLane)
                return std::abs((band.minimum_offset + band.maximum_offset) * .5);
        }
    }
    return std::min(profile_width(profile) * .5 * .36, 3.25);
}

using ActivityGeometry = std::pair<std::vector<transport::RoadGeometryPoint>, std::vector<double>>;
struct ActivityGeometryCache {
    std::unordered_map<transport::RoadSegmentId, ActivityGeometry> paths;
    std::deque<transport::RoadSegmentId> insertion_order;
    std::size_t bytes = 0U;
    static constexpr std::size_t maximum_bytes = 4U * 1024U * 1024U;
    static constexpr std::size_t maximum_entries = 4096U;
    static std::size_t storage_bytes(const ActivityGeometry& value) {
        return value.first.capacity() * sizeof(transport::RoadGeometryPoint) +
            value.second.capacity() * sizeof(double);
    }
};

// Caller-owned, bounded geometry reuse. Content mutations invalidate both
// geometry and routes before sampling; no live source pointers are retained.
struct ActivitySource {
    const transport::RoadNetworkSource& source;
    bool cached = true;
    ActivityGeometryCache local_paths;
    ActivityGeometryCache* shared_paths = nullptr;
    ActivityGeometry scratch;
    std::size_t builds = 0U, hits = 0U;
    auto find_node(transport::RoadSourceNodeId id) const { return source.find_node(id); }
    auto find_segment(transport::RoadSegmentId id) const { return source.find_segment(id); }
    const ActivityGeometry& path(const transport::RoadSourceSegment& segment,
        transport::RoadWorldPosition from, transport::RoadWorldPosition to) {
        auto& cache = shared_paths != nullptr ? *shared_paths : local_paths;
        if (cached) {
            const auto found = cache.paths.find(segment.id);
            if (found != cache.paths.end()) { ++hits; return found->second; }
        }
        scratch.first = transport::segment_centerline(segment, from, to);
        scratch.second = cumulative_lengths(scratch.first);
        ++builds;
        const auto bytes = ActivityGeometryCache::storage_bytes(scratch);
        if (!cached || bytes > ActivityGeometryCache::maximum_bytes) return scratch;
        while (!cache.paths.empty() && (cache.bytes + bytes > ActivityGeometryCache::maximum_bytes ||
                cache.paths.size() >= ActivityGeometryCache::maximum_entries)) {
            const auto oldest = cache.paths.find(cache.insertion_order.front());
            cache.bytes -= ActivityGeometryCache::storage_bytes(oldest->second);
            cache.paths.erase(oldest);
            cache.insertion_order.pop_front();
        }
        cache.bytes += bytes;
        cache.insertion_order.push_back(segment.id);
        return cache.paths.emplace(segment.id, std::move(scratch)).first->second;
    }
};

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

bool append_route_leg(AnalyticalRoute& route, ActivitySource& source,
    const transport::RoadSourceSegment& segment, bool reverse) {
    const auto* from = source.find_node(segment.from_node);
    const auto* to = source.find_node(segment.to_node);
    if (from == nullptr || to == nullptr || route.count >= route.legs.size()) return false;
    const auto& [points, cumulative] = source.path(segment, from->position, to->position);
    if (cumulative.empty() || cumulative.back() < 0.5) return false;
    route.legs[route.count++] = {segment.id, reverse, cumulative.back()};
    route.length += cumulative.back();
    return true;
}

AnalyticalRoute build_route(ActivitySource& source,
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

bool sample_route_leg(ActivitySource& source, const RouteLeg& leg,
    double travel_distance, RoutePose& output) {
    output.segment = source.find_segment(leg.segment);
    if (output.segment == nullptr) return false;
    const auto* from = source.find_node(output.segment->from_node);
    const auto* to = source.find_node(output.segment->to_node);
    if (from == nullptr || to == nullptr) return false;
    const auto& [points, cumulative] = source.path(*output.segment, from->position, to->position);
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

bool sample_turn_connector(ActivitySource& source,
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

bool sample_route(ActivitySource& source, const AnalyticalRoute& route,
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
    double travelled_metres = 0.0;
    double steering = 0.0;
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
    const auto lane_offset = profile_lane_offset(segment.profile);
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
    const auto lane_offset = profile_lane_offset(segment.profile);
    auto color = actor.color;
    color[3] = static_cast<float>(std::clamp(actor.alpha, 0.0, 1.0));
    if (actor.pedestrian) {
        const auto pedestrian_offset = std::max(road_half_width - 0.95, lane_offset + 1.5);
        const auto side = ((actor.stable_id >> 7U) & 1U) == 0U ? -1.0 : 1.0;
        const auto x = sample.point.x - sample.tangent.y * pedestrian_offset * side;
        const auto z = sample.point.y + sample.tangent.x * pedestrian_offset * side;
        const auto elevation = visual_elevation(segment, sample, terrain) + 0.14;
        const auto heading = std::atan2(sample.tangent.y, sample.tangent.x);
        const auto original_side = actor.pose.reverse ? -side : side;
        const auto road_lateral = static_cast<float>(std::clamp(
            original_side * pedestrian_offset / road_half_width, -1.25, 1.25));
        const auto lighting_profile = road_visual_profile_code(segment.profile);
        const auto lighting_metadata = road_lighting_metadata(actor);
        product::Builder person{mesh,x,elevation,z,heading,road_activity_actor_visual_code,
            lighting_profile,lighting_metadata,road_lateral,static_cast<float>(actor.pose.segment_distance)};
        product::append_pedestrian(person,actor.travelled_metres,actor.stable_id,color);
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
        const std::array<float, 4>& part_color,
        std::uint32_t material = vehicle_material_paint) {
        append_prism(mesh,
            x + sample.tangent.x * longitudinal + normal_x * side,
            z + sample.tangent.y * longitudinal + normal_z * side,
            base_y, heading, length, width, height, part_color,
            road_activity_actor_visual_code, lighting_profile | (1U << 8U) | material, lighting_metadata,
            road_lateral, static_cast<float>(actor.pose.segment_distance), true);
    };
    const std::array<float, 4> tyre{0.035F, 0.042F, 0.046F, color[3]};
    const std::array<float, 4> glass{0.035F, 0.105F, 0.145F, color[3]};
    const std::array<float, 4> bumper{0.22F, 0.24F, 0.25F, color[3]};
    auto roof = color;
    roof[0] *= 0.76F; roof[1] *= 0.80F; roof[2] *= 0.86F;
    if (!actor.freight) {
        product::Builder body{mesh,x,elevation,z,heading,road_activity_actor_visual_code,
            lighting_profile|(1U<<8U)|vehicle_material_paint,lighting_metadata,road_lateral,
            static_cast<float>(actor.pose.segment_distance)};
        const double l=vehicle_length*.5,w=vehicle_width*.5;
        const std::array<product::Section,8> lower{{
            {-l,.28,.64,w*.84},{-l+.14,.22,.75,w*.96},
            {-l*.68,.22,.80,w},{-l*.32,.22,.82,w},
            {l*.25,.22,.81,w},{l*.65,.22,.76,w*.99},
            {l-.12,.26,.64,w*.94},{l,.31,.55,w*.83}}};
        // Cut actual wheel clearance into the body, rather than overlaying
        // tyres on a solid rounded box. Dense longitudinal rings preserve
        // the arch silhouette at ground-camera distance.
        std::vector<product::Section> wheel_clearance;
        for(unsigned i=0;i<=112;++i) {
            const double px=std::lerp(-l,l,i/112.0);
            std::size_t ring=0;
            while(ring+2<lower.size() && px>lower[ring+1].x) ++ring;
            const auto& a=lower[ring];const auto& b=lower[ring+1];
            const double t=std::clamp((px-a.x)/(b.x-a.x),0.0,1.0);
            auto bottom=std::lerp(a.bottom,b.bottom,t);
            for(const double axle : {-vehicle_length*.30,vehicle_length*.30}) {
                const double d=std::abs(px-axle),r=.365;
                if(d<r) bottom=std::max(bottom,.30+std::sqrt(r*r-d*d));
            }
            wheel_clearance.push_back({px,bottom,std::lerp(a.top,b.top,t),
                std::lerp(a.half_width,b.half_width,t)});
        }
        product::loft(body,wheel_clearance,color);
        // Sloped A/C pillars and one continuous curved roof; no black boxes
        // protrude beyond the painted shell.
        const double rear=style==VehicleVisualStyle::Sedan ? -l*.68 : -l*.79;
        const double rear_roof=style==VehicleVisualStyle::Sedan ? -l*.40 : -l*.62;
        const double roof_y=.81+dimensions.cabin_height;
        const std::array<product::Section,6> cabin{{
            {rear,.75,.79,w*.82},{rear_roof,.76,roof_y-.035,w*.78},
            {-.22,.76,roof_y,w*.80},{.38,.76,roof_y-.035,w*.77},
            {l*.55,.75,.83,w*.86},{l*.58,.75,.78,w*.82}}};
        product::loft(body,cabin,roof);
        auto windows=body; windows.flags=vehicle_material_with(windows.flags,vehicle_material_glass);
        // Follow the same cross-section facets as the shell. A planar pane
        // intersects a rounded roof and becomes paint-coloured at its centre.
        const auto windscreen=[&](const product::Section& from,const product::Section& to) {
            const auto point=[&](double t,unsigned angle) {
                const double a=angle*3.141592653589793/16.0;
                const auto shape=[](double v) { return std::copysign(std::pow(std::abs(v),.36),v); };
                const auto bottom=std::lerp(from.bottom,to.bottom,t);
                const auto top=std::lerp(from.top,to.top,t);
                return product::Point{std::lerp(from.x,to.x,t),
                    (top+bottom)*.5+(top-bottom)*.5*shape(std::sin(a))+.008,
                    std::lerp(from.half_width,to.half_width,t)*shape(std::cos(a))};
            };
            for(unsigned a=4;a<12;++a)
                windows.quad(point(.08,a),point(.92,a),point(.92,a+1),point(.08,a+1),glass);
        };
        windscreen(cabin[3],cabin[4]);
        windscreen(cabin[0],cabin[1]);
        for(const double side : {-1.,1.}) {
            // Project the side glazing onto each authored cabin facet. The
            // old planar quadrilaterals intersected the curved C/B pillars.
            const auto side_window=[&](double back,double front) {
                const auto sample=[&](double px,double angle) {
                    std::size_t ring=0;
                    while(ring+2<cabin.size() && px>cabin[ring+1].x) ++ring;
                    const auto& a=cabin[ring];const auto& b=cabin[ring+1];
                    const double t=std::clamp((px-a.x)/(b.x-a.x),0.0,1.0);
                    const auto shape=[](double v){return std::copysign(std::pow(std::abs(v),.36),v);};
                    const double bottom=std::lerp(a.bottom,b.bottom,t),top=std::lerp(a.top,b.top,t);
                    return product::Point{px,(top+bottom)*.5+(top-bottom)*.5*shape(std::sin(angle)),
                        side*(std::lerp(a.half_width,b.half_width,t)*shape(std::cos(angle))+.009)};
                };
                std::vector<double> rings{back};
                for(const auto& section:cabin) if(section.x>back && section.x<front) rings.push_back(section.x);
                rings.push_back(front);
                for(std::size_t r=1;r<rings.size();++r) for(int j=-1;j<4;++j) {
                    const double a=j*3.141592653589793/16,b=(j+1)*3.141592653589793/16;
                    const auto p=sample(rings[r-1],a),q=sample(rings[r],a);
                    const auto s=sample(rings[r],b),t=sample(rings[r-1],b);
                    const auto normal=[&](double px,double theta) {
                        const auto left=sample(px-.001,theta),right=sample(px+.001,theta);
                        const auto down=sample(px,theta-.001),up=sample(px,theta+.001);
                        product::Point u{},v{};
                        for(unsigned k=0;k<3;++k){u[k]=right[k]-left[k];v[k]=up[k]-down[k];}
                        return product::unit({side*(u[1]*v[2]-u[2]*v[1]),
                            side*(u[2]*v[0]-u[0]*v[2]),side*(u[0]*v[1]-u[1]*v[0])});
                    };
                    const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
                    windows.vertex(p,normal(rings[r-1],a),glass);
                    windows.vertex(q,normal(rings[r],a),glass);
                    windows.vertex(s,normal(rings[r],b),glass);
                    windows.vertex(t,normal(rings[r-1],b),glass);
                    if(side>0) mesh.indices.insert(mesh.indices.end(),{base,base+1,base+2,base,base+2,base+3});
                    else mesh.indices.insert(mesh.indices.end(),{base+3,base+2,base,base+2,base+1,base});
                }
            };
            side_window(rear_roof+.10,-.15);
            side_window(-.065,.38);
            append_vehicle_part(.49,side*w*.94,elevation+.91,.09,.16,.035,tyre,vehicle_material_plastic);
            append_vehicle_part(.49,side*w*1.04,elevation+.925,.18,.13,.065,color);
            for(const double door : {-.64,.44})
                append_vehicle_part(door,side*w*1.006,elevation+.74,.15,.018,.035,bumper,vehicle_material_metal);
            body.wheel(-vehicle_length*.30,side*w,.30,.19,actor.travelled_metres,0,color[3]);
            body.wheel(vehicle_length*.30,side*w,.30,.19,actor.travelled_metres,actor.steering,color[3]);
            auto trim=body; trim.flags=vehicle_material_with(trim.flags,vehicle_material_plastic);
            for(const double axle : {-vehicle_length*.30,vehicle_length*.30}) {
                for(unsigned j=0;j<24;++j) {
                    const double a=j*3.141592653589793/24,b=(j+1)*3.141592653589793/24;
                    const auto point=[&](double r,double theta){return product::Point{
                        axle+r*std::cos(theta),.30+r*std::sin(theta),side*(w+.008)};};
                    const auto p=point(.364,a),q=point(.385,a),s=point(.385,b),t=point(.364,b);
                    if(side>0) trim.quad(p,q,s,t,tyre);else trim.quad(t,s,q,p,tyre);
                }
            }
            // Rocker sill and door shut lines are physical trim, not painted
            // stripes baked into the body colour.
            append_vehicle_part(0,side*w*.99,elevation+.225,vehicle_length*.38,.035,.055,tyre,vehicle_material_plastic);
            append_vehicle_part(-.105,side*w*1.005,elevation+.32,.006,.008,.45,tyre,vehicle_material_plastic);
        }
        append_vehicle_part(l+.018,0,elevation+.34,.045,vehicle_width*.47,.16,tyre,vehicle_material_plastic);
        for(unsigned grille=0;grille<4;++grille)
            append_vehicle_part(l+.045,0,elevation+.352+grille*.035,.012,vehicle_width*.43,.009,bumper,vehicle_material_metal);
        append_vehicle_part(l+.055,0,elevation+.295,.016,.34,.10,bumper,vehicle_material_metal);
        append_vehicle_part(-l-.005,0,elevation+.40,.016,.34,.10,bumper,vehicle_material_metal);
        for(const double side : {-1.,1.}) {
            append_vehicle_part(l+.018,side*w*.56,elevation+.475,.025,.23,.10,tyre,vehicle_material_plastic);
            append_vehicle_part(-l-.018,side*w*.56,elevation+.465,.025,.23,.11,tyre,vehicle_material_plastic);
        }
    } else if (style == VehicleVisualStyle::Truck) {
        auto cargo = color;
        cargo[0] = std::clamp(cargo[0] * 0.72F + 0.19F, 0.0F, 1.0F);
        cargo[1] = std::clamp(cargo[1] * 0.72F + 0.19F, 0.0F, 1.0F);
        cargo[2] = std::clamp(cargo[2] * 0.72F + 0.19F, 0.0F, 1.0F);
        append_vehicle_part(0.0, 0.0, elevation + 0.24, vehicle_length,
            vehicle_width * 0.90, 0.38, bumper,vehicle_material_metal);
        append_vehicle_part(-1.15, 0.0, elevation + 0.56, 3.75,
            vehicle_width, 1.72, cargo);
        append_vehicle_part(1.95, 0.0, elevation + 0.54, 1.85,
            vehicle_width * 0.94, 1.50, color);
        append_vehicle_part(2.89, 0.0, elevation + 1.02, 0.055,
            vehicle_width * 0.74, 0.62, glass, vehicle_material_glass);
        for (const auto axle : {-2.05, 1.82}) {
            for (const auto wheel_side : {-1.0, 1.0})
                append_vehicle_part(axle, wheel_side * vehicle_width * 0.49,
                    elevation + 0.10, 0.68, 0.20, 0.52, tyre,vehicle_material_rubber);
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
            vehicle_width * 0.68, 0.42, glass, vehicle_material_glass);
        append_vehicle_part(-1.57, 0.0, elevation + 1.16, 0.055,
            vehicle_width * 0.60, 0.38, glass, vehicle_material_glass);
        for (const auto axle : {-1.62, 1.62}) {
            for (const auto wheel_side : {-1.0, 1.0})
                append_vehicle_part(axle, wheel_side * vehicle_width * 0.49,
                    elevation + 0.08, 0.62, 0.18, 0.48, tyre,vehicle_material_rubber);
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
        append_vehicle_part(cabin_center + dimensions.cabin_length * .5 - .015, 0.0, window_y, 0.055,
            vehicle_width * 0.67, cabin_height * 0.58, glass, vehicle_material_glass);
        append_vehicle_part(cabin_center - dimensions.cabin_length * .5 + .015, 0.0, window_y, 0.055,
            vehicle_width * 0.67, cabin_height * 0.58, glass, vehicle_material_glass);
        for (const auto window_side : {-1.0, 1.0})
            append_vehicle_part(cabin_center, window_side * vehicle_width * 0.425,
                window_y, dimensions.cabin_length * 0.68, 0.045,
                cabin_height * 0.58, glass, vehicle_material_glass);
        const auto axle = vehicle_length * 0.30;
        for (const auto axle_position : {-axle, axle}) {
            for (const auto wheel_side : {-1.0, 1.0})
                append_vehicle_part(axle_position, wheel_side * vehicle_width * 0.49,
                    elevation + 0.09, 0.58, 0.18, 0.46, tyre,vehicle_material_rubber);
        }
        append_vehicle_part(vehicle_length * 0.5 - 0.06, 0.0,
            elevation + 0.28, 0.10, vehicle_width * 0.88, 0.18, bumper,vehicle_material_plastic);
    }
    // Lamps are tiny emissive geometry rather than point lights. They remain
    // cheap, survive the close-to-flow cross-fade, and make direction readable
    // at night without introducing hundreds of shadow-casting lights.
    const auto lamp_y = elevation + (actor.freight ? 0.82 : 0.48);
    const auto lamp_lateral = vehicle_width * 0.28;
    for (const auto side : {-1.0, 1.0}) {
        const auto lamp_x_offset = normal_x * lamp_lateral * side;
        const auto lamp_z_offset = normal_z * lamp_lateral * side;
        const auto lamp_end=actor.freight ? vehicle_length*.49 : vehicle_length*.5+.044;
        const auto front_x = x + sample.tangent.x * lamp_end + lamp_x_offset;
        const auto front_z = z + sample.tangent.y * lamp_end + lamp_z_offset;
        const auto rear_x = x - sample.tangent.x * lamp_end + lamp_x_offset;
        const auto rear_z = z - sample.tangent.y * lamp_end + lamp_z_offset;
        const std::array<float, 4> headlamp{1.00F, 0.91F, 0.66F, color[3]};
        const std::array<float, 4> tail_lamp{0.95F, 0.05F, 0.025F, color[3]};
        append_prism(mesh, front_x, front_z, lamp_y, heading,
            actor.freight ? .12 : .028, .20, actor.freight ? .13 : .085,
            headlamp, road_activity_lamp_visual_code);
        append_prism(mesh, rear_x, rear_z, lamp_y, heading,
            actor.freight ? .12 : .028, .20, actor.freight ? .13 : .085,
            tail_lamp, road_activity_lamp_visual_code);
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

struct RoadActivityCache::State {
    struct Key {
        transport::RoadSegmentId origin;
        std::uint64_t actor;
        std::size_t maximum_legs;
        bool reverse;
        bool operator==(const Key&) const = default;
    };
    struct Hash {
        std::size_t operator()(const Key& key) const noexcept {
            return static_cast<std::size_t>(splitmix64(key.actor ^ key.origin ^
                (key.maximum_legs << 1U) ^ static_cast<std::size_t>(key.reverse)));
        }
    };
    std::uint64_t source_stamp = 0U;
    ActivityGeometryCache geometry;
    bool origin_query_valid = false;
    RoadRenderBounds origin_query_bounds{};
    std::vector<transport::RoadSegmentId> origin_query_ids;
    std::unordered_map<Key, AnalyticalRoute, Hash> routes;
    std::deque<Key> insertion_order;
    struct ActorMotion {
        double travelled_metres = 0.0;
        double visual_time_seconds = 0.0;
        double speed_metres_per_second = 0.0;
        double distance_offset = 0.0;
        bool reverse = false;
    };
    // Motion is presentation state, not transport state.  Keeping it beside
    // the route cache means a traffic-statistics refresh can change an actor's
    // speed without recomputing its whole-world position from the new speed.
    // The latter made every refresh look like a rewind or teleport.
    std::unordered_map<std::uint64_t, ActorMotion> actor_motion;
    std::deque<std::uint64_t> actor_motion_order;
    // FIFO bounds residency across arbitrary camera travel; eviction affects
    // only recomputation, never actor identity, route choice or simulation.
    static constexpr std::size_t maximum_routes = 16'384U;
    static constexpr std::size_t maximum_actor_motion = 65'536U;
};

RoadActivityCache::RoadActivityCache() : state_(std::make_unique<State>()) {}
RoadActivityCache::~RoadActivityCache() = default;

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
    RoadActivityMetrics* output_metrics, RoadActivityCache* cache) {
    RoadRenderMesh mesh;
    RoadActivityMetrics metrics{};
    ActivitySource activity_source{source, config.cache_centerlines};
    auto* route_cache = cache != nullptr && config.cache_centerlines &&
        config.individual_visibility > 0.001 ? cache->state_.get() : nullptr;
    if (route_cache != nullptr) {
        // O(1), including replacement/rollback: saved version counters alone
        // cannot distinguish restored worlds with reused road IDs.
        const auto source_stamp = source.change_stamp();
        if (source_stamp != route_cache->source_stamp) {
            route_cache->routes.clear();
            route_cache->insertion_order.clear();
            route_cache->actor_motion.clear();
            route_cache->actor_motion_order.clear();
            route_cache->geometry = {};
            route_cache->origin_query_valid = false;
            route_cache->origin_query_ids = {};
            route_cache->source_stamp = source_stamp;
        }
        activity_source.shared_paths = &route_cache->geometry;
    }
    const auto route_for = [&](const transport::RoadSourceSegment& origin, bool reverse,
        std::uint64_t actor, std::size_t maximum_legs) {
        const RoadActivityCache::State::Key key{origin.id, actor, maximum_legs, reverse};
        if (route_cache != nullptr) {
            const auto found = route_cache->routes.find(key);
            if (found != route_cache->routes.end()) { ++metrics.route_cache_hits; return found->second; }
        }
        ++metrics.route_builds;
        auto route = build_route(activity_source, origin, reverse, actor, maximum_legs);
        if (route_cache != nullptr) {
            if (route_cache->routes.size() >= RoadActivityCache::State::maximum_routes) {
                route_cache->routes.erase(route_cache->insertion_order.front());
                route_cache->insertion_order.pop_front();
            }
            route_cache->routes.emplace(key, route);
            route_cache->insertion_order.push_back(key);
        }
        return route;
    };
    const auto motion_for = [&](std::uint64_t actor, bool proposed_reverse,
        double phase, double speed) {
        if (route_cache == nullptr) return RoadActivityCache::State::ActorMotion{
            visual_time_seconds * speed + phase, visual_time_seconds, speed, 0.0,
            proposed_reverse};
        auto found = route_cache->actor_motion.find(actor);
        const bool inserted = found == route_cache->actor_motion.end();
        if (inserted) {
            if (route_cache->actor_motion.size() >=
                RoadActivityCache::State::maximum_actor_motion) {
                route_cache->actor_motion.erase(route_cache->actor_motion_order.front());
                route_cache->actor_motion_order.pop_front();
            }
            found = route_cache->actor_motion.emplace(actor,
            RoadActivityCache::State::ActorMotion{
                visual_time_seconds * speed + phase, visual_time_seconds, speed, 0.0,
                proposed_reverse}).first;
            route_cache->actor_motion_order.push_back(actor);
        }
        if (!inserted) {
            // A delayed async result or a paused same-tick rebuild must never
            // move persistent actors backwards.  Speed changes apply only to
            // elapsed time after the last accepted sample.
            if (visual_time_seconds < found->second.visual_time_seconds) {
                // A stale async request is not allowed to mutate the accepted
                // motion state. For an unchanged speed, still return the exact
                // deterministic analytical pose; poll() prevents publication.
                auto stale = found->second;
                if (speed == stale.speed_metres_per_second)
                    stale.travelled_metres = visual_time_seconds * speed + phase +
                        stale.distance_offset;
                return stale;
            }
            if (speed != found->second.speed_metres_per_second) {
                // Carry only the correction introduced by a speed transition.
                // With unchanged traffic this keeps cached and stateless paths
                // byte-identical instead of accumulating rounding error across
                // several presentation updates.
                found->second.distance_offset = found->second.travelled_metres -
                    found->second.visual_time_seconds * speed - phase;
                found->second.speed_metres_per_second = speed;
            }
            found->second.travelled_metres = visual_time_seconds * speed + phase +
                found->second.distance_offset;
            found->second.visual_time_seconds = visual_time_seconds;
        }
        return found->second;
    };
    const auto direction_for = [&](std::uint64_t actor, bool proposed_reverse) {
        if (route_cache == nullptr) return proposed_reverse;
        const auto found = route_cache->actor_motion.find(actor);
        return found == route_cache->actor_motion.end() ? proposed_reverse : found->second.reverse;
    };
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
    const bool sorted_statistics = config.cache_centerlines && std::is_sorted(
        statistics.begin(), statistics.end(), [](const auto& a, const auto& b) {
            return a.segment_id < b.segment_id;
        });
    if (!sorted_statistics) {
        by_segment.reserve(statistics.size());
        for (const auto& value : statistics) by_segment[value.segment_id] = &value;
    }
    const auto statistic_for = [&](transport::RoadSegmentId id) -> const transport::RoadSegmentTrafficStats* {
        if (sorted_statistics) {
            // upper_bound preserves the reference map's last-duplicate-wins contract.
            auto found = std::upper_bound(statistics.begin(), statistics.end(), id,
                [](auto key, const auto& value) { return key < value.segment_id; });
            if (found == statistics.begin()) return nullptr;
            --found;
            return found->segment_id == id ? &*found : nullptr;
        }
        const auto found = by_segment.find(id);
        return found == by_segment.end() ? nullptr : found->second;
    };

    std::vector<transport::RoadSegmentId> origin_ids;
    if (config.individual_visibility > 0.001) {
        if (valid_bounds(render_bounds)) {
            const RoadRenderBounds query{render_bounds->minimum_x - config.origin_query_margin,
                render_bounds->minimum_y - config.origin_query_margin,
                render_bounds->maximum_x + config.origin_query_margin,
                render_bounds->maximum_y + config.origin_query_margin};
            const auto same_query = route_cache != nullptr && route_cache->origin_query_valid &&
                query.minimum_x == route_cache->origin_query_bounds.minimum_x &&
                query.minimum_y == route_cache->origin_query_bounds.minimum_y &&
                query.maximum_x == route_cache->origin_query_bounds.maximum_x &&
                query.maximum_y == route_cache->origin_query_bounds.maximum_y;
            if (same_query) origin_ids = route_cache->origin_query_ids;
            else {
                origin_ids = source.segments_in_bounds({query.minimum_x, query.minimum_y},
                    {query.maximum_x, query.maximum_y});
                if (route_cache != nullptr) {
                    route_cache->origin_query_valid = origin_ids.size() <= 32768U;
                    route_cache->origin_query_bounds = query;
                    if (route_cache->origin_query_valid) route_cache->origin_query_ids = origin_ids;
                    else route_cache->origin_query_ids = {};
                }
            }
        } else {
            origin_ids.reserve(source.segments().size());
            for (const auto& segment : source.segments()) origin_ids.push_back(segment.id);
        }
        // A district can contain tens of thousands of roads. Select a stable,
        // ID-unbiased origin reservoir before building routes so the presentation
        // layer has a hard CPU bound as well as a vertex bound. This selection is
        // deterministic and independent of camera iteration order.
        std::erase_if(origin_ids, [&](transport::RoadSegmentId id) {
            const auto* found = statistic_for(id);
            return found == nullptr || found->combined_flow < config.minimum_visible_flow;
        });
        const auto origin_order = [](const auto left, const auto right) {
            const auto left_priority = splitmix64(left ^ 0x4F524947494E5345ULL);
            const auto right_priority = splitmix64(right ^ 0x4F524947494E5345ULL);
            return left_priority != right_priority ? left_priority < right_priority : left < right;
        };
        if (config.cache_centerlines && origin_ids.size() > config.maximum_origin_segments)
            std::partial_sort(origin_ids.begin(), origin_ids.begin() + config.maximum_origin_segments,
                origin_ids.end(), origin_order);
        else std::sort(origin_ids.begin(), origin_ids.end(), origin_order);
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
            const auto* found = statistic_for(segment_id);
            ++metrics.considered_segments;
            if (segment == nullptr || found == nullptr) continue;
            const auto& traffic = *found;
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
                const bool proposed_reverse = direction_sample < reverse_share;
                const auto phase_fraction = static_cast<double>(stable_id & 0xffffffU) / 16777215.0;
                const auto speed = 4.5 + 9.5 *
                    (1.0 - std::clamp(traffic.combined_vc, 0.0, 1.0));
                // Direction is part of an actor's persistent identity.  A new
                // directional flow ratio affects newly observed actors, not
                // cars already on screen.
                const bool reverse = direction_for(stable_id, proposed_reverse);
                const auto route = route_for(*segment, reverse, stable_id,
                    config.maximum_route_legs);
                RoutePose pose{};
                const auto phase = route.length *
                    phase_fraction;
                const auto motion = motion_for(stable_id, reverse, phase, speed);
                if (!sample_route(activity_source, route, motion.travelled_metres, pose) ||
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
                auto& candidate=vehicle_candidates.back();
                candidate.travelled_metres=motion.travelled_metres;
                RoutePose ahead{}, behind{};
                if(sample_route(activity_source,route,candidate.travelled_metres+.75,ahead) &&
                   sample_route(activity_source,route,candidate.travelled_metres-.75,behind)) {
                    const auto& a=ahead.sample.tangent; const auto& b=behind.sample.tangent;
                    const auto curvature=std::atan2(b.x*a.y-b.y*a.x,b.x*a.x+b.y*a.y)/1.5;
                    candidate.steering=std::clamp(std::atan(curvature*vehicle_dimensions(candidate).length*.6),-.48,.48);
                }
                if (route.count > 1U) ++metrics.multi_segment_trip_count;
            }

            for (std::size_t index = 0U; index < pedestrians; ++index) {
                const auto stable_id = splitmix64(segment_id ^ 0x5045444553545249ULL ^
                    (static_cast<std::uint64_t>(index) * 0xD6E8FEB86659FD93ULL));
                const auto route = route_for(*segment, false, stable_id,
                    std::min<std::size_t>(config.maximum_route_legs, 5U));
                RoutePose pose{};
                const auto walking_speed = 1.25 + static_cast<double>((stable_id >> 20U) & 7U) * 0.04;
                const auto phase = route.length *
                    (static_cast<double>(stable_id & 0xffffffU) / 16777215.0);
                const auto motion = motion_for(stable_id, false, phase, walking_speed);
                if (!sample_route(activity_source, route, motion.travelled_metres, pose) ||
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
                pedestrian_candidates.back().travelled_metres=motion.travelled_metres;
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
    if (config.cache_centerlines) {
        // Fifteen prisms is the largest car silhouette; a pedestrian uses four.
        // Reserve once after selection instead of repeatedly copying megabytes
        // while append_actor grows three vectors. Geometry/order stay identical.
        const auto prisms = vehicle_candidates.size() * 15U + pedestrian_candidates.size() * 4U;
        mesh.vertices.reserve(prisms * 8U);
        mesh.structural_values.reserve(prisms * 8U);
        mesh.indices.reserve(prisms * 36U);
    }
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
            const auto* found = statistic_for(id);
            if (segment == nullptr || found == nullptr ||
                found->combined_flow < config.minimum_visible_flow) continue;
            const auto intensity = std::clamp(std::log2(found->combined_flow + 1.0) / 9.0,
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
    metrics.centerline_builds = activity_source.builds;
    metrics.centerline_cache_hits = activity_source.hits;
    metrics.resident_routes = route_cache != nullptr ? route_cache->routes.size() : 0U;
    const auto& geometry = route_cache != nullptr ? route_cache->geometry : activity_source.local_paths;
    metrics.resident_centerlines = geometry.paths.size();
    metrics.centerline_bytes = geometry.bytes;
    if (output_metrics != nullptr) *output_metrics = metrics;
    return mesh;
}

} // namespace metroplex::graphics

#include "engine/graphics/road_activity.h"
#include "engine/graphics/actor_mesh_welding.h"
#include "engine/graphics/actor_geometry_diagnostics.h"
#include "engine/graphics/local_traffic_geometry.h"
#include "engine/graphics/product_geometry.h"
#include "engine/graphics/liftback_geometry.h"
#include "engine/graphics/liftback_palette.h"
#include "engine/graphics/passenger_fleet_geometry.h"
#include "engine/graphics/commercial_fleet_geometry.h"
#include "engine/graphics/patrol_geometry.h"
#include "engine/graphics/citizen_appearance.h"
#include "engine/graphics/authored_pedestrian.h"
#include "engine/graphics/junction_traffic_control.h"

#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/road_geometry.h"
#include "engine/transport/road_corridor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <future>
#include <iostream>
#include <list>
#include <numbers>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace metroplex::graphics {

static_assert(road_actor_citizen_appearance_count == product::citizen_appearance_count);
static_assert(road_actor_citizen_gait_phase_count == product::citizen_gait_phase_count);
namespace {

using detail::VehicleFootprint;
using detail::overlaps;
using detail::crosswalk_obstacle_blocks;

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

// Each sampler sees at most 17 x 17 canonical grid points. Retaining a bounded
// set of these tiles avoids regenerating terrain under every moving actor on
// every update. The snapshot owns the sampler's source, including stored edits.
struct ActivityTerrainCache {
    struct Key {
        std::int64_t x, z;
        bool operator==(const Key&) const = default;
    };
    struct Hash {
        std::size_t operator()(Key key) const noexcept {
            return static_cast<std::size_t>(splitmix64(static_cast<std::uint64_t>(key.x)) ^
                splitmix64(static_cast<std::uint64_t>(key.z)));
        }
    };
    struct Tile {
        terrain::TerrainHeightfield::RenderSampler sampler;
        std::list<Key>::iterator recency;
        std::uint64_t generation;
    };
    std::shared_ptr<const terrain::TerrainHeightfield> snapshot;
    std::uint64_t content_hash = 0U;
    std::uint64_t generation = 0U;
    std::list<Key> recency;
    std::unordered_map<Key, Tile, Hash> tiles;
    static constexpr std::size_t maximum_tiles = 2048U;
    void prepare(const terrain::TerrainHeightfield& source) {
        ++generation;
        const auto hash = source.render_content_hash();
        if (snapshot && content_hash == hash) return;
        tiles.clear();
        recency.clear();
        snapshot = source.render_world_snapshot();
        content_hash = hash;
    }
    double sample(double x, double z, terrain::TerrainHeightfield::RenderSampler& fallback) {
        const double extent = snapshot->config().sample_spacing * 16.0;
        if (!std::isfinite(x) || !std::isfinite(z) || std::abs(x / extent) > 1.0e15 ||
            std::abs(z / extent) > 1.0e15) return snapshot->sample_render_height(x, z);
        const Key key{static_cast<std::int64_t>(std::floor(x / extent)),
            static_cast<std::int64_t>(std::floor(z / extent))};
        auto found = tiles.find(key);
        if (found == tiles.end()) {
            if (tiles.size() == maximum_tiles) {
                // A wide shot can exceed the persistent budget. Do not let a
                // sequential scan evict every useful tile on every update.
                // Remaining samples still share this job's canonical cache.
                auto oldest = tiles.find(recency.back());
                if (oldest != tiles.end()) {
                    if (oldest->second.generation == generation)
                        return fallback.sample(x, z);
                    tiles.erase(oldest);
                }
                recency.pop_back();
            }
            recency.push_front(key);
            found = tiles.emplace(key, Tile{
                terrain::TerrainHeightfield::RenderSampler{*snapshot}, recency.begin(), generation}).first;
        } else {
            recency.splice(recency.begin(), recency, found->second.recency);
            found->second.generation = generation;
        }
        return found->second.sampler.sample(x, z);
    }
};

struct ActivityTerrain {
    const terrain::TerrainHeightfield* source;
    std::optional<terrain::TerrainHeightfield::RenderSampler> sampler;
    ActivityTerrainCache* persistent = nullptr;
    ActivityTerrain(const terrain::TerrainHeightfield* value, bool cached) : source(value) {
        if (source != nullptr && cached) sampler.emplace(*source);
    }
    double sample(double x, double z) {
        if (source == nullptr) return 0.0;
        // Hachiyo's canonical generator has exact-zero terrace fast paths.
        // Hashing/allocating four memoized grid points for each moving pose
        // costs more than evaluating it, unlike the expensive V6 generator.
        // Keep the canonical render API so resident/stored edits still win.
        if (terrain::terrain_generator_is_hachiyo(source->config().generator_version))
            return source->sample_render_height(x, z);
        if (persistent != nullptr) return persistent->sample(x, z, *sampler);
        return sampler ? sampler->sample(x, z) : source->sample_render_height(x, z);
    }
};

double visual_elevation(const transport::RoadSourceSegment& segment,
    const PathSample& sample, ActivityTerrain& terrain) {
    if (segment.elevation_mode == transport::RoadElevationMode::FollowTerrain) {
        return terrain.sample(sample.point.x, sample.point.y) + surface_offset;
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
    std::size_t byte_limit = maximum_bytes, entry_limit = maximum_entries;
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
    std::unordered_map<transport::RoadSegmentId,const RoadActivityRoadLayout*> layouts;
    RoadCorridorRuntimeMap corridor_bindings;
    const RoadActivityRoadLayout* layout(transport::RoadSegmentId id) const {
        const auto found=layouts.find(id);return found==layouts.end()?nullptr:found->second;
    }
    double width(const transport::RoadSourceSegment& segment) const {
        const auto* value=layout(segment.id);
        return value!=nullptr?value->total_width:profile_width(segment.profile);
    }
    bool permits(const transport::RoadSourceSegment& segment,bool reverse) const {
        if(reverse && segment.directionality!=transport::RoadDirectionality::TwoWay)return false;
        const auto* value=layout(segment.id);
        return !value || !value->corridor_runtime || transport::road_corridor_direction(*value->corridor_runtime,
            reverse?corridor::CorridorDirection::Backward:corridor::CorridorDirection::Forward).routable();
    }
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
        // Curve tessellation reserves its recursion worst case (1024 points).
        // Most roads only use a handful. Retaining that scratch capacity made
        // a few curved roads evict the whole city's otherwise tiny path cache.
        if (cached && scratch.first.capacity() > scratch.first.size() * 2U)
            scratch.first.shrink_to_fit();
        scratch.second = cumulative_lengths(scratch.first);
        ++builds;
        const auto bytes = ActivityGeometryCache::storage_bytes(scratch);
        if (!cached || bytes > cache.byte_limit) return scratch;
        while (!cache.paths.empty() && (cache.bytes + bytes > cache.byte_limit ||
                cache.paths.size() >= cache.entry_limit)) {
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
    if(road_is_embedded_dead_end(source.source,segment) || !source.permits(segment,reverse))return false;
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
            if (segment == nullptr || road_is_embedded_dead_end(source.source,*segment)) continue;
            if (segment->from_node == current_node && source.permits(*segment,false)) candidates.push_back({segment, false});
            else if (segment->to_node == current_node && source.permits(*segment,true))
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
    double lane_offset_override = std::numeric_limits<double>::quiet_NaN();
    double width_override = std::numeric_limits<double>::quiet_NaN();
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
    output.lane_offset_override = std::numeric_limits<double>::quiet_NaN();
    output.width_override = std::numeric_limits<double>::quiet_NaN();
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
    const bool uturn=incoming.segment==outgoing.segment && incoming.reverse!=outgoing.reverse;
    auto start_point=start.sample.point;
    auto finish_point=finish.sample.point;
    const auto* start_layout=source.layout(start.segment->id);
    const auto* finish_layout=source.layout(finish.segment->id);
    const auto lane=[&](const auto& pose,const auto* layout) {
        return layout?(pose.reverse?layout->reverse_lane_offset:layout->forward_lane_offset):
            profile_lane_offset(pose.segment->profile);
    };
    if(uturn) {
        const auto a=lane(start,start_layout),b=lane(finish,finish_layout);
        start_point.x-=start.sample.tangent.y*a;start_point.y+=start.sample.tangent.x*a;
        finish_point.x-=finish.sample.tangent.y*b;finish_point.y+=finish.sample.tangent.x*b;
    }
    const auto control = node->position;
    const transport::RoadGeometryPoint curve_point{
        inverse * inverse * start_point.x +
            2.0 * inverse * progress * control.x +
            progress * progress * finish_point.x,
        inverse * inverse * start_point.y +
            2.0 * inverse * progress * control.y +
            progress * progress * finish_point.y};
    transport::RoadGeometryPoint curve_tangent{
        2.0 * inverse * (control.x - start_point.x) +
            2.0 * progress * (finish_point.x - control.x),
        2.0 * inverse * (control.y - start_point.y) +
            2.0 * progress * (finish_point.y - control.y)};
    const auto tangent_length = std::hypot(curve_tangent.x, curve_tangent.y);
    if (tangent_length <= 1.0e-9) return false;
    curve_tangent.x /= tangent_length;
    curve_tangent.y /= tangent_length;

    output = progress < 0.5 ? start : finish;
    // Lane progress must advance through every connector. Reusing endpoint
    // stations collapses following vehicles onto one position in the queue;
    // junction reservations independently retain the complete vehicle body.
    const auto station=progress<.5?incoming.length-radius+2.*radius*progress:
        2.*radius*progress-radius;
    output.segment_distance=output.reverse?output.segment_length-station:station;
    output.sample.point = curve_point;
    output.sample.tangent = curve_tangent;
    if(start_layout || finish_layout || uturn) {
        output.lane_offset_override=uturn?0.:
            std::lerp(lane(start,start_layout),lane(finish,finish_layout),progress);
        output.width_override=std::lerp(source.width(*start.segment),source.width(*finish.segment),progress);
    }
    output.turning = uturn || std::abs(start.sample.tangent.x * finish.sample.tangent.y -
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
            const auto road_scale = std::max(source.width(*first_segment),source.width(*second_segment));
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
    bool origin_reverse = false;
    double sidewalk_height = .14;
    transport::RoadSegmentId destination_segment = 0U;
    double speed_metres_per_second = 0.0;
    double previous_travelled_metres = 0.0;
    double phase_metres = 0.0;
    double road_width = 0.0;
    double layout_lane_offset = std::numeric_limits<double>::quiet_NaN();
    double layout_pedestrian_offset = std::numeric_limits<double>::quiet_NaN();
    bool crossing = false;
    transport::RoadSourceNodeId crossing_node = 0U;
    transport::RoadSegmentId crossing_segment = 0U;
};

struct LocalSidewalkPath;
struct LocalCrosswalkService {
    double walk_until = -1.0;
    double vehicle_until = -1.0;
};
struct LocalTrafficActor {
    ActorCandidate actor;
    AnalyticalRoute route;
    double desired_speed = 0.0;
    double speed = 0.0;
    double last_seen = 0.0;
    double stopped_since = -1.0;
    transport::RoadSourceNodeId stopped_node = 0U;
    double route_offset = 0.0;
    std::shared_ptr<const LocalSidewalkPath> cached_sidewalk;
    std::uint64_t cached_sidewalk_source = 0U;
    transport::RoadSegmentId cached_incoming = 0U, cached_outgoing = 0U;
    transport::RoadSourceNodeId cached_node = 0U;
    double cached_radius = 0.0;
    bool physical_active = false;
    double stationary_seconds = 0.0;
    bool yield_retreat = false;
};

void apply_actor_road_layout(ActorCandidate& actor,const ActivitySource& source) {
    const auto* layout=source.layout(actor.pose.segment->id);
    if(layout==nullptr) {
        actor.road_width=std::isfinite(actor.pose.width_override)?actor.pose.width_override:
            profile_width(actor.pose.segment->profile);
        actor.layout_lane_offset=std::isfinite(actor.pose.lane_offset_override)?actor.pose.lane_offset_override:
            profile_lane_offset(actor.pose.segment->profile);
        actor.layout_pedestrian_offset=std::numeric_limits<double>::quiet_NaN();
        return;
    }
    actor.road_width=std::isfinite(actor.pose.width_override)?actor.pose.width_override:layout->total_width;
    actor.layout_lane_offset=std::isfinite(actor.pose.lane_offset_override)?actor.pose.lane_offset_override:
        actor.pose.reverse?layout->reverse_lane_offset:layout->forward_lane_offset;
    const auto side=((actor.stable_id>>7U)&1U)==0U?-1.0:1.0;
    const auto source_side=actor.pose.reverse?-side:side;
    const auto source_offset=source_side<0?layout->minimum_walk_offset:layout->maximum_walk_offset;
    actor.layout_pedestrian_offset=actor.pose.reverse?-source_offset:source_offset;
    actor.sidewalk_height=layout->sidewalk_height;
}

double actor_lane_offset(const ActorCandidate& actor) {
    return std::isfinite(actor.layout_lane_offset)?actor.layout_lane_offset:
        profile_lane_offset(actor.pose.segment->profile);
}

double actor_pedestrian_offset(const ActorCandidate& actor) {
    if(std::isfinite(actor.layout_pedestrian_offset))return actor.layout_pedestrian_offset;
    const auto half_width=(actor.road_width>0?actor.road_width:
        profile_width(actor.pose.segment->profile))*.5;
    const auto side=((actor.stable_id>>7U)&1U)==0U?-1.0:1.0;
    return std::max(half_width-.95,actor_lane_offset(actor)+1.5)*side;
}

struct DrivewayOpening { double station, half_width, side; };
using DrivewayOpenings = std::unordered_map<transport::RoadSegmentId,std::vector<DrivewayOpening>>;

// A null snapshot is distinct from an expired non-null snapshot. For non-null
// inputs, locking also rules out address/control-block reuse after expiration.
template<class T>
bool same_snapshot(const std::weak_ptr<const T>& stored, bool stored_nonnull,
    const std::shared_ptr<const T>& supplied) {
    if (!supplied) return !stored_nonnull;
    if (!stored_nonnull) return false;
    const auto locked = stored.lock();
    return locked && locked.get() == supplied.get() &&
        !locked.owner_before(supplied) && !supplied.owner_before(locked);
}

DrivewayOpenings project_driveway_openings(ActivitySource& source,
    std::span<const RoadDrivewayAccess> accesses) {
    DrivewayOpenings openings;
    for(const auto& access:accesses) {
        if(!std::isfinite(access.width) || access.width<1.5 ||
            !std::isfinite(access.center.x) || !std::isfinite(access.center.y))continue;
        const auto* segment=source.find_segment(access.segment_id);
        if(!segment || segment->grade!=transport::RoadGrade::AtGrade)continue;
        const auto* from=source.find_node(segment->from_node);
        const auto* to=source.find_node(segment->to_node);
        if(!from || !to)continue;
        const auto& [points,distances]=source.path(*segment,from->position,to->position);
        if(points.size()<2)continue;
        double best=std::numeric_limits<double>::infinity(),station=0,lateral=0;
        for(std::size_t i=1;i<points.size();++i) {
            const double dx=points[i].x-points[i-1].x,dz=points[i].y-points[i-1].y;
            const double length=std::hypot(dx,dz);
            if(length<1.e-8)continue;
            const double px=access.center.x-points[i-1].x,pz=access.center.y-points[i-1].y;
            const double t=std::clamp((px*dx+pz*dz)/(length*length),0.,1.);
            const double distance=std::hypot(px-t*dx,pz-t*dz);
            if(distance>=best)continue;
            best=distance;station=std::lerp(distances[i-1],distances[i],t);
            lateral=(pz*dx-px*dz)/length;
        }
        const auto width=source.width(*segment);
        const double half=access.width*.5;
        if(std::abs(lateral)<1.e-8 || best>width*.5+12. ||
            station-half-road_driveway_transition_length<distances.front() ||
            station+half+road_driveway_transition_length>distances.back())continue;
        openings[segment->id].push_back({station,half,lateral<0?-1.:1.});
    }
    return openings;
}

void follow_driveway_sidewalks(std::vector<ActorCandidate>& pedestrians,
    ActivitySource& source, const DrivewayOpenings& openings) {
    for(auto& actor:pedestrians) {
        if(const auto* layout=source.layout(actor.pose.segment->id);layout && layout->sidewalk_height<=0.0)continue;
        const auto found=openings.find(actor.pose.segment->id);
        if(found==openings.end() || actor.pose.turning)continue;
        const double normal_height=road_sidewalk_render_height(
            transport::road_corridor_type(actor.pose.segment->profile).total_width);
        actor.sidewalk_height=normal_height;
        // Entrances are measured in the source road direction; a returning
        // pedestrian's local side is reversed along with its route tangent.
        const double travel_side=((actor.stable_id>>7U)&1U)==0U?-1.:1.;
        const double side=actor.pose.reverse?-travel_side:travel_side;
        for(const auto& opening:found->second) {
            if(opening.side*side<=0)continue;
            const double blend=std::clamp((std::abs(actor.pose.segment_distance-opening.station)-
                opening.half_width)/road_driveway_transition_length,0.,1.);
            actor.sidewalk_height=std::min(actor.sidewalk_height,
                road_driveway_sidewalk_height+blend*(normal_height-road_driveway_sidewalk_height));
        }
    }
}

enum class VehicleVisualStyle : std::uint8_t {
    Kei = 0U,
    Sedan,
    Hatchback,
    Wagon,
    Van,
    Truck,
    KeiTruck,
};

struct VehicleDimensions {
    double length, width, wheelbase;
};

VehicleVisualStyle vehicle_style(const ActorCandidate& actor) noexcept {
    const auto max_style = actor.freight ? VehicleVisualStyle::KeiTruck :
        VehicleVisualStyle::Wagon;
    return static_cast<VehicleVisualStyle>(std::min<std::uint8_t>(
        actor.vehicle_style, static_cast<std::uint8_t>(max_style)));
}

VehicleDimensions vehicle_dimensions(const ActorCandidate& actor) noexcept {
    const auto style=vehicle_style(actor);
    if(style==VehicleVisualStyle::Sedan)
        return {product::liftback::length,product::liftback::width,2.75};
    if(style==VehicleVisualStyle::Kei || style==VehicleVisualStyle::Hatchback || style==VehicleVisualStyle::Wagon) {
        const auto& d=product::passenger_fleet::dimensions_for(static_cast<std::uint8_t>(style));
        return {d.length,d.width,d.wheelbase};
    }
    const auto d=product::commercial_fleet::dimensions(static_cast<std::uint8_t>(style));
    return {d.length,d.width,d.wheelbase};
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

VehicleFootprint vehicle_footprint(const ActorCandidate& actor,
    ActivityTerrain& terrain, bool padded) {
    const auto& sample = actor.pose.sample;
    const auto& segment = *actor.pose.segment;
    const auto lane_offset = actor_lane_offset(actor);
    // The tangent's positive normal points to the actor's left. Japanese
    // traffic keeps that side in both directions, including collision checks.
    const auto lateral = lane_offset;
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


void append_actor(RoadRenderMesh& mesh, const ActorCandidate& actor,
    ActivityTerrain& terrain, std::uint32_t lod = 0U) {
    const auto& sample = actor.pose.sample;
    const auto& segment = *actor.pose.segment;
    const auto road_half_width = (actor.road_width>0?actor.road_width:profile_width(segment.profile)) * 0.5;
    const auto lane_offset = actor_lane_offset(actor);
    auto color = actor.color;
    color[3] = static_cast<float>(std::clamp(actor.alpha, 0.0, 1.0));
    if (actor.pedestrian) {
        const auto pedestrian_offset = actor_pedestrian_offset(actor);
        const auto x = sample.point.x - sample.tangent.y * pedestrian_offset;
        const auto z = sample.point.y + sample.tangent.x * pedestrian_offset;
        const auto elevation = visual_elevation(segment, sample, terrain) + actor.sidewalk_height;
        const auto heading = std::atan2(sample.tangent.y, sample.tangent.x);
        const auto original_offset = actor.pose.reverse ? -pedestrian_offset : pedestrian_offset;
        const auto road_lateral = static_cast<float>(std::clamp(
            original_offset / road_half_width, -1.25, 1.25));
        const auto lighting_profile = road_visual_profile_code(segment.profile);
        const auto lighting_metadata = road_lighting_metadata(actor);
        product::Builder person{mesh,x,elevation,z,heading,road_activity_actor_visual_code,
            lighting_profile,lighting_metadata,road_lateral,static_cast<float>(actor.pose.segment_distance)};
        product::append_citizen(person,actor.travelled_metres,
            product::citizen_appearance_for_id(actor.stable_id),lod,color[3]);
        return;
    }

    const auto x = sample.point.x - sample.tangent.y * lane_offset;
    const auto z = sample.point.y + sample.tangent.x * lane_offset;
    const auto heading = std::atan2(sample.tangent.y, sample.tangent.x);
    const auto elevation = visual_elevation(segment, sample, terrain);
    const auto style = vehicle_style(actor);
    const auto lighting_profile = road_visual_profile_code(segment.profile);
    const auto road_lateral = static_cast<float>((actor.pose.reverse ?
        -lane_offset : lane_offset) / road_half_width);
    product::Builder body{mesh,x,elevation,z,heading,road_activity_actor_visual_code,
        lighting_profile|(1U<<8U)|vehicle_material_paint,road_lighting_metadata(actor),
        road_lateral,static_cast<float>(actor.pose.segment_distance)};
    if (style == VehicleVisualStyle::Sedan)
        product::liftback::append(body,color,actor.travelled_metres,actor.steering,lod);
    else if (style == VehicleVisualStyle::Kei || style == VehicleVisualStyle::Hatchback ||
        style == VehicleVisualStyle::Wagon)
        product::passenger_fleet::append(body,static_cast<std::uint8_t>(style),color,
            actor.travelled_metres,actor.steering,lod);
    else
        product::commercial_fleet::append(body,static_cast<std::uint8_t>(style),color,
            actor.travelled_metres,actor.steering,lod);
}

bool append_flow_ribbon(RoadRenderMesh& mesh, const transport::RoadNetworkSource& source,
    const transport::RoadSourceSegment& segment, double alpha, double intensity,
    ActivityTerrain& terrain, const RoadRenderBounds* bounds,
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
    ActorGeometryMonitor geometry_monitor;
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
    DrivewayOpenings driveway_openings;
    std::weak_ptr<const std::vector<RoadDrivewayAccess>> driveway_snapshot;
    std::weak_ptr<const std::vector<RoadActivityRoadLayout>> driveway_layout_snapshot;
    bool driveway_layout_nonnull = false;
    std::uint64_t driveway_source_stamp = 0U;
    bool driveway_openings_valid = false;
    ActivityTerrainCache terrain;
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
        double steering = 0.0;
        double steering_time_seconds = -std::numeric_limits<double>::infinity();
    };
    // Motion is presentation state, not transport state.  Keeping it beside
    // the route cache means a traffic-statistics refresh can change an actor's
    // speed without recomputing its whole-world position from the new speed.
    // The latter made every refresh look like a rewind or teleport.
    std::unordered_map<std::uint64_t, ActorMotion> actor_motion;
    std::deque<std::uint64_t> actor_motion_order;
    std::unordered_map<std::uint32_t, std::shared_ptr<const RoadRenderMesh>> actor_templates;
    std::array<bool,7U> prewarmed_vehicle_styles{};
    std::array<bool,product::citizen_appearance_count> prewarmed_citizen_appearances{};
    std::unordered_map<std::uint64_t, LocalTrafficActor> local_actors;
    std::unordered_map<transport::RoadSourceNodeId, RoadJunctionTrafficControl> local_junctions;
    std::weak_ptr<const std::vector<RoadActivityRoadLayout>> junction_layouts;
    bool junction_layouts_nonnull = false;
    std::unordered_map<transport::RoadSourceNodeId,
        std::unordered_map<transport::RoadSegmentId,LocalCrosswalkService>> local_crosswalk_services;
    double local_time = std::numeric_limits<double>::quiet_NaN();
    RoadRenderBounds local_previous_bounds{};
    bool local_has_bounds = false;
    // FIFO bounds residency across arbitrary camera travel; eviction affects
    // only recomputation, never actor identity, route choice or simulation.
    static constexpr std::size_t maximum_routes = 16'384U;
    static constexpr std::size_t maximum_actor_motion = 65'536U;
    std::size_t route_limit = maximum_routes;
    std::size_t motion_limit = maximum_actor_motion;
};

RoadActivityCache::RoadActivityCache() : state_(std::make_unique<State>()) {}
RoadActivityCache::~RoadActivityCache() = default;
void RoadActivityCache::reset() { state_=std::make_unique<State>(); }

#include "engine/graphics/local_road_traffic.inl"

RoadActivityVisibility road_activity_visibility_for_camera(double world_height) noexcept {
    return {inverse_smooth_range(world_height, road_activity_individual_fade_start_height,
                road_activity_individual_fade_end_height),
        smooth_range(world_height, road_activity_flow_fade_start_height,
            road_activity_flow_fade_end_height)};
}

std::uint64_t road_activity_topology_hash(const RoadRenderMesh& mesh) noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    const auto mix = [&hash](std::uint64_t value) {
        hash ^= value;
        hash *= 1099511628211ULL;
    };
    mix(mesh.vertices.size());
    mix(mesh.indices.size());
    mix(mesh.structural_values.size());
    for (const auto index : mesh.indices) mix(index);
    for (const auto semantic : mesh.structural_values) mix(semantic);
    return hash;
}

std::uint64_t road_activity_actor_identity_signature(
    std::span<const std::uint64_t> ordered_actor_keys) noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    hash ^= ordered_actor_keys.size();
    hash *= 1099511628211ULL;
    for (const auto key : ordered_actor_keys) {
        hash ^= key;
        hash *= 1099511628211ULL;
    }
    return hash;
}

RoadRenderMesh build_representative_road_activity(
    const transport::RoadNetworkSource& source,
    std::span<const transport::RoadSegmentTrafficStats> statistics,
    double visual_time_seconds, const terrain::TerrainHeightfield* terrain,
    const RoadRenderBounds* render_bounds, RoadActivityConfig config,
    RoadActivityMetrics* output_metrics, RoadActivityCache* cache,
    RoadActorInstanceScene* output_instances, ActorGeometryContext* output_context) {
    RoadRenderMesh mesh;
    RoadActivityMetrics metrics{};
    const auto build_started = std::chrono::steady_clock::now();
    ActivityTerrain height_sampler{terrain, config.cache_centerlines};
    ActivitySource activity_source{source, config.cache_centerlines};
    if(config.road_layouts)for(const auto& layout:*config.road_layouts) {
        if(layout.total_width<2.0 || !std::isfinite(layout.total_width) ||
           !std::isfinite(layout.forward_lane_offset) || !std::isfinite(layout.reverse_lane_offset) ||
           !std::isfinite(layout.minimum_walk_offset) || !std::isfinite(layout.maximum_walk_offset) ||
           !std::isfinite(layout.sidewalk_height))continue;
        activity_source.layouts[layout.segment]=&layout;
        if(layout.corridor_runtime)activity_source.corridor_bindings[layout.segment]=layout.corridor_runtime.get();
    }
    auto* route_cache = cache != nullptr && config.cache_centerlines ? cache->state_.get() : nullptr;
    if (cache != nullptr && route_cache == nullptr) {
        DrivewayOpenings{}.swap(cache->state_->driveway_openings);
        cache->state_->driveway_snapshot.reset();
        cache->state_->driveway_layout_snapshot.reset();
        cache->state_->driveway_layout_nonnull = false;
        cache->state_->driveway_openings_valid = false;
    }
    if (route_cache != nullptr) {
        if(!same_snapshot(route_cache->junction_layouts, route_cache->junction_layouts_nonnull, config.road_layouts)) {
            route_cache->local_junctions.clear();
            route_cache->local_crosswalk_services.clear();
            route_cache->junction_layouts=config.road_layouts;
            route_cache->junction_layouts_nonnull=static_cast<bool>(config.road_layouts);
            for(auto& [id,resident]:route_cache->local_actors) {static_cast<void>(id);resident.cached_sidewalk.reset();}
        }
        // O(1), including replacement/rollback: saved version counters alone
        // cannot distinguish restored worlds with reused road IDs.
        const auto source_stamp = source.change_stamp();
        if (source_stamp != route_cache->source_stamp) {
            route_cache->routes.clear();
            route_cache->insertion_order.clear();
            route_cache->actor_motion.clear();
            route_cache->actor_motion_order.clear();
            route_cache->actor_templates.clear();
            route_cache->prewarmed_vehicle_styles.fill(false);
            route_cache->prewarmed_citizen_appearances.fill(false);
            route_cache->local_junctions.clear();
            route_cache->local_crosswalk_services.clear();
            // Road edits refresh paths and junction controls. Intact trips
            // retain their identity and accumulated distance through the edit.
            std::erase_if(route_cache->local_actors,[&](const auto& item) {
                for(std::size_t leg=0;leg<item.second.route.count;++leg)
                    if(!source.find_segment(item.second.route.legs[leg].segment))return true;
                return false;
            });
            route_cache->geometry = {};
            // Accommodate one active route per possible representative in this
            // scene, within fixed memory ceilings. The old 16K FIFO continually
            // evicted the next job's routes on large cities, yielding no hits.
            const auto scene_actors = std::min<std::size_t>(source.segments().size(),
                262'144U / 9U) * 9U;
            route_cache->route_limit = std::max(
                RoadActivityCache::State::maximum_routes, scene_actors);
            route_cache->motion_limit = std::max(
                RoadActivityCache::State::maximum_actor_motion, scene_actors);
            route_cache->geometry.entry_limit = std::clamp(source.segments().size(),
                ActivityGeometryCache::maximum_entries, std::size_t{65'536U});
            route_cache->geometry.byte_limit = std::max(ActivityGeometryCache::maximum_bytes,
                route_cache->geometry.entry_limit * 512U);
            route_cache->origin_query_valid = false;
            route_cache->origin_query_ids = {};
            route_cache->source_stamp = source_stamp;
        }
        activity_source.shared_paths = &route_cache->geometry;
        if (terrain != nullptr &&
            !terrain::terrain_generator_is_hachiyo(terrain->config().generator_version)) {
            route_cache->terrain.prepare(*terrain);
            height_sampler.persistent = &route_cache->terrain;
        }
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
            if (route_cache->routes.size() >= route_cache->route_limit) {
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
            if (route_cache->actor_motion.size() >= route_cache->motion_limit) {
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
    // Count limits are caller policy. In ordinary play their defaults are
    // unlimited, so every actor/ribbon produced by the bounded spatial query
    // remains eligible. Explicit zero and finite limits retain their useful
    // test/capture semantics.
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

    struct SelectedOrigin {
        transport::RoadSegmentId id;
        const transport::RoadSegmentTrafficStats* statistics;
        std::uint64_t priority;
    };
    std::vector<transport::RoadSegmentId> origin_ids;
    std::vector<SelectedOrigin> origins;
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
        origins.reserve(origin_ids.size());
        for (const auto id : origin_ids) {
            const auto* found = statistic_for(id);
            if (found != nullptr && !(found->combined_flow < config.minimum_visible_flow))
                origins.push_back({id, found, splitmix64(id ^ 0x4F524947494E5345ULL)});
        }
        const auto origin_order = [](const auto& left, const auto& right) {
            return left.priority != right.priority ? left.priority < right.priority : left.id < right.id;
        };
        if (config.cache_centerlines && origins.size() > config.maximum_origin_segments)
            std::partial_sort(origins.begin(), origins.begin() + config.maximum_origin_segments,
                origins.end(), origin_order);
        else std::sort(origins.begin(), origins.end(), origin_order);
        if (origins.size() > config.maximum_origin_segments)
            origins.resize(config.maximum_origin_segments);
    }

    // Japanese traffic is dominated by white, silver, grey, and black cars.
    // Equal-probability saturated paint made the inhabited fixture read like
    // a board game as soon as its warm-up activity became visible.
    constexpr std::array<std::array<float, 4>, 8U> vehicle_colors{{
        {0.82F,0.82F,0.78F,1.0F}, {0.70F,0.72F,0.72F,1.0F},
        {0.52F,0.55F,0.56F,1.0F}, {0.11F,0.12F,0.13F,1.0F},
        {0.18F,0.20F,0.22F,1.0F}, {0.62F,0.64F,0.63F,1.0F},
        {0.48F,0.12F,0.10F,1.0F}, {0.08F,0.20F,0.34F,1.0F}}};


    std::vector<ActorCandidate> vehicle_candidates;
    std::vector<ActorCandidate> pedestrian_candidates;
    RoadRenderBounds local_seed_bounds{};
    const RoadRenderBounds* candidate_bounds=render_bounds;
    if(config.persistent_local_traffic && valid_bounds(render_bounds)) {
        local_seed_bounds={render_bounds->minimum_x-config.origin_query_margin,
            render_bounds->minimum_y-config.origin_query_margin,
            render_bounds->maximum_x+config.origin_query_margin,
            render_bounds->maximum_y+config.origin_query_margin};
        candidate_bounds=&local_seed_bounds;
    }
    vehicle_candidates.reserve(origins.size() * 6U);
    pedestrian_candidates.reserve(origins.size() * 3U);
    if (config.individual_visibility > 0.001) {
        for (const auto& origin : origins) {
            const auto segment_id = origin.id;
            const auto* segment = source.find_segment(segment_id);
            const auto* found = origin.statistics;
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
                // Stable driver variation breaks the identical-speed parade
                // while aggregate congestion still controls the whole flow.
                const double driving_pace=.86+.14*static_cast<double>(
                    (splitmix64(stable_id^0x445249564552ULL)>>8U)&255U)/255.0;
                auto speed = (4.5 + 9.5 *
                    (1.0 - std::clamp(traffic.combined_vc, 0.0, 1.0)))*driving_pace;
                // Direction is part of an actor's persistent identity.  A new
                // directional flow ratio affects newly observed actors, not
                // cars already on screen.
                const bool reverse = direction_for(stable_id, proposed_reverse);
                const auto route = route_for(*segment, reverse, stable_id,
                    config.maximum_route_legs);
                for(std::size_t leg=0;leg<route.count;++leg) {
                    const auto* layout=activity_source.layout(route.legs[leg].segment);
                    if(layout && std::isfinite(layout->maximum_speed_kmh) && layout->maximum_speed_kmh>0)
                        speed=std::min(speed,layout->maximum_speed_kmh/3.6);
                }
                RoutePose pose{};
                const auto phase = route.length *
                    phase_fraction;
                double previous_metres=phase;
                if(route_cache) {
                    const auto previous=route_cache->actor_motion.find(stable_id);
                    if(previous!=route_cache->actor_motion.end())previous_metres=previous->second.travelled_metres;
                    else previous_metres=visual_time_seconds*speed+phase;
                }
                const auto motion = motion_for(stable_id, reverse, phase, speed);
                if (!sample_route(activity_source, route, motion.travelled_metres, pose) ||
                    !within_bounds(pose.sample.point, candidate_bounds)) continue;
                const auto alpha = config.individual_visibility * (config.persistent_local_traffic?1.:
                    pose.endpoint_alpha*boundary_alpha(pose.sample.point, render_bounds,
                        config.boundary_fade_distance));
                if (alpha < 0.01) continue;
                const auto color_index = static_cast<std::size_t>(splitmix64(stable_id) %
                    vehicle_colors.size());
                const bool freight = splitmix64(stable_id ^ 0x46524549474854ULL) % 5U == 0U;
                const auto family = splitmix64(stable_id ^ 0x4341525354594C45ULL) % 20U;
                const auto commercial = splitmix64(stable_id ^ 0x545255434BULL) % 10U;
                const auto style = static_cast<std::uint8_t>(freight ?
                    commercial < 5U ? VehicleVisualStyle::Van :
                    commercial < 9U ? VehicleVisualStyle::KeiTruck : VehicleVisualStyle::Truck :
                    family < 5U ? VehicleVisualStyle::Kei :
                    family < 11U ? VehicleVisualStyle::Hatchback :
                    family < 16U ? VehicleVisualStyle::Sedan : VehicleVisualStyle::Wagon);
                const auto paint = style == static_cast<std::uint8_t>(VehicleVisualStyle::Sedan) ?
                    liftback_paint_for_id(stable_id).color :
                    freight && (style == static_cast<std::uint8_t>(VehicleVisualStyle::Van) ||
                    style == static_cast<std::uint8_t>(VehicleVisualStyle::KeiTruck)) ?
                    vehicle_colors[static_cast<std::size_t>(splitmix64(stable_id) & 1U)] :
                    vehicle_colors[color_index];
                vehicle_candidates.push_back({stable_id, splitmix64(stable_id ^ 0x5052494F52495459ULL),
                    segment_id, pose, alpha, false, freight, style, paint});
                auto& candidate=vehicle_candidates.back();
                candidate.travelled_metres=motion.travelled_metres;
                candidate.origin_reverse=reverse;
                candidate.destination_segment=route.count>0U ? route.legs[route.count-1U].segment : segment_id;
                candidate.speed_metres_per_second=speed;
                candidate.previous_travelled_metres=previous_metres;
                candidate.phase_metres=phase;
                apply_actor_road_layout(candidate,activity_source);
                if(!config.persistent_local_traffic || !route_cache) {
                    RoutePose ahead{}, behind{};
                    if(sample_route(activity_source,route,candidate.travelled_metres+.75,ahead) &&
                       sample_route(activity_source,route,candidate.travelled_metres-.75,behind)) {
                        const auto& a=ahead.sample.tangent; const auto& b=behind.sample.tangent;
                        const auto curvature=std::atan2(b.x*a.y-b.y*a.x,b.x*a.x+b.y*a.y)/1.5;
                        candidate.steering=std::clamp(std::atan(curvature*vehicle_dimensions(candidate).wheelbase),-.48,.48);
                    }
                    if(route_cache && config.smooth_vehicle_steering) {
                        if (const auto motion_it = route_cache->actor_motion.find(stable_id);
                            motion_it != route_cache->actor_motion.end()) {
                            auto& accepted = motion_it->second;
                            if(visual_time_seconds>=accepted.steering_time_seconds) {
                                if(std::isfinite(accepted.steering_time_seconds))
                                    accepted.steering+=std::clamp(candidate.steering-accepted.steering,
                                        -.8*(visual_time_seconds-accepted.steering_time_seconds),
                                        .8*(visual_time_seconds-accepted.steering_time_seconds));
                                else accepted.steering=candidate.steering;
                                accepted.steering_time_seconds=visual_time_seconds;
                                candidate.steering=accepted.steering;
                            }
                        }
                        // A historical request is a deterministic sample,
                        // never the front-axle pose accepted in its future.
                    }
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
                double previous_metres=visual_time_seconds*walking_speed+phase;
                if(route_cache) {
                    const auto previous=route_cache->actor_motion.find(stable_id);
                    if(previous!=route_cache->actor_motion.end())
                        previous_metres=previous->second.travelled_metres;
                }
                const auto motion = motion_for(stable_id, false, phase, walking_speed);
                if (!sample_route(activity_source, route, motion.travelled_metres, pose) ||
                    !within_bounds(pose.sample.point, candidate_bounds)) continue;
                const auto alpha = config.individual_visibility * (config.persistent_local_traffic?1.:
                    pose.endpoint_alpha*boundary_alpha(pose.sample.point, render_bounds,
                        config.boundary_fade_distance));
                if (alpha < 0.01) continue;
                const auto appearance = product::citizen_appearance_for_id(stable_id);
                pedestrian_candidates.push_back({stable_id,
                    splitmix64(stable_id ^ 0x5045445052494FULL), segment_id, pose, alpha,
                    true, false, 0U, product::citizen_palettes[appearance].clothes});
                pedestrian_candidates.back().travelled_metres=motion.travelled_metres;
                pedestrian_candidates.back().previous_travelled_metres=previous_metres;
                pedestrian_candidates.back().phase_metres=phase;
                pedestrian_candidates.back().destination_segment=route.count>0U ? route.legs[route.count-1U].segment : segment_id;
                pedestrian_candidates.back().speed_metres_per_second=walking_speed;
                apply_actor_road_layout(pedestrian_candidates.back(),activity_source);
                if (route.count > 1U) ++metrics.multi_segment_trip_count;
            }
        }
    }

    if(config.persistent_local_traffic && route_cache)
        update_local_traffic(*route_cache,activity_source,height_sampler,config,render_bounds,
            visual_time_seconds,vehicle_candidates,pedestrian_candidates,metrics,route_for);

    if(config.crossing_controls && !config.crossing_controls->empty() &&
       !config.persistent_local_traffic) {
        for(auto* candidates:{&vehicle_candidates,&pedestrian_candidates}) {
        struct CrossingArrival {
            std::size_t actor=0U,control=0U;
            bool reverse=false;
            double stop_distance=0.0,remaining=0.0;
            AnalyticalRoute route{};
        };
        std::vector<CrossingArrival> arrivals;
        for(std::size_t index=0;index<candidates->size();++index) {
            const auto& actor=(*candidates)[index];
            const auto* origin=source.find_segment(actor.origin_segment);
            if(!origin)continue;
            const auto route=route_for(*origin,actor.origin_reverse,actor.stable_id,config.maximum_route_legs);
            if(route.length<=0.0)continue;
            CrossingArrival selected{};selected.actor=index;selected.remaining=125.0;selected.route=route;
            bool found=false;
            double leg_start=0.0;
            for(std::size_t leg=0;leg<route.count;++leg) {
                for(std::size_t control=0;control<config.crossing_controls->size();++control) {
                    const auto& gate=(*config.crossing_controls)[control];
                    if(!gate.blocked || gate.segment!=route.legs[leg].segment ||
                       !std::isfinite(gate.station_metres) || !std::isfinite(gate.protected_half_length) ||
                       gate.protected_half_length<0.0 || gate.station_metres<0.0 ||
                       gate.station_metres>route.legs[leg].length)continue;
                    const auto margin=gate.protected_half_length+
                        (actor.pedestrian?.4:vehicle_dimensions(actor).length*.5)+.6;
                    const auto local=route.legs[leg].reverse?
                        route.legs[leg].length-gate.station_metres-margin:gate.station_metres-margin;
                    // At a split/node the stop line may lie on the preceding
                    // route leg. Only a line before this route's own origin is
                    // already passed; sample_route resolves upstream legs.
                    if(leg_start+local<0.0 || local>route.legs[leg].length)continue;
                    double stop=leg_start+local+std::floor(actor.previous_travelled_metres/route.length)*route.length;
                    if(stop<actor.previous_travelled_metres-1.e-5)stop+=route.length;
                    const auto remaining=stop-actor.previous_travelled_metres;
                    if(remaining<selected.remaining) {
                        selected.control=control;selected.reverse=route.legs[leg].reverse;
                        selected.stop_distance=stop;selected.remaining=remaining;found=true;
                    }
                }
                leg_start+=route.legs[leg].length;
            }
            if(found)arrivals.push_back(std::move(selected));
        }
        std::sort(arrivals.begin(),arrivals.end(),[&](const auto& a,const auto& b) {
            if(a.control!=b.control)return a.control<b.control;
            if(a.reverse!=b.reverse)return a.reverse<b.reverse;
            if(a.remaining!=b.remaining)return a.remaining<b.remaining;
            return (*candidates)[a.actor].stable_id<(*candidates)[b.actor].stable_id;
        });
        std::size_t previous_control=std::numeric_limits<std::size_t>::max();
        bool previous_reverse=false;
        double queue_back=0.0;
        for(const auto& arrival:arrivals) {
            auto& actor=(*candidates)[arrival.actor];
            if(arrival.control!=previous_control || arrival.reverse!=previous_reverse)queue_back=0.0;
            previous_control=arrival.control;previous_reverse=arrival.reverse;
            const auto target=arrival.stop_distance-queue_back;
            // Cars already inside the crossing clear it; approaching cars
            // never reverse to populate a queue. Their accepted motion stays
            // at the stop position, so opening resumes without a catch-up jump.
            const auto accepted=std::min(actor.travelled_metres,
                std::max(actor.previous_travelled_metres,target));
            if(actor.travelled_metres>=target-1.e-7) {
                actor.travelled_metres=accepted;
                actor.speed_metres_per_second=0.0;
                sample_route(activity_source,arrival.route,accepted,actor.pose);
                apply_actor_road_layout(actor,activity_source);
                if(route_cache) {
                    const auto motion=route_cache->actor_motion.find(actor.stable_id);
                    if(motion!=route_cache->actor_motion.end() &&
                       visual_time_seconds>=motion->second.visual_time_seconds) {
                        motion->second.travelled_metres=accepted;
                        motion->second.distance_offset=accepted-visual_time_seconds*
                            motion->second.speed_metres_per_second-actor.phase_metres;
                    }
                }
            }
            queue_back+=actor.pedestrian?.8:vehicle_dimensions(actor).length+2.5;
        }
        }
    }
    metrics.candidate_vehicle_count = vehicle_candidates.size();
    metrics.candidate_pedestrian_count = pedestrian_candidates.size();
    const auto candidates_finished = std::chrono::steady_clock::now();
    metrics.candidate_ms = std::chrono::duration<double, std::milli>(
        candidates_finished - build_started).count();
    const auto priority_order = [](const ActorCandidate& left, const ActorCandidate& right) {
        return left.priority != right.priority ? left.priority < right.priority :
            left.stable_id < right.stable_id;
    };
    std::sort(vehicle_candidates.begin(), vehicle_candidates.end(), priority_order);
    std::sort(pedestrian_candidates.begin(), pedestrian_candidates.end(), priority_order);
    if (config.persistent_local_traffic) {
        // This presentation pass never rejects a persistent trip, even when
        // no route cache is present, so its collision grid cannot change the
        // result. Cached local traffic owns its physical safety pass above.
        // Keep the same sorted prefix and terrain-cache sampling sequence.
        const auto count = std::min(config.maximum_vehicles, vehicle_candidates.size());
        for (std::size_t index = 0U; index < count; ++index)
            static_cast<void>(vehicle_footprint(vehicle_candidates[index], height_sampler, true));
        vehicle_candidates.resize(count);
    } else {
        std::vector<ActorCandidate> separated_vehicles;
        std::vector<VehicleFootprint> occupied_vehicle_space;
        std::vector<std::size_t> last_collision_test;
        std::size_t collision_generation = 0U;
        // Exact broad phase for unlimited presentation actors. Priority order and
        // the oriented-box narrow phase remain unchanged, but distant vehicles no
        // longer make separation quadratic in the visible population.
        constexpr double separation_cell_size = 8.0;
        constexpr auto no_occupant = std::numeric_limits<std::size_t>::max();
        struct CellOccupant { std::size_t vehicle, next; };
        // One contiguous entry stream replaces a separately allocated vector for
        // each spatial cell. The same footprints and exact narrow phase decide
        // acceptance; only broad-phase storage and traversal order change.
        std::unordered_map<std::uint64_t, std::size_t> occupied_cells;
        std::vector<CellOccupant> cell_occupants;
        occupied_cells.reserve(vehicle_candidates.size() * 2U);
        cell_occupants.reserve(vehicle_candidates.size() * 4U);
        const auto footprint_cells = [&](const VehicleFootprint& footprint, auto&& visit) {
            const auto extent_x = footprint.half_length * std::abs(footprint.axis_x) +
                footprint.half_width * std::abs(footprint.axis_z);
            const auto extent_z = footprint.half_length * std::abs(footprint.axis_z) +
                footprint.half_width * std::abs(footprint.axis_x);
            const auto minimum_x = static_cast<std::int32_t>(std::floor(
                (footprint.x - extent_x) / separation_cell_size));
            const auto maximum_x = static_cast<std::int32_t>(std::floor(
                (footprint.x + extent_x) / separation_cell_size));
            const auto minimum_z = static_cast<std::int32_t>(std::floor(
                (footprint.z - extent_z) / separation_cell_size));
            const auto maximum_z = static_cast<std::int32_t>(std::floor(
                (footprint.z + extent_z) / separation_cell_size));
            for (auto z = minimum_z; z <= maximum_z; ++z)
                for (auto x = minimum_x; x <= maximum_x; ++x)
                    visit((static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32U) |
                        static_cast<std::uint32_t>(z));
        };
        separated_vehicles.reserve(std::min(config.maximum_vehicles,
            vehicle_candidates.size()));
        occupied_vehicle_space.reserve(separated_vehicles.capacity());
        last_collision_test.reserve(separated_vehicles.capacity());
        for (const auto& candidate : vehicle_candidates) {
            if (separated_vehicles.size() >= config.maximum_vehicles) break;
            ++collision_generation;
            const auto footprint = vehicle_footprint(candidate, height_sampler, true);
            bool collision = false;
            footprint_cells(footprint, [&](std::uint64_t cell) {
                if (collision) return;
                const auto found = occupied_cells.find(cell);
                if (found == occupied_cells.end()) return;
                for (auto entry = found->second; entry != no_occupant;
                    entry = cell_occupants[entry].next) {
                    const auto occupied = cell_occupants[entry].vehicle;
                    // Adjacent cells frequently contain the same long vehicle.
                    // Its pure overlap predicate only needs evaluating once.
                    if (last_collision_test[occupied] == collision_generation) continue;
                    last_collision_test[occupied] = collision_generation;
                    if (overlaps(footprint, occupied_vehicle_space[occupied])) {
                        collision = true;
                        break;
                    }
                }
            });
            if (collision && !config.persistent_local_traffic) {
                ++metrics.collision_rejected_vehicle_count;
                continue;
            }
            separated_vehicles.push_back(candidate);
            occupied_vehicle_space.push_back(footprint);
            last_collision_test.push_back(0U);
            const auto occupied_index = occupied_vehicle_space.size() - 1U;
            footprint_cells(footprint, [&](std::uint64_t cell) {
                auto [head, inserted] = occupied_cells.try_emplace(cell, no_occupant);
                cell_occupants.push_back({occupied_index, head->second});
                head->second = cell_occupants.size() - 1U;
            });
        }
        vehicle_candidates = std::move(separated_vehicles);
    }
    if (pedestrian_candidates.size() > config.maximum_pedestrians)
        pedestrian_candidates.resize(config.maximum_pedestrians);
    if(config.driveway_accesses && !config.driveway_accesses->empty()) {
        constexpr std::size_t driveway_retained_limit = 65'536U;
        constexpr std::size_t driveway_bucket_limit = 131'072U;
        const bool driveway_cacheable = route_cache != nullptr &&
            config.driveway_accesses->size() <= driveway_retained_limit &&
            config.driveway_accesses->capacity() <= driveway_retained_limit;
        if(driveway_cacheable) {
            if(!route_cache->driveway_openings_valid ||
                route_cache->driveway_source_stamp != source.change_stamp() ||
                !same_snapshot(route_cache->driveway_snapshot, true, config.driveway_accesses) ||
                !same_snapshot(route_cache->driveway_layout_snapshot, route_cache->driveway_layout_nonnull,
                    config.road_layouts)) {
                auto projected = project_driveway_openings(activity_source, *config.driveway_accesses);
                std::size_t capacity = 0U;
                bool bounded = projected.size() <= driveway_retained_limit &&
                    projected.bucket_count() <= driveway_bucket_limit;
                for (const auto& [segment, openings] : projected) {
                    static_cast<void>(segment);
                    if (openings.capacity() > driveway_retained_limit - capacity) {
                        bounded = false;
                        break;
                    }
                    capacity += openings.capacity();
                }
                DrivewayOpenings{}.swap(route_cache->driveway_openings);
                route_cache->driveway_snapshot.reset();
                route_cache->driveway_layout_snapshot.reset();
                route_cache->driveway_layout_nonnull = false;
                route_cache->driveway_openings_valid = false;
                if (!bounded) {
                    follow_driveway_sidewalks(pedestrian_candidates, activity_source, projected);
                } else {
                    route_cache->driveway_openings = std::move(projected);
                    route_cache->driveway_snapshot = config.driveway_accesses;
                    route_cache->driveway_layout_snapshot = config.road_layouts;
                    route_cache->driveway_layout_nonnull = static_cast<bool>(config.road_layouts);
                    route_cache->driveway_source_stamp = source.change_stamp();
                    route_cache->driveway_openings_valid = true;
                }
            }
            if (route_cache->driveway_openings_valid)
                follow_driveway_sidewalks(pedestrian_candidates, activity_source, route_cache->driveway_openings);
        } else {
            if(route_cache != nullptr) {
                DrivewayOpenings{}.swap(route_cache->driveway_openings);
                route_cache->driveway_snapshot.reset();
                route_cache->driveway_layout_snapshot.reset();
                route_cache->driveway_layout_nonnull = false;
                route_cache->driveway_openings_valid = false;
            }
            const auto openings = project_driveway_openings(activity_source, *config.driveway_accesses);
            follow_driveway_sidewalks(pedestrian_candidates, activity_source, openings);
        }
    } else if(route_cache != nullptr) {
        DrivewayOpenings{}.swap(route_cache->driveway_openings);
        route_cache->driveway_snapshot.reset();
        route_cache->driveway_layout_snapshot.reset();
        route_cache->driveway_layout_nonnull = false;
        route_cache->driveway_openings_valid = false;
    }
    const auto separation_finished = std::chrono::steady_clock::now();
    metrics.separation_ms = std::chrono::duration<double, std::milli>(
        separation_finished - candidates_finished).count();
    const auto actor_count = vehicle_candidates.size() + pedestrian_candidates.size();
    const auto actor_at = [&](std::size_t index) -> const ActorCandidate& {
        return index < vehicle_candidates.size() ? vehicle_candidates[index] :
            pedestrian_candidates[index - vehicle_candidates.size()];
    };
    const bool bounded_baked_geometry=config.camera_lod_reference_valid &&
        std::isfinite(config.camera_lod_x) && std::isfinite(config.camera_lod_z);
    const auto bounds_distance = [&](const ActorCandidate& actor) {
        if (!valid_bounds(render_bounds)) return 0.0;
        return std::hypot(actor.pose.sample.point.x -
            (render_bounds->minimum_x + render_bounds->maximum_x) * .5,
            actor.pose.sample.point.y - (render_bounds->minimum_y + render_bounds->maximum_y) * .5);
    };
    const auto camera_distance = [&](const ActorCandidate& actor) {
        return config.camera_lod_reference_valid ?
            std::hypot(actor.pose.sample.point.x-config.camera_lod_x,
                actor.pose.sample.point.y-config.camera_lod_z) : bounds_distance(actor);
    };
    const auto actor_lod = [&](const ActorCandidate& actor) {
        if (config.camera_lod_viewport_height != 0U)
            return road_actor_projected_lod(camera_distance(actor), actor.pedestrian, config);
        return road_actor_instance_lod_near_camera(
            valid_bounds(render_bounds) ? bounds_distance(actor) : camera_distance(actor),
            camera_distance(actor),actor.pedestrian);
    };
    if (output_instances != nullptr) {
        *output_instances = {};
        output_instances->actor_count = actor_count;
        const auto create_actor_template = [&](const ActorCandidate& actor,std::uint32_t lod,
            std::uint32_t phase,std::uint32_t appearance,std::uint32_t steering_phase,
            bool authored_template) -> std::shared_ptr<const RoadRenderMesh> {
            auto template_actor = actor;
            // A shared pose is canonical for its key, never whichever
            // actor happened to populate the cache first. Fewer phases
            // at distance keep the realized citizen cache to 140 meshes.
            if (actor.pedestrian) template_actor.travelled_metres =
                product::citizen_gait_metres(phase,lod);
            // Both wheel rotation and steering are canonical for this
            // cache key. No first car can imprint its turn on others.
            if (!actor.pedestrian) {
                template_actor.travelled_metres = (static_cast<double>(phase) + .5) / 1.25;
                template_actor.steering = (static_cast<double>(steering_phase) - 4.) * .12;
            }
            auto mutable_template = std::make_shared<RoadRenderMesh>();
            if (authored_template)
                *mutable_template = *config.authored_pedestrians->lods[lod];
            else if (actor.pedestrian) {
                // Build a shared citizen directly in its own frame.
                // World float coordinates and packed world normals
                // lose precision when translated/rotated back at a
                // distant first actor. Keep the existing road-light
                // metadata, with fade supplied only by the instance.
                const auto& segment=*actor.pose.segment;
                const auto road_half_width=(actor.road_width>0?
                    actor.road_width:profile_width(segment.profile))*.5;
                const auto offset=actor_pedestrian_offset(actor);
                const auto original_offset=actor.pose.reverse?-offset:offset;
                product::Builder person{*mutable_template,0,0,0,0,
                    road_activity_actor_visual_code,road_visual_profile_code(segment.profile),
                    road_lighting_metadata(actor),static_cast<float>(std::clamp(
                        original_offset/road_half_width,-1.25,1.25)),
                    static_cast<float>(actor.pose.segment_distance)};
                product::append_citizen(person,template_actor.travelled_metres,
                    appearance,lod);
            }
            else
                append_actor(*mutable_template, template_actor, height_sampler, lod);
            if (!actor.pedestrian && lod>=1U && mutable_template->vertices.size()>=256U)
                (void)weld_actor_mesh_vertices(*mutable_template);
            const auto& sample=actor.pose.sample;
            const auto& segment=*actor.pose.segment;
            const auto lateral=actor.pedestrian?actor_pedestrian_offset(actor):actor_lane_offset(actor);
            const auto x=sample.point.x-sample.tangent.y*lateral;
            const auto z=sample.point.y+sample.tangent.x*lateral;
            const auto elevation=visual_elevation(segment,sample,height_sampler)+
                (actor.pedestrian?actor.sidewalk_height:0.0);
            const auto yaw=std::atan2(sample.tangent.y,sample.tangent.x);
            if (!authored_template && !actor.pedestrian) {
                const auto cosine = std::cos(yaw), sine = std::sin(yaw);
                std::size_t vertex_index = 0U;
                for (auto& vertex : mutable_template->vertices) {
                    const auto dx = static_cast<double>(vertex.position[0]) - x;
                    const auto dz = static_cast<double>(vertex.position[2]) - z;
                    vertex.position[0] = static_cast<float>(dx * cosine + dz * sine);
                    vertex.position[1] -= static_cast<float>(elevation);
                    vertex.position[2] = static_cast<float>(-dx * sine + dz * cosine);
                    if ((vertex.road_flags & (1U << 15U)) != 0U) {
                        const auto unpack = [&](unsigned shift) {
                            return static_cast<double>((vertex.road_profile >> shift) & 1023U) *
                                (2.0 / 1023.0) - 1.0;
                        };
                        const auto nx = unpack(0U), ny = unpack(10U), nz = unpack(20U);
                        const auto local_x = nx * cosine + nz * sine;
                        const auto local_z = -nx * sine + nz * cosine;
                        const auto pack = [](double value) {
                            return static_cast<std::uint32_t>(std::lround(
                                std::clamp(value * 0.5 + 0.5, 0.0, 1.0) * 1023.0));
                        };
                        vertex.road_profile = pack(local_x) | (pack(ny) << 10U) |
                            (pack(local_z) << 20U);
                    }
                    if (!actor.pedestrian && vertex_index < mutable_template->structural_values.size() &&
                        mutable_template->structural_values[vertex_index] == road_activity_actor_visual_code &&
                        vehicle_material_from(vertex.road_flags) == vehicle_material_paint) {
                        // Templates are shared by every palette colour. Retain
                        // authored per-part shading (for example the darker
                        // roof) as a multiplier, not the first actor's paint.
                        for (std::size_t channel = 0; channel < 3U; ++channel)
                            vertex.color[channel] /= std::max(actor.color[channel], 0.001F);
                    }
                    vertex.color[3] = actor.alpha > 0.0 ?
                        static_cast<float>(vertex.color[3] / actor.alpha) : 1.0F;
                    ++vertex_index;
                }
            }
            ++metrics.actor_template_builds;
            return mutable_template;
        };
        std::array<const ActorCandidate*,7U> vehicle_families{};
        std::array<const ActorCandidate*,product::citizen_appearance_count> citizen_families{};
        std::unordered_map<std::uint32_t, std::size_t> group_by_key;
        group_by_key.reserve(road_actor_template_count);
        std::vector<std::size_t> instance_order;
        instance_order.reserve(actor_count);
        for (std::size_t index = 0; index < actor_count; ++index)
            instance_order.push_back(index);
        if (config.authored_pedestrians) {
            // Allocate the detailed representation to the nearest people.
            // Route priority remains intact for candidate selection above.
            std::sort(instance_order.begin() + vehicle_candidates.size(),
                instance_order.end(), [&](std::size_t left, std::size_t right) {
                    const auto a = camera_distance(actor_at(left));
                    const auto b = camera_distance(actor_at(right));
                    return a != b ? a < b : actor_at(left).stable_id < actor_at(right).stable_id;
                });
        }
        std::size_t authored_near_count = 0U;
        std::size_t authored_mid_count = 0U;
        for (std::size_t index = 0; index < actor_count; ++index) {
            const auto& actor = actor_at(instance_order[index]);
            auto lod = actor_lod(actor);
            const auto phase = actor.pedestrian ? product::citizen_gait_phase(actor.travelled_metres,lod) :
                static_cast<std::uint32_t>(std::floor(actor.travelled_metres * 1.25)) & 3U;
            const auto appearance = actor.pedestrian ? product::citizen_appearance_for_id(actor.stable_id) : 0U;
            if(config.prewarm_instance_lods && route_cache) {
                if(actor.pedestrian) citizen_families[appearance]=&actor;
                else if(actor.vehicle_style<vehicle_families.size()) vehicle_families[actor.vehicle_style]=&actor;
            }
            const auto steering_phase = static_cast<std::uint32_t>(std::clamp(
                std::lround(actor.steering / .12) + 4L, 0L, 8L));
            const auto semantic_key = actor.pedestrian ?
                road_actor_vehicle_templates_per_lod +
                    (config.authored_pedestrians ? 0U : appearance * product::citizen_gait_phase_count + phase) :
                static_cast<std::uint32_t>(actor.vehicle_style) * road_actor_vehicle_templates_per_style +
                    steering_phase * 4U + phase;
            if (config.authored_pedestrians && actor.pedestrian) {
                if (lod == 0U && authored_near_count >=
                    config.maximum_authored_near_pedestrians) lod = 1U;
                if (lod == 1U && authored_mid_count >=
                    config.maximum_authored_mid_pedestrians) lod = 2U;
                if (lod == 0U) ++authored_near_count;
                else if (lod == 1U) ++authored_mid_count;
            }
            ++metrics.instance_lod_counts[lod];
            if (config.authored_pedestrians && actor.pedestrian)
                ++metrics.authored_pedestrian_lod_counts[lod];
            const auto key = config.authored_pedestrians && actor.pedestrian ?
                road_actor_authored_pedestrian_base + lod :
                semantic_key + lod * road_actor_templates_per_lod;
            auto [found, inserted] = group_by_key.try_emplace(key,
                output_instances->groups.size());
            const bool authored_template = actor.pedestrian &&
                static_cast<bool>(config.authored_pedestrians);
            if (inserted) {
                RoadActorInstanceGroup group;
                group.template_key = key;
                if (route_cache != nullptr) {
                    const auto cached = route_cache->actor_templates.find(key);
                    if (cached != route_cache->actor_templates.end())
                        group.geometry = cached->second;
                    else {
                        group.geometry = create_actor_template(actor,lod,phase,appearance,steering_phase,authored_template);
                        route_cache->actor_templates[key] = group.geometry;
                    }
                } else {
                    group.geometry = create_actor_template(actor,lod,phase,appearance,steering_phase,authored_template);
                }
                output_instances->groups.push_back(std::move(group));
            }
            const auto& sample = actor.pose.sample;
            const auto& segment = *actor.pose.segment;
            const auto lane_offset = actor_lane_offset(actor);
            const auto lateral = actor.pedestrian ?
                actor_pedestrian_offset(actor) : lane_offset;
            const auto x = sample.point.x - sample.tangent.y * lateral;
            const auto z = sample.point.y + sample.tangent.x * lateral;
            const auto elevation = visual_elevation(segment, sample, height_sampler) +
                (actor.pedestrian ? actor.sidewalk_height : 0.0);
            const auto yaw = std::atan2(sample.tangent.y, sample.tangent.x);
            auto& group = output_instances->groups[found->second];
            RoadActorInstance instance;
            instance.stable_id = actor.stable_id;
            instance.origin_segment = actor.origin_segment;
            instance.current_segment = actor.pose.segment->id;
            instance.destination_segment = actor.destination_segment;
            instance.speed_kmh = static_cast<float>(actor.speed_metres_per_second * 3.6);
            instance.position = {static_cast<float>(x), static_cast<float>(elevation),
                static_cast<float>(z)};
            instance.yaw = static_cast<float>(yaw);
            instance.previous_position = instance.position;
            instance.previous_yaw = instance.yaw;
            instance.tint = actor.color;
            // Pedestrian templates are already keyed by complete appearance;
            // preserve authored skin, hair and accessory colours.
            if (actor.pedestrian)
                instance.tint[0] = instance.tint[1] = instance.tint[2] = 1.0F;
            instance.tint[3] = static_cast<float>(actor.alpha);
            if (authored_template) {
                const auto quantize_phase = [](double metres) {
                    const double cycle = metres / product::pedestrian_stride;
                    const double fraction = cycle - std::floor(cycle);
                    return static_cast<std::uint32_t>(std::lround(fraction * 65535.0));
                };
                instance.gait_phases = quantize_phase(actor.previous_travelled_metres) |
                    (quantize_phase(actor.travelled_metres) << 16U);
            }
            group.instances.push_back(instance);
        }
        if(config.prewarm_instance_lods && route_cache) {
            const auto generated_before=metrics.actor_template_builds;
            // Warm only families actually present in this scene, but every
            // supported LOD, wheel pose and steering pose in each family. The
            // camera can then change LOD without discovering a new template.
            for(std::uint32_t style=0U;style<vehicle_families.size();++style) {
                const auto* actor=vehicle_families[style];
                if(!actor || route_cache->prewarmed_vehicle_styles[style])continue;
                for(std::uint32_t lod=0U;lod<3U;++lod)
                    for(std::uint32_t steering=0U;steering<road_actor_vehicle_steering_count;++steering)
                        for(std::uint32_t phase=0U;phase<4U;++phase) {
                            const auto key=lod*road_actor_templates_per_lod+
                                style*road_actor_vehicle_templates_per_style+steering*4U+phase;
                            if(!route_cache->actor_templates.contains(key))
                                route_cache->actor_templates[key]=create_actor_template(*actor,lod,phase,0U,steering,false);
                        }
                route_cache->prewarmed_vehicle_styles[style]=true;
            }
            for(std::uint32_t appearance=0U;appearance<citizen_families.size();++appearance) {
                const auto* actor=citizen_families[appearance];
                if(!actor || config.authored_pedestrians || route_cache->prewarmed_citizen_appearances[appearance])continue;
                for(std::uint32_t lod=0U;lod<3U;++lod)
                    for(std::uint32_t phase=0U;phase<(product::citizen_gait_phase_count>>lod);++phase) {
                        const auto key=lod*road_actor_templates_per_lod+road_actor_vehicle_templates_per_lod+
                            appearance*product::citizen_gait_phase_count+phase;
                        if(!route_cache->actor_templates.contains(key))
                            route_cache->actor_templates[key]=create_actor_template(*actor,lod,phase,appearance,4U,false);
                    }
                route_cache->prewarmed_citizen_appearances[appearance]=true;
            }
            if(config.authored_pedestrians)
                for(std::uint32_t lod=0U;lod<3U;++lod)
                    route_cache->actor_templates[road_actor_authored_pedestrian_base+lod]=config.authored_pedestrians->lods[lod];
            metrics.actor_template_prewarm_builds=metrics.actor_template_builds-generated_before;
            // Geometry-only groups are deliberately empty: preload the exact
            // future representation without creating/drawing additional actors.
            for(std::uint32_t key=0U;key<road_actor_template_count;++key) {
                const auto cached=route_cache->actor_templates.find(key);
                if(cached==route_cache->actor_templates.end() || group_by_key.contains(key))continue;
                group_by_key.emplace(key,output_instances->groups.size());
                output_instances->groups.push_back({key,cached->second,{}});
            }
        }
        if(route_cache)metrics.resident_actor_templates=route_cache->actor_templates.size();
        if (config.authored_pedestrians &&
            !group_by_key.contains(road_actor_authored_pedestrian_base + 2U)) {
            // The far silhouette also serves as the near NPC's shadow proxy.
            // Keep its GPU geometry resident even when this view has no far NPC.
            RoadActorInstanceGroup proxy;
            proxy.template_key = road_actor_authored_pedestrian_base + 2U;
            proxy.geometry = config.authored_pedestrians->lods[2U];
            output_instances->groups.push_back(std::move(proxy));
        }
    }
    // Opt-in staging probe for the intermittent packed-normal invariant.
    // It validates the bytes without repairing or otherwise changing them.
    const bool diagnose_geometry=[] {
#ifdef _MSC_VER
        char* value=nullptr;
        std::size_t length=0U;
        const auto result=_dupenv_s(&value,&length,"METROPLEX_DIAGNOSE_ACTOR_GEOMETRY");
        const bool enabled=result==0 && value!=nullptr && length>1U;
        std::free(value);
        return enabled;
#else
        return std::getenv("METROPLEX_DIAGNOSE_ACTOR_GEOMETRY")!=nullptr;
#endif
    }();
    const auto geometry_diagnostics=[&] {
        if (!diagnose_geometry) return actor_geometry_diagnostics::Config{};
        const auto environment=[](const char* name) -> std::optional<std::string> {
#ifdef _MSC_VER
            char* value=nullptr;
            std::size_t length=0U;
            const auto result=_dupenv_s(&value,&length,name);
            std::optional<std::string> text;
            if (result==0 && value!=nullptr) text=std::string(value);
            std::free(value);
            return text;
#else
            const auto* value=std::getenv(name);
            return value==nullptr ? std::nullopt : std::optional<std::string>{value};
#endif
        };
        const auto workers=environment("METROPLEX_ACTOR_GEOMETRY_WORKERS");
        const auto worker=environment("METROPLEX_ACTOR_GEOMETRY_WATCH_WORKER");
        const auto vertex=environment("METROPLEX_ACTOR_GEOMETRY_WATCH_VERTEX");
        const auto view=[](const std::optional<std::string>& value) -> std::optional<std::string_view> {
            return value ? std::optional<std::string_view>{*value} : std::nullopt;
        };
        return actor_geometry_diagnostics::parse_config(view(workers),view(worker),view(vertex));
    }();
    const auto validate_geometry=[&](const RoadRenderMesh& value,std::size_t first,
        const char* stage,std::size_t actor,std::optional<std::size_t> worker=std::nullopt) {
        if (!diagnose_geometry) return;
        for (auto vertex=first;vertex<value.vertices.size();++vertex) {
            const auto& v=value.vertices[vertex];
            if (v.road_profile==0U || (v.road_flags&product::smooth_normal_flag)!=0U) continue;
            std::ostringstream error;
            error<<"actor geometry staging failure stage="<<stage<<" actor="<<actor
                <<" vertex="<<vertex<<" size="<<value.vertices.size()
                <<" capacity="<<value.vertices.capacity()<<" generator="
                <<(terrain!=nullptr ? terrain->config().generator_version : 0U)
                <<" cache_centerlines="<<config.cache_centerlines
                <<" address="<<&v<<" base="<<value.vertices.data()
                <<std::hex<<" profile=0x"<<v.road_profile<<" flags=0x"<<v.road_flags;
            if (worker) error<<std::dec<<" worker="<<*worker;
            throw std::runtime_error(error.str());
        }
    };
    std::vector<std::size_t> emitted_actors;
    emitted_actors.reserve(actor_count);
    if (output_instances != nullptr) {
        for (std::size_t index=0;index<actor_count;++index) emitted_actors.push_back(index);
    } else if (!bounded_baked_geometry && actor_count>=64U) {
        // The no-camera export/reference path retains its original parallel
        // LOD0 emission and ordering; camera budgets are presentation policy.
        const auto workers=geometry_diagnostics.worker_count.value_or(
            std::clamp<std::size_t>(std::thread::hardware_concurrency()/2U,2U,8U));
        if (geometry_diagnostics.watch && geometry_diagnostics.watch->worker>=workers)
            throw std::invalid_argument("actor geometry watch worker exceeds the active worker count");
        if (geometry_diagnostics.worker_count || geometry_diagnostics.watch)
            std::clog<<"actor geometry diagnostic workers="<<workers<<" actors="<<actor_count
                <<" generator="<<(terrain!=nullptr ? terrain->config().generator_version : 0U)
                <<" cache_centerlines="<<config.cache_centerlines<<'\n';
        std::array<std::future<RoadRenderMesh>,8U> jobs;
        for (std::size_t i=0;i<workers;++i) {
            const auto begin=actor_count*i/workers,end=actor_count*(i+1)/workers;
            jobs[i]=std::async(std::launch::async,[&,begin,end,i] {
                RoadRenderMesh part;
                actor_geometry_diagnostics::VertexWatch watch(geometry_diagnostics,i,
                    {terrain!=nullptr ? terrain->config().generator_version : 0U,
                        config.cache_centerlines,visual_time_seconds});
                const auto cars=std::min(end,vehicle_candidates.size())-std::min(begin,vehicle_candidates.size());
                const auto estimate=cars*6144U+(end-begin-cars)*2048U;
                part.vertices.reserve(estimate);part.structural_values.reserve(estimate);
                part.indices.reserve(estimate*4U);
                ActivityTerrain samples{terrain,true};
                for (auto index=begin;index<end;++index) {
                    const auto first=part.vertices.size();
                    const auto allocation=reinterpret_cast<std::uintptr_t>(part.vertices.data());
                    const auto& actor=actor_at(index);
                    const auto description=watch.enabled() ? actor_geometry_diagnostics::Actor{
                        index,actor.stable_id,actor.pedestrian ?
                            product::citizen_appearance_for_id(actor.stable_id) :
                            static_cast<std::uint32_t>(vehicle_style(actor)),actor.pedestrian} :
                        actor_geometry_diagnostics::Actor{};
                    watch.before_append(part.vertices,description);
                    append_actor(part,actor,samples);
                    watch.after_append(part.vertices,description);
                    validate_geometry(part,first,"actor-generated",index,i);
                    watch.arm_after_validated_append(part.vertices,first,description);
                    if (diagnose_geometry && allocation!=reinterpret_cast<std::uintptr_t>(part.vertices.data()))
                        validate_geometry(part,0U,"worker-reallocated",index,i);
                }
                validate_geometry(part,0U,"worker-completed",begin,i);
                if (watch.enabled())
                    std::clog<<"actor geometry watch completed worker="<<i<<" vertex="
                        <<*watch.target_index()<<" armed="<<watch.armed()
                        <<" size="<<part.vertices.size()<<'\n';
                return part;
            });
        }
        std::array<RoadRenderMesh,8U> parts;
        std::size_t vertices=0,indices=0;
        for (std::size_t i=0;i<workers;++i) {
            parts[i]=jobs[i].get();vertices+=parts[i].vertices.size();indices+=parts[i].indices.size();
        }
        mesh.vertices.reserve(vertices);mesh.structural_values.reserve(vertices);mesh.indices.reserve(indices);
        for (std::size_t i=0;i<workers;++i) {
            const auto& part=parts[i];const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
            validate_geometry(part,0U,"part-before-merge",i);
            mesh.vertices.insert(mesh.vertices.end(),part.vertices.begin(),part.vertices.end());
            if (diagnose_geometry)
                actor_geometry_diagnostics::verify_vertex_copy(part.vertices,
                    std::span<const RoadRenderVertex>(mesh.vertices).subspan(base,part.vertices.size()),i,base,
                    {terrain!=nullptr ? terrain->config().generator_version : 0U,
                        config.cache_centerlines,visual_time_seconds});
            validate_geometry(mesh,base,"part-after-copy",i);
            mesh.structural_values.insert(mesh.structural_values.end(),part.structural_values.begin(),part.structural_values.end());
            for (const auto index:part.indices) mesh.indices.push_back(base+index);
        }
        validate_geometry(mesh,0U,"merge-completed",0U);
        for (std::size_t index=0;index<actor_count;++index) emitted_actors.push_back(index);
    } else {
        // Captures and the reference renderer also need distance LOD. Baking
        // every actor as LOD0 expanded shallow city views into >7 GiB vertex
        // arenas before GPU frustum culling could ever run. Spend a fixed byte
        // budget in nearest-camera order, not hash/road iteration order.
        std::vector<std::size_t> priority(actor_count);
        for (std::size_t index=0;index<actor_count;++index) priority[index]=index;
        if (bounded_baked_geometry)
            std::sort(priority.begin(),priority.end(),[&](std::size_t left,std::size_t right) {
                const auto a=camera_distance(actor_at(left)),b=camera_distance(actor_at(right));
                return a!=b ? a<b : actor_at(left).stable_id<actor_at(right).stable_id;
            });
        RoadRenderMesh actor_mesh;
        std::size_t geometry_bytes=0U;
        const auto byte_size=[](const RoadRenderMesh& value) {
            return value.vertices.size()*sizeof(RoadRenderVertex) +
                value.indices.size()*sizeof(std::uint32_t) + value.structural_values.size();
        };
        for (const auto index:priority) {
            const auto& actor=actor_at(index);
            if (!bounded_baked_geometry) {
                // Keep the no-camera geometry reference byte-identical for
                // deterministic exports and cached/uncached parity checks.
                append_actor(mesh,actor,height_sampler);
                emitted_actors.push_back(index);
                continue;
            }
            // Beyond these ranges individual people/cars are subpixel in the
            // intended local perspective views; compact instances remain the
            // unrestricted representation for ordinary interactive play.
            const double far_distance=actor.pedestrian ? 900.0 : 2400.0;
            const auto distance=camera_distance(actor);
            if ((config.camera_lod_reference_valid || valid_bounds(render_bounds)) && distance>far_distance) {
                ++metrics.baked_distance_culled_actor_count;
                continue;
            }
            auto visible_actor=actor;
            visible_actor.alpha*=std::clamp((far_distance-distance)/(far_distance*.20),0.0,1.0);
            auto lod=actor_lod(actor);
            const auto generate=[&] {
                actor_mesh.vertices.clear();actor_mesh.indices.clear();actor_mesh.structural_values.clear();
                append_actor(actor_mesh,visible_actor,height_sampler,lod);
            };
            generate();
            const auto remaining=config.maximum_baked_geometry_bytes-geometry_bytes;
            if (byte_size(actor_mesh)>remaining && lod==1U) {lod=2U;generate();}
            if (byte_size(actor_mesh)>remaining) {
                ++metrics.baked_budget_rejected_actor_count;
                continue;
            }
            const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
            mesh.vertices.insert(mesh.vertices.end(),actor_mesh.vertices.begin(),actor_mesh.vertices.end());
            mesh.structural_values.insert(mesh.structural_values.end(),
                actor_mesh.structural_values.begin(),actor_mesh.structural_values.end());
            for (const auto vertex:actor_mesh.indices) mesh.indices.push_back(base+vertex);
            geometry_bytes+=byte_size(actor_mesh);
            emitted_actors.push_back(index);
            ++metrics.instance_lod_counts[lod];
        }
    }
    std::vector<std::uint64_t> ordered_actor_keys;
    ordered_actor_keys.reserve(emitted_actors.size()*2U);
    std::unordered_set<transport::RoadSegmentId> represented;
    for (const auto index:emitted_actors) {
        const auto& actor=actor_at(index);
        // Follow actual emitted body order, including distance-prioritized
        // fallback selection, so interpolation cannot pair unrelated actors.
        ordered_actor_keys.push_back(actor.stable_id);
        ordered_actor_keys.push_back(static_cast<std::uint64_t>(actor.vehicle_style) |
            (static_cast<std::uint64_t>(actor.pedestrian)<<8U) |
            (static_cast<std::uint64_t>(actor.freight)<<9U));
        represented.insert(actor.origin_segment);
        if (actor.pedestrian) ++metrics.pedestrian_count;
        else {
            ++metrics.vehicle_count;
            if (actor.pose.turning) ++metrics.turning_vehicle_count;
        }
    }
    validate_geometry(mesh,0U,"after-actor-identity-collection",0U);
    metrics.actor_identity_signature=road_activity_actor_identity_signature(ordered_actor_keys);
    validate_geometry(mesh,0U,"after-actor-identity-signature",0U);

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
        validate_geometry(mesh,0U,"after-flow-candidates",flows.size());
        std::sort(flows.begin(), flows.end(), [](const auto& left, const auto& right) {
            return left.priority < right.priority;
        });
        validate_geometry(mesh,0U,"after-flow-sort",flows.size());
        if (flows.size() > config.maximum_flow_ribbons) flows.resize(config.maximum_flow_ribbons);
        validate_geometry(mesh,0U,"before-flows",0U);
        for (const auto& flow : flows) {
            const auto* previous_vertices=mesh.vertices.data();
            const auto alpha = config.flow_visibility * (0.12 + flow.intensity * 0.42);
            if (append_flow_ribbon(mesh, source, *flow.segment, alpha, flow.intensity,
                    height_sampler, render_bounds, config.boundary_fade_distance)) {
                represented.insert(flow.segment->id);
                ++metrics.flow_ribbon_count;
            }
            if (previous_vertices!=mesh.vertices.data())
                validate_geometry(mesh,0U,"flow-reallocated",metrics.flow_ribbon_count);
        }
        validate_geometry(mesh,0U,"flows-completed",metrics.flow_ribbon_count);
    }

    metrics.represented_segments = represented.size();
    metrics.centerline_builds = activity_source.builds;
    metrics.centerline_cache_hits = activity_source.hits;
    metrics.resident_routes = route_cache != nullptr ? route_cache->routes.size() : 0U;
    const auto& geometry = route_cache != nullptr ? route_cache->geometry : activity_source.local_paths;
    metrics.resident_centerlines = geometry.paths.size();
    metrics.centerline_bytes = geometry.bytes;
    validate_geometry(mesh,0U,"build-completed",0U);
    // Always-on lightweight checks are separate from the opt-in staging
    // probes. New immutable templates are scanned once, not per instance.
    ActorGeometryContext health_context;
    health_context.stage="actor-build-completed";
    health_context.source_stamp=source.change_stamp();
    health_context.generator_version=terrain?terrain->config().generator_version:0U;
    health_context.terrain_seed=terrain?terrain->config().seed:0U;
    health_context.visual_time=visual_time_seconds;
    health_context.compact_instances=output_instances!=nullptr;
    health_context.cache_centerlines=config.cache_centerlines;
    health_context.maximum_vehicles=config.maximum_vehicles;
    health_context.maximum_pedestrians=config.maximum_pedestrians;
    health_context.baked_byte_budget=config.maximum_baked_geometry_bytes;
    health_context.camera={config.camera_lod_x,config.camera_lod_eye_height,config.camera_lod_z};
    if(render_bounds) health_context.bounds={render_bounds->minimum_x,render_bounds->minimum_y,
        render_bounds->maximum_x,render_bounds->maximum_y};
    if(output_context)*output_context=health_context;
    thread_local ActorGeometryMonitor uncached_monitor;
    auto& health=route_cache?route_cache->geometry_monitor:uncached_monitor;
    health.check_generated(mesh,health_context);
    if(output_instances) {
        output_instances->diagnostic_context=health_context;
        for(const auto& group:output_instances->groups) {
            health_context.template_key=group.template_key;
            health_context.actor_id=group.instances.empty()?0U:group.instances.front().stable_id;
            health.check_shared(group.geometry,health_context);
        }
    }
    metrics.geometry_ms=std::chrono::duration<double,std::milli>(
        std::chrono::steady_clock::now()-separation_finished).count();
    if(output_metrics)*output_metrics=metrics;
    return mesh;
}

RoadRenderMesh build_road_citizen_style_specimen(std::uint32_t appearance,
    std::uint32_t lod, double metres) {
    RoadRenderMesh mesh;
    if (appearance >= product::citizen_appearance_count || !std::isfinite(metres)) return mesh;
    product::Builder person{mesh,0,0,0,0,road_activity_actor_visual_code};
    product::append_citizen(person,metres,appearance,std::min(lod,2U));
    return mesh;
}

RoadRenderMesh build_parked_road_vehicle_visual(std::uint8_t style,double x,double z,
    double elevation,double heading,const std::array<float,4>& color,std::uint32_t lod) {
    RoadRenderMesh mesh;
    if(!std::isfinite(x)||!std::isfinite(z)||!std::isfinite(elevation)||!std::isfinite(heading))return mesh;
    if(style==7U) {
        product::Builder body{mesh,x,elevation,z,heading,road_activity_actor_visual_code,
            (1U<<8U)|vehicle_material_paint};
        product::patrol::append(body,color,0,0,std::min(lod,2U));
        return mesh;
    }
    transport::RoadSourceSegment segment{};
    segment.id=1; segment.from_node=1; segment.to_node=2;
    segment.geometry={{-12,0},{12,0}};
    ActorCandidate actor{};
    actor.stable_id=17U; actor.vehicle_style=std::min<std::uint8_t>(style,6U);
    actor.freight=actor.vehicle_style>=static_cast<std::uint8_t>(VehicleVisualStyle::Van);
    actor.color=color; actor.alpha=1.0;
    const double tx=std::cos(heading),tz=std::sin(heading);
    const double lane=profile_lane_offset(segment.profile);
    actor.pose.segment=&segment; actor.pose.sample.point={x+tz*lane,z-tx*lane};
    actor.pose.sample.tangent={tx,tz}; actor.pose.segment_distance=12;
    actor.pose.segment_length=24; actor.travelled_metres=1.25;
    ActivityTerrain terrain{nullptr,false};
    append_actor(mesh,actor,terrain,std::min(lod,2U));
    for(auto& vertex:mesh.vertices)vertex.position[1]+=static_cast<float>(elevation-surface_offset);
    return mesh;
}

std::array<double,2> road_vehicle_visual_footprint(std::uint8_t style) {
    // Measure the production meshes once, including mirrors and bumpers.
    // Both private and public parking reserve these real full-size extents.
    static const auto footprints=[] {
        std::array<std::array<double,2>,8> values{};
        for(std::uint8_t vehicle=0;vehicle<values.size();++vehicle) {
            const auto mesh=build_parked_road_vehicle_visual(vehicle,0,0,0,0);
            for(const auto& vertex:mesh.vertices) {
                values[vehicle][0]=std::max(values[vehicle][0],2.0*std::abs(vertex.position[2]));
                values[vehicle][1]=std::max(values[vehicle][1],2.0*std::abs(vertex.position[0]));
            }
        }
        return values;
    }();
    return footprints[std::min<std::uint8_t>(style,7U)];
}

RoadRenderMesh build_road_vehicle_style_specimen(std::uint8_t style) {
    return build_parked_road_vehicle_visual(style,0,0,0,0,
        style==1U || style==7U ? liftback_paints[0].color :
            std::array<float,4>{.22F,.48F,.72F,1.0F});
}

} // namespace metroplex::graphics

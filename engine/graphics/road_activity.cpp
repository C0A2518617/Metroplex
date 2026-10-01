#include "engine/graphics/road_activity.h"
#include "engine/graphics/product_geometry.h"
#include "engine/graphics/pedestrian_geometry.h"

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
#include <list>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <thread>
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
                if (tiles.at(recency.back()).generation == generation)
                    return fallback.sample(x, z);
                tiles.erase(recency.back());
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
    bool origin_reverse = false;
};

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
    double length = 4.2;
    double width = 1.78;
    double body_height = 0.62;
    double cabin_length = 2.22;
    double cabin_height = 0.55;
};

VehicleVisualStyle vehicle_style(const ActorCandidate& actor) noexcept {
    const auto max_style = actor.freight ? VehicleVisualStyle::KeiTruck :
        VehicleVisualStyle::Wagon;
    return static_cast<VehicleVisualStyle>(std::min<std::uint8_t>(
        actor.vehicle_style, static_cast<std::uint8_t>(max_style)));
}

VehicleDimensions vehicle_dimensions(const ActorCandidate& actor) noexcept {
    switch (vehicle_style(actor)) {
    case VehicleVisualStyle::Kei: return {3.32, 1.48, 0.50, 2.55, 0.88};
    case VehicleVisualStyle::Hatchback: return {3.95, 1.72, 0.58, 2.08, 0.62};
    case VehicleVisualStyle::Wagon: return {4.55, 1.80, 0.60, 2.70, 0.58};
    case VehicleVisualStyle::Van: return {5.05, 1.90, 0.62, 3.10, 0.98};
    case VehicleVisualStyle::Truck: return {6.20, 2.25, 0.62, 1.85, 1.50};
    case VehicleVisualStyle::KeiTruck: return {3.39, 1.47, 0.54, 1.20, 0.99};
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
    ActivityTerrain& terrain, bool padded) {
    const auto& sample = actor.pose.sample;
    const auto& segment = *actor.pose.segment;
    const auto lane_offset = profile_lane_offset(segment.profile);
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

// Coarse templates are complete solids, never subsets of the near mesh's
// triangles. Each loft ring is joined and both ends are capped so distance
// transitions cannot expose holes in the body, cabin, wheels or people.
void append_actor_lod_loft(product::Builder& builder,
    std::span<const product::Section> sections, unsigned sides,
    product::Color color, const product::Color* roof = nullptr) {
    const auto point = [&](std::size_t ring, unsigned side) {
        const auto& section = sections[ring];
        const double angle = 6.283185307179586 * side / sides;
        const auto shape = [&](double v) {
            return std::copysign(std::pow(std::abs(v), section.curvature), v);
        };
        return product::Point{section.x, (section.top + section.bottom) * .5 +
            (section.top - section.bottom) * .5 * shape(std::sin(angle)),
            section.half_width * shape(std::cos(angle))};
    };
    for (std::size_t ring = 0; ring + 1 < sections.size(); ++ring) {
        for (unsigned side = 0; side < sides; ++side) {
            auto surface = builder;
            const bool painted_roof = roof != nullptr &&
                side >= sides / 8 && side < sides * 3 / 8;
            if (painted_roof)
                surface.flags = vehicle_material_with(surface.flags, vehicle_material_paint);
            surface.quad(point(ring, side), point(ring + 1, side),
                point(ring + 1, (side + 1) % sides), point(ring, (side + 1) % sides),
                painted_roof ? *roof : color);
        }
    }
    for (const auto ring : {std::size_t{0}, sections.size() - 1}) {
        const auto& section = sections[ring];
        const product::Point center{section.x, (section.top + section.bottom) * .5, 0};
        for (unsigned side = 0; side < sides; ++side) {
            auto a = point(ring, side), b = point(ring, (side + 1) % sides);
            if (ring == 0) builder.triangle(center, a, b, color);
            else builder.triangle(center, b, a, color);
        }
    }
}

void append_pedestrian_lod(product::Builder& builder, const ActorCandidate& actor,
    product::Color clothes, std::uint32_t lod) {
    const unsigned sides = lod == 1U ? 6U : 4U;
    const product::Color trousers{.075F,.095F,.13F,clothes[3]};
    constexpr std::array<product::Color,4> skins{{{.72F,.52F,.38F,1},{.48F,.30F,.20F,1},
        {.82F,.65F,.50F,1},{.32F,.20F,.14F,1}}};
    auto skin = skins[(actor.stable_id >> 2U) % skins.size()];
    skin[3] = clothes[3];
    const product::Color shoes{.028F,.032F,.037F,clothes[3]};
    const auto limb = [&](product::Point a, product::Point b, double radius,
        product::Color tint) {
        product::Point center{}, axis{};
        double squared_length = 0;
        for (unsigned k = 0; k < 3; ++k) {
            center[k] = (a[k] + b[k]) * .5;
            axis[k] = b[k] - a[k];
            squared_length += axis[k] * axis[k];
        }
        product::person_volume(builder, center,
            {radius, std::sqrt(squared_length) * .5 + radius, radius},
            tint, axis, sides, 3);
    };
    product::person_volume(builder, {0,1.05,0}, {.145,.32,.22},
        clothes, {0,1,0}, sides, 3);
    product::person_volume(builder, {0,1.53,0}, {.12,.19,.135},
        skin, {0,1,0}, sides, lod == 1U ? 4U : 3U);
    for (const bool right : {false, true}) {
        const auto foot = product::walking_foot(actor.travelled_metres, right);
        const double side = right ? 1.0 : -1.0;
        limb({0,.80,side*.09}, {foot.x,.10+foot.lift,side*.09}, .075, trousers);
        limb({0,1.25,side*.23}, {-foot.x*.55,.83,side*.25}, .061, clothes);
        if (lod == 1U)
            product::person_volume(builder, {foot.x+.045,.07+foot.lift,side*.09},
                {.14,.055,.07}, shoes, {0,1,0}, 4, 3);
    }
}

void append_pedestrian_identity(product::Builder& builder, const ActorCandidate& actor,
    std::uint32_t lod) {
    if (lod == 2U) return;
    const auto palette = splitmix64(actor.stable_id) % 6U;
    const float alpha = static_cast<float>(std::clamp(actor.alpha,0.0,1.0));
    const unsigned sides = lod == 0U ? 8U : 4U;
    if (palette == 0U) {
        // Office briefcase, carried low so it remains distinct from a bag.
        product::person_volume(builder,{.025,.64,.31},{.16,.19,.055},
            {.055F,.068F,.083F,alpha},{0,1,0},sides,3);
    } else if (palette == 1U) {
        // School backpack. Its depth is visible even from a shallow camera.
        product::person_volume(builder,{-.175,1.12,0},{.105,.25,.17},
            {.085F,.105F,.15F,alpha},{0,1,0},sides,3);
    } else if (palette == 2U) {
        // A modest brim gives the older civilian cohort a different profile.
        product::person_volume(builder,{.025,1.725,0},{.13,.027,.145},
            {.31F,.30F,.27F,alpha},{0,1,0},sides,3);
    }
}

void append_vehicle_lod(product::Builder& builder, const ActorCandidate& actor,
    product::Color color, std::uint32_t lod) {
    const auto dimensions = vehicle_dimensions(actor);
    const auto style = vehicle_style(actor);
    const double l = dimensions.length * .5, w = dimensions.width * .5;
    const unsigned sides = lod == 1U ? 12U : 8U;
    const product::Color glass{.035F,.105F,.145F,color[3]};
    const product::Color tyre{.035F,.042F,.046F,color[3]};
    auto roof = color;
    for (unsigned c = 0; c < 3; ++c) roof[c] *= .82F;
    const std::array<product::Section, 4> body{{
        {-l,.29,.62,w*.84}, {-l*.68,.24,.80,w},
        {l*.65,.24,.78,w}, {l,.30,.57,w*.84}}};
    append_actor_lod_loft(builder, body, sides, color);
    auto windows = builder;
    windows.flags = vehicle_material_with(windows.flags, vehicle_material_glass);
    const bool kei_truck = style == VehicleVisualStyle::KeiTruck;
    const bool truck = style == VehicleVisualStyle::Truck || kei_truck;
    const bool van = style == VehicleVisualStyle::Van;
    const bool kei = style == VehicleVisualStyle::Kei;
    const double rear = truck ? l - (kei_truck ? 1.20 : 1.86) :
        -l * (style == VehicleVisualStyle::Sedan ? .68 : kei ? .86 : .79);
    const double rear_roof = truck ? rear + .08 :
        -l * (style == VehicleVisualStyle::Sedan ? .40 : kei ? .80 : .62);
    const double front_roof = truck || van ? l - .35 : kei ? l * .69 : .38;
    const double front = truck || van ? l - .08 : kei ? l * .83 : l * .58;
    const double top = kei_truck ? 1.83 : truck ? 2.14 : van ? 2.02 : .81 + dimensions.cabin_height;
    const std::array<product::Section, 4> cabin{{
        {rear,.735,.80,w*.75,.56}, {rear_roof,.76,top,w*.80,.56},
        {front_roof,.76,top-.035,w*.80,.56}, {front,.735,.81,w*.75,.56}}};
    append_actor_lod_loft(windows, cabin, sides, glass, &roof);
    if (truck) {
        const std::array<product::Section, 2> cargo{{
            {-l+.10,.82,kei_truck ? 1.03 : 2.67,w,.22},
            {rear-.03,.82,kei_truck ? 1.03 : 2.67,w,.22}}};
        append_actor_lod_loft(builder, cargo, 4, roof);
    }
    // Four capped polygonal cylinders retain round wheel silhouettes.
    for (double axle : {-dimensions.length*.30, dimensions.length*.30}) {
        for (double side : {-1.0, 1.0}) {
            auto wheel = builder;
            wheel.flags = vehicle_material_with(wheel.flags, vehicle_material_rubber);
            const unsigned segments = lod == 1U ? 12U : 4U;
            const double radius = actor.freight ? .37 : .31;
            const auto point = [&](unsigned index, double depth) {
                const double angle = 6.283185307179586 * index / segments + .7853981633974483;
                return product::Point{axle + radius*std::cos(angle),
                    radius + radius*std::sin(angle), side*(w*.97+depth)};
            };
            for (unsigned i = 0; i < segments; ++i) {
                const auto j = (i+1)%segments;
                auto a=point(i,-.10), b=point(j,-.10), c=point(j,.10), d=point(i,.10);
                if (side > 0) wheel.quad(a,b,c,d,tyre);
                else wheel.quad(d,c,b,a,tyre);
                for (double depth : {-.10,.10}) {
                    const product::Point center{axle,radius,side*(w*.97+depth)};
                    auto p=point(i,depth), q=point(j,depth);
                    if (side*depth < 0) wheel.triangle(center,q,p,tyre);
                    else wheel.triangle(center,p,q,tyre);
                }
            }
        }
    }
    for (double end : {-1.0,1.0}) for (double side : {-1.0,1.0}) {
        auto lamp = builder;
        lamp.code = road_activity_lamp_visual_code;
        const product::Color tint = end > 0 ? product::Color{1,.91F,.66F,color[3]} :
            product::Color{.95F,.05F,.025F,color[3]};
        const double center = end*(l+.02);
        const std::array<product::Section,2> lens{{
            {center-.015,.43,.54,.12}, {center+.015,.43,.54,.12}}};
        lamp.x -= std::sin(lamp.heading)*side*w*.56;
        lamp.z += std::cos(lamp.heading)*side*w*.56;
        append_actor_lod_loft(lamp,lens,3,tint);
    }
}

void append_actor(RoadRenderMesh& mesh, const ActorCandidate& actor,
    ActivityTerrain& terrain, std::uint32_t lod = 0U) {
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
        if (lod == 0U)
            product::append_pedestrian(person,actor.travelled_metres,actor.stable_id,color);
        else append_pedestrian_lod(person,actor,color,lod);
        append_pedestrian_identity(person,actor,lod);
        return;
    }

    const auto normal_x = -sample.tangent.y;
    const auto normal_z = sample.tangent.x;
    const auto lateral = lane_offset;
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
        -lane_offset : lane_offset) / road_half_width);
    if (lod != 0U) {
        product::Builder body{mesh,x,elevation,z,heading,road_activity_actor_visual_code,
            lighting_profile|(1U<<8U)|vehicle_material_paint,lighting_metadata,road_lateral,
            static_cast<float>(actor.pose.segment_distance)};
        append_vehicle_lod(body,actor,color,lod);
        return;
    }
    const auto append_vehicle_part = [&](double longitudinal, double side,
        double base_y, double length, double width, double height,
        const std::array<float, 4>& part_color,
        std::uint32_t material = vehicle_material_paint,bool sculpted=true) {
        append_prism(mesh,
            x + sample.tangent.x * longitudinal + normal_x * side,
            z + sample.tangent.y * longitudinal + normal_z * side,
            base_y, heading, length, width, height, part_color,
            road_activity_actor_visual_code, lighting_profile | (1U << 8U) | material, lighting_metadata,
            road_lateral, static_cast<float>(actor.pose.segment_distance), sculpted);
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
        for(unsigned i=0;i<=108;++i) {
            const double px=std::lerp(-l,l,i/108.0);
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
        const bool kei=style==VehicleVisualStyle::Kei;
        const double rear=style==VehicleVisualStyle::Sedan ? -l*.68 : kei ? -l*.90 : -l*.79;
        const double rear_roof=style==VehicleVisualStyle::Sedan ? -l*.40 : kei ? -l*.83 : -l*.62;
        const double roof_y=.81+dimensions.cabin_height;
        std::array<product::Section,6> cabin{{
            {rear,.735,.765,w*.68},{rear_roof,.76,roof_y-.035,w*.78},
            {kei ? -l*.35 : -.22,.76,roof_y,w*.80},
            {kei ? l*.65 : .38,.76,roof_y-.035,w*.77},
            {l*(kei ? .78 : .55),.75,.81,w*.77},
            {l*(kei ? .81 : .58),.735,.765,w*.68}}};
        for(auto& section:cabin) section.curvature=.56;
        product::loft(body,cabin,roof);
        auto windows=body; windows.flags=vehicle_material_with(windows.flags,vehicle_material_glass);
        // Follow the same cross-section facets as the shell. A planar pane
        // intersects a rounded roof and becomes paint-coloured at its centre.
        const auto windscreen=[&](const product::Section& from,const product::Section& to) {
            const auto point=[&](double t,double angle) {
                const double a=angle*3.141592653589793/16.0;
                const auto shape=[&](double v) { return std::copysign(std::pow(std::abs(v),std::lerp(from.curvature,to.curvature,t)),v); };
                const auto bottom=std::lerp(from.bottom,to.bottom,t);
                const auto top=std::lerp(from.top,to.top,t);
                return product::Point{std::lerp(from.x,to.x,t),
                    (top+bottom)*.5+(top-bottom)*.5*shape(std::sin(a))+.008,
                    std::lerp(from.half_width,to.half_width,t)*shape(std::cos(a))};
            };
            for(unsigned a=4;a<12;++a)
                windows.quad(point(.08,a),point(.92,a),point(.92,a+1),point(.08,a+1),glass);
            auto seal=body;seal.flags=vehicle_material_with(seal.flags,vehicle_material_plastic);
            const auto raised=[&](double t,double a) {auto p=point(t,a);p[1]+=.012;return p;};
            const auto seal_quad=[&](product::Point p,product::Point q,product::Point r,product::Point s) {
                const double up=(q[2]-p[2])*(r[0]-p[0])-(q[0]-p[0])*(r[2]-p[2]);
                if(up>=0) seal.quad(p,q,r,s,tyre);else seal.quad(s,r,q,p,tyre);
            };
            for(unsigned a=4;a<12;++a) for(const double edge:{.08,.92}) {
                const double outside=edge<.5?.045:.955;
                seal_quad(raised(edge,a),raised(outside,a),raised(outside,a+1),raised(edge,a+1));
            }
            for(const double a:{4.,12.}) {
                const double outside=a<8?3.82:12.18;
                seal_quad(raised(.08,a),raised(.92,a),raised(.92,outside),raised(.08,outside));
            }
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
                    const auto shape=[&](double v){return std::copysign(std::pow(std::abs(v),std::lerp(a.curvature,b.curvature,t)),v);};
                    const double bottom=std::lerp(a.bottom,b.bottom,t),top=std::lerp(a.top,b.top,t);
                    return product::Point{px,(top+bottom)*.5+(top-bottom)*.5*shape(std::sin(angle)),
                        side*(std::lerp(a.half_width,b.half_width,t)*shape(std::cos(angle))+.009)};
                };
                std::vector<double> rings{back};
                for(const auto& section:cabin) if(section.x>back && section.x<front) rings.push_back(section.x);
                rings.push_back(front);
                auto seal=body;seal.flags=vehicle_material_with(seal.flags,vehicle_material_plastic);
                const auto raised=[&](double px,double theta){auto p=sample(px,theta);p[2]+=side*.014;return p;};
                const auto seal_quad=[&](product::Point p,product::Point q,product::Point r,product::Point s) {
                    const double outward=(q[0]-p[0])*(r[1]-p[1])-(q[1]-p[1])*(r[0]-p[0]);
                    if(outward*side>=0) seal.quad(p,q,r,s,tyre);else seal.quad(s,r,q,p,tyre);
                };
                constexpr double low=-3.141592653589793/16,high=3.141592653589793/4;
                for(std::size_t r=1;r<rings.size();++r) for(const double edge:{low,high}) {
                    const double outside=edge<0?edge-.045:edge+.045;
                    seal_quad(raised(rings[r-1],edge),raised(rings[r],edge),raised(rings[r],outside),raised(rings[r-1],outside));
                }
                for(const double edge:{back,front}) {
                    const double outside=edge==back?edge-.024:edge+.024;
                    for(int j=-1;j<4;++j) {
                        const double a=j*3.141592653589793/16,b=(j+1)*3.141592653589793/16;
                        seal_quad(raised(edge,a),raised(outside,a),raised(outside,b),raised(edge,b));
                    }
                }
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
            side_window(-.065,cabin[3].x-.04);
            product::vehicle_mirror(body,.49,.953,side*w,color);
            for(const double door : {-.64,.44})
                append_vehicle_part(door,side*w*1.006,elevation+.74,.15,.018,.035,bumper,vehicle_material_metal);
            body.wheel(-vehicle_length*.30,side*w,.30,.19,actor.travelled_metres,0,color[3]);
            body.wheel(vehicle_length*.30,side*w,.30,.19,actor.travelled_metres,actor.steering,color[3]);
            auto trim=body; trim.flags=vehicle_material_with(trim.flags,vehicle_material_plastic);
            for(const double axle : {-vehicle_length*.30,vehicle_length*.30}) {
                for(unsigned j=0;j<16;++j) {
                    const double a=j*3.141592653589793/16,b=(j+1)*3.141592653589793/16;
                    const auto point=[&](double r,double theta){return product::Point{
                        axle+r*std::cos(theta),.30+r*std::sin(theta),side*(w+.008)};};
                    const auto p=point(.364,a),q=point(.385,a),s=point(.385,b),t=point(.364,b);
                    if(side>0) trim.quad(p,q,s,t,tyre);else trim.quad(t,s,q,p,tyre);
                    auto outer_a=point(.401,a),outer_b=point(.401,b);
                    outer_a[2]-=side*.040;outer_b[2]-=side*.040;
                    if(side>0) body.quad(q,outer_a,outer_b,s,color);else body.quad(s,outer_b,outer_a,q,color);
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
            // Rounded recessed lamp apertures: eight-corner chamfered bezels
            // surround the existing luminous lenses without new material IDs.
            auto housing=body;housing.flags=vehicle_material_with(housing.flags,vehicle_material_plastic);
            constexpr std::array<std::array<double,2>,8> outline{{
                {{-.80,-1}},{{.80,-1}},{{1,-.60}},{{1,.60}},
                {{.80,1}},{{-.80,1}},{{-1,.60}},{{-1,-.60}}}};
            for(const double end:{-1.,1.}) {
                const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
                for(unsigned ring=0;ring<2;++ring) for(const auto& p:outline) {
                    const double size=ring?.84:1;
                    housing.vertex({end*(l+(ring?.063:-.010)),.485+p[1]*.075*size,side*w*.56+p[0]*.170*size},
                        {end,p[1]*.35,p[0]*.35},tyre);
                }
                for(unsigned i=0;i<8;++i) {
                    const auto a=base+i,b=base+(i+1)%8;
                    if(end>0) mesh.indices.insert(mesh.indices.end(),{a+8,b+8,a,b+8,b,a});
                    else mesh.indices.insert(mesh.indices.end(),{a,b,b+8,a,b+8,a+8});
                }
            }
        }
    } else if (style == VehicleVisualStyle::KeiTruck) {
        // A narrow cab-over kei truck with an open low bed. The silhouette is
        // readable from above without a high box body or per-actor assets.
        const double l=vehicle_length*.5,w=vehicle_width*.5;
        const std::array<float,4> bed{.70F,.72F,.70F,color[3]};
        append_vehicle_part(.98,0,elevation+.25,1.40,vehicle_width,.57,color);
        append_vehicle_part(1.02,0,elevation+.82,1.29,vehicle_width*.91,.97,color);
        // Keep the windscreen in front of the rounded cab shell. Its old
        // centre was inside the cab, so the paint hid most of the glass.
        append_vehicle_part(1.671,0,elevation+1.12,.018,vehicle_width*.73,.48,
            tyre,vehicle_material_plastic,false);
        append_vehicle_part(1.683,0,elevation+1.145,.010,vehicle_width*.69,.43,
            glass,vehicle_material_glass,false);
        append_vehicle_part(-.80,0,elevation+.40,1.78,vehicle_width*.94,.19,bed,
            vehicle_material_metal,false);
        for(double side:{-1.,1.}) {
            // Thin tall prisms trigger append_prism's wheel shortcut. Explicit
            // flat sashes preserve the side-window silhouette and glass.
            append_vehicle_part(1.02,side*w*.918,elevation+1.13,.79,.018,.47,
                tyre,vehicle_material_plastic,false);
            append_vehicle_part(1.02,side*(w*.918+.012),elevation+1.155,.73,.010,.42,
                glass,vehicle_material_glass,false);
            append_vehicle_part(-.80,side*w*.95,elevation+.59,1.78,.065,.28,
                color,vehicle_material_paint,false);
            append_vehicle_part(1.15,side*w*.99,elevation+.72,.018,.025,.95,
                bumper,vehicle_material_plastic);
            append_vehicle_part(1.10,side*w*1.01,elevation+1.04,.18,.035,.045,
                bumper,vehicle_material_plastic);
            append_vehicle_part(.17,side*(w+.07),elevation+.51,.13,.13,.27,
                bumper,vehicle_material_metal);
        }
        append_vehicle_part(-l+.035,0,elevation+.55,.065,vehicle_width,.38,
            color,vehicle_material_paint,false);
        append_vehicle_part(-l-.025,0,elevation+.42,.055,vehicle_width*.83,.12,
            bumper,vehicle_material_plastic);
        append_vehicle_part(l+.015,0,elevation+.41,.065,vehicle_width*.86,.17,
            bumper,vehicle_material_plastic);
        for(double axle:{-1.04,1.02}) for(double side:{-1.,1.}) {
            product::Builder wheel{mesh,x,elevation,z,heading,road_activity_actor_visual_code,
                lighting_profile|(1U<<8U)|vehicle_material_rubber,lighting_metadata,
                road_lateral,static_cast<float>(actor.pose.segment_distance)};
            wheel.wheel(axle,side*w,.29,.16,actor.travelled_metres,
                axle>0?actor.steering:0,color[3]);
        }
    } else if (style == VehicleVisualStyle::Truck || style == VehicleVisualStyle::Van) {
        // Commercial bodies share the production actor materials and wheels,
        // but have their own cab-over proportions and real panel construction.
        const bool truck=style==VehicleVisualStyle::Truck;
        const double l=vehicle_length*.5,w=vehicle_width*.5;
        const double radius=truck?.38:.33;
        const double rear_axle=truck?-2.05:-1.62,front_axle=truck?1.82:1.62;
        product::Builder body{mesh,x,elevation,z,heading,road_activity_actor_visual_code,
            lighting_profile|(1U<<8U)|vehicle_material_paint,lighting_metadata,road_lateral,
            static_cast<float>(actor.pose.segment_distance)};
        auto trim=body; trim.flags=vehicle_material_with(trim.flags,vehicle_material_plastic);
        auto windows=body; windows.flags=vehicle_material_with(windows.flags,vehicle_material_glass);
        const std::array<float,4> metal{.52F,.55F,.57F,color[3]}, cargo{.69F,.71F,.70F,color[3]};
        // A densely sampled sill cuts through the wheel arches. Wheels are
        // never attached to the outside of an uninterrupted solid side wall.
        std::vector<product::Section> sections;
        const double rear=truck?1.01:-l+.04,front=l-.035;
        for(unsigned ring=0;ring<=76;++ring) {
            const double px=std::lerp(rear,front,ring/76.0);
            double bottom=.27;
            for(const double axle:{rear_axle,front_axle}) {
                const double d=std::abs(px-axle),r=radius+.075;
                if(d<r) bottom=std::max(bottom,radius+std::sqrt(r*r-d*d));
            }
            const double nose=std::clamp((px-(l-.64))/.60,0.0,1.0);
            const double back=std::clamp((rear+.14-px)/.14,0.0,1.0);
            sections.push_back({px,bottom,(truck?2.12:2.04)-nose*.60-back*.055,
                w*(.97-.07*nose-.035*back),.15});
        }
        product::loft(body,sections,color);
        // Broad windscreen follows the sloping nose, with visible pillars,
        // gasket and two resting wipers. Positive X is always the cab front.
        const double screen_back=l-.64, screen_front=l-.115;
        const double screen_top=truck?2.12:2.04,screen_bottom=screen_top-.525;
        const auto pane=[&](product::Builder& p,double inset,double lift,
                            const std::array<float,4>& tint) {
            p.quad({screen_back+inset,screen_top+lift,-w*.76},
                {screen_back+inset,screen_top+lift,w*.76},
                {screen_front-inset,screen_bottom+lift,w*.76},
                {screen_front-inset,screen_bottom+lift,-w*.76},tint);
        };
        pane(trim,0,.024,tyre);pane(windows,.025,.036,glass);
        for(const double side:{-1.,1.}) {
            const double pane_x=truck?1.16:.51,pane_end=l-.67;
            const double pane_lateral=side*(w*.972+.008);
            const auto panel=[&](product::Builder& p,double x0,double x1,double y0,double y1,
                                double offset,const std::array<float,4>& tint) {
                const product::Point a{x0,y0,pane_lateral+side*offset},b{x1,y0,pane_lateral+side*offset},
                    c{x1,y1,pane_lateral+side*offset},d{x0,y1,pane_lateral+side*offset};
                if(side>0)p.quad(a,b,c,d,tint);else p.quad(d,c,b,a,tint);
            };
            panel(trim,pane_x-.025,pane_end+.025,1.18,1.91,0,tyre);
            panel(windows,pane_x,pane_end,1.23,1.86,.012,glass);
            if(!truck) {
                // Rear cargo glazing and sliding door runners identify a
                // Japanese one-box delivery van from either side.
                panel(trim,-2.22,.38,1.19,1.89,0,tyre);
                panel(windows,-2.16,-.88,1.25,1.83,.012,glass);
                panel(windows,-.80,.30,1.25,1.83,.012,glass);
                append_vehicle_part(-.57,side*w*.987,elevation+1.08,2.65,.023,.038,metal,vehicle_material_metal);
                for(double seam:{-2.28,-.84,.43})
                    append_vehicle_part(seam,side*w*.985,elevation+.76,.012,.016,1.13,tyre,vehicle_material_plastic);
                append_vehicle_part(-.69,side*w*.996,elevation+1.03,.20,.032,.043,bumper,vehicle_material_plastic);
            }
            append_vehicle_part(pane_x-.045,side*w*.985,elevation+.74,.012,.018,1.20,tyre,vehicle_material_plastic);
            append_vehicle_part(pane_x+.13,side*w*.996,elevation+1.075,.20,.035,.045,bumper,vehicle_material_plastic);
            product::vehicle_mirror(body,l-.68,1.40,side*(w+.10),color);
            body.wheel(rear_axle,side*w,radius,truck?.26:.20,actor.travelled_metres,0,color[3]);
            body.wheel(front_axle,side*w,radius,truck?.24:.20,actor.travelled_metres,actor.steering,color[3]);
            for(double axle:{rear_axle,front_axle}) for(unsigned j=0;j<20;++j) {
                const double a=j*3.141592653589793/20,b=(j+1)*3.141592653589793/20;
                const auto p=[&](double r,double theta){return product::Point{axle+r*std::cos(theta),
                    radius+r*std::sin(theta),side*w*.99};};
                if(side>0)trim.quad(p(radius+.07,a),p(radius+.10,a),p(radius+.10,b),p(radius+.07,b),tyre);
                else trim.quad(p(radius+.07,b),p(radius+.10,b),p(radius+.10,a),p(radius+.07,a),tyre);
            }
            append_vehicle_part(truck?1.2:0,side*w*.98,elevation+.26,truck?.48:1.9,.14,.10,bumper,vehicle_material_plastic);
            append_vehicle_part(l-.11,side*w*.43,elevation+1.455,.23,.026,.017,tyre,vehicle_material_plastic);
        }
        if(truck) {
            append_vehicle_part(-.15,0,elevation+.37,5.9,1.50,.20,tyre,vehicle_material_metal);
            // Flat aluminium box with corner extrusions, roof seams, rear
            // split doors, hinge leaves and locking bars; deliberately no
            // inflated bevel on the whole cargo compartment.
            append_vehicle_part(-1.14,0,elevation+.82,3.72,vehicle_width,1.85,cargo,vehicle_material_metal,false);
            append_vehicle_part(-1.14,0,elevation+2.67,3.80,vehicle_width+.03,.07,metal,vehicle_material_metal);
            for(double side:{-1.,1.}) {
                for(double edge:{-2.99,.71})
                    append_vehicle_part(edge,side*w,elevation+.82,.055,.055,1.91,metal,vehicle_material_metal);
                for(unsigned rib=0;rib<18;++rib)
                    append_vehicle_part(-2.88+rib*.20,side*(w+.008),elevation+.92,.024,.022,1.61,metal,vehicle_material_metal);
                for(double y:{.83,2.59})
                    append_vehicle_part(-1.14,side*(w+.018),elevation+y,3.70,.040,.060,metal,vehicle_material_metal);
                append_vehicle_part(-1.1,side*w,elevation+.52,1.76,.09,.12,metal,vehicle_material_metal);
                append_vehicle_part(-2.15,side*w,elevation+.06,.44,.10,.25,tyre,vehicle_material_rubber);
                append_vehicle_part(-.24,side*.48,elevation+.41,.82,.45,.29,bumper,vehicle_material_metal);
                append_vehicle_part(-3.015,side*.48,elevation+.96,.035,.032,1.50,metal,vehicle_material_metal);
                for(double y:{1.03,1.67,2.35})
                    append_vehicle_part(-3.026,side*.99,elevation+y,.04,.16,.085,metal,vehicle_material_metal);
            }
            append_vehicle_part(-3.018,0,elevation+.85,.04,.016,1.80,tyre,vehicle_material_plastic);
        } else {
            append_vehicle_part(-l-.012,0,elevation+1.25,.024,1.37,.53,glass,vehicle_material_glass);
            append_vehicle_part(-l-.028,0,elevation+1.07,.027,.24,.055,bumper,vehicle_material_plastic);
            append_vehicle_part(-l-.025,0,elevation+.68,.021,.015,1.23,tyre,vehicle_material_plastic);
            for(double side:{-1.,1.})
                append_vehicle_part(-.15,side*w*.965,elevation+1.91,4.48,.026,.028,metal,vehicle_material_metal);
        }
        for(double end:{-1.,1.}) {
            append_vehicle_part(end*l,0,elevation+.42,.13,vehicle_width*.91,.17,bumper,vehicle_material_plastic);
            append_vehicle_part(end*(l+.072),0,elevation+.49,.018,.33,.165,cargo,vehicle_material_metal);
        }
        append_vehicle_part(l+.032,0,elevation+.89,.05,vehicle_width*.57,.30,tyre,vehicle_material_plastic);
        for(unsigned rib=0;rib<4;++rib)
            append_vehicle_part(l+.059,0,elevation+.92+rib*.057,.018,vehicle_width*.54,.014,metal,vehicle_material_metal);
        for(double side:{-1.,1.})
            append_vehicle_part(l+.02,side*vehicle_width*.28,elevation+.76,.08,.42,.24,tyre,vehicle_material_plastic);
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
    const bool kei_truck_lamps = style == VehicleVisualStyle::KeiTruck;
    const auto lamp_y = elevation + (actor.freight ? 0.82 : 0.48);
    const auto lamp_lateral = vehicle_width * (kei_truck_lamps ? .32 : .28);
    for (const auto side : {-1.0, 1.0}) {
        const auto lamp_x_offset = normal_x * lamp_lateral * side;
        const auto lamp_z_offset = normal_z * lamp_lateral * side;
        const auto lamp_end=kei_truck_lamps ? vehicle_length*.5+.02 :
            actor.freight ? vehicle_length*.49 : vehicle_length*.5+.044;
        const auto front_x = x + sample.tangent.x * lamp_end + lamp_x_offset;
        const auto front_z = z + sample.tangent.y * lamp_end + lamp_z_offset;
        const auto rear_x = x - sample.tangent.x * lamp_end + lamp_x_offset;
        const auto rear_z = z - sample.tangent.y * lamp_end + lamp_z_offset;
        const std::array<float, 4> headlamp{1.00F, 0.91F, 0.66F, color[3]};
        const std::array<float, 4> tail_lamp{0.95F, 0.05F, 0.025F, color[3]};
        if(!actor.freight) {
            // Convex chamfered lens inside the housing. Preserve lamp semantic
            // and colour; this changes surface shape only, not its brightness.
            for(const double end:{-1.,1.}) {
                const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
                const auto& tint=end>0?headlamp:tail_lamp;
                constexpr std::array<std::array<double,2>,8> outline{{
                    {{-.78,-1}},{{.78,-1}},{{1,-.55}},{{1,.55}},
                    {{.78,1}},{{-.78,1}},{{-1,.55}},{{-1,-.55}}}};
                const auto emit=[&](double px,double py,double pz) {
                    RoadRenderVertex v{};
                    v.position[0]=static_cast<float>(x+px*std::cos(heading)-pz*std::sin(heading));
                    v.position[1]=static_cast<float>(elevation+py);
                    v.position[2]=static_cast<float>(z+px*std::sin(heading)+pz*std::cos(heading));
                    std::copy(tint.begin(),tint.end(),v.color);
                    mesh.vertices.push_back(v);mesh.structural_values.push_back(road_activity_lamp_visual_code);
                };
                for(unsigned ring=0;ring<2;++ring) for(const auto& p:outline) {
                    const double scale=ring?.86:1;
                    emit(end*(vehicle_length*.5+(ring?.058:.039)),.485+p[1]*.054*scale,
                        side*lamp_lateral+p[0]*.135*scale);
                }
                emit(end*(vehicle_length*.5+.060),.485,side*lamp_lateral);
                const auto tri=[&](unsigned a,unsigned b,unsigned c) {
                    if(end>0) mesh.indices.insert(mesh.indices.end(),{base+c,base+b,base+a});
                    else mesh.indices.insert(mesh.indices.end(),{base+a,base+b,base+c});
                };
                for(unsigned i=0;i<8;++i) {const unsigned next=(i+1)%8;
                    tri(i,next,next+8);tri(i,next+8,i+8);tri(16,i+8,next+8);}
            }
            continue;
        }
        append_prism(mesh, front_x, front_z,
            kei_truck_lamps ? elevation+.62 : lamp_y, heading,
            kei_truck_lamps ? .028 : .12,
            kei_truck_lamps ? .15 : .20,
            kei_truck_lamps ? .10 : .13,
            headlamp, road_activity_lamp_visual_code);
        append_prism(mesh, rear_x, rear_z,
            kei_truck_lamps ? elevation+.55 : lamp_y, heading,
            kei_truck_lamps ? .028 : .12,
            kei_truck_lamps ? .15 : .20,
            kei_truck_lamps ? .10 : .13,
            tail_lamp, road_activity_lamp_visual_code);
    }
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
    };
    // Motion is presentation state, not transport state.  Keeping it beside
    // the route cache means a traffic-statistics refresh can change an actor's
    // speed without recomputing its whole-world position from the new speed.
    // The latter made every refresh look like a rewind or teleport.
    std::unordered_map<std::uint64_t, ActorMotion> actor_motion;
    std::deque<std::uint64_t> actor_motion_order;
    std::unordered_map<std::uint32_t, std::shared_ptr<const RoadRenderMesh>> actor_templates;
    // FIFO bounds residency across arbitrary camera travel; eviction affects
    // only recomputation, never actor identity, route choice or simulation.
    static constexpr std::size_t maximum_routes = 16'384U;
    static constexpr std::size_t maximum_actor_motion = 65'536U;
    std::size_t route_limit = maximum_routes;
    std::size_t motion_limit = maximum_actor_motion;
};

RoadActivityCache::RoadActivityCache() : state_(std::make_unique<State>()) {}
RoadActivityCache::~RoadActivityCache() = default;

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
    RoadActorInstanceScene* output_instances) {
    RoadRenderMesh mesh;
    RoadActivityMetrics metrics{};
    const auto build_started = std::chrono::steady_clock::now();
    ActivityTerrain height_sampler{terrain, config.cache_centerlines};
    ActivitySource activity_source{source, config.cache_centerlines};
    auto* route_cache = cache != nullptr && config.cache_centerlines ? cache->state_.get() : nullptr;
    if (route_cache != nullptr) {
        // O(1), including replacement/rollback: saved version counters alone
        // cannot distinguish restored worlds with reused road IDs.
        const auto source_stamp = source.change_stamp();
        if (source_stamp != route_cache->source_stamp) {
            route_cache->routes.clear();
            route_cache->insertion_order.clear();
            route_cache->actor_motion.clear();
            route_cache->actor_motion_order.clear();
            route_cache->actor_templates.clear();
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
        {0.15F,0.19F,0.25F,1.0F}, {0.16F,0.27F,0.42F,1.0F},
        {0.54F,0.49F,0.39F,1.0F}, {0.29F,0.43F,0.30F,1.0F},
        {0.54F,0.27F,0.26F,1.0F}, {0.65F,0.64F,0.60F,1.0F}}};

    std::vector<ActorCandidate> vehicle_candidates;
    std::vector<ActorCandidate> pedestrian_candidates;
    vehicle_candidates.reserve(origin_ids.size() * 6U);
    pedestrian_candidates.reserve(origin_ids.size() * 3U);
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
                const auto family = splitmix64(stable_id ^ 0x4341525354594C45ULL) % 20U;
                const auto commercial = splitmix64(stable_id ^ 0x545255434BULL) % 10U;
                const auto style = static_cast<std::uint8_t>(freight ?
                    commercial < 5U ? VehicleVisualStyle::Van :
                    commercial < 9U ? VehicleVisualStyle::KeiTruck : VehicleVisualStyle::Truck :
                    family < 7U ? VehicleVisualStyle::Kei :
                    family < 12U ? VehicleVisualStyle::Hatchback :
                    family < 16U ? VehicleVisualStyle::Sedan : VehicleVisualStyle::Wagon);
                const auto paint = freight && (style == static_cast<std::uint8_t>(VehicleVisualStyle::Van) ||
                    style == static_cast<std::uint8_t>(VehicleVisualStyle::KeiTruck)) ?
                    vehicle_colors[static_cast<std::size_t>(splitmix64(stable_id) & 1U)] :
                    vehicle_colors[color_index];
                vehicle_candidates.push_back({stable_id, splitmix64(stable_id ^ 0x5052494F52495459ULL),
                    segment_id, pose, alpha, false, freight, style, paint});
                auto& candidate=vehicle_candidates.back();
                candidate.travelled_metres=motion.travelled_metres;
                candidate.origin_reverse=reverse;
                if (output_instances == nullptr) {
                    RoutePose ahead{}, behind{};
                    if(sample_route(activity_source,route,candidate.travelled_metres+.75,ahead) &&
                       sample_route(activity_source,route,candidate.travelled_metres-.75,behind)) {
                        const auto& a=ahead.sample.tangent; const auto& b=behind.sample.tangent;
                        const auto curvature=std::atan2(b.x*a.y-b.y*a.x,b.x*a.x+b.y*a.y)/1.5;
                        candidate.steering=std::clamp(std::atan(curvature*vehicle_dimensions(candidate).length*.6),-.48,.48);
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
    const auto candidates_finished = std::chrono::steady_clock::now();
    metrics.candidate_ms = std::chrono::duration<double, std::milli>(
        candidates_finished - build_started).count();
    const auto priority_order = [](const ActorCandidate& left, const ActorCandidate& right) {
        return left.priority != right.priority ? left.priority < right.priority :
            left.stable_id < right.stable_id;
    };
    std::sort(vehicle_candidates.begin(), vehicle_candidates.end(), priority_order);
    std::sort(pedestrian_candidates.begin(), pedestrian_candidates.end(), priority_order);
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
        if (collision) {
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
    if (pedestrian_candidates.size() > config.maximum_pedestrians)
        pedestrian_candidates.resize(config.maximum_pedestrians);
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
        std::unordered_map<std::uint32_t, std::size_t> group_by_key;
        group_by_key.reserve(road_actor_template_count);
        for (std::size_t index = 0; index < actor_count; ++index) {
            const auto& actor = actor_at(index);
            const auto phase = actor.pedestrian ?
                static_cast<std::uint32_t>(std::floor(actor.travelled_metres * 2.0)) & 7U :
                static_cast<std::uint32_t>(std::floor(actor.travelled_metres * 1.25)) & 3U;
            const auto palette = actor.pedestrian ? static_cast<std::uint32_t>(
                splitmix64(actor.stable_id) % 6U) : 0U;
            const auto semantic_key = actor.pedestrian ?
                road_actor_vehicle_templates_per_lod + palette * 8U + phase :
                static_cast<std::uint32_t>(actor.vehicle_style) * 4U + phase;
            const auto lod = actor_lod(actor);
            ++metrics.instance_lod_counts[lod];
            const auto key = semantic_key + lod * road_actor_templates_per_lod;
            auto [found, inserted] = group_by_key.try_emplace(key,
                output_instances->groups.size());
            bool generated_template = false;
            std::shared_ptr<RoadRenderMesh> mutable_template;
            if (inserted) {
                const auto create_template = [&] {
                    auto template_actor = actor;
                    // Compact transforms have no steering field. Only the
                    // first actor creating a shared wheel/gait template uses
                    // this curvature, so do not sample two extra route poses
                    // for every car on every tick when its mesh already exists.
                    if (!actor.pedestrian) {
                        const auto* origin = source.find_segment(actor.origin_segment);
                        if (origin != nullptr) {
                            const auto route = route_for(*origin, actor.origin_reverse,
                                actor.stable_id, config.maximum_route_legs);
                            RoutePose ahead{}, behind{};
                            if (sample_route(activity_source, route, actor.travelled_metres + .75, ahead) &&
                                sample_route(activity_source, route, actor.travelled_metres - .75, behind)) {
                                const auto& a = ahead.sample.tangent;
                                const auto& b = behind.sample.tangent;
                                const auto curvature = std::atan2(b.x*a.y-b.y*a.x,b.x*a.x+b.y*a.y)/1.5;
                                template_actor.steering = std::clamp(std::atan(curvature *
                                    vehicle_dimensions(template_actor).length*.6),-.48,.48);
                            }
                        }
                    }
                    mutable_template = std::make_shared<RoadRenderMesh>();
                    append_actor(*mutable_template, template_actor, height_sampler, lod);
                    generated_template = true;
                };
                RoadActorInstanceGroup group;
                group.template_key = key;
                if (route_cache != nullptr) {
                    const auto cached = route_cache->actor_templates.find(key);
                    if (cached != route_cache->actor_templates.end())
                        group.geometry = cached->second;
                    else {
                        create_template();
                        group.geometry = mutable_template;
                    }
                } else {
                    create_template();
                    group.geometry = mutable_template;
                }
                output_instances->groups.push_back(std::move(group));
            }
            const auto& sample = actor.pose.sample;
            const auto& segment = *actor.pose.segment;
            const auto road_half_width = profile_width(segment.profile) * 0.5;
            const auto lane_offset = profile_lane_offset(segment.profile);
            const auto side = ((actor.stable_id >> 7U) & 1U) == 0U ? -1.0 : 1.0;
            const auto lateral = actor.pedestrian ?
                std::max(road_half_width - 0.95, lane_offset + 1.5) * side : lane_offset;
            const auto x = sample.point.x - sample.tangent.y * lateral;
            const auto z = sample.point.y + sample.tangent.x * lateral;
            const auto elevation = visual_elevation(segment, sample, height_sampler) +
                (actor.pedestrian ? 0.14 : 0.0);
            const auto yaw = std::atan2(sample.tangent.y, sample.tangent.x);
            auto& group = output_instances->groups[found->second];
            if (generated_template) {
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
                if (route_cache != nullptr)
                    route_cache->actor_templates[key] = group.geometry;
            }
            RoadActorInstance instance;
            instance.stable_id = actor.stable_id;
            instance.position = {static_cast<float>(x), static_cast<float>(elevation),
                static_cast<float>(z)};
            instance.yaw = static_cast<float>(yaw);
            instance.previous_position = instance.position;
            instance.previous_yaw = instance.yaw;
            instance.tint = actor.color;
            // Pedestrian templates are already keyed by clothing palette;
            // preserve authored skin, hair and accessory colours.
            if (actor.pedestrian)
                instance.tint[0] = instance.tint[1] = instance.tint[2] = 1.0F;
            instance.tint[3] = static_cast<float>(actor.alpha);
            group.instances.push_back(instance);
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
    const auto validate_geometry=[&](const RoadRenderMesh& value,std::size_t first,
        const char* stage,std::size_t actor) {
        if (!diagnose_geometry) return;
        for (auto vertex=first;vertex<value.vertices.size();++vertex) {
            const auto& v=value.vertices[vertex];
            if (v.road_profile==0U || (v.road_flags&product::smooth_normal_flag)!=0U) continue;
            std::ostringstream error;
            error<<"actor geometry staging failure stage="<<stage<<" actor="<<actor
                <<" vertex="<<vertex<<" size="<<value.vertices.size()<<" address="<<&v
                <<std::hex<<" profile=0x"<<v.road_profile<<" flags=0x"<<v.road_flags;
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
        const auto workers=std::clamp<std::size_t>(std::thread::hardware_concurrency()/2U,2U,8U);
        std::array<std::future<RoadRenderMesh>,8U> jobs;
        for (std::size_t i=0;i<workers;++i) {
            const auto begin=actor_count*i/workers,end=actor_count*(i+1)/workers;
            jobs[i]=std::async(std::launch::async,[&,begin,end] {
                RoadRenderMesh part;
                const auto cars=std::min(end,vehicle_candidates.size())-std::min(begin,vehicle_candidates.size());
                const auto estimate=cars*6144U+(end-begin-cars)*2048U;
                part.vertices.reserve(estimate);part.structural_values.reserve(estimate);
                part.indices.reserve(estimate*4U);
                ActivityTerrain samples{terrain,true};
                for (auto index=begin;index<end;++index) {
                    const auto first=part.vertices.size();
                    append_actor(part,actor_at(index),samples);
                    validate_geometry(part,first,"actor-generated",index);
                }
                validate_geometry(part,0U,"worker-completed",begin);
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

    metrics.geometry_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - separation_finished).count();
    metrics.represented_segments = represented.size();
    metrics.centerline_builds = activity_source.builds;
    metrics.centerline_cache_hits = activity_source.hits;
    metrics.resident_routes = route_cache != nullptr ? route_cache->routes.size() : 0U;
    const auto& geometry = route_cache != nullptr ? route_cache->geometry : activity_source.local_paths;
    metrics.resident_centerlines = geometry.paths.size();
    metrics.centerline_bytes = geometry.bytes;
    if (output_metrics != nullptr) *output_metrics = metrics;
    validate_geometry(mesh,0U,"build-completed",0U);
    return mesh;
}

RoadRenderMesh build_parked_road_vehicle_visual(std::uint8_t style,double x,double z,
    double elevation,double heading,const std::array<float,4>& color) {
    RoadRenderMesh mesh;
    if(!std::isfinite(x)||!std::isfinite(z)||!std::isfinite(elevation)||!std::isfinite(heading))return mesh;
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
    append_actor(mesh,actor,terrain);
    for(auto& vertex:mesh.vertices)vertex.position[1]+=static_cast<float>(elevation-surface_offset);
    return mesh;
}

RoadRenderMesh build_road_vehicle_style_specimen(std::uint8_t style) {
    return build_parked_road_vehicle_visual(style,0,0,0,0,{.22F,.48F,.72F,1.0F});
}

} // namespace metroplex::graphics

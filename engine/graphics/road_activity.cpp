#include "engine/graphics/road_activity.h"

#include "engine/graphics/rail_render.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/road_geometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace metroplex::graphics {
namespace {

constexpr double surface_offset = 0.095;

std::uint64_t splitmix64(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

void append_prism(RoadRenderMesh& mesh, double x, double z, double y,
    double heading, double length, double width, double height,
    const std::array<float, 4>& color) {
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
            mesh.vertices.push_back(vertex);
            mesh.structural_values.push_back(rail_train_visual_code);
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

bool within_bounds(const transport::RoadGeometryPoint& point,
    const RoadRenderBounds* bounds) noexcept {
    return bounds == nullptr || (point.x >= bounds->minimum_x && point.x <= bounds->maximum_x &&
        point.y >= bounds->minimum_y && point.y <= bounds->maximum_y);
}

} // namespace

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
    config.minimum_visible_flow = std::max(0.0, config.minimum_visible_flow);

    std::unordered_map<transport::RoadSegmentId, const transport::RoadSegmentTrafficStats*> by_segment;
    by_segment.reserve(statistics.size());
    for (const auto& value : statistics) by_segment[value.segment_id] = &value;

    std::vector<transport::RoadSegmentId> segment_ids;
    if (render_bounds != nullptr) {
        segment_ids = source.segments_in_bounds({render_bounds->minimum_x, render_bounds->minimum_y},
            {render_bounds->maximum_x, render_bounds->maximum_y});
    } else {
        segment_ids.reserve(source.segments().size());
        for (const auto& segment : source.segments()) segment_ids.push_back(segment.id);
    }
    std::sort(segment_ids.begin(), segment_ids.end());

    constexpr std::array<std::array<float, 4>, 8U> vehicle_colors{{
        {0.76F,0.12F,0.10F,1.0F}, {0.08F,0.23F,0.54F,1.0F},
        {0.82F,0.82F,0.78F,1.0F}, {0.12F,0.12F,0.13F,1.0F},
        {0.92F,0.58F,0.08F,1.0F}, {0.18F,0.50F,0.32F,1.0F},
        {0.53F,0.18F,0.48F,1.0F}, {0.68F,0.70F,0.73F,1.0F}}};
    constexpr std::array<std::array<float, 4>, 6U> pedestrian_colors{{
        {0.86F,0.22F,0.18F,1.0F}, {0.12F,0.36F,0.72F,1.0F},
        {0.88F,0.67F,0.18F,1.0F}, {0.18F,0.54F,0.36F,1.0F},
        {0.54F,0.28F,0.67F,1.0F}, {0.78F,0.78F,0.75F,1.0F}}};

    for (const auto segment_id : segment_ids) {
        if (metrics.vehicle_count >= config.maximum_vehicles &&
            metrics.pedestrian_count >= config.maximum_pedestrians) break;
        const auto* segment = source.find_segment(segment_id);
        const auto found = by_segment.find(segment_id);
        ++metrics.considered_segments;
        if (segment == nullptr || found == by_segment.end() ||
            found->second->combined_flow < config.minimum_visible_flow) continue;
        const auto* from = source.find_node(segment->from_node);
        const auto* to = source.find_node(segment->to_node);
        if (from == nullptr || to == nullptr) continue;
        auto points = transport::segment_centerline(*segment, from->position, to->position);
        if (points.size() < 2U) continue;
        std::vector<double> cumulative(points.size(), 0.0);
        for (std::size_t index = 1U; index < points.size(); ++index) {
            cumulative[index] = cumulative[index - 1U] + std::hypot(
                points[index].x - points[index - 1U].x,
                points[index].y - points[index - 1U].y);
        }
        const auto length = cumulative.back();
        if (length < 8.0) continue;

        const auto& traffic = *found->second;
        const auto flow_score = std::log2(traffic.combined_flow + 1.0) * 0.72 +
            std::clamp(traffic.combined_vc, 0.0, 2.0) * 1.7;
        auto vehicles = static_cast<std::size_t>(std::clamp(std::floor(flow_score), 1.0, 6.0));
        vehicles = std::min(vehicles, config.maximum_vehicles - metrics.vehicle_count);
        auto pedestrians = segment->profile == transport::RoadProfile::HighCapacity ? 0U :
            static_cast<std::size_t>(std::clamp(std::floor(flow_score * 0.42), 0.0, 3.0));
        pedestrians = std::min(pedestrians,
            config.maximum_pedestrians - metrics.pedestrian_count);
        const auto seed = splitmix64(segment_id ^ 0x524F414441435449ULL);
        const auto speed = 4.5 + 9.5 * (1.0 - std::clamp(traffic.combined_vc, 0.0, 1.0));
        const auto road_half_width = road_visual_width(segment->profile) * 0.5;
        const auto lane_offset = std::min(road_half_width * 0.36, 3.25);

        bool represented = false;
        for (std::size_t index = 0U; index < vehicles; ++index) {
            const bool reverse = segment->directionality == transport::RoadDirectionality::TwoWay &&
                ((index + static_cast<std::size_t>(seed & 1U)) & 1U) != 0U;
            const auto phase = std::fmod(visual_time_seconds * speed +
                static_cast<double>((seed >> (index % 8U)) & 0xffffU) * 0.013 +
                static_cast<double>(index) * length / std::max<std::size_t>(1U, vehicles), length);
            PathSample sample{};
            if (!sample_path(points, cumulative, reverse ? length - phase : phase, sample) ||
                !within_bounds(sample.point, render_bounds)) continue;
            const auto normal_x = -sample.tangent.y;
            const auto normal_z = sample.tangent.x;
            const auto lateral = reverse ? lane_offset : -lane_offset;
            const auto x = sample.point.x + normal_x * lateral;
            const auto z = sample.point.y + normal_z * lateral;
            const auto heading = std::atan2(sample.tangent.y, sample.tangent.x) +
                (reverse ? 3.14159265358979323846 : 0.0);
            const auto color_index = static_cast<std::size_t>(splitmix64(seed + index) %
                vehicle_colors.size());
            const bool freight = ((splitmix64(seed + index * 17U) >> 8U) & 7U) == 0U;
            const auto elevation = visual_elevation(*segment, sample, terrain);
            append_prism(mesh, x, z, elevation, heading, freight ? 6.2 : 4.2,
                freight ? 2.25 : 1.78, freight ? 2.45 : 1.25,
                vehicle_colors[color_index]);
            if (!freight) {
                auto roof = vehicle_colors[color_index];
                roof[0] *= 0.74F; roof[1] *= 0.78F; roof[2] *= 0.84F;
                append_prism(mesh, x - std::cos(heading) * 0.18,
                    z - std::sin(heading) * 0.18, elevation + 1.25, heading,
                    2.15, 1.48, 0.46, roof);
            }
            ++metrics.vehicle_count;
            represented = true;
        }

        const auto pedestrian_offset = std::max(road_half_width - 0.95, lane_offset + 1.5);
        for (std::size_t index = 0U; index < pedestrians; ++index) {
            const auto walking_speed = 1.25 + static_cast<double>((seed >> 20U) & 7U) * 0.04;
            const auto phase = std::fmod(visual_time_seconds * walking_speed +
                static_cast<double>((seed >> ((index + 3U) % 8U)) & 0xffffU) * 0.009 +
                static_cast<double>(index) * length / std::max<std::size_t>(1U, pedestrians), length);
            PathSample sample{};
            if (!sample_path(points, cumulative, phase, sample) ||
                !within_bounds(sample.point, render_bounds)) continue;
            const auto side = ((seed >> index) & 1U) == 0U ? -1.0 : 1.0;
            const auto x = sample.point.x - sample.tangent.y * pedestrian_offset * side;
            const auto z = sample.point.y + sample.tangent.x * pedestrian_offset * side;
            const auto elevation = visual_elevation(*segment, sample, terrain) + 0.14;
            const auto color_index = static_cast<std::size_t>(splitmix64(seed + index * 31U) %
                pedestrian_colors.size());
            append_prism(mesh, x, z, elevation, 0.0, 0.34, 0.34, 1.48,
                pedestrian_colors[color_index]);
            std::array<float, 4> head{0.72F,0.55F,0.42F,1.0F};
            append_prism(mesh, x, z, elevation + 1.48, 0.0, 0.30, 0.30, 0.30, head);
            ++metrics.pedestrian_count;
            represented = true;
        }
        if (represented) ++metrics.represented_segments;
    }
    if (output_metrics != nullptr) *output_metrics = metrics;
    return mesh;
}

} // namespace metroplex::graphics

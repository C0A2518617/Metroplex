#include "engine/terrain/road_elevation.h"

#include <algorithm>
#include <cmath>

namespace metroplex::terrain {

RoadElevationProfile build_road_elevation_profile(const TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& source, const transport::RoadSourceSegment& segment) {
    RoadElevationProfile profile{};
    profile.mode = segment.elevation_mode;
    const auto* from = source.find_node(segment.from_node);
    const auto* to = source.find_node(segment.to_node);
    if (from == nullptr || to == nullptr) return profile;
    auto points = transport::segment_centerline(segment, from->position, to->position);
    if (points.size() < 2U) return profile;
    if (segment.elevation_mode == transport::RoadElevationMode::FollowTerrain) {
        std::vector<transport::RoadGeometryPoint> sampled;
        sampled.reserve(points.size()); sampled.push_back(points.front());
        const double interval = std::max(terrain.config().sample_spacing, 2.0);
        for (std::size_t index = 1; index < points.size(); ++index) {
            const auto a = points[index - 1U]; const auto b = points[index];
            const double horizontal = std::hypot(b.x - a.x, b.y - a.y);
            const auto pieces = std::max<std::uint32_t>(1U, static_cast<std::uint32_t>(std::ceil(horizontal / interval)));
            for (std::uint32_t piece = 1; piece <= pieces; ++piece) {
                const double t = static_cast<double>(piece) / pieces;
                sampled.push_back({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t});
            }
        }
        points = std::move(sampled);
    }
    profile.samples.reserve(points.size());
    profile.dependencies.reserve(points.size());
    for (const auto point : points) {
        double elevation = segment.fixed_elevation;
        if (segment.elevation_mode == transport::RoadElevationMode::FollowTerrain) {
            const auto sample = terrain.sample_height(point.x, point.y);
            ++profile.terrain_queries;
            if (!sample) return profile;
            elevation = sample.height;
            profile.dependencies.push_back(terrain.page_coord(point.x, point.y));
        }
        if (segment.grade == transport::RoadGrade::GradeSeparated) elevation += 0.18;
        profile.samples.push_back({point, elevation});
    }
    std::sort(profile.dependencies.begin(), profile.dependencies.end(), [](auto a, auto b) { return a.z != b.z ? a.z < b.z : a.x < b.x; });
    profile.dependencies.erase(std::unique(profile.dependencies.begin(), profile.dependencies.end()), profile.dependencies.end());
    double grade_sum = 0.0;
    std::size_t grade_count = 0;
    for (std::size_t index = 1; index < profile.samples.size(); ++index) {
        const auto& a = profile.samples[index - 1U];
        const auto& b = profile.samples[index];
        const double horizontal = std::hypot(b.position.x - a.position.x, b.position.y - a.position.y);
        if (horizontal <= 1.0e-12) continue;
        const double grade = std::abs(b.elevation - a.elevation) / horizontal;
        grade_sum += grade; ++grade_count; profile.max_grade = std::max(profile.max_grade, grade);
    }
    profile.mean_grade = grade_count == 0U ? 0.0 : grade_sum / static_cast<double>(grade_count);
    profile.slope_class = profile.max_grade <= 0.08 ? RoadSlopeClass::Acceptable :
        (profile.max_grade <= 0.15 ? RoadSlopeClass::Steep : RoadSlopeClass::Extreme);
    profile.complete = true;
    return profile;
}

} // namespace metroplex::terrain

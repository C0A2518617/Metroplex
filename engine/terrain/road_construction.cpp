#include "engine/terrain/road_construction.h"
#include "engine/transport/road_corridor.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace metroplex::terrain {
namespace {
double prototype_width(transport::RoadProfile profile) noexcept {
    return transport::road_corridor_type(profile).total_width;
}
}

transport::InfrastructureAlignment build_road_infrastructure_alignment(
    const TerrainHeightfield& terrain, const transport::RoadNetworkSource& source,
    const transport::RoadSourceSegment& segment, const RoadElevationProfile& elevation,
    const RoadConstructionConfig& config) {
    if (!elevation.complete || elevation.samples.size() < 2U ||
        source.find_node(segment.from_node) == nullptr || source.find_node(segment.to_node) == nullptr)
        return {};
    std::vector<transport::InfrastructureAlignmentSample> samples;
    const auto interval = std::max(terrain.config().sample_spacing, 2.0);
    double base_distance = 0.0;
    for (std::size_t index = 1U; index < elevation.samples.size(); ++index) {
        const auto& a = elevation.samples[index - 1U];
        const auto& b = elevation.samples[index];
        const auto length = std::hypot(b.position.x - a.position.x,
            b.position.y - a.position.y);
        const auto steps = std::max<std::size_t>(1U,
            static_cast<std::size_t>(std::ceil(length / interval)));
        const auto first_step = index == 1U ? 0U : 1U;
        for (std::size_t step = first_step; step <= steps; ++step) {
            const auto t = static_cast<double>(step) / static_cast<double>(steps);
            const auto x = a.position.x + (b.position.x - a.position.x) * t;
            const auto z = a.position.y + (b.position.y - a.position.y) * t;
            const auto road_elevation = a.elevation + (b.elevation - a.elevation) * t;
            const auto height = terrain.sample_height(x, z);
            if (!height) return {};
            samples.push_back({base_distance + length * t, x, z,
                road_elevation, height.height});
        }
        base_distance += length;
    }
    const transport::InfrastructureCrossSection section{
        prototype_width(segment.profile), config.tunnel_internal_height,
        config.required_clearance, config.lining_thickness, config.deck_thickness};
    return transport::classify_infrastructure_alignment(samples, section,
        {config.bridge_clearance, config.tunnel_cover, config.minimum_structure_span});
}

RoadStructuralProfile build_road_structural_profile(
    const TerrainHeightfield& terrain, const transport::RoadNetworkSource& source,
    const transport::RoadSourceSegment& segment, const RoadElevationProfile& elevation,
    const RoadConstructionConfig& config) {
    RoadStructuralProfile result{};
    const auto alignment = build_road_infrastructure_alignment(
        terrain, source, segment, elevation, config);
    if (!alignment.complete) return result;
    result.terrain_queries = alignment.samples.size();
    result.bridge_length = alignment.bridge_length;
    result.tunnel_length = alignment.tunnel_length;
    bool first_sample = true;
    for (const auto& sample : alignment.samples) {
        result.minimum_bridge_clearance = first_sample ? sample.ground_clearance :
            std::min(result.minimum_bridge_clearance, sample.ground_clearance);
        result.maximum_tunnel_cover = std::max(result.maximum_tunnel_cover,
            sample.terrain_elevation - sample.elevation);
        first_sample = false;
    }
    result.spans.reserve(alignment.spans.size());
    for (const auto& span : alignment.spans) {
        const auto type = span.mode == transport::InfrastructureMode::Tunnel ?
            transport::RoadStructuralType::Tunnel :
            span.mode == transport::InfrastructureMode::Bridge ?
                transport::RoadStructuralType::Bridge : transport::RoadStructuralType::Surface;
        result.spans.push_back({type, span.start_distance, span.end_distance});
    }
    result.complete = true;
    return result;
}

RoadConstructionDiagnostic evaluate_road_construction(const TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& source, const transport::RoadSourceSegment& segment,
    const RoadConstructionConfig& config) {
    RoadConstructionDiagnostic result{};
    if (!std::isfinite(config.normal_grade) || !std::isfinite(config.steep_grade) ||
        !std::isfinite(config.bridge_clearance) || !std::isfinite(config.tunnel_cover) ||
        !std::isfinite(config.minimum_structure_span) || config.normal_grade < 0.0 ||
        config.steep_grade < config.normal_grade || config.bridge_clearance < 0.0 ||
        config.tunnel_cover < 0.0 || config.minimum_structure_span < 0.0 ||
        !std::isfinite(config.tunnel_internal_height) || !std::isfinite(config.required_clearance) ||
        !std::isfinite(config.lining_thickness) || !std::isfinite(config.deck_thickness) ||
        config.tunnel_internal_height < 0.0 || config.required_clearance < 0.0 ||
        config.lining_thickness < 0.0 || config.deck_thickness < 0.0) return result;
    const auto* from = source.find_node(segment.from_node); const auto* to = source.find_node(segment.to_node);
    if (from == nullptr || to == nullptr) return result;
    auto points = transport::segment_centerline(segment, from->position, to->position);
    if (points.size() < 2U) return result;
    std::vector<transport::RoadGeometryPoint> sampled;
    sampled.push_back(points.front());
    const double interval = std::max(terrain.config().sample_spacing, 2.0);
    for (std::size_t index = 1; index < points.size(); ++index) {
        const auto a = points[index - 1U]; const auto b = points[index];
        const double length = std::hypot(b.x - a.x, b.y - a.y);
        const double piece_count = std::ceil(length / interval);
        if (!std::isfinite(piece_count) || piece_count > std::numeric_limits<std::uint32_t>::max()) return result;
        const auto pieces = std::max<std::uint32_t>(1U, static_cast<std::uint32_t>(piece_count));
        for (std::uint32_t piece = 1; piece <= pieces; ++piece) {
            const double t = static_cast<double>(piece) / pieces;
            sampled.push_back({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t});
        }
    }
    std::vector<double> terrain_heights; terrain_heights.reserve(sampled.size());
    std::vector<double> desired; desired.reserve(sampled.size());
    double total_horizontal = 0.0;
    std::vector<double> distances(sampled.size(), 0.0);
    for (std::size_t index = 1; index < sampled.size(); ++index) {
        total_horizontal += std::hypot(sampled[index].x - sampled[index - 1U].x, sampled[index].y - sampled[index - 1U].y);
        distances[index] = total_horizontal;
    }
    for (std::size_t index = 0; index < sampled.size(); ++index) {
        const auto point = sampled[index];
        const auto height = terrain.sample_height(point.x, point.y); ++result.terrain_queries;
        if (!height) return result;
        terrain_heights.push_back(height.height);
        double constructed = segment.elevation_mode == transport::RoadElevationMode::FollowTerrain ? height.height : segment.fixed_elevation;
        if (segment.elevation_mode == transport::RoadElevationMode::Fixed && segment.linear_vertical_profile && total_horizontal > 1.0e-12) {
            constructed += (segment.fixed_elevation_end - segment.fixed_elevation) *
                transport::road_vertical_profile_blend(distances[index] / total_horizontal);
        }
        desired.push_back(constructed +
            (segment.grade == transport::RoadGrade::GradeSeparated ? 0.18 : 0.0));
        result.affected_pages.push_back(terrain.page_coord(point.x, point.y));
    }
    std::sort(result.affected_pages.begin(), result.affected_pages.end(), [](auto a, auto b) { return a.z != b.z ? a.z < b.z : a.x < b.x; });
    result.affected_pages.erase(std::unique(result.affected_pages.begin(), result.affected_pages.end()), result.affected_pages.end());
    const double width = prototype_width(segment.profile);
    const double bridge_threshold = config.bridge_clearance + config.deck_thickness;
    const double tunnel_threshold = config.tunnel_cover + config.tunnel_internal_height +
        config.required_clearance + config.lining_thickness;
    double grade_sum = 0.0; std::size_t grade_count = 0; double bridge_run = 0.0; double tunnel_run = 0.0;
    for (std::size_t index = 0; index < sampled.size(); ++index) {
        const double delta = desired[index] - terrain_heights[index];
        result.maximum_fill_height = std::max(result.maximum_fill_height, delta);
        result.maximum_cut_depth = std::max(result.maximum_cut_depth, -delta);
        if (index == 0U) continue;
        const double horizontal = std::hypot(sampled[index].x - sampled[index - 1U].x, sampled[index].y - sampled[index - 1U].y);
        if (horizontal <= 1.0e-12) continue;
        const double previous_delta = desired[index - 1U] - terrain_heights[index - 1U];
        result.fill += (std::max(delta, 0.0) + std::max(previous_delta, 0.0)) * 0.5 * horizontal * width;
        result.cut += (std::max(-delta, 0.0) + std::max(-previous_delta, 0.0)) * 0.5 * horizontal * width;
        const double elevation_delta = desired[index] - desired[index - 1U];
        const double grade = std::abs(elevation_delta) / horizontal;
        if (config.normal_grade > 0.0) result.minimum_transition_length = std::max(
            result.minimum_transition_length, std::abs(elevation_delta) / config.normal_grade);
        grade_sum += grade; ++grade_count; result.max_grade = std::max(result.max_grade, grade);
        result.horizontal_length += horizontal; result.spatial_length += std::hypot(horizontal, elevation_delta);
        if (delta >= bridge_threshold && previous_delta >= bridge_threshold) bridge_run += horizontal;
        else { result.bridge_span = std::max(result.bridge_span, bridge_run); bridge_run = 0.0; }
        if (-delta >= tunnel_threshold && -previous_delta >= tunnel_threshold) tunnel_run += horizontal;
        else { result.tunnel_span = std::max(result.tunnel_span, tunnel_run); tunnel_run = 0.0; }
    }
    result.bridge_span = std::max(result.bridge_span, bridge_run); result.tunnel_span = std::max(result.tunnel_span, tunnel_run);
    result.mean_grade = grade_count == 0U ? 0.0 : grade_sum / static_cast<double>(grade_count);
    result.difficulty = result.horizontal_length + (result.cut + result.fill) * 0.5 + result.max_grade * result.horizontal_length * 4.0;
    if (result.bridge_span >= config.minimum_structure_span && result.bridge_span >= result.tunnel_span) result.classification = RoadConstructionClass::BridgeCandidate;
    else if (result.tunnel_span >= config.minimum_structure_span) result.classification = RoadConstructionClass::TunnelCandidate;
    else if (result.max_grade > config.steep_grade) result.classification = RoadConstructionClass::RequiresIntervention;
    else if (result.max_grade > config.normal_grade || result.cut + result.fill > 1.0e-6) result.classification = RoadConstructionClass::SurfaceWithEarthwork;
    else result.classification = RoadConstructionClass::SurfaceFeasible;
    return result;
}

const char* road_construction_class_name(RoadConstructionClass value) noexcept {
    switch (value) {
    case RoadConstructionClass::SurfaceFeasible: return "surface";
    case RoadConstructionClass::SurfaceWithEarthwork: return "earthwork";
    case RoadConstructionClass::BridgeCandidate: return "bridge-candidate";
    case RoadConstructionClass::TunnelCandidate: return "tunnel-candidate";
    case RoadConstructionClass::RequiresIntervention: return "requires-intervention";
    case RoadConstructionClass::Invalid: return "invalid";
    }
    return "invalid";
}

} // namespace metroplex::terrain

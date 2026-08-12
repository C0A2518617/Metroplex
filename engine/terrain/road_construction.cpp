#include "engine/terrain/road_construction.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace metroplex::terrain {
namespace {
double prototype_width(transport::RoadProfile profile) noexcept {
    switch (profile) {
    case transport::RoadProfile::Local: return 0.8;
    case transport::RoadProfile::Arterial: return 1.35;
    case transport::RoadProfile::HighCapacity: return 2.0;
    case transport::RoadProfile::Collector: return 1.05;
    }
    return 0.8;
}
}

RoadStructuralProfile build_road_structural_profile(
    const TerrainHeightfield& terrain, const transport::RoadNetworkSource& source,
    const transport::RoadSourceSegment& segment, const RoadElevationProfile& elevation,
    const RoadConstructionConfig& config) {
    RoadStructuralProfile result{};
    if (!elevation.complete || elevation.samples.size() < 2U || !std::isfinite(config.bridge_clearance) ||
        !std::isfinite(config.tunnel_cover) || !std::isfinite(config.minimum_structure_span) ||
        config.bridge_clearance < 0.0 || config.tunnel_cover < 0.0 || config.minimum_structure_span < 0.0) return result;
    const auto* from = source.find_node(segment.from_node);
    const auto* to = source.find_node(segment.to_node);
    if (from == nullptr || to == nullptr) return result;

    struct Sample { double distance = 0.0; double terrain = 0.0; double elevation = 0.0; };
    std::vector<Sample> samples;
    samples.reserve(elevation.samples.size());
    double distance = 0.0;
    for (std::size_t index = 0; index < elevation.samples.size(); ++index) {
        if (index != 0U) {
            const auto& a = elevation.samples[index - 1U].position;
            const auto& b = elevation.samples[index].position;
            distance += std::hypot(b.x - a.x, b.y - a.y);
        }
        const auto& point = elevation.samples[index];
        const auto height = terrain.sample_height(point.position.x, point.position.y);
        ++result.terrain_queries;
        if (!height) return result;
        samples.push_back({distance, height.height, point.elevation});
    }
    if (samples.back().distance <= 1.0e-9) return result;

    result.spans.push_back({transport::RoadStructuralType::Surface, 0.0, samples.back().distance});
    const auto replace_interval = [&](double start, double end, transport::RoadStructuralType type) {
        if (end - start < config.minimum_structure_span) return;
        std::vector<RoadStructuralSpan> next;
        next.reserve(result.spans.size() + 2U);
        for (const auto span : result.spans) {
            if (span.end_distance <= start + 1.0e-9 || span.start_distance >= end - 1.0e-9) {
                next.push_back(span);
                continue;
            }
            if (span.start_distance < start) next.push_back({span.type, span.start_distance, start});
            next.push_back({type, std::max(span.start_distance, start), std::min(span.end_distance, end)});
            if (span.end_distance > end) next.push_back({span.type, end, span.end_distance});
        }
        std::sort(next.begin(), next.end(), [](const auto& left, const auto& right) {
            return left.start_distance < right.start_distance;
        });
        result.spans = std::move(next);
    };
    auto emit_run = [&](transport::RoadStructuralType type, double start, double end) {
        if (end - start < config.minimum_structure_span) return;
        replace_interval(start, end, type);
        if (type == transport::RoadStructuralType::Bridge) result.bridge_length += end - start;
        if (type == transport::RoadStructuralType::Tunnel) result.tunnel_length += end - start;
    };
    double bridge_start = -1.0; double tunnel_start = -1.0;
    for (std::size_t index = 0; index + 1U < samples.size(); ++index) {
        const auto& a = samples[index]; const auto& b = samples[index + 1U];
        const double interval = b.distance - a.distance;
        if (interval <= 1.0e-9) continue;
        const double clearance_a = a.elevation - a.terrain;
        const double clearance_b = b.elevation - b.terrain;
        result.minimum_bridge_clearance = index == 0U ? std::min(clearance_a, clearance_b) :
            std::min(result.minimum_bridge_clearance, std::min(clearance_a, clearance_b));
        result.maximum_tunnel_cover = std::max(result.maximum_tunnel_cover, std::max(-clearance_a, -clearance_b));
        const bool bridge = clearance_a >= config.bridge_clearance && clearance_b >= config.bridge_clearance;
        const bool tunnel = -clearance_a >= config.tunnel_cover && -clearance_b >= config.tunnel_cover;
        if (bridge && bridge_start < 0.0) bridge_start = a.distance;
        if (!bridge && bridge_start >= 0.0) { emit_run(transport::RoadStructuralType::Bridge, bridge_start, a.distance); bridge_start = -1.0; }
        if (tunnel && tunnel_start < 0.0) tunnel_start = a.distance;
        if (!tunnel && tunnel_start >= 0.0) { emit_run(transport::RoadStructuralType::Tunnel, tunnel_start, a.distance); tunnel_start = -1.0; }
    }
    if (bridge_start >= 0.0) emit_run(transport::RoadStructuralType::Bridge, bridge_start, samples.back().distance);
    if (tunnel_start >= 0.0) emit_run(transport::RoadStructuralType::Tunnel, tunnel_start, samples.back().distance);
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
        config.tunnel_cover < 0.0 || config.minimum_structure_span < 0.0) return result;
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
            constructed += (segment.fixed_elevation_end - segment.fixed_elevation) * distances[index] / total_horizontal;
        }
        desired.push_back(constructed +
            (segment.grade == transport::RoadGrade::GradeSeparated ? 0.18 : 0.0));
        result.affected_pages.push_back(terrain.page_coord(point.x, point.y));
    }
    std::sort(result.affected_pages.begin(), result.affected_pages.end(), [](auto a, auto b) { return a.z != b.z ? a.z < b.z : a.x < b.x; });
    result.affected_pages.erase(std::unique(result.affected_pages.begin(), result.affected_pages.end()), result.affected_pages.end());
    const double width = prototype_width(segment.profile);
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
        if (delta >= config.bridge_clearance && previous_delta >= config.bridge_clearance) bridge_run += horizontal;
        else { result.bridge_span = std::max(result.bridge_span, bridge_run); bridge_run = 0.0; }
        if (-delta >= config.tunnel_cover && -previous_delta >= config.tunnel_cover) tunnel_run += horizontal;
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

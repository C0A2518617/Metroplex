#include "engine/transport/infrastructure_alignment.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace metroplex::transport {
namespace {

bool finite_sample(const InfrastructureAlignmentSample& sample) noexcept {
    return std::isfinite(sample.distance) && std::isfinite(sample.x) &&
        std::isfinite(sample.z) && std::isfinite(sample.elevation) &&
        std::isfinite(sample.terrain_elevation);
}

double mode_envelope(const InfrastructureCrossSection& section,
    InfrastructureMode mode) noexcept {
    if (mode == InfrastructureMode::Tunnel)
        return section.internal_height + section.required_clearance + section.lining_thickness;
    return section.deck_thickness + section.required_clearance;
}

InfrastructureAlignmentSample interpolate(const InfrastructureAlignmentSample& a,
    const InfrastructureAlignmentSample& b, double distance) noexcept {
    const auto range = b.distance - a.distance;
    const auto t = range <= 1.0e-12 ? 0.0 : std::clamp((distance - a.distance) / range, 0.0, 1.0);
    InfrastructureAlignmentSample result{};
    result.distance = distance;
    result.x = a.x + (b.x - a.x) * t;
    result.z = a.z + (b.z - a.z) * t;
    result.elevation = a.elevation + (b.elevation - a.elevation) * t;
    result.terrain_elevation = a.terrain_elevation +
        (b.terrain_elevation - a.terrain_elevation) * t;
    result.grade = a.grade + (b.grade - a.grade) * t;
    result.ground_clearance = result.elevation - result.terrain_elevation;
    result.tunnel_depth = std::max(0.0, -result.ground_clearance);
    result.mode = t < 0.5 ? a.mode : b.mode;
    return result;
}

InfrastructureAlignmentSample sample_at(const InfrastructureAlignment& alignment,
    double distance) noexcept {
    if (alignment.samples.empty()) return {};
    const auto upper = std::lower_bound(alignment.samples.begin(), alignment.samples.end(), distance,
        [](const auto& sample, double value) { return sample.distance < value; });
    if (upper == alignment.samples.begin()) return *upper;
    if (upper == alignment.samples.end()) return alignment.samples.back();
    return interpolate(*(upper - 1), *upper, distance);
}

InfrastructureMode mode_at(const InfrastructureAlignment& alignment, double distance) noexcept {
    for (const auto& span : alignment.spans) {
        if (distance >= span.start_distance - 1.0e-8 &&
            distance <= span.end_distance + 1.0e-8) return span.mode;
    }
    return InfrastructureMode::Surface;
}

} // namespace

InfrastructureAlignment classify_infrastructure_alignment(
    std::span<const InfrastructureAlignmentSample> input,
    const InfrastructureCrossSection& cross_section,
    const InfrastructureClassificationConfig& config) {
    InfrastructureAlignment result{};
    result.cross_section = cross_section;
    if (input.size() < 2U || !std::isfinite(cross_section.width) ||
        !std::isfinite(cross_section.internal_height) ||
        !std::isfinite(cross_section.required_clearance) ||
        !std::isfinite(cross_section.lining_thickness) ||
        !std::isfinite(cross_section.deck_thickness) || cross_section.width <= 0.0 ||
        cross_section.internal_height < 0.0 || cross_section.required_clearance < 0.0 ||
        cross_section.lining_thickness < 0.0 || cross_section.deck_thickness < 0.0 ||
        !std::isfinite(config.bridge_clearance) || !std::isfinite(config.tunnel_cover) ||
        !std::isfinite(config.minimum_structure_span) || config.bridge_clearance < 0.0 ||
        config.tunnel_cover < 0.0 || config.minimum_structure_span < 0.0 ||
        !std::all_of(input.begin(), input.end(), finite_sample)) return result;

    result.samples.assign(input.begin(), input.end());
    for (std::size_t index = 0U; index < result.samples.size(); ++index) {
        auto& sample = result.samples[index];
        sample.ground_clearance = sample.elevation - sample.terrain_elevation;
        sample.tunnel_depth = std::max(0.0, -sample.ground_clearance);
        if (index != 0U) {
            const auto& previous = result.samples[index - 1U];
            const auto horizontal = std::hypot(sample.x - previous.x, sample.z - previous.z);
            if (horizontal > 1.0e-12) {
                sample.grade = (sample.elevation - previous.elevation) / horizontal;
                result.maximum_grade = std::max(result.maximum_grade, std::abs(sample.grade));
                result.horizontal_length += horizontal;
            }
        }
    }
    if (result.horizontal_length <= 1.0e-9) return result;

    const auto tunnel_threshold = cross_section.internal_height +
        cross_section.required_clearance + cross_section.lining_thickness + config.tunnel_cover;
    const auto bridge_threshold = cross_section.deck_thickness + config.bridge_clearance;
    for (auto& sample : result.samples) {
        if (sample.terrain_elevation - sample.elevation >= tunnel_threshold)
            sample.mode = InfrastructureMode::Tunnel;
        else if (sample.elevation - sample.terrain_elevation >= bridge_threshold)
            sample.mode = InfrastructureMode::Bridge;
        else
            sample.mode = InfrastructureMode::Surface;
    }

    // Interpolate threshold crossings so portal positions do not jump between
    // coarse terrain samples as the alignment is moved.
    std::vector<double> boundaries{result.samples.front().distance,
        result.samples.back().distance};
    for (std::size_t index = 1U; index < result.samples.size(); ++index) {
        const auto& a = result.samples[index - 1U];
        const auto& b = result.samples[index];
        const auto add_crossing = [&](double threshold) {
            const auto da = a.terrain_elevation - a.elevation - threshold;
            const auto db = b.terrain_elevation - b.elevation - threshold;
            if ((da < 0.0 && db >= 0.0) || (da >= 0.0 && db < 0.0)) {
                const auto denominator = da - db;
                if (std::abs(denominator) > 1.0e-12)
                    boundaries.push_back(a.distance + (b.distance - a.distance) * da / denominator);
            }
        };
        add_crossing(tunnel_threshold);
        const auto bridge_da = a.elevation - a.terrain_elevation - bridge_threshold;
        const auto bridge_db = b.elevation - b.terrain_elevation - bridge_threshold;
        if ((bridge_da < 0.0 && bridge_db >= 0.0) ||
            (bridge_da >= 0.0 && bridge_db < 0.0)) {
            const auto denominator = bridge_da - bridge_db;
            if (std::abs(denominator) > 1.0e-12)
                boundaries.push_back(a.distance + (b.distance - a.distance) *
                    bridge_da / denominator);
        }
    }
    std::sort(boundaries.begin(), boundaries.end());
    boundaries.erase(std::unique(boundaries.begin(), boundaries.end(),
        [](double left, double right) { return std::abs(left - right) <= 1.0e-8; }), boundaries.end());

    for (std::size_t index = 1U; index < boundaries.size(); ++index) {
        const auto start = boundaries[index - 1U];
        const auto end = boundaries[index];
        if (end - start <= 1.0e-9) continue;
        const auto middle = sample_at(result, (start + end) * 0.5);
        auto mode = InfrastructureMode::Surface;
        if (middle.terrain_elevation - middle.elevation >= tunnel_threshold)
            mode = InfrastructureMode::Tunnel;
        else if (middle.elevation - middle.terrain_elevation >= bridge_threshold)
            mode = InfrastructureMode::Bridge;
        result.spans.push_back({mode, start, end});
    }
    for (auto& span : result.spans) {
        if (span.mode != InfrastructureMode::Surface &&
            span.end_distance - span.start_distance < config.minimum_structure_span)
            span.mode = InfrastructureMode::Surface;
    }
    std::vector<InfrastructureSpan> merged;
    for (const auto span : result.spans) {
        if (!merged.empty() && merged.back().mode == span.mode &&
            std::abs(merged.back().end_distance - span.start_distance) <= 1.0e-8)
            merged.back().end_distance = span.end_distance;
        else
            merged.push_back(span);
    }
    result.spans = std::move(merged);
    for (const auto& span : result.spans) {
        if (span.mode == InfrastructureMode::Bridge)
            result.bridge_length += span.end_distance - span.start_distance;
        if (span.mode == InfrastructureMode::Tunnel)
            result.tunnel_length += span.end_distance - span.start_distance;
    }
    result.complete = true;
    return result;
}

std::vector<TunnelPortalDescriptor> build_tunnel_portals(
    const InfrastructureAlignment& alignment) {
    std::vector<TunnelPortalDescriptor> result;
    if (!alignment.complete || alignment.samples.size() < 2U) return result;
    for (const auto& span : alignment.spans) {
        if (span.mode != InfrastructureMode::Tunnel) continue;
        for (const auto endpoint : {std::pair{span.start_distance, true},
            std::pair{span.end_distance, false}}) {
            const auto sample = sample_at(alignment, endpoint.first);
            const auto epsilon = std::max(0.05, alignment.horizontal_length * 0.0005);
            const auto before = sample_at(alignment, std::max(0.0, endpoint.first - epsilon));
            const auto after = sample_at(alignment,
                std::min(alignment.horizontal_length, endpoint.first + epsilon));
            auto tangent_x = after.x - before.x;
            auto tangent_z = after.z - before.z;
            const auto length = std::hypot(tangent_x, tangent_z);
            if (length > 1.0e-12) { tangent_x /= length; tangent_z /= length; }
            result.push_back({endpoint.first, sample.x, sample.z, sample.elevation,
                tangent_x, tangent_z,
                alignment.cross_section.width + alignment.cross_section.lining_thickness * 2.0,
                alignment.cross_section.internal_height + alignment.cross_section.required_clearance +
                    alignment.cross_section.lining_thickness * 2.0,
                endpoint.second});
        }
    }
    return result;
}

InfrastructureCostMetrics estimate_infrastructure_cost(
    const InfrastructureAlignment& alignment, double cut_unit_cost,
    double fill_unit_cost, double tunnel_unit_cost_per_cubic_metre,
    double portal_unit_cost) {
    InfrastructureCostMetrics result{};
    if (!alignment.complete || alignment.samples.size() < 2U ||
        !std::isfinite(cut_unit_cost) || !std::isfinite(fill_unit_cost) ||
        !std::isfinite(tunnel_unit_cost_per_cubic_metre) || !std::isfinite(portal_unit_cost))
        return result;
    for (std::size_t index = 1U; index < alignment.samples.size(); ++index) {
        const auto& a = alignment.samples[index - 1U];
        const auto& b = alignment.samples[index];
        const auto length = std::hypot(b.x - a.x, b.z - a.z);
        const auto delta_a = a.elevation - a.terrain_elevation;
        const auto delta_b = b.elevation - b.terrain_elevation;
        result.fill_volume += (std::max(0.0, delta_a) + std::max(0.0, delta_b)) *
            0.5 * length * alignment.cross_section.width;
        result.cut_volume += (std::max(0.0, -delta_a) + std::max(0.0, -delta_b)) *
            0.5 * length * alignment.cross_section.width;
    }
    result.tunnel_length = alignment.tunnel_length;
    result.tunnel_cross_section = alignment.cross_section.width *
        (alignment.cross_section.internal_height + alignment.cross_section.required_clearance +
            alignment.cross_section.lining_thickness * 2.0);
    result.portal_count = build_tunnel_portals(alignment).size();
    result.estimated_earthwork_cost = result.cut_volume * cut_unit_cost +
        result.fill_volume * fill_unit_cost;
    result.estimated_tunnel_cost = result.tunnel_length * result.tunnel_cross_section *
        tunnel_unit_cost_per_cubic_metre + static_cast<double>(result.portal_count) * portal_unit_cost;
    return result;
}

InfrastructureEarthworkPlan build_infrastructure_earthwork_plan(
    const InfrastructureAlignment& alignment,
    const InfrastructureEarthworkConfig& config) {
    InfrastructureEarthworkPlan result{};
    if (!alignment.complete || alignment.samples.size() < 2U ||
        !std::isfinite(config.shoulder_width) ||
        !std::isfinite(config.transition_margin) ||
        config.shoulder_width < 0.0 || config.transition_margin < 0.0)
        return result;
    const auto flatten_half_width = alignment.cross_section.width * 0.5 +
        config.shoulder_width;
    const auto affected_half_width = flatten_half_width + config.transition_margin;
    result.maximum_affected_half_width = affected_half_width;
    result.samples.reserve(alignment.samples.size() + alignment.spans.size() * 2U);
    for (const auto& span : alignment.spans) {
        if (span.mode != InfrastructureMode::Surface &&
            span.mode != InfrastructureMode::FollowTerrain) continue;
        std::vector<double> distances{span.start_distance};
        for (const auto& sample : alignment.samples) {
            if (sample.distance > span.start_distance + 1.0e-8 &&
                sample.distance < span.end_distance - 1.0e-8)
                distances.push_back(sample.distance);
        }
        if (span.end_distance > span.start_distance + 1.0e-8)
            distances.push_back(span.end_distance);
        for (std::size_t index = 0U; index < distances.size(); ++index) {
            const auto sample = sample_at(alignment, distances[index]);
            result.samples.push_back({sample.distance, sample.x, sample.z,
                sample.elevation, flatten_half_width, affected_half_width,
                index == 0U});
        }
    }
    result.complete = true;
    return result;
}

InfrastructureClearanceResult evaluate_infrastructure_clearance(
    const InfrastructureAlignment& first, const InfrastructureAlignment& second,
    const InfrastructureClearanceConfig& config) {
    InfrastructureClearanceResult result{};
    result.vertical_separation = std::numeric_limits<double>::infinity();
    if (!first.complete || !second.complete || first.samples.size() < 2U ||
        second.samples.size() < 2U || !std::isfinite(config.plan_tolerance) ||
        !std::isfinite(config.minimum_vertical_separation) ||
        !std::isfinite(config.open_air_vertical_separation) || config.plan_tolerance < 0.0 ||
        config.minimum_vertical_separation < 0.0 || config.open_air_vertical_separation < 0.0) {
        result.clearance_satisfied = false;
        result.reason = "InvalidAlignment";
        return result;
    }
    for (std::size_t a_index = 1U; a_index < first.samples.size(); ++a_index) {
        const auto& a0 = first.samples[a_index - 1U];
        const auto& a1 = first.samples[a_index];
        const auto adx = a1.x - a0.x;
        const auto adz = a1.z - a0.z;
        for (std::size_t b_index = 1U; b_index < second.samples.size(); ++b_index) {
            const auto& b0 = second.samples[b_index - 1U];
            const auto& b1 = second.samples[b_index];
            const auto bdx = b1.x - b0.x;
            const auto bdz = b1.z - b0.z;
            const auto denominator = adx * bdz - adz * bdx;
            if (std::abs(denominator) <= 1.0e-10) continue;
            const auto offset_x = b0.x - a0.x;
            const auto offset_z = b0.z - a0.z;
            const auto ta = (offset_x * bdz - offset_z * bdx) / denominator;
            const auto tb = (offset_x * adz - offset_z * adx) / denominator;
            if (ta < -config.plan_tolerance || ta > 1.0 + config.plan_tolerance ||
                tb < -config.plan_tolerance || tb > 1.0 + config.plan_tolerance) continue;
            result.intersects_in_plan = true;
            const auto clamped_a = std::clamp(ta, 0.0, 1.0);
            const auto clamped_b = std::clamp(tb, 0.0, 1.0);
            const auto elevation_a = a0.elevation + (a1.elevation - a0.elevation) * clamped_a;
            const auto elevation_b = b0.elevation + (b1.elevation - b0.elevation) * clamped_b;
            const auto separation = std::abs(elevation_a - elevation_b);
            const auto distance_a = a0.distance + (a1.distance - a0.distance) * clamped_a;
            const auto distance_b = b0.distance + (b1.distance - b0.distance) * clamped_b;
            const auto mode_a = mode_at(first, distance_a);
            const auto mode_b = mode_at(second, distance_b);
            const auto required = mode_envelope(first.cross_section, mode_a) +
                mode_envelope(second.cross_section, mode_b) +
                (mode_a == InfrastructureMode::Tunnel || mode_b == InfrastructureMode::Tunnel ?
                    config.minimum_vertical_separation : config.open_air_vertical_separation);
            if (separation < result.vertical_separation) {
                result.vertical_separation = separation;
                result.required_vertical_separation = required;
                result.x = a0.x + adx * clamped_a;
                result.z = a0.z + adz * clamped_a;
                result.creates_surface_junction = mode_a == InfrastructureMode::Surface &&
                    mode_b == InfrastructureMode::Surface && separation <= config.plan_tolerance;
                result.clearance_satisfied = result.creates_surface_junction || separation >= required;
                result.reason = result.creates_surface_junction ? "SurfaceJunction" :
                    result.clearance_satisfied ? "GradeSeparated" : "InsufficientVerticalClearance";
            }
        }
    }
    if (!result.intersects_in_plan) {
        result.clearance_satisfied = true;
        result.reason = "NoPlanIntersection";
    }
    return result;
}

} // namespace metroplex::transport

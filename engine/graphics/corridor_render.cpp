#include "engine/graphics/corridor_render.h"

#include <algorithm>
#include <cmath>

namespace metroplex::graphics {
namespace {

bool vehicle_lane(const corridor::RuntimeCorridorBand& band) noexcept {
    return band.type == corridor::CorridorElementType::VehicleLane;
}

bool opposite_directions(corridor::CorridorDirection left, corridor::CorridorDirection right) noexcept {
    return (left == corridor::CorridorDirection::Forward && right == corridor::CorridorDirection::Backward) ||
        (left == corridor::CorridorDirection::Backward && right == corridor::CorridorDirection::Forward);
}

bool road_edge_element(const corridor::RuntimeCorridorBand& band) noexcept {
    return band.type == corridor::CorridorElementType::Sidewalk ||
        band.type == corridor::CorridorElementType::Separator ||
        band.type == corridor::CorridorElementType::ParkingLane ||
        band.type == corridor::CorridorElementType::Decoration;
}

} // namespace

RoadPresentationProfile road_presentation_profile(
    const corridor::RuntimeCorridorType& runtime) noexcept {
    RoadPresentationProfile profile{};
    profile.metre_scale = runtime.total_width >= 3.0;
    bool minimum_sidewalk = false;
    bool maximum_sidewalk = false;
    for (const auto& band : runtime.bands) {
        if (band.type == corridor::CorridorElementType::VehicleLane) {
            ++profile.lane_count;
            profile.maximum_speed_kmh = std::max(profile.maximum_speed_kmh, band.maximum_speed_kmh);
            if (band.direction == corridor::CorridorDirection::Backward ||
                band.direction == corridor::CorridorDirection::Bidirectional) ++profile.backward_lanes;
            if (band.direction == corridor::CorridorDirection::Forward ||
                band.direction == corridor::CorridorDirection::Bidirectional) ++profile.forward_lanes;
        } else if (band.type == corridor::CorridorElementType::Median) {
            profile.has_median = true;
        } else if (band.type == corridor::CorridorElementType::Sidewalk) {
            minimum_sidewalk = minimum_sidewalk ||
                std::abs(band.minimum_offset + runtime.left_extent) <= 1.0e-8;
            maximum_sidewalk = maximum_sidewalk ||
                std::abs(band.maximum_offset - runtime.right_extent) <= 1.0e-8;
        }
    }
    profile.has_outer_sidewalks = minimum_sidewalk && maximum_sidewalk;
    const auto legacy = runtime.visual_style.legacy_profile_code;
    if (!profile.metre_scale) {
        profile.road_class = legacy >= 4U ? RoadPresentationClass::Expressway :
            legacy >= 3U ? RoadPresentationClass::Arterial :
            legacy >= 2U ? RoadPresentationClass::Collector : RoadPresentationClass::Local;
    } else if ((!profile.has_outer_sidewalks && profile.lane_count >= 4U) ||
        profile.maximum_speed_kmh >= 80.0) {
        profile.road_class = RoadPresentationClass::Expressway;
    } else if (profile.lane_count >= 4U) {
        profile.road_class = RoadPresentationClass::Arterial;
    } else if (profile.maximum_speed_kmh >= 50.0) {
        profile.road_class = RoadPresentationClass::Collector;
    }
    return profile;
}

RoadMarkingPolicy road_marking_policy(const corridor::RuntimeCorridorType& runtime) noexcept {
    RoadMarkingPolicy policy{};
    const auto presentation = road_presentation_profile(runtime);
    // Japanese residential streets commonly have neither a centre line nor
    // outer edge lines.  A yellow centre line represents a traffic regulation,
    // not merely opposing traffic, so it must not be inferred from geometry.
    if (presentation.road_class == RoadPresentationClass::Local && presentation.lane_count <= 2U) {
        policy.centerline = RoadCenterlineStyle::None;
        policy.edge_lines = false;
    } else if (presentation.lane_count >= 4U && !presentation.has_median) {
        policy.centerline = RoadCenterlineStyle::WhiteSolid;
    } else {
        policy.centerline = RoadCenterlineStyle::WhiteDashed;
    }
    policy.inferred_divider = presentation.lane_count >= 6U && !presentation.has_median &&
        presentation.backward_lanes > 0U && presentation.forward_lanes > 0U;
    return policy;
}

CorridorRenderSection build_corridor_render_section(
    const corridor::RuntimeCorridorType& runtime, CorridorRenderLod lod) {
    CorridorRenderSection result{};
    result.left_extent = runtime.left_extent;
    result.right_extent = runtime.right_extent;
    if (runtime.total_width <= 0.0 || runtime.bands.empty()) return result;

    // At metropolitan zoom, narrow sidewalks, medians and paint strips are
    // below a pixel and alternating coverage makes them sparkle. One stable
    // road silhouette preserves the network shape until a closer LOD is used.
    if (lod == CorridorRenderLod::Far) {
        result.bands.push_back({-runtime.left_extent, runtime.right_extent,
            corridor::CorridorElementType::VehicleLane, runtime.visual_style.surface,
            CorridorRenderBandRole::Element, false, false});
        return result;
    }

    result.bands.reserve(runtime.bands.size() * 2U + 4U);
    for (const auto& band : runtime.bands) {
        result.bands.push_back({band.minimum_offset, band.maximum_offset, band.type, band.surface,
            CorridorRenderBandRole::Element, false, false});
    }

    const double automatic_marking_width = std::min(0.12, runtime.total_width * 0.0125);
    const double base_marking_width = std::max(runtime.visual_style.marking_width,
        automatic_marking_width);
    // Stable solid dividers survive the medium LOD, so give them a minimum
    // world width instead of letting a sub-pixel strip flash on and off.
    const double marking_width = lod == CorridorRenderLod::Medium ?
        std::max(base_marking_width, 0.32) : base_marking_width;
    const double boundary_width = std::min(marking_width * 0.45, runtime.total_width * 0.004);
    const auto presentation = road_presentation_profile(runtime);
    const auto policy = road_marking_policy(runtime);
    for (std::size_t index = 1U; index < runtime.bands.size(); ++index) {
        const auto& left = runtime.bands[index - 1U];
        const auto& right = runtime.bands[index];
        const double offset = (left.maximum_offset + right.minimum_offset) * 0.5;
        bool marking = false;
        bool dashed = false;
        bool yellow = false;
        bool double_marking = false;
        if (vehicle_lane(left) && vehicle_lane(right)) {
            if (opposite_directions(left.direction, right.direction)) {
                if (policy.inferred_divider && !result.inferred_median) {
                    const auto lane_width = std::min(left.maximum_offset - left.minimum_offset,
                        right.maximum_offset - right.minimum_offset);
                    const auto divider_width = std::min(lane_width * 0.45,
                        presentation.metre_scale ? 1.6 : 0.16);
                    if (divider_width > boundary_width * 2.0) {
                        result.bands.push_back({offset - divider_width * 0.5,
                            offset + divider_width * 0.5, corridor::CorridorElementType::Median,
                            corridor::CorridorSurface::Concrete, CorridorRenderBandRole::Element,
                            false, false});
                        for (const auto sign : {-1.0, 1.0}) {
                            const auto line_center = offset + sign * divider_width * 0.5;
                            result.bands.push_back({line_center - marking_width * 0.5,
                                line_center + marking_width * 0.5,
                                corridor::CorridorElementType::VehicleLane,
                                corridor::CorridorSurface::Asphalt,
                                CorridorRenderBandRole::LaneMarking, false, false});
                        }
                        result.inferred_median = true;
                        continue;
                    }
                }
                marking = policy.centerline != RoadCenterlineStyle::None;
                dashed = policy.centerline == RoadCenterlineStyle::WhiteDashed;
                yellow = policy.centerline == RoadCenterlineStyle::YellowSolid ||
                    policy.centerline == RoadCenterlineStyle::DoubleYellow;
                double_marking = policy.centerline == RoadCenterlineStyle::DoubleYellow;
            } else {
                marking = policy.lane_dividers;
                dashed = marking;
            }
        } else if ((vehicle_lane(left) && right.type == corridor::CorridorElementType::Shoulder) ||
                   (vehicle_lane(right) && left.type == corridor::CorridorElementType::Shoulder)) {
            marking = policy.edge_lines;
        } else if ((vehicle_lane(left) && right.type == corridor::CorridorElementType::Median) ||
                   (vehicle_lane(right) && left.type == corridor::CorridorElementType::Median)) {
            marking = policy.median_edge_lines;
        } else if ((vehicle_lane(left) && road_edge_element(right)) ||
                   (vehicle_lane(right) && road_edge_element(left))) {
            marking = policy.edge_lines;
        }
        if (marking) {
            // Medium detail keeps only stable solid dividers and road edges;
            // short dashes shimmer when they approach sub-pixel size.
            if (lod != CorridorRenderLod::Near && dashed) continue;
            if (double_marking) {
                const auto line_width = marking_width * 0.42;
                const auto separation = marking_width * 0.62;
                for (const auto sign : {-1.0, 1.0}) {
                    const auto center = offset + sign * separation;
                    result.bands.push_back({center - line_width * 0.5, center + line_width * 0.5,
                        corridor::CorridorElementType::VehicleLane, corridor::CorridorSurface::Asphalt,
                        CorridorRenderBandRole::LaneMarking, false, true});
                }
            } else {
                result.bands.push_back({offset - marking_width * 0.5, offset + marking_width * 0.5,
                    corridor::CorridorElementType::VehicleLane, corridor::CorridorSurface::Asphalt,
                    CorridorRenderBandRole::LaneMarking, dashed, yellow});
            }
            if (lod == CorridorRenderLod::Near && boundary_width > 0.0 &&
                ((vehicle_lane(left) && road_edge_element(right)) ||
                 (vehicle_lane(right) && road_edge_element(left)))) {
                const auto& edge = vehicle_lane(left) ? right : left;
                result.bands.push_back({offset - boundary_width * 0.5, offset + boundary_width * 0.5,
                    edge.type, edge.surface, CorridorRenderBandRole::ElementBoundary, false, false});
            }
        } else if (lod == CorridorRenderLod::Near && left.type != right.type && boundary_width > 0.0) {
            result.bands.push_back({offset - boundary_width * 0.5, offset + boundary_width * 0.5,
                right.type, right.surface, CorridorRenderBandRole::ElementBoundary, false, false});
        }
    }
    for (auto& band : result.bands) {
        band.minimum_offset = std::clamp(band.minimum_offset, -runtime.left_extent, runtime.right_extent);
        band.maximum_offset = std::clamp(band.maximum_offset, -runtime.left_extent, runtime.right_extent);
    }
    result.bands.erase(std::remove_if(result.bands.begin(), result.bands.end(), [](const auto& band) {
        return !std::isfinite(band.minimum_offset) || !std::isfinite(band.maximum_offset) ||
            band.maximum_offset - band.minimum_offset <= 1.0e-9;
    }), result.bands.end());
    return result;
}

CorridorRenderLod corridor_render_lod_for_camera(double world_height) noexcept {
    if (!std::isfinite(world_height) || world_height <= corridor_near_maximum_world_height)
        return CorridorRenderLod::Near;
    if (world_height <= corridor_medium_maximum_world_height) return CorridorRenderLod::Medium;
    return CorridorRenderLod::Far;
}

CorridorRenderLod corridor_render_lod_for_camera(
    double world_height, CorridorRenderLod current) noexcept {
    if (!std::isfinite(world_height)) return CorridorRenderLod::Near;
    const double lower = 1.0 - corridor_lod_hysteresis_ratio;
    const double upper = 1.0 + corridor_lod_hysteresis_ratio;
    switch (current) {
    case CorridorRenderLod::Near:
        return world_height > corridor_near_maximum_world_height * upper ?
            corridor_render_lod_for_camera(world_height) : CorridorRenderLod::Near;
    case CorridorRenderLod::Medium:
        if (world_height < corridor_near_maximum_world_height * lower)
            return CorridorRenderLod::Near;
        if (world_height > corridor_medium_maximum_world_height * upper)
            return CorridorRenderLod::Far;
        return CorridorRenderLod::Medium;
    case CorridorRenderLod::Far:
        return world_height < corridor_medium_maximum_world_height * lower ?
            corridor_render_lod_for_camera(world_height) : CorridorRenderLod::Far;
    }
    return corridor_render_lod_for_camera(world_height);
}

} // namespace metroplex::graphics

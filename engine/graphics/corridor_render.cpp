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

} // namespace

CorridorRenderSection build_corridor_render_section(
    const corridor::RuntimeCorridorType& runtime, CorridorRenderLod lod) {
    CorridorRenderSection result{};
    result.left_extent = runtime.left_extent;
    result.right_extent = runtime.right_extent;
    if (runtime.total_width <= 0.0 || runtime.bands.empty()) return result;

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
    const double marking_width = std::max(runtime.visual_style.marking_width, automatic_marking_width);
    const double boundary_width = std::min(marking_width * 0.45, runtime.total_width * 0.004);
    for (std::size_t index = 1U; index < runtime.bands.size(); ++index) {
        const auto& left = runtime.bands[index - 1U];
        const auto& right = runtime.bands[index];
        const double offset = (left.maximum_offset + right.minimum_offset) * 0.5;
        bool marking = false;
        bool dashed = false;
        bool yellow = false;
        if (vehicle_lane(left) && vehicle_lane(right)) {
            marking = true;
            yellow = opposite_directions(left.direction, right.direction);
            dashed = !yellow;
        } else if ((vehicle_lane(left) && right.type == corridor::CorridorElementType::Shoulder) ||
                   (vehicle_lane(right) && left.type == corridor::CorridorElementType::Shoulder)) {
            marking = true;
        } else if ((vehicle_lane(left) && right.type == corridor::CorridorElementType::Median) ||
                   (vehicle_lane(right) && left.type == corridor::CorridorElementType::Median)) {
            marking = true;
            yellow = true;
        }
        if (marking) {
            result.bands.push_back({offset - marking_width * 0.5, offset + marking_width * 0.5,
                corridor::CorridorElementType::VehicleLane, corridor::CorridorSurface::Asphalt,
                CorridorRenderBandRole::LaneMarking, dashed, yellow});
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
    if (!std::isfinite(world_height) || world_height <= 96.0) return CorridorRenderLod::Near;
    if (world_height <= 640.0) return CorridorRenderLod::Medium;
    return CorridorRenderLod::Far;
}

} // namespace metroplex::graphics

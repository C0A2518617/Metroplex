#pragma once

#include "engine/graphics/road_render.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>

namespace metroplex::graphics {

inline constexpr std::size_t sun_shadow_cascade_count = 3;
inline constexpr double sun_shadow_span_step = 1.125;

// Use larger zoom bands on the outer maps while keeping their full depth
// resolution and enclosing the original light footprint. The middle and
// far boundaries no longer both move on every near-map step.
inline std::array<double, sun_shadow_cascade_count> sun_shadow_zoom_spans(
    double view_height, bool stable_outer_spans) noexcept {
    const double requested = std::clamp(view_height * .95, 96.0, 2048.0);
    const auto step_for = [](double span) {
        return static_cast<unsigned>(std::ceil(std::log(span / 96.0) /
            std::log(sun_shadow_span_step)));
    };
    const auto step = step_for(requested);
    const double near_span = 96.0 * std::pow(sun_shadow_span_step, step);
    std::array<double, sun_shadow_cascade_count> spans{near_span, near_span, near_span};
    if (stable_outer_spans && step > 0U) {
        const auto middle_step = step + (step - 1U) % 2U;
        const auto far_step = step + (3U - step % 3U) % 3U;
        const auto max_span = 96.0 * std::pow(sun_shadow_span_step, step_for(2048.0));
        spans[1] = std::min(max_span, 96.0 * std::pow(sun_shadow_span_step, middle_step));
        spans[2] = std::min(max_span, 96.0 * std::pow(sun_shadow_span_step, far_step));
    }
    return spans;
}

// Conservative pixel bounds for a world-space caster in the current light
// projection. Return false for invalid or perspective-crossing bounds so the
// caller can redraw the whole slice. Extra world space covers authored foliage
// sway; pixel padding covers rasterization and floating-point rounding.
inline bool sun_shadow_project_bounds(const std::array<float,20>& matrix,
    const std::array<float,3>& minimum, const std::array<float,3>& maximum,
    unsigned resolution, std::array<std::int32_t,4>& rect) noexcept {
    if (!resolution) return false;
    double lo_x = 1.0, lo_y = 1.0, hi_x = -1.0, hi_y = -1.0;
    for (unsigned i=0; i<8; ++i) {
        std::array<double,4> p{};
        for (unsigned axis=0; axis<3; ++axis) {
            if (!std::isfinite(minimum[axis]) || !std::isfinite(maximum[axis]) || minimum[axis]>maximum[axis]) return false;
            p[axis] = (i & (1U<<axis)) ? maximum[axis]+.125 : minimum[axis]-.125;
        }
        p[0]-=matrix[16]; p[2]-=matrix[17]; p[3]=1.0;
        double x=0, y=0, w=0;
        for (unsigned j=0; j<4; ++j) { x+=matrix[j]*p[j]; y+=matrix[4+j]*p[j]; w+=matrix[12+j]*p[j]; }
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(w) || w<=1e-6) return false;
        x/=w; y/=w;
        lo_x=std::min(lo_x,x); hi_x=std::max(hi_x,x);
        lo_y=std::min(lo_y,y); hi_y=std::max(hi_y,y);
    }
    const auto pixel = [resolution](double ndc) { return (ndc*.5+.5)*resolution; };
    const auto edge = [resolution](double n) { return static_cast<std::int32_t>(std::clamp(n,0.0,static_cast<double>(resolution))); };
    rect={edge(std::floor(pixel(lo_x))-4), edge(std::floor(pixel(-hi_y))-4),
          edge(std::ceil(pixel(hi_x))+4), edge(std::ceil(pixel(-lo_y))+4)};
    return true;
}

// Exact, segmented dependency comparison for diagnostics. Segment lengths may
// change during publication: compare corresponding segments, never shifted
// offsets in the complete key. Bits 1..5 denote config, light, static geometry,
// foliage and buildings; bit 0 denotes an empty cache or disabled reuse.
inline std::uint32_t sun_shadow_dependency_changes(
    std::span<const std::uint64_t> previous, const std::array<std::size_t,5>& previous_ends,
    std::span<const std::uint64_t> current, const std::array<std::size_t,5>& current_ends,
    bool enabled) noexcept {
    if (!enabled || previous.empty() || previous_ends.back()!=previous.size() ||
        current_ends.back()!=current.size()) return 1U;
    std::uint32_t changes=0U;
    std::size_t previous_start=0U,current_start=0U;
    for(std::size_t segment=0U;segment<current_ends.size();++segment) {
        const auto previous_end=previous_ends[segment],current_end=current_ends[segment];
        if(previous_end<previous_start || previous_end>previous.size() ||
            current_end<current_start || current_end>current.size()) return 1U;
        if(!std::equal(previous.begin()+previous_start,previous.begin()+previous_end,
            current.begin()+current_start,current.begin()+current_end)) changes|=2U<<segment;
        previous_start=previous_end;current_start=current_end;
    }
    return changes;
}


// Moving by whole texels keeps the sample lattice aligned across cells.
inline bool shadow_snap_preserves_texel_phase(unsigned map_resolution,
    unsigned far_resolution, unsigned texel_step) noexcept {
    if (map_resolution == 0U || far_resolution == 0U || far_resolution > map_resolution ||
        texel_step == 0U) return false;
    const unsigned snap_resolution = std::max(32U, map_resolution / texel_step);
    return map_resolution % snap_resolution == 0U && far_resolution % snap_resolution == 0U;
}

inline bool coarse_shadow_snap_allowed(unsigned map_resolution,
    unsigned far_resolution, bool cinematic, unsigned texel_step = 16U) noexcept {
    return !cinematic && (texel_step == 16U || texel_step == 32U) &&
        shadow_snap_preserves_texel_phase(map_resolution, far_resolution, texel_step);
}

// Moving casters (vehicles, trains, pedestrians) are copied over the cached
// static depth and redrawn in every live cascade each frame. Where one texel
// exceeds max_texel_metres a car-sized caster covers only a few filtered
// texels; that cascade keeps its cached static depth instead. The receiver
// blend band between cascades fades these shadows out rather than popping.
inline constexpr double dynamic_shadow_max_texel_metres = .6;
inline bool dynamic_shadow_cascade_allowed(bool limit_enabled, double cascade_world_height,
    unsigned resolution, double max_texel_metres = dynamic_shadow_max_texel_metres) noexcept {
    if (!limit_enabled) return true;
    if (resolution == 0U || !(cascade_world_height > 0.0) || !std::isfinite(cascade_world_height))
        return true;
    return cascade_world_height / resolution <= max_texel_metres;
}

// Nested light-space cascades, selected by receiver coverage rather than a
// camera-height switch. The small map keeps curb/pole contact, the other two
// retain district silhouettes. No simulation/residency radius is changed.
inline std::array<RoadCamera, sun_shadow_cascade_count> sun_shadow_cameras(
    const RoadCamera& view, const std::array<float, 3>& sun,
    unsigned resolution = 2048, double spread = 3.0,
    bool quantize_target_height = false, unsigned far_snap_multiplier = 1U,
    unsigned active_cascades = 3U, double distance_scale = 1.0, double length_scale = 1.0,
    bool stable_outer_spans = false) noexcept {
    std::array<RoadCamera, sun_shadow_cascade_count> result{};
    const double height = std::isfinite(view.world_height) ?
        std::max(1.0, view.world_height) : 80.0;
    const auto spans = sun_shadow_zoom_spans(height, stable_outer_spans);
    spread = std::clamp(spread, 2.0, 4.0);
    active_cascades = std::clamp(active_cascades, 1U, 3U);
    // A reduced map count must retain far coverage. Keeping only the near
    // cascade produced a small island of shadows at the camera centre.
    const double factors[3]{active_cascades == 1U ? spread * spread : 1.0,
        active_cascades <= 2U ? spread * spread : spread, spread * spread};
    distance_scale = std::isfinite(distance_scale) ? std::clamp(distance_scale, .5, 2.0) : 1.0;
    length_scale = std::isfinite(length_scale) ? std::clamp(length_scale, .5, 2.0) : 1.0;
    for (std::size_t index = 0; index < result.size(); ++index) {
        auto& camera = result[index];
        // Far static shadows tolerate a wider light-space cell. The real map
        // resolution is unchanged, and caster/receiver transforms stay paired.
        const unsigned snap_resolution=std::max(1U,resolution/(index==0U || far_snap_multiplier<=1U?1U:
            std::clamp(far_snap_multiplier,1U,4U)*(index==2U?2U:1U)));
        camera.center_x = std::isfinite(view.center_x) ? view.center_x : 0;
        camera.center_y = std::isfinite(view.center_y) ? view.center_y : 0;
        camera.target_height = std::isfinite(view.target_height) ? view.target_height : 0;
        camera.world_height = spans[index] * factors[index] * distance_scale;
        // Diagnostic grid; effective resolution is not the actual map size.
        // Quantization changes coverage and requires visual validation.
        if (quantize_target_height && resolution > 0U) {
            const double height_step = camera.world_height / snap_resolution;
            const double rounded = std::round(camera.target_height / height_step) * height_step;
            if (std::isfinite(rounded)) camera.target_height = rounded;
        }
        camera.distance = camera.world_height * 1.5;
        camera.projection = CameraProjection::Orthographic;
        camera.allow_horizon = true;
        camera.pitch = std::acos(std::clamp(static_cast<double>(sun[1]), .035, .999));
        if (length_scale != 1.0)
            camera.pitch = std::atan2(std::hypot(double(sun[0]), double(sun[2])) * length_scale,
                std::clamp(double(sun[1]), .035, .999));
        camera.yaw = std::atan2(-static_cast<double>(sun[0]), -static_cast<double>(sun[2]));
        // Snap in LIGHT space, not world XZ. A world-space grid is not aligned
        // to shadow texels except at one sun angle and crawls during a pan.
        const auto rows = camera.clip_rows(1.0);
        const double rx = rows[0], rz = rows[2], ux = rows[4], uz = rows[6];
        const double determinant = rx * uz - rz * ux;
        const double step = 2.0 / snap_resolution;
        const double x = rx * camera.center_x + rz * camera.center_y;
        const double y = ux * camera.center_x + uz * camera.center_y - rows[7];
        const double snapped_x = std::round(x / step) * step;
        const double snapped_y = std::round(y / step) * step + rows[7];
        if (std::abs(determinant) > 1.e-12) {
            // Reconstruct from the integer texel cell directly. Applying a
            // cancelling delta to the unsnapped centre retained its low bits,
            // so two positions in the same cell produced unequal cache keys.
            camera.center_x = (snapped_x * uz - rz * snapped_y) / determinant;
            camera.center_y = (rx * snapped_y - snapped_x * ux) / determinant;
        }
    }
    return result;
}

} // namespace metroplex::graphics

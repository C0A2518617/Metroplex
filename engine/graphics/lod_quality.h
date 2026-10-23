#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace metroplex::graphics {
// Output/display pixels, never internal render-scale pixels. A certificate
// belongs to a source + candidate + material/shader revision, not an asset name.
struct LodQualityCertificate {
    std::uint64_t source_hash = 0, candidate_hash = 0, evaluator_hash = 0;
    double maximum_pixels_per_metre = 0;
    bool all_views_passed = false;
    [[nodiscard]] bool valid() const noexcept {
        return source_hash && candidate_hash && evaluator_hash && all_views_passed &&
            std::isfinite(maximum_pixels_per_metre) && maximum_pixels_per_metre > 0;
    }
};

// Upper bound over a sphere, including off-axis perspective magnification.
// Invalid or near-plane-crossing bounds deliberately retain the detailed mesh.
[[nodiscard]] inline double lod_pixels_per_metre(double output_height,
    double vertical_fov, double visible_world_height, bool perspective,
    double forward_depth, double lateral_distance, double sphere_radius) noexcept {
    if (!std::isfinite(output_height + vertical_fov + visible_world_height +
            forward_depth + lateral_distance + sphere_radius) || output_height <= 0 ||
        sphere_radius < 0 || lateral_distance < 0) return INFINITY;
    if (!perspective)
        return visible_world_height > 0 ? output_height / visible_world_height : INFINITY;
    const double depth = forward_depth - sphere_radius;
    if (depth <= .01 || vertical_fov <= .01 || vertical_fov >= 3.) return INFINITY;
    const double focal = output_height / (2 * std::tan(vertical_fov * .5));
    return focal / depth * std::hypot(1., (lateral_distance + sphere_radius) / depth);
}

// Hysteresis stays INSIDE the certified interval. Zoom-in restores the source
// at the proven limit, rather than extending the low LOD's validity by 10%.
[[nodiscard]] inline bool use_certified_lod(const LodQualityCertificate& proof,
    std::uint64_t source, std::uint64_t candidate, std::uint64_t evaluator,
    double pixels_per_metre, bool was_low, bool candidate_ready) noexcept {
    if (!candidate_ready || !proof.valid() || source != proof.source_hash ||
        candidate != proof.candidate_hash || evaluator != proof.evaluator_hash ||
        !std::isfinite(pixels_per_metre) || pixels_per_metre < 0) return false;
    return pixels_per_metre <= proof.maximum_pixels_per_metre * (was_low ? 1. : .8);
}
}

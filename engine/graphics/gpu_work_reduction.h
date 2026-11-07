#pragma once
#include "engine/graphics/mesh_visibility.h"

namespace metroplex::graphics {
inline bool optional_range_faded(const MeshVisibilityRange& range,
    double x, double z, float scale) noexcept {
    if (!(range.optional_fade_end > 0)) return false;
    const double dx = std::max({double(range.minimum[0])-x, 0.0, x-double(range.maximum[0])});
    const double dz = std::max({double(range.minimum[2])-z, 0.0, z-double(range.maximum[2])});
    const double radius = range.optional_fade_end * std::max(.5F,scale);
    return std::isfinite(dx+dz) && dx*dx+dz*dz > radius*radius;
}

// Require every point (and any stable fade anchor) to be past 80% of the
// shader's smooth fade before removing a subpixel colour cluster. Its maximum
// remaining dither coverage is then about 10%, avoiding an obvious pop.
inline bool optional_range_nearly_faded(const MeshVisibilityRange& range,
    double x, double z, float scale) noexcept {
    if (!(range.optional_fade_end > 0.F)) return false;
    const double dx = std::max({double(range.minimum[0])-x, 0.0, x-double(range.maximum[0])});
    const double dz = std::max({double(range.minimum[2])-z, 0.0, z-double(range.maximum[2])});
    const double start = range.optional_fade_end <= 320.F ? 160.0 : 380.0;
    const double distance = (start + (range.optional_fade_end-start)*.8) * std::max(.5F,scale);
    return std::isfinite(dx+dz) && dx*dx+dz*dz > distance*distance;
}

// Reject a complete detail cluster only when its light-space footprint is
// subpixel. Long thin silhouettes and unknown/displaced bounds survive.
inline bool subpixel_shadow_range(const MeshVisibilityRange& range,
    const std::array<float,20>& light, unsigned resolution, float threshold) noexcept {
    if (!(threshold > 0)) return false;
    float pixels[2]{};
    for (unsigned row=0;row<2;++row) for(unsigned axis=0;axis<3;++axis)
        pixels[row] += std::abs(light[row*4+axis]) *
            (range.maximum[axis]-range.minimum[axis]) * resolution * .5F;
    return std::isfinite(pixels[0]+pixels[1]) && std::max(pixels[0],pixels[1]) < threshold;
}

// Only wholly optional, undisplaced clusters can be dropped for a tiny
// projected footprint. Project all AABB corners: positive-W perspective
// extrema occur at corners, including oblique and orthographic cameras.
// Unknown bounds or a box crossing the eye plane always remain drawable.
inline bool subpixel_optional_range(const MeshVisibilityRange& range,
    const std::array<float,20>& camera, unsigned width, unsigned height, float threshold) noexcept {
    if (!(range.optional_fade_end > 0.F) || !(threshold > 0.F) || !width || !height) return false;
    double minimum[2]{std::numeric_limits<double>::infinity(),std::numeric_limits<double>::infinity()};
    double maximum[2]{-std::numeric_limits<double>::infinity(),-std::numeric_limits<double>::infinity()};
    for (unsigned corner = 0; corner < 8U; ++corner) {
        const double point[4]{
            double((corner & 1U) ? range.maximum[0] : range.minimum[0]) - camera[16],
            double((corner & 2U) ? range.maximum[1] : range.minimum[1]),
            double((corner & 4U) ? range.maximum[2] : range.minimum[2]) - camera[17],1.0};
        double clip[3]{};
        for (unsigned row = 0; row < 3U; ++row)
            for (unsigned axis = 0; axis < 4U; ++axis)
                clip[row] += double(camera[(row == 2U ? 3U : row)*4U + axis]) * point[axis];
        if (!std::isfinite(clip[0]) || !std::isfinite(clip[1]) ||
            !std::isfinite(clip[2]) || clip[2] <= 1.e-4) return false;
        for (unsigned axis = 0; axis < 2U; ++axis) {
            const auto projected = clip[axis] / clip[2];
            minimum[axis] = std::min(minimum[axis], projected);
            maximum[axis] = std::max(maximum[axis], projected);
        }
    }
    const double pixels_x = (maximum[0] - minimum[0]) * .5 * width;
    const double pixels_y = (maximum[1] - minimum[1]) * .5 * height;
    return std::isfinite(pixels_x + pixels_y) && std::max(pixels_x, pixels_y) < threshold;
}

template<class Accept,class Draw>
void draw_selected_ranges(const std::vector<MeshVisibilityRange>& ranges, Accept accept, Draw draw) {
    std::uint32_t first=0,count=0;
    for(const auto& range:ranges) {
        if(!accept(range)) { if(count)draw(first,count);count=0;continue; }
        if(count && first+count!=range.first){draw(first,count);count=0;}
        if(!count)first=range.first;
        count+=range.count;
    }
    if(count)draw(first,count);
}

inline float gpu_render_scale(float maximum, float minimum, unsigned tier,
    bool adaptive, bool photo) noexcept {
    if(photo)return 1.F;
    maximum=std::clamp(maximum,.5F,1.F);
    minimum=std::clamp(minimum,.5F,maximum);
    constexpr float scales[]{1.F,.9F,.8F,.7F};
    return std::max(minimum,maximum*(adaptive?scales[std::min(tier,3U)]:1.F));
}
}

#pragma once
#include "engine/graphics/road_render.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace metroplex::graphics {
// Axial view depth, not Euclidean distance: matches perspective depth reconstruction.
inline std::array<float, 3> photo_focus_parameters(const RoadCamera& camera,
    const std::array<double, 3>& subject, bool enabled) noexcept {
    if (!enabled || camera.projection != CameraProjection::Perspective) return {};
    double origin[3]{}, forward[3]{};
    camera.screen_ray(1,1,2,2,origin,forward);
    double depth=0;
    for (unsigned i=0;i<3;++i) depth+=(subject[i]-origin[i])*forward[i];
    if (!std::isfinite(depth) || depth<=1.0) return {};
    return {static_cast<float>(std::clamp(depth,1.0,100000.0)),1.0F,1.0F};
}
}

#pragma once

#include "engine/graphics/road_render.h"

#include <array>
#include <cstdint>

namespace metroplex::graphics {

struct LandscapeFoliageInstance {
    std::array<float, 3> position{};
    float radius = 1.F;
    float height = 1.F;
    std::uint32_t phase = 0;
    std::uint32_t tint_rg = 0;
    std::uint32_t tint_ba = 0;
};
static_assert(sizeof(LandscapeFoliageInstance) == 32U);

struct LandscapeFoliage {
    std::array<std::vector<LandscapeFoliageInstance>, 4> by_segments;
};

inline constexpr std::array<unsigned, 4> landscape_foliage_segments{6U, 8U, 10U, 12U};
inline constexpr std::uint32_t landscape_foliage_instance_marker = 0x4c464f4cU;

} // namespace metroplex::graphics

#pragma once
#include "engine/assets/growable_buildings.h"
#include <algorithm>
#include <array>
#include <cstdint>

namespace metroplex::graphics {

// The high seven bits of authored road_flags encode the one-based building
// texture ID. Keep this palette tied to material identity, not vertex height:
// parapets, window glass, signs and roof plant can share a height band.
inline std::array<float, 3> authored_building_material_color(
    std::array<float, 3> base, std::uint32_t texture_id,
    assets::GrowableBuildingUse use, assets::GrowableBuildingDensity density,
    std::uint64_t palette_key) noexcept {
    if (density == assets::GrowableBuildingDensity::Low) return base;

    const auto blend = [&](std::array<float, 3> target, float amount) {
        for (std::size_t channel = 0; channel < 3; ++channel)
            base[channel] = std::clamp(base[channel] * (1.0F - amount) +
                target[channel] * amount, 0.0F, 1.0F);
        return base;
    };

    // Flat waterproof roofs carry the strongest identity in a city camera.
    // The albedo texture remains in place; these are plausible coating colors.
    if (texture_id == 32U || texture_id == 91U) {
        constexpr std::array<std::array<float, 3>, 5> coatings{{
            {0.98F, 0.97F, 0.91F}, // pale waterproof membrane
            {0.67F, 0.70F, 0.70F}, // concrete gray
            {0.37F, 0.42F, 0.46F}, // blue-gray
            {0.45F, 0.48F, 0.43F}, // weathered green-gray
            {0.27F, 0.29F, 0.31F}, // charcoal
        }};
        const auto variant = static_cast<std::size_t>((palette_key >> 3U) % coatings.size());
        return coatings[variant];
    }
    if (texture_id == 31U || texture_id == 33U) {
        constexpr std::array<std::array<float, 3>, 3> metals{{
            {0.73F, 0.76F, 0.76F}, {0.44F, 0.49F, 0.53F},
            {0.39F, 0.43F, 0.40F},
        }};
        return blend(metals[(palette_key >> 3U) % metals.size()], 0.45F);
    }

    // Brick keeps its clay identity and joint contrast. The other wall families
    // receive restrained district paint casts while their texture and authored
    // primary/secondary material difference remain legible.
    if (texture_id == 2U || texture_id == 94U)
        return blend({0.83F, 0.67F, 0.58F}, 0.15F);
    const bool mineral_wall = (texture_id >= 34U && texture_id <= 39U) ||
        texture_id == 44U || texture_id == 45U ||
        texture_id == 88U || texture_id == 89U ||
        texture_id == 93U || texture_id == 95U;
    if (!mineral_wall) return base;
    constexpr std::array<std::array<float, 3>, 9> wall_colors{{
        {0.98F, 0.95F, 0.87F}, // warm white render
        {0.86F, 0.81F, 0.70F}, // beige render
        {0.73F, 0.76F, 0.76F}, // pale gray ceramic
        {0.57F, 0.59F, 0.60F}, // weathered gray
        {0.63F, 0.65F, 0.59F}, // gray olive
        {0.33F, 0.38F, 0.43F}, // charcoal
        {0.55F, 0.43F, 0.34F}, // brown mineral finish
        {0.75F, 0.70F, 0.61F}, // warm stone
        {0.38F, 0.35F, 0.31F}, // dark brown siding
    }};
    // District selects a family, each persisted building selects a nearby
    // member. Previously all buildings in a 64m block shared one wall cast.
    auto variant = static_cast<std::size_t>(((palette_key >> 9U) +
        (palette_key & 3U) * 2U) % wall_colors.size());
    if (texture_id == 95U && variant < 2U) variant = 2U + variant;
    // Office concrete stays cool; retail can carry cream or brick warmth.
    if (use == assets::GrowableBuildingUse::Office && variant == 1U) variant = 2U;
    return blend(wall_colors[variant], texture_id == 95U ? 0.60F : 0.72F);
}

} // namespace metroplex::graphics

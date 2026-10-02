#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace metroplex::graphics {

struct LiftbackPaint {
    std::string_view name;
    std::array<float, 4> color;
};

// One paint catalogue for traffic, public parking, private driveways and
// previews. Only body paint is tinted; glazing, lamps and trim keep their finish.
inline constexpr std::array<LiftbackPaint, 8> liftback_paints{{
    {"white",     {.78F, .80F, .79F, 1.0F}},
    {"silver",    {.48F, .52F, .55F, 1.0F}},
    {"graphite",  {.19F, .22F, .24F, 1.0F}},
    {"black",     {.025F, .030F, .038F, 1.0F}},
    {"red",       {.50F, .055F, .044F, 1.0F}},
    {"blue",      {.035F, .13F, .36F, 1.0F}},
    {"green",     {.055F, .23F, .16F, 1.0F}},
    {"champagne", {.58F, .48F, .30F, 1.0F}},
}};

constexpr const LiftbackPaint& liftback_paint_for_id(std::uint64_t id) noexcept {
    // Salt paint independently of vehicle style, occupancy and motion. Stable
    // identity keeps colours unchanged across reloads, frames and LOD switches.
    id ^= 0x4C4946545041494EULL;
    id = (id ^ (id >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    id = (id ^ (id >> 27U)) * 0x94D049BB133111EBULL;
    id ^= id >> 31U;
    return liftback_paints[id % liftback_paints.size()];
}

} // namespace metroplex::graphics

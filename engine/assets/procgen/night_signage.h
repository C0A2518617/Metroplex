#pragma once

#include "engine/assets/asset_builder.h"
#include <array>
#include <cstdint>
#include <vector>

namespace metroplex::assets::procgen {

enum class NightSignKind : std::uint32_t { Wall, TopLogo, Vertical, Billboard, Station, WindowRoom };
struct NightSignCell {
    std::uint32_t kind, texture_id;
    std::array<float, 4> uv;
};
inline constexpr NightSignCell night_sign_cells[] = {
#include "engine/assets/procgen/night_sign_atlas.inc"
};
inline constexpr std::size_t night_sign_limit = 60;

// Metre coordinates after building fitting. Always generated from the full
// document, so the attachment points and choices cannot jump between LODs.
struct NightSignPanel {
    NightSignKind kind;
    std::array<float, 3> center;
    std::array<float, 2> tangent; // X/Z; outward normal is (-tz, tx)
    float width, height;
    std::uint32_t cell;
    bool near_only;
};
struct NightSignLayout {
    std::vector<NightSignPanel> panels;
};

[[nodiscard]] NightSignLayout make_night_sign_layout(const AssetDocument& document,
    GrowableBuildingUse use, GrowableBuildingDensity density, std::uint64_t seed,
    float horizontal_scale, float vertical_scale);

} // namespace metroplex::assets::procgen

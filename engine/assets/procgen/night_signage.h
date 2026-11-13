#pragma once

#include "engine/assets/asset_builder.h"
#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace metroplex::assets::procgen {

enum class NightSignKind : std::uint32_t { Wall, TopLogo, Vertical, Billboard, Station, WindowRoom, Banner };
struct NightSignCell {
    std::uint32_t kind, texture_id;
    std::array<float, 4> uv;
};
inline constexpr NightSignCell night_sign_cells[] = {
#include "engine/assets/procgen/night_sign_atlas.inc"
};
inline constexpr std::size_t night_sign_limit = 60;
[[nodiscard]] bool automatic_building_signage_enabled() noexcept;

[[nodiscard]] inline bool is_automatic_rooftop_sign(std::string_view name) noexcept {
    constexpr std::string_view detail = " C detail ";
    const auto marker=name.find(detail);
    if (marker==std::string_view::npos) return false;
    name.remove_prefix(marker+detail.size());
    return name=="automatic rooftop sign support" || name=="automatic rooftop sign" ||
        name=="weathered rooftop sign" || name=="automatic rooftop lettering" ||
        name=="weathered rooftop lettering";
}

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

// Local metre coordinate of the nearest obstruction on +X, measured over
// the complete facade depth. Unknown inputs suppress side signs, including
// after loading until parcel geometry is available. Plain snapshot data only.
struct NightSignSideExposure {
    float open_until_x_m = 0.F;
    bool known = false;
};

[[nodiscard]] NightSignLayout make_night_sign_layout(const AssetDocument& document,
    GrowableBuildingUse use, GrowableBuildingDensity density, std::uint64_t seed,
    float horizontal_scale, float vertical_scale, NightSignSideExposure side_exposure = {});

} // namespace metroplex::assets::procgen

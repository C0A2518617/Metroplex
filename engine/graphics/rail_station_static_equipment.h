#pragma once

#include "engine/rail/station_static_equipment.h"
#include "engine/ui/font.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <string>
#include <vector>

namespace metroplex::graphics::station_static_equipment {

// Non-authored station traffic29/profile0 only. Bit31's existing road-light
// decoder requires a nonzero road profile; authored architectural lighting
// additionally requires roadFlags bit31 AND assetMaterial bit22. Neither is
// present here. Never use the global data-overlay bit28 or parcel-ground bit30.
// No save fields or new shader interpretation are introduced.
inline constexpr std::uint32_t marker = 1U << 31U;
static_assert((marker&((1U<<28U)|(1U<<30U)|(1U<<22U)))==0U);
enum class PosterContent : std::uint8_t { NeutralStationArtwork };
inline constexpr PosterContent poster_content = PosterContent::NeutralStationArtwork;

// Truthful source-name text only. Japanese names use complete Unicode scalars;
// longer names receive an explicit ellipsis rather than invented abbreviations,
// readings, station codes, or romanization. ASCII names use a rotated baseline.
struct NameLabel { std::string text; bool stack=false; };
[[nodiscard]] inline NameLabel name_label(std::string_view name) {
    auto scalars=ui::utf8_to_codepoints(name);
    const bool stack=std::any_of(scalars.begin(),scalars.end(),[](char32_t c) {
        return (c>=0x3040 && c<=0x30ff) || (c>=0x3400 && c<=0x9fff) ||
            (c>=0xf900 && c<=0xfaff);
    });
    const std::size_t maximum=stack?8U:24U;
    if(scalars.size()>maximum) {scalars.resize(maximum-1);scalars.push_back(0x2026);}
    return {ui::codepoints_to_utf8(scalars),stack};
}

} // namespace metroplex::graphics::station_static_equipment

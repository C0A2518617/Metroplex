#pragma once

#include "engine/graphics/rail_station_information_anchor.h"
#include "engine/graphics/rail_station_hardware.h"
#include <cstdint>

namespace metroplex::graphics {

// Canopy-base relative metres; deck is base+.08, leaving 2.28 m headroom.
// Shared by the static case and independent live LED layer. No floor posts.
inline constexpr double station_approach_body_bottom = 2.36;
inline constexpr double station_approach_body_top = 2.92;
inline constexpr double station_approach_body_width = 1.18;
inline constexpr double station_approach_body_depth = .16;
inline constexpr double station_approach_panel_bottom = 2.43;
inline constexpr double station_approach_panel_top = 2.85;
inline constexpr double station_approach_panel_width = 1.02;
inline constexpr double station_approach_face_depth = .084;
inline constexpr double station_approach_text_depth = .088;
inline constexpr double station_approach_distance_metres = 300.;
inline constexpr std::uint64_t station_approach_blink_ticks = 20U;

[[nodiscard]] constexpr bool rail_station_approach_lit(std::uint64_t simulation_tick) noexcept {
    return ((simulation_tick / station_approach_blink_ticks) & 1U) == 0U;
}

[[nodiscard]] inline RailStationInformationLocalAnchor rail_station_approach_anchor(
    const rail::RailStation& station, unsigned platform) {
    RailStationInformationLocalAnchor result{};
    if (!rail::local_station_access::enabled(station) || platform >= station.platforms) return result;
    const auto board=rail_station_information_anchor(station,platform);
    const auto breaks=rail_station_information_roof_bays(station);
    const double transverse_guide=rail_station_local_hanging_guide_along(station);
    const double canopy=std::min(rail::rail_station_spec(station).platform_length-4.,
        rail::rail_station_spec(station).platform_length*.62);
    double best=1.e9;
    for(std::size_t bay=1;bay<breaks.size();++bay) {
        const double a=breaks[bay-1],b=breaks[bay],middle=(a+b)*.5;
        if(middle<0. || std::abs(middle-transverse_guide)<station_approach_body_width*.5+.14 ||
            rail::local_station_access::in_roof_well(middle,station_approach_body_width*.5+.35)||
            b-a<station_approach_body_width+.70) continue;
        if(board.valid&&std::abs(middle-board.along)<(board.width+station_approach_body_width)*.5+.40) continue;
        const double score=std::abs(middle-canopy*.36);
        if(score<best) {best=score;result.valid=true;result.along=middle;}
    }
    result.width=station_approach_body_width;
    result.lateral=rail::rail_station_platform_offset(station.layout,platform,station.platforms);
    return result;
}

// The builder origin is the same canopy base as the live display anchors.
// Medium retains only its small supported housing; Far adds nothing.
inline void append_station_approach_housing(station_photo::Builder builder,
    const rail::RailStation& station, unsigned platform, CorridorRenderLod lod) {
    if (lod == CorridorRenderLod::Far) return;
    auto anchor=rail_station_approach_anchor(station,platform);
    if (!anchor.valid) return;
    const double c=std::cos(builder.heading),s=std::sin(builder.heading);
    builder.x+=c*anchor.along-s*anchor.lateral;
    builder.z+=s*anchor.along+c*anchor.lateral;
    builder.heading+=std::numbers::pi*.5;
    anchor.along=anchor.lateral=0.;
    builder.marker=rail_station_sign_structure_marker;
    const station_photo::Color metal{.34F,.36F,.35F,1},black{.006F,.010F,.012F,1};
    for(double side:{-.32,.32}) {
        builder.box(anchor.along+side,anchor.lateral,station_approach_body_top,
            .065,.075,3.35-station_approach_body_top,metal);
        builder.box(anchor.along+side,anchor.lateral,3.31,.20,.24,.04,metal);
    }
    if(lod==CorridorRenderLod::Near)
        station_photo::beveled_box(builder,anchor.along,anchor.lateral,station_approach_body_bottom,
            station_approach_body_width,station_approach_body_depth,
            station_approach_body_top-station_approach_body_bottom,.045,metal);
    else builder.box(anchor.along,anchor.lateral,station_approach_body_bottom,
        station_approach_body_width,station_approach_body_depth,
        station_approach_body_top-station_approach_body_bottom,metal);
    for(double face:{-1.,1.})
        builder.box(anchor.along,anchor.lateral+face*.081,station_approach_panel_bottom,
            station_approach_panel_width,.002,station_approach_panel_top-station_approach_panel_bottom,
            black,rail_station_display_surface);
}

} // namespace metroplex::graphics

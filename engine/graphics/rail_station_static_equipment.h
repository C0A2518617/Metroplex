#pragma once

#include "engine/graphics/rail_station_local_access.h"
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
enum class Kind : std::uint8_t { VerticalNameplate, ExitSign, PosterFrame, TicketMachine, VendingMachine };
enum class PosterContent : std::uint8_t { NeutralStationArtwork };
inline constexpr PosterContent poster_content = PosterContent::NeutralStationArtwork;

struct Item {
    Kind kind{};
    double along=0., lateral=0., rotation=0.;
    double length=0., depth=0., bottom=0., top=0.;
    int platform=-1;
    double exit_along=0., exit_lateral=0.;
    bool queue_clearance=false;
    [[nodiscard]] building::ParcelFootprint footprint() const noexcept {
        return {along,lateral,length,depth,rotation};
    }
};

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

// Same authored post grid as the roof renderer, split around the open stairwell.
[[nodiscard]] inline std::vector<double> canopy_posts(double canopy) {
    std::vector<double> result;
    for(const auto span:std::array<std::array<double,2>,2>{{
            {-canopy*.5,local_station_access::roof_well_first},
            {local_station_access::roof_well_last,canopy*.5}}}) {
        const double a=std::max(-canopy*.5,span[0]),b=std::min(canopy*.5,span[1]);
        if(b<=a)continue;
        const auto count=std::max(1U,static_cast<unsigned>(std::ceil((b-a)/9.)));
        for(unsigned i=0;i<count;++i)result.push_back(a+(b-a)*(i+.5)/count);
    }
    return result;
}

// Renderer and pedestrian/queue checks consume these exact complete envelopes.
// Everything is inside existing hall/platform reservation, independent of service,
// time, station heading and Save16 state. Far omits detail but keeps its obstacles.
[[nodiscard]] inline std::vector<Item> layout(const rail::RailStation& station) {
    std::vector<Item> result;
    if(station.layout==rail::RailStationLayout::CentralTenCar &&
        station.elevation_mode==rail::RailElevationMode::Surface && !station.document_revision.bound()) {
        result.reserve(7U);
        // Civic hall is fixed at local z=16.0. Public-side equipment stays outside
        // the central entrance/gate lanes; no new machines on either island aisle.
        result.push_back({Kind::PosterFrame,3.14,18.80,-std::numbers::pi*.5,
            1.20,.14,1.02,2.22});
        result.push_back({Kind::VendingMachine,4.65,20.22,0.,
            1.56,.94,.178,2.028});
        // Back of the existing 4.5m inward guide: do not hide its incoming face.
        result.push_back({Kind::ExitSign,0.,17.76,std::numbers::pi,
            2.25,.14,2.44,3.15,-1,0.,1.,false});
        // Reuse plate hardware on two actual roof posts per island. The column
        // spine is clear of the +/-0.95m walking aisles and +/-1.75m queues.
        const double canopy=rail::rail_station_spec(station).platform_length*.72;
        const unsigned bays=std::max(2U,static_cast<unsigned>(std::ceil(canopy/9.)));
        const unsigned last_plate=(bays-2U)%8U==0U?bays-3U:bays-2U;
        for(unsigned platform=0;platform<2;++platform)for(unsigned bay:{1U,last_plate}) {
            const double v=rail::rail_station_platform_offset(station.layout,platform,2U);
            result.push_back({Kind::VerticalNameplate,canopy*((bay+.5)/bays-.5),v-(v<0?-1.:1.)*.035,
                0.,.32,.30,1.64,3.41,static_cast<int>(platform),0.,0.,false});
        }
        return result;
    }
    if(!local_station_access::enabled(station) || station.platforms!=2U)return result;
    result.reserve(24U);
    const double side=(station.id&1U)?1.:-1.;
    constexpr double floor=local_station_access::hall_floor;
    // Shallow wall-mounted shell, entirely outside the full 1.20 m IN aisle.
    result.push_back({Kind::TicketMachine,3.55,side*7.41,0.,.92,.42,floor,floor+1.84});
    // Rear-wall frame. Its clear panel is a replaceable, owned neutral asset slot.
    result.push_back({Kind::PosterFrame,-4.48,side*8.9,std::numbers::pi*.5,
        1.20,.14,floor+.85,floor+2.05});
    // Outbound follows +u through the OUT lane, then the existing entry stair.
    // The sign is transverse and suspended above 2.25 m clear headroom.
    result.push_back({Kind::ExitSign,1.,side*8.90,std::numbers::pi*.5,
        2.25,.14,floor+2.25,floor+3.15,-1,1.,0.,false});
    const double length=rail::rail_station_spec(station).platform_length;
    const auto posts=canopy_posts(std::min(length-4.,length*.62));
    for(unsigned platform=0;platform<station.platforms;++platform) {
        const double lateral=rail::rail_station_platform_offset(station.layout,platform,station.platforms);
        const double outward=lateral<0?-1.:1.;
        // Never reuse camera/electrical bays (0,8,16,...). Two short-station
        // plates, with additional fixed-size instances only on long roofs.
        std::vector<std::size_t> selected;
        for(std::size_t i=1;i<posts.size();i+=6)if(i%8!=0)selected.push_back(i);
        if(posts.size()>2 && (selected.empty() || posts.size()-1-selected.back()>1) &&
            (posts.size()-1)%8!=0)selected.push_back(posts.size()-1);
        for(const auto i:selected)
            result.push_back({Kind::VerticalNameplate,posts[i],lateral-outward*.035,0.,
                .32,.30,floor+.48,floor+2.25,static_cast<int>(platform),0.,0.,true});
    }
    // Reuse one existing 1:1 machine + recycling companion in a rear equipment
    // bay. It faces the platform and stops before the fence's inner face. Queue
    // exclusions retain the trackside passing aisle and its transverse access.
    const int platform=side>0?1:0;
    result.push_back({Kind::VendingMachine,length*.5-4.,side*6.02,
        side>0?std::numbers::pi:0.,1.56,.94,floor,floor+1.85,
        platform,0.,0.,true});
    return result;
}

} // namespace metroplex::graphics::station_static_equipment

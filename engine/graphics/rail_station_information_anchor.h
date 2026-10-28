#pragma once

#include "engine/rail/station_local_access.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace metroplex::graphics {

struct RailStationInformationLocalAnchor {
    bool valid = false;
    double along = 0.0;
    double lateral = 0.0;
    double width = 0.0;
    double roof_base_height = rail::local_station_access::hall_floor - .08;
};

// Grounded civic nameboards need the same clear inter-column bays as the
// suspended information panels. A percentage of canopy length can hit a post.
[[nodiscard]] inline double rail_station_civic_nameboard_along(const rail::RailStation& station) {
    const double length=rail::rail_station_spec(station).platform_length;
    const double canopy=std::min(length-4.,length*.72);
    const unsigned bays=std::max(2U,static_cast<unsigned>(std::ceil(canopy/9.)));
    std::vector<double> breaks{-canopy*.5,canopy*.5,-8.9,2.6};
    for(unsigned bay=0;bay<bays;++bay) {
        const double u=canopy*((bay+.5)/bays-.5);
        if(u<=-8.9 || u>=2.6)breaks.push_back(u);
    }
    std::sort(breaks.begin(),breaks.end());
    double result=std::max(4.35,canopy*.18),score=1.e9;
    for(std::size_t i=1;i<breaks.size();++i) {
        const double a=breaks[i-1],b=breaks[i],middle=(a+b)*.5;
        if(middle<2.6 || b-a<4.0)continue;
        const double candidate=std::abs(middle-canopy*.18);
        if(candidate<score){result=middle;score=candidate;}
    }
    return result;
}

[[nodiscard]] inline RailStationInformationLocalAnchor rail_station_central_information_anchor(
    const rail::RailStation& station,unsigned track) {
    RailStationInformationLocalAnchor result{};
    if(station.layout!=rail::RailStationLayout::CentralTenCar || track>=4 || station.document_revision.bound() ||
        station.elevation_mode!=rail::RailElevationMode::Surface)return result;
    const double length=rail::rail_station_spec(station).platform_length;
    const double canopy=std::min(length-4.,length*.72);
    const auto bays=std::max(2U,static_cast<unsigned>(std::ceil(canopy/9.)));
    for(unsigned bay=1;bay<bays;++bay) {
        const double first=canopy*((bay-.5)/bays-.5),last=canopy*((bay+.5)/bays-.5);
        if(first<2.6 || last-first<4.4)continue;
        result.valid=true;result.along=(first+last)*.5;result.width=3.70;break;
    }
    result.lateral=rail::rail_station_platform_offset(station.layout,track/2)+((track%2)==0?-1.3:1.3);
    return result;
}

// The same authored clear roof bays drive both static housings and live text.
[[nodiscard]] inline std::vector<double> rail_station_information_roof_posts(
    const rail::RailStation& station) {
    const double length = rail::rail_station_spec(station).platform_length;
    const double canopy = std::min(length - 4.0, length * .62);
    std::vector<double> breaks;
    for (const auto span : std::array<std::array<double,2>,2>{{
            {-canopy*.5,rail::local_station_access::roof_well_first},
            {rail::local_station_access::roof_well_last,canopy*.5}}}) {
        const double first=std::max(-canopy*.5,span[0]);
        const double last=std::min(canopy*.5,span[1]);
        if(last<=first)continue;
        const unsigned count=std::max(1U,static_cast<unsigned>(std::ceil((last-first)/9.0)));
        for(unsigned index=0;index<count;++index)
            breaks.push_back(first+(last-first)*(index+.5)/count);
    }
    return breaks;
}

[[nodiscard]] inline double rail_station_local_hanging_guide_along(const rail::RailStation& station) {
    const auto posts=rail_station_information_roof_posts(station);
    return posts.size()>=2U?(posts[posts.size()-2U]+posts.back())*.5:0.;
}

[[nodiscard]] inline std::vector<double> rail_station_information_roof_bays(const rail::RailStation& station) {
    const double length=rail::rail_station_spec(station).platform_length;
    const double canopy=std::min(length-4.,length*.62);
    auto breaks=rail_station_information_roof_posts(station);
    breaks.push_back(-canopy*.5);breaks.push_back(canopy*.5);
    breaks.push_back(rail::local_station_access::roof_well_first);
    breaks.push_back(rail::local_station_access::roof_well_last);
    std::sort(breaks.begin(),breaks.end());
    return breaks;
}

[[nodiscard]] inline RailStationInformationLocalAnchor rail_station_information_anchor(
    const rail::RailStation& station, unsigned platform) {
    RailStationInformationLocalAnchor result{};
    if (!rail::local_station_access::enabled(station) || platform >= station.platforms) return result;
    const auto posts=rail_station_information_roof_posts(station);
    // Use the first complete inter-column bay beyond the stair opening.
    // The old roof-edge position visually merged with the stair header and
    // put foreground columns across the content. A full bay provides a real
    // standing reading area on both sides, independent of the stair route.
    for(std::size_t bay=1;bay<posts.size();++bay) {
        const double a=posts[bay-1],b=posts[bay];
        if(a<rail::local_station_access::roof_well_last || b-a<6.40)continue;
        result.valid=true;
        result.along=(a+b)*.5;
        result.width=1.60;
        break;
    }
    const double platform_lateral=rail::rail_station_platform_offset(station.layout,platform,station.platforms);
    // A modest aisle bias leaves 0.40 m to the track-facing deck edge and
    // 0.90 m to its rear edge. The full housing stays well inside the platform.
    result.lateral=platform_lateral-(platform_lateral<0?-.25:.25);
    return result;
}

} // namespace metroplex::graphics

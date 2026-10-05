#pragma once

#include "engine/graphics/rail_station_local_access.h"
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
    double roof_base_height = local_station_access::hall_floor - .08;
};

// The same authored clear roof bays drive both static housings and live text.
[[nodiscard]] inline std::vector<double> rail_station_information_roof_posts(
    const rail::RailStation& station) {
    const double length = rail::rail_station_spec(station).platform_length;
    const double canopy = std::min(length - 4.0, length * .62);
    std::vector<double> breaks;
    for (const auto span : std::array<std::array<double,2>,2>{{
            {-canopy*.5,local_station_access::roof_well_first},
            {local_station_access::roof_well_last,canopy*.5}}}) {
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
    breaks.push_back(local_station_access::roof_well_first);
    breaks.push_back(local_station_access::roof_well_last);
    std::sort(breaks.begin(),breaks.end());
    return breaks;
}

[[nodiscard]] inline RailStationInformationLocalAnchor rail_station_information_anchor(
    const rail::RailStation& station, unsigned platform) {
    RailStationInformationLocalAnchor result{};
    if (!local_station_access::enabled(station) || platform >= station.platforms) return result;
    const auto breaks=rail_station_information_roof_bays(station);
    // Keep the first reader-facing panel just ahead of the stair opening.
    // Long sightlines to this panel pass to the aisle side of the first post.
    const double target=local_station_access::roof_well_last+.30;
    double best=1.e9;
    for(std::size_t bay=1;bay<breaks.size();++bay) {
        const double a=breaks[bay-1],b=breaks[bay],middle=(a+b)*.5;
        if(local_station_access::in_roof_well(middle))continue;
        const double width=std::min(1.60,b-a-.70);
        if(width<1.45)continue;
        const double candidate=std::clamp(target,a+.25,b-.25);
        const double score=std::abs(candidate-target)+(1.60-width)*4.;
        if(score<best) {best=score;result.valid=true;result.along=candidate;result.width=width;}
    }
    const double platform_lateral=rail::rail_station_platform_offset(station.layout,platform,station.platforms);
    // Bias the reading axis toward the passing aisle, away from central H-posts.
    result.lateral=platform_lateral-(platform_lateral<0?-.60:.60);
    return result;
}

} // namespace metroplex::graphics

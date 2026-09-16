#pragma once
#include "engine/building/parcel_building.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <span>

namespace metroplex::ui {
// Latent regional development pressure, independent of whether the player has
// supplied empty zoned parcels. Site feasibility is a separate diagnosis.
inline std::array<double,4> city_demand_values(
    std::span<const building::ParcelDevelopmentInput> regions) {
    std::array<double,4> result{};
    constexpr std::array<std::size_t,4> uses{0,1,2,4};
    if(regions.empty())return result;
    for(const auto& region:regions)
        for(std::size_t i=0;i<uses.size();++i) {
            const auto value=region.demand[uses[i]];
            result[i]+=std::isfinite(value)?std::clamp(value,0.0,1.0):0.0;
        }
    for(auto& value:result)value/=static_cast<double>(regions.size());
    return result;
}
}

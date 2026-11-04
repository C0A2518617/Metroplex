#pragma once

#include "engine/building/parcel_footprint.h"

#include <cmath>

namespace metroplex::rail {

inline constexpr double rail_depot_site_length = 104.0;
inline constexpr double rail_depot_site_width = 29.0;
inline constexpr double rail_depot_site_center_from_throat = 51.5;

inline building::ParcelFootprint rail_depot_site_footprint(
    double throat_x, double throat_z, double heading) noexcept {
    return {throat_x - std::cos(heading) * rail_depot_site_center_from_throat,
        throat_z - std::sin(heading) * rail_depot_site_center_from_throat,
        rail_depot_site_length, rail_depot_site_width, heading};
}

} // namespace metroplex::rail

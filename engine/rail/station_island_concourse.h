#pragma once

#include "engine/rail/rail_network.h"

namespace metroplex::rail::island_concourse {

// Shared local dimensions for the raised station, placement and passenger graph.
inline constexpr unsigned default_cars = 8U;
inline constexpr double ground_floor = .16;
inline constexpr double bridge_floor = 6.20;
inline constexpr double bridge_half_span = 8.90;
inline constexpr double public_aisle = -1.50;
inline constexpr double entrance_lateral = 12.40;
inline constexpr double forecourt_inner = 6.60;
inline constexpr double forecourt_first = -18.00;
inline constexpr double forecourt_last = 4.00;
inline constexpr double public_stair_lateral = 8.05;
inline constexpr double public_stair_bottom = -14.50;
inline constexpr double public_stair_top = -2.40;
inline constexpr unsigned public_stair_steps = 36;
inline constexpr unsigned public_stair_landing_after = 18;
inline constexpr double public_stair_landing_length = 1.60;
inline constexpr double public_stair_width = 1.85;
inline constexpr double gate_unpaid = -.50;
inline constexpr double gate_paid = .72;
inline constexpr double platform_stair_top = 8.00;
inline constexpr double platform_stair_bottom = 17.40;
inline constexpr unsigned platform_stair_steps = 30;
inline constexpr double platform_stair_width = 1.65;
inline constexpr double platform_aisle_lateral = 1.65;
inline constexpr double platform_lift_along = 5.45;
inline constexpr double platform_lift_length = 1.85;
inline constexpr double platform_lift_width = 1.90;
inline constexpr double side_lift_along = .65;
inline constexpr double side_lift_lateral = 9.65;
inline constexpr double roof_well_first = -2.80;
inline constexpr double roof_well_last = 17.95;

[[nodiscard]] constexpr bool enabled(const RailStation& station) noexcept {
    return station.layout == RailStationLayout::IslandTwoTrack &&
        station.civic_concourse && !station.document_revision.bound() &&
        station.elevation_mode == RailElevationMode::Surface &&
        station.platform_length_metres >= rail_station_platform_length_for_cars(default_cars);
}

[[nodiscard]] constexpr bool in_roof_well(double along) noexcept {
    return along > roof_well_first && along < roof_well_last;
}

[[nodiscard]] constexpr double stair_along(double bottom, double top, unsigned steps,
    unsigned step, double landing_length = 0.0, unsigned landing_after = 0U,
    bool past_landing = false) noexcept {
    const double sign = top < bottom ? -1.0 : 1.0;
    const double pitch = (sign * (top - bottom) - landing_length) / steps;
    const bool upper_flight = step > landing_after || (step == landing_after && past_landing);
    return bottom + sign * (pitch * step + (upper_flight ? landing_length : 0.0));
}

} // namespace metroplex::rail::island_concourse

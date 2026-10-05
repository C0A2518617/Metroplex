#pragma once

#include "engine/rail/rail_network.h"

namespace metroplex::graphics::local_station_access {

// Formation-relative, station-local metres. The paid route changes neither
// the 75 x 22 m minimum civil reservation nor the independent platform length.
inline constexpr double hall_floor = 1.24;
inline constexpr double paid_exit_first = -3.60;
inline constexpr double paid_exit_last = -1.40;
inline constexpr double gate_line = 2.25;
inline constexpr double bridge_first = -17.60;
inline constexpr double bridge_last = -15.40;
inline constexpr double bridge_underside = 5.90;
inline constexpr double bridge_floor = 6.12;
inline constexpr double bridge_half_width = 6.62;
inline constexpr double stair_bottom = -5.60;
inline constexpr double stair_landing_first = -11.20;
inline constexpr double stair_landing_last = -9.80;
inline constexpr double stair_lateral = 5.87;
inline constexpr double stair_width = 1.20;
inline constexpr double roof_well_first = -17.85;
inline constexpr double roof_well_last = -5.00;
inline constexpr unsigned flight_steps = 14U;
inline constexpr double tread = .30;

[[nodiscard]] inline bool enabled(const rail::RailStation& station) noexcept {
    return station.layout == rail::RailStationLayout::LocalThreeCar &&
        !station.document_revision.bound() &&
        station.elevation_mode == rail::RailElevationMode::Surface &&
        !rail::rail_station_has_civic_concourse(station);
}

[[nodiscard]] constexpr bool in_roof_well(double u, double radius = 0.) noexcept {
    return u + radius > roof_well_first && u - radius < roof_well_last;
}

} // namespace metroplex::graphics::local_station_access

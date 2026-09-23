#pragma once

#include "engine/rail/rail_network.h"

#include <array>
#include <cmath>

namespace metroplex::rail {

// Match the endpoint direction used by station_port_point, including the
// derived heading of pre-v7 stations restored from their existing track nodes.
[[nodiscard]] inline std::array<double, 2U> station_port_construction_tangent(
    const RailNetwork& network, const RailSnapTarget& port) noexcept {
    const double heading = network.station_heading_radians(port.station_id);
    const double sign = port.end_index == 0U ? 1.0 : -1.0;
    return {sign * std::cos(heading), sign * std::sin(heading)};
}

} // namespace metroplex::rail

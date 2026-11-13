#pragma once

#include "engine/rail/station_island_concourse.h"

namespace metroplex::app {
[[nodiscard]] constexpr double station_platform_length(
    rail::RailStationLayout layout, unsigned cars) noexcept {
    return layout == rail::RailStationLayout::IslandTwoTrack ?
        rail::rail_station_platform_length_for_cars(cars) : 0.0;
}

[[nodiscard]] constexpr double island_station_construction_cost(
    double local_cost, double platform_length_metres) noexcept {
    return local_cost * (platform_length_metres / 65.0);
}
} // namespace metroplex::app

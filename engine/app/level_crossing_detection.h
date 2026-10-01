#pragma once

#include <cmath>

namespace metroplex::app {

// Rendering places cars on both sides of the formation centre. Retain its
// complete footprint even when paused or held at a signal over the crossing.
[[nodiscard]] inline bool level_crossing_requires_warning(
    float crossing_x, float crossing_z, float train_x, float train_z,
    float heading, float length, float speed, bool dwelling, bool signal_held) noexcept {
    const float dx = crossing_x - train_x;
    const float dz = crossing_z - train_z;
    const float forward_x = std::cos(heading);
    const float forward_z = std::sin(heading);
    const float along = dx * forward_x + dz * forward_z;
    const float lateral = std::abs(-dx * forward_z + dz * forward_x);
    const float occupied_half_length = length * 0.5F + 20.0F;
    if (std::abs(along) <= occupied_half_length && lateral <= 8.0F) {
        return true;
    }
    // At 120 km/h, 240 m allows the warning lead and gate travel to finish.
    return !dwelling && !signal_held && speed >= 1.0F &&
        along >= -(length + 20.0F) && along <= 240.0F && lateral <= 28.0F;
}

} // namespace metroplex::app

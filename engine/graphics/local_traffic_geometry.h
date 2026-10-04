#pragma once

#include <cmath>

namespace metroplex::graphics::detail {

struct VehicleFootprint {
    double x = 0.0;
    double z = 0.0;
    double elevation = 0.0;
    double axis_x = 1.0;
    double axis_z = 0.0;
    double half_length = 0.0;
    double half_width = 0.0;
};

inline bool overlaps(const VehicleFootprint& left, const VehicleFootprint& right) noexcept {
    // Roads that cross on separate decks may overlap in XZ without sharing
    // road space.
    if (std::abs(left.elevation - right.elevation) > 2.8) return false;
    const auto dx = right.x - left.x;
    const auto dz = right.z - left.z;
    const auto left_normal_x = -left.axis_z;
    const auto left_normal_z = left.axis_x;
    const auto right_normal_x = -right.axis_z;
    const auto right_normal_z = right.axis_x;
    const auto separated = [&](double axis_x, double axis_z) noexcept {
        const auto centre_distance = std::abs(dx * axis_x + dz * axis_z);
        const auto left_radius = left.half_length *
            std::abs(left.axis_x * axis_x + left.axis_z * axis_z) +
            left.half_width * std::abs(left_normal_x * axis_x + left_normal_z * axis_z);
        const auto right_radius = right.half_length *
            std::abs(right.axis_x * axis_x + right.axis_z * axis_z) +
            right.half_width * std::abs(right_normal_x * axis_x + right_normal_z * axis_z);
        return centre_distance >= left_radius + right_radius;
    };
    return !separated(left.axis_x, left.axis_z) &&
        !separated(left_normal_x, left_normal_z) &&
        !separated(right.axis_x, right.axis_z) &&
        !separated(right_normal_x, right_normal_z);
}

// Curbs are waiting points, not occupied carriageway. In particular an
// unadmitted walker at distance zero must not reserve a crossing forever.
inline bool crosswalk_progress_is_inside(double distance,double length) noexcept {
    return distance>1.e-5 && distance<length-1.e-5;
}

// Moving traffic still reserves its crossing approach; a stopped vehicle
// can release a crossing it has already cleared. A queued car that still
// needs to cross keeps its reservation, so it can drain the junction without
// stopping inside another vehicle's path when the queue starts moving.
inline bool crosswalk_obstacle_blocks(const VehicleFootprint& crossing,
    const VehicleFootprint& vehicle, bool shares_crossing_road, double speed,
    bool crossing_ahead=false) noexcept {
    return (shares_crossing_road && (speed>.1 || crossing_ahead)) || overlaps(crossing,vehicle);
}

} // namespace metroplex::graphics::detail

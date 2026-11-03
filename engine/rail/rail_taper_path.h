#pragma once

#include "engine/rail/rail_network.h"

namespace metroplex::rail {

// Positive offsets use the left normal. Invalid, degenerate, or shorter-than-
// combined-taper centrelines return an empty path, regardless of vertex count.
// Zero taper leaves that end at full offset; negative tapers are invalid.
[[nodiscard]] std::vector<RailAlignmentPoint> tapered_offset_path(
    std::span<const RailAlignmentPoint> centre, double offset,
    double taper_start_metres, double taper_end_metres);

// Join each exact start point to its normal centreline offset over a positive
// transition length. All lanes share samples; invalid inputs return no paths.
[[nodiscard]] std::vector<std::vector<RailAlignmentPoint>> branch_lane_paths(
    std::span<const RailAlignmentPoint> centre, std::span<const double> offsets,
    std::span<const RailAlignmentPoint> start_points, double transition_metres);

} // namespace metroplex::rail

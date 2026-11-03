#pragma once

#include "engine/rail/rail_network.h"

namespace metroplex::rail {

// Positive offsets use the left normal. Invalid, degenerate, or shorter-than-
// combined-taper centrelines return an empty path, regardless of vertex count.
// Zero taper leaves that end at full offset; negative tapers are invalid.
[[nodiscard]] std::vector<RailAlignmentPoint> tapered_offset_path(
    std::span<const RailAlignmentPoint> centre, double offset,
    double taper_start_metres, double taper_end_metres);

} // namespace metroplex::rail

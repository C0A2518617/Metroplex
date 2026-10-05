#pragma once

#include <array>

namespace metroplex::rail {

// The generic service renderer and its optional boarding marks share these
// authored car dimensions. Custom train documents must not be inferred from
// a station's nominal maximum car count.
inline constexpr double generic_commuter_car_length_metres = 19.35;
inline constexpr std::array<double, 4U> commuter_door_offsets_metres{
    -6.45, -2.15, 2.15, 6.45};

// Body-to-body gap inside the consist; this determines car-centre spacing.
inline constexpr double train_coupling_gap_metres = 0.42;

// The cab-end coupler is the outermost part of each end car. Its centre is
// 0.43 m beyond the body and its longitudinal half-length is 0.085 m.
inline constexpr double train_end_overhang_metres = 0.515;

} // namespace metroplex::rail

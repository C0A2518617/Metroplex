#pragma once
#include <cmath>

namespace metroplex::pedestrian {
inline constexpr double pedestrian_stride = 1.35;
struct WalkingFoot { double x, lift; };
inline WalkingFoot walking_foot(double metres, bool right) {
    const double cycles=metres/pedestrian_stride+(right?.5:0.0);
    const double phase=cycles-std::floor(cycles);
    if(phase<.5) return {pedestrian_stride*(.25-phase),0};
    const double swing=(phase-.5)*2;
    return {pedestrian_stride*(-.25+.5*swing*swing*(3-2*swing)),
        .105*std::sin(swing*3.141592653589793)};
}

} // namespace metroplex::pedestrian

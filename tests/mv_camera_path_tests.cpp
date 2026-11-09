#include "engine/app/mv_camera_path.h"
#include <cmath>
#include <vector>

int main() {
    using namespace metroplex::app;
    const std::vector<MvCameraKey> keys{{0.0, {0.0}}, {1.0, {10.0}},
        {2.0, {30.0}}, {3.0, {60.0}}};
    const auto near = [](double a, double b) { return std::abs(a - b) < 1e-10; };
    if (!near(mv_camera_at(keys, 1.5, MvInterpolation::Linear, false)[0], 20.0)) return 1;
    if (!near(mv_camera_at(keys, 1.5, MvInterpolation::CatmullRom, false)[0], 18.75)) return 2;
    if (!near(mv_camera_at(keys, 1.25, MvInterpolation::Smoothstep, false)[0], 13.125)) return 3;
    if (!near(mv_camera_at(keys, 0.75, MvInterpolation::Linear, true)[0], 4.6875)) return 4;
    for (auto mode : {MvInterpolation::Linear, MvInterpolation::Smoothstep, MvInterpolation::CatmullRom}) {
        if (mv_camera_at(keys, -1.0, mode, true) != keys.front().values ||
            mv_camera_at(keys, 3.0, mode, true) != keys.back().values ||
            mv_camera_at(keys, 1.0, mode, false) != keys[1].values) return 5;
    }
    const double t = mv_frame_time(91, 60.0);
    if (!near(t, 91.0 / 60.0) || mv_camera_at(keys, t, MvInterpolation::CatmullRom, false) !=
        mv_camera_at(keys, mv_frame_time(91, 60.0), MvInterpolation::CatmullRom, false)) return 6;
    return 0;
}

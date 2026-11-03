#include "engine/rail/rail_taper_path.h"

#include <cmath>
#include <iostream>
#include <vector>

using namespace metroplex::rail;
#define CHECK(x) do { if (!(x)) { std::cerr << "rail taper check failed: " << #x << '\n'; return 1; } } while (false)

int main() {
    const std::vector<RailAlignmentPoint> centre{{0, 0}, {100, 0}};
    const auto path = tapered_offset_path(centre, 2.2, 30, 0);
    CHECK(path.size() > 2U && std::abs(path.front().z) < 1e-6);
    for (std::size_t i = 1; i < path.size(); ++i) {
        CHECK(path[i].z >= path[i-1].z - 1e-9);
        if (path[i].x >= 30.0) CHECK(std::abs(path[i].z - 2.2) < 1e-6);
        if (path[i].x <= 30.0) CHECK(std::hypot(path[i].x-path[i-1].x, path[i].z-path[i-1].z) <= 3.0);
    }
    CHECK(rail_alignment_minimum_curve_radius(path) >= 20.0);
    const auto left = tapered_offset_path(centre, 2.2, 30, 30);
    const auto right = tapered_offset_path(centre, -2.2, 30, 30);
    CHECK(left.size() == right.size() && left.size() > 2U);
    CHECK(std::abs(left.front().z) < 1e-6 && std::abs(left.back().z) < 1e-6);
    bool middle_is_full_offset = false;
    for (std::size_t i = 0; i < left.size(); ++i) {
        CHECK(std::abs(left[i].x-right[i].x) < 1e-6 && std::abs(left[i].z+right[i].z) < 1e-6);
        if (i > 0 && left[i-1].x <= 50.0 && left[i].x >= 50.0) {
            const double t = (50.0-left[i-1].x)/(left[i].x-left[i-1].x);
            middle_is_full_offset = std::abs(std::lerp(left[i-1].z, left[i].z, t)-2.2) < 1e-6;
        }
    }
    CHECK(middle_is_full_offset && rail_alignment_minimum_curve_radius(left) >= 20.0);
    constexpr double pi = 3.14159265358979323846;
    std::vector<RailAlignmentPoint> arc;
    for (int i = 0; i <= 12; ++i) {
        const double theta = (pi/2.0)*i/12.0;
        arc.push_back({150.0*std::sin(theta), 150.0*(1.0-std::cos(theta))});
    }
    const auto curved = tapered_offset_path(arc, 2.2, 30, 0);
    CHECK(!curved.empty() && std::hypot(curved.front().x-arc.front().x, curved.front().z-arc.front().z) < 1e-6);
    CHECK(tapered_offset_path(centre, 2.2, 60, 60).empty());
    const auto constant = tapered_offset_path(centre, 2.2, 0, 0);
    CHECK(constant.size() == 2U && std::abs(constant.front().z-2.2) < 1e-6 &&
        std::abs(constant.back().z-2.2) < 1e-6);
    return 0;
}

#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>

namespace metroplex::terrain {

// Analytic drainage network evaluated in world coordinates. Branches have
// explicit confluences: their centerlines reach their parent's centerline with
// zero tangent change before the parent's lower course. No mutable simulation
// state or tile-local coordinates are involved.
struct TerrainDrainage {
    double incision = 0.0;
    double deposition = 0.0;
    double moisture = 0.0;
};
inline double drainage_ramp(double a, double b, double x) noexcept {
    const double t = std::clamp((x-a)/(b-a), 0.0, 1.0);
    return t*t*(3.0-2.0*t);
}
inline double drainage_bell(double distance, double width) noexcept {
    // Past six widths the maximum height contribution is below 0.00001 m.
    // Most other drainage branches are much farther away than this.
    if (std::abs(distance) >= width * 6.0) return 0.0;
    const double t = distance / width;
    return std::exp(-0.5*t*t);
}
inline double drainage_angular_distance(double a, double b) noexcept {
    return std::remainder(a-b, 2.0 * std::numbers::pi);
}
inline double radial_parent_angle(int index, double q, double phase,
    bool mountain_basin = false) noexcept {
    const double asymmetry = mountain_basin ?
        0.12 * std::sin(index * 2.37 + phase * 1.13) : 0.0;
    return phase + index * (2.0 * std::numbers::pi / 5.0) + asymmetry +
        0.13 * std::sin(q*4.1 + index*1.7 + phase);
}
inline double radial_branch_offset(int index, int side, double q,
    double phase, bool mountain_basin) noexcept {
    if (!mountain_basin) return 0.29 * (1.0-drainage_ramp(0.40,0.72,q));
    // Unequal tributary spacing and merge positions break the radial star
    // without compromising their exact parent confluence downstream.
    const double span=side<0 ? 0.23 : 0.32;
    const double seeded=1.0+0.12*std::sin(index*2.11+phase+side);
    const double merge=0.70+0.055*std::sin(index*1.83+phase*0.7+side);
    return span*seeded*(1.0-drainage_ramp(merge-0.31,merge,q));
}
inline double radial_branch_angle(int index, int side, double q, double phase,
    bool mountain_basin = false) noexcept {
    return radial_parent_angle(index,q,phase,mountain_basin) +
        side*radial_branch_offset(index,side,q,phase,mountain_basin);
}
inline double radial_tertiary_angle(int index, int side, double q, double phase,
    bool mountain_basin = false) noexcept {
    const double split = 1.0 - drainage_ramp(0.19, 0.43, q);
    return radial_branch_angle(index,side,q,phase,mountain_basin) +
        side * (mountain_basin ? 0.12 : 0.105) * split;
}
inline TerrainDrainage radial_drainage(double q, double angle, double phase,
    double physical_radius, bool mountain_basin = false) noexcept {
    TerrainDrainage result{};
    if (q < 0.08 || q > 1.30) return result;
    const double radius = std::max(120.0, physical_radius * q);
    double parent = 0.0, branch = 0.0, tertiary = 0.0;
    const double leaf_split=(mountain_basin?0.12:0.105)*
        (1.0-drainage_ramp(0.19,0.43,q));
    const double parent_width = mountain_basin ? 48.0+q*125.0 : 34.0+q*78.0;
    const double branch_width = mountain_basin ? 38.0+q*82.0 : 18.0+q*37.0;
    const double leaf_width = mountain_basin ? 23.0+q*46.0 : 10.0+q*21.0;
    for (int index=0; index<5; ++index) {
        const double center = radial_parent_angle(index,q,phase,mountain_basin);
        const double distance = radius * drainage_angular_distance(angle,center);
        parent = std::max(parent, drainage_bell(distance, parent_width));
        const double left_split=radial_branch_offset(index,-1,q,phase,mountain_basin);
        const double right_split=radial_branch_offset(index,1,q,phase,mountain_basin);
        if (std::abs(distance) > radius*(std::max(left_split,right_split)+leaf_split) +
            6.0*std::max(branch_width,leaf_width)) continue;
        for (int side : {-1,1}) {
            const double child = center + side*(side<0?left_split:right_split);
            const double child_distance = radius * drainage_angular_distance(angle,child);
            branch = std::max(branch, drainage_bell(child_distance, branch_width));
            const double leaf_distance = radius * drainage_angular_distance(
                angle,child+side*leaf_split);
            tertiary = std::max(tertiary, drainage_bell(leaf_distance, leaf_width));
        }
    }
    const double envelope = drainage_ramp(0.11,0.30,q) *
        (1.0-drainage_ramp(0.94,1.24,q));
    result.incision = envelope * std::max({
        parent * (0.58 + 0.42*q),
        branch * (mountain_basin ? 0.43+0.25*q : 0.33+0.28*q),
        tertiary * (mountain_basin ? 0.24+0.18*q : 0.15+0.12*q)});
    result.deposition = drainage_ramp(0.79,0.94,q) *
        (1.0-drainage_ramp(1.09,1.27,q)) *
        std::max(parent, branch*0.55);
    result.moisture = std::max({parent,branch*0.72,tertiary*0.45});
    return result;
}

inline double alpine_valley_profile(double distance, double width) noexcept {
    const double t = std::abs(distance) / width;
    if (t >= 5.0) return 0.0;
    // A broad, gently concave V: lower walls begin close to the channel,
    // while the shoulders feather out without a cliff at either edge.
    return std::exp(-0.85 * t * std::sqrt(t));
}

// V9 alpine catchments. Eight unequal trunk valleys originate beneath a
// fractured summit; paired tributaries and headwater gullies join each trunk
// downstream. The V12 hierarchy narrows and deepens branches and adds
// downhill grooves that join their parent headwaters. Distances are measured
// in metres so the same watershed survives every terrain tile and mesh LOD.
inline TerrainDrainage alpine_radial_drainage(double q, double angle,
    double phase, double physical_radius, bool hierarchical = false) noexcept {
    TerrainDrainage result{};
    if (q < 0.035 || q > 1.27) return result;
    const double radius = std::max(80.0, q * physical_radius);
    // Headwaters can be sharp on the high mountain, but the mountain toe
    // needs a broad receiving valley. Blend the V12 details back into the
    // established V9/V11 cross-section before the alluvial apron and plains.
    const double fine_weight = hierarchical ?
        1.0 - drainage_ramp(0.60, 0.88, q) : 0.0;
    double trunk = 0.0, branch = 0.0, gully = 0.0, groove = 0.0;
    constexpr int count = 8;
    for (int i = 0; i < count; ++i) {
        const double identity = static_cast<double>(i);
        const double bearing = phase + identity * (2.0 * std::numbers::pi / count) +
            0.105 * std::sin(identity * 2.31 + phase) +
            0.085 * std::sin(q * (3.7 + 0.19 * identity) + identity * 1.73);
        const double relative = radius * drainage_angular_distance(angle, bearing);
        const double trunk_width = 85.0 + 170.0 * q -
            fine_weight * (15.0 + 55.0 * q);
        trunk = std::max(trunk, alpine_valley_profile(relative, trunk_width));
        const double merge = 0.90 + 0.05 * std::sin(identity * 1.91 + phase);
        const double split = (0.24 + 0.045 * std::sin(identity * 2.43 + phase)) *
            (1.0 - drainage_ramp(merge - 0.32, merge, q));
        if (std::abs(relative) > radius * (split + 0.19) + 5.0 * (45.0 + q * 125.0))
            continue;
        for (int side : {-1, 1}) {
            const double child = bearing + side * split +
                split * 0.14 * std::sin(q * 8.0 + identity * 2.7 + side);
            const double child_distance = radius * drainage_angular_distance(angle, child);
            const double branch_width = 45.0 + 125.0 * q -
                fine_weight * (18.0 + 53.0 * q);
            branch = std::max(branch, alpine_valley_profile(child_distance, branch_width));
            // Two unequal headwaters per branch join at different downstream
            // positions. Their offset vanishes at the confluence, so the
            // 40-100 m gullies have a real parent instead of ending as stripes.
            for (int fork : {-1, 1}) {
                const double join = fork < 0 ?
                    0.57 + 0.035 * std::sin(identity * 1.43 + phase) :
                    0.82 + 0.04 * std::sin(identity * 2.17 - phase);
                // Both headwaters enter from the exposed outside of a
                // branch. An inward fork would disappear beneath the much
                // wider trunk and fail to form a visible tributary.
                const double headwater_split = side *
                    (fork < 0 ? 0.085 : 0.17) *
                    (1.0 + 0.17 * std::sin(identity * 3.43 + side + fork)) *
                    (1.0 - drainage_ramp(join - 0.23, join, q));
                const double headwater_curve = headwater_split * 0.16 *
                    std::sin(q * 11.0 + identity * 2.31 + side * 1.7 + fork);
                const double leaf_distance = radius * drainage_angular_distance(
                    angle, child + headwater_split + headwater_curve);
                const double leaf_life = drainage_ramp(0.16, 0.29, q) *
                    (1.0 - drainage_ramp(join - 0.07, join + 0.035, q));
                const double gully_width = 28.0 + 74.0 * q -
                    fine_weight * (12.0 + 32.0 * q);
                gully = std::max(gully, leaf_life *
                    alpine_valley_profile(leaf_distance, gully_width));
                if (fine_weight > 0.0) {
                    // A narrow outside groove joins its headwater before the
                    // headwater joins the branch. All offsets shrink toward
                    // increasing q, the downhill direction on this mass.
                    const double groove_join = join - 0.13;
                    const double groove_span = 0.037 + 0.003 *
                        ((i * 3 + (fork > 0 ? 1 : 0)) % 4);
                    const double groove_split = side *
                        groove_span *
                        (1.0 - drainage_ramp(groove_join - 0.19,
                            groove_join, q));
                    const double groove_distance = radius *
                        drainage_angular_distance(angle,
                            child + headwater_split + headwater_curve + groove_split);
                    const double groove_life = drainage_ramp(0.15, 0.26, q) *
                        (1.0 - drainage_ramp(groove_join - 0.05,
                            groove_join + 0.02, q));
                    groove = std::max(groove, fine_weight * groove_life *
                        alpine_valley_profile(groove_distance, 9.0 + 20.0 * q));
                }
            }
        }
    }
    const double envelope = drainage_ramp(0.075, 0.23, q) *
        (1.0 - drainage_ramp(0.97, 1.23, q));
    result.incision = hierarchical ?
        envelope * std::max({trunk * (0.68 + 0.28 * q),
            branch * (0.38 + 0.24 * q + fine_weight * (0.18 + 0.05 * q)),
            gully * (0.23 + 0.11 * q + fine_weight * (0.16 + 0.06 * q)),
            groove * (0.19 + 0.07 * q)}) :
        envelope * std::max({trunk * (0.68 + 0.28 * q),
            branch * (0.38 + 0.24 * q), gully * (0.23 + 0.11 * q)});
    result.deposition = drainage_ramp(0.80, 0.98, q) *
        (1.0 - drainage_ramp(1.11, 1.25, q)) *
        std::max(trunk, branch * 0.52);
    result.moisture = std::max({trunk, branch * 0.79, gully * 0.54});
    return result;
}

inline double linear_parent_center(int index, double q, double phase,
    double spacing) noexcept {
    return phase + index*spacing + 48.0*std::sin(q*3.7+index*1.3);
}
inline double linear_branch_center(int index, int side, double q,
    double phase, double spacing) noexcept {
    return linear_parent_center(index,q,phase,spacing) +
        side * spacing*0.31 * (1.0-drainage_ramp(0.42,0.77,q));
}
inline TerrainDrainage linear_drainage(double q, double along,
    double phase, double spacing) noexcept {
    TerrainDrainage result{};
    if (q < 0.05 || q > 1.32) return result;
    const int nearest = static_cast<int>(std::floor((along-phase)/spacing));
    double parent=0.0, branch=0.0, tertiary=0.0;
    const double child_split=spacing*0.31*(1.0-drainage_ramp(0.42,0.77,q));
    const double leaf_split=spacing*0.105*(1.0-drainage_ramp(0.20,0.44,q));
    for (int index=nearest-1;index<=nearest+2;++index) {
        const double center=linear_parent_center(index,q,phase,spacing);
        const double distance=along-center;
        parent=std::max(parent,drainage_bell(distance,24.0+q*58.0));
        if (std::abs(distance)>child_split+leaf_split+6.0*(15.0+q*26.0)) continue;
        for (int side : {-1,1}) {
            const double child=center+side*child_split;
            branch=std::max(branch,drainage_bell(along-child,15.0+q*26.0));
            tertiary=std::max(tertiary,drainage_bell(
                along-(child+side*leaf_split),10.0+q*15.0));
        }
    }
    const double envelope=drainage_ramp(0.10,0.28,q)*
        (1.0-drainage_ramp(0.96,1.25,q));
    result.incision=envelope*std::max({parent*(0.58+0.42*q),
        branch*(0.34+0.25*q),tertiary*(0.16+0.11*q)});
    result.deposition=drainage_ramp(0.80,0.96,q)*
        (1.0-drainage_ramp(1.10,1.28,q))*std::max(parent,branch*0.55);
    result.moisture=std::max({parent,branch*0.72,tertiary*0.45});
    return result;
}
} // namespace metroplex::terrain

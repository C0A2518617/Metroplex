#pragma once

#include "engine/terrain/terrain_geomorphology.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace metroplex::terrain {

// Shared, immutable geography for the authored Hachiyo scenario. Versioned by
// TerrainConfig so saves do not depend on the selected launcher or display name.
inline constexpr double hachiyo_width = 7680.0;
inline constexpr double hachiyo_depth = 6144.0;
inline constexpr double hachiyo_water_level = -2.0;
// The analytic channel and coast cross the -2 m water plane at these offsets.
// They are the inverse smoothstep roots used in hachiyo_height below.
inline constexpr double hachiyo_river_water_bank_radius = 34.0 + 52.0 * 0.7408509852556853;
inline constexpr double hachiyo_coast_water_bank_offset = -80.0 + 130.0 * 0.79269191952203;
// Normalized settlement geometry is shared by the fixture and distant ground.
// This prevents a forest/field mask from running straight through downtown.
inline constexpr std::array<std::array<double,4>,8> hachiyo_settlements{{
    {{.50,.50,.115,.140}},{{.18,.39,.075,.090}},{{.82,.61,.080,.090}},
    {{.50,.20,.075,.080}},{{.82,.82,.075,.075}},{{.50,.82,.080,.085}},
    {{.18,.80,.070,.085}},{{.18,.15,.070,.080}}}};
inline std::pair<std::size_t,double> hachiyo_nearest_settlement(double x,double z) noexcept {
    std::pair<std::size_t,double> best{0,1.e30};
    for (std::size_t i=0;i<hachiyo_settlements.size();++i) {
        const auto& c=hachiyo_settlements[i];
        const double dx=(x-c[0]+.012*(std::sin(z*43+i)-std::sin(c[1]*43+i)))/c[2];
        const double dz=(z-c[1]+.015*(std::sin(x*37+i)-std::sin(c[0]*37+i)))/c[3];
        const double angle=std::atan2(dz,dx);
        const double d=std::hypot(dx,dz)/(1+.20*std::sin(angle*3+i)+.12*std::cos(angle*5-i));
        if (d<best.second) best={i,d};
    }
    return best;
}
inline double hachiyo_development_corridor_distance(double x,double z) noexcept {
    double best=1.0;
    constexpr std::array<std::array<std::size_t,2>,7> links{{{1,0},{0,2},{7,1},{1,6},{3,0},{0,5},{2,4}}};
    for (const auto& link:links) {
        const auto& a=hachiyo_settlements[link[0]];
        const auto& b=hachiyo_settlements[link[1]];
        const double dx=b[0]-a[0],dz=b[1]-a[1];
        const double t=std::clamp(((x-a[0])*dx+(z-a[1])*dz)/(dx*dx+dz*dz),0.0,1.0);
        best=std::min(best,std::hypot(x-a[0]-t*dx,z-a[1]-t*dz));
    }
    return best;
}
inline bool hachiyo_settled_ground(double x,double z) noexcept {
    if (!(x>=0 && x<hachiyo_width && z>=0 && z<hachiyo_depth)) return false;
    // Visual cover is block-scale. Bake its expensive eight-center trigonometry
    // once, not for every half-metre terrain vertex during camera streaming.
    static const auto cover=[] {
        std::array<bool,240*192> result{};
        for (std::size_t z=0;z<192;++z) for (std::size_t x=0;x<240;++x) {
            const double nx=(x+.5)/240.0,nz=(z+.5)/192.0;
            result[z*240+x]=hachiyo_nearest_settlement(nx,nz).second<1.15 ||
                hachiyo_development_corridor_distance(nx,nz)<.018;
        }
        return result;
    }();
    return cover[static_cast<std::size_t>(z/32)*240+static_cast<std::size_t>(x/32)];
}

inline double hachiyo_river_x(double z) noexcept {
    return hachiyo_width * .685 + 220.0 * std::sin(z / 950.0) +
        90.0 * std::sin(z / 370.0);
}
inline double hachiyo_coast_x(double z) noexcept {
    const auto bay = (z - hachiyo_depth * .80) / (hachiyo_depth * .26);
    return hachiyo_width * (.975 - .085 * std::exp(-bay * bay)) +
        60.0 * std::sin(z / 700.0);
}
inline double hachiyo_height(double x, double z) noexcept {
    // Conservative analytic bounds: sin amplitudes, coastline minimum and
    // hill extents prove these terraces are exactly zero. Preserve the full
    // formula at river/coast/hill boundaries and for authored terrain edits.
    constexpr double river_min=hachiyo_width*.685-310.0-86.0;
    constexpr double river_max=hachiyo_width*.685+310.0+86.0;
    constexpr double coast_min=hachiyo_width*.89-60.0-50.0;
    if (x>=660.0 && z>=350.0 && (x<=river_min || (x>=river_max && x<=coast_min))) return 0.0;
    const double river = std::abs(x - hachiyo_river_x(z));
    const double coast = hachiyo_coast_x(z) - x;
    const auto ramp = [](double t) { t = std::clamp(t, 0.0, 1.0); return t*t*(3.0-2.0*t); };
    const double channel = -12.0 * (1.0 - ramp((river - 34.0) / 52.0));
    const double sea = -18.0 * (1.0 - ramp((coast + 80.0) / 130.0));
    if (channel < -.001 || sea < -.001) return std::min(channel, sea);
    // Foothills live outside the developed terraces. The plains and road
    // approaches stay level; no whole-city flattening pass or page allocation.
    const double west = ramp((500.0 + 160.0*std::sin(z/800.0) - x) / 620.0);
    const double north = ramp((260.0 + 90.0*std::sin(x/630.0) - z) / 580.0);
    const double ridges = .70 + .18*std::sin(x/170.0+z/280.0) + .12*std::cos(z/130.0);
    return (240.0*west + 155.0*north) * ridges;
}
// V8 outer mountain texture. The base V5 height remains available for old saves.
// Relief scales with the authored hill height, so all zero-height development
// terraces, road approaches, river and coast retain their exact geometry.
inline double hachiyo_landform_height(double x, double z) noexcept {
    const double base = hachiyo_height(x, z);
    if (base <= 0.0) return base;
    const double west = std::clamp((660.0 - x) / 900.0, 0.0, 1.0);
    const double north = std::clamp((440.0 - z) / 760.0, 0.0, 1.0);
    const double mountain = std::max(west, north);
    if (mountain <= 0.0) return base;
    const double west_weight = drainage_ramp(-0.12, 0.12, west - north);
    const auto west_flow = west_weight > 0.0 ?
        linear_drainage((x + 310.0) / 970.0,z,121.0,670.0) : TerrainDrainage{};
    const auto north_flow = west_weight < 1.0 ?
        linear_drainage((z + 260.0) / 780.0,x,267.0,590.0) : TerrainDrainage{};
    const double incision = std::lerp(north_flow.incision,
        west_flow.incision, west_weight);
    const double deposition = std::lerp(north_flow.deposition,
        west_flow.deposition, west_weight);
    const double west_shoulder = 0.035 * std::sin(z / 152.0 +
        ((x + 310.0) / 970.0) * 1.4);
    const double north_shoulder = 0.035 * std::sin(x / 152.0 +
        ((z + 260.0) / 780.0) * 1.4);
    const double shoulder = std::lerp(north_shoulder,west_shoulder,west_weight);
    return base * (1.0 + mountain * (shoulder -
        incision * 0.24 + deposition * 0.055));
}
// V10 adds a finer, branching watershed on the outer hills. All changes are
// proportional to the V8 relief, leaving the authored level terraces and
// hydraulic bank crossings exactly where they were.
inline double hachiyo_alpine_height(double x, double z) noexcept {
    const double base = hachiyo_landform_height(x, z);
    if (base <= 0.0) return base;
    const double west = std::clamp((660.0 - x) / 900.0, 0.0, 1.0);
    const double north = std::clamp((440.0 - z) / 760.0, 0.0, 1.0);
    const double mountain = std::max(west, north);
    if (mountain <= 0.0) return base;
    const double weight = drainage_ramp(-0.12, 0.12, west - north);
    const auto west_flow = linear_drainage((x + 310.0) / 970.0,
        z + 39.0 * std::sin(x / 121.0 + z / 490.0), 73.0, 315.0);
    const auto north_flow = linear_drainage((z + 260.0) / 780.0,
        x + 34.0 * std::sin(z / 117.0 + x / 470.0), 181.0, 285.0);
    const double incision = std::lerp(north_flow.incision,
        west_flow.incision, weight);
    const double interfluve = std::lerp(1.0 - north_flow.moisture,
        1.0 - west_flow.moisture, weight);
    const double rugged = 0.05 * std::sin(x / 67.0 + z / 105.0) +
        0.025 * std::sin(x / 29.0 - z / 51.0);
    return base * (1.0 + mountain *
        (rugged + 0.07 * interfluve - 0.33 * incision));
}
inline bool hachiyo_buildable_land(double x, double z, double clearance = 28.0) noexcept {
    return std::abs(x - hachiyo_river_x(z)) > 86.0 + clearance &&
        hachiyo_coast_x(z) - x > 55.0 + clearance && hachiyo_height(x,z) < 1.0;
}
} // namespace metroplex::terrain

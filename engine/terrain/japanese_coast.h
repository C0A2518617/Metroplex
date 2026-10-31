#pragma once
#include "engine/terrain/terrain_heightfield.h"
#include <algorithm>
#include <cmath>

namespace metroplex::terrain {
// V19 is an immutable, seed-driven recipe. Keep earlier Coastal saves on V3.
inline double japanese_coast_phase(std::uint64_t seed, unsigned shift) noexcept {
    return static_cast<double>((seed >> shift) & 65535U) * (6.283185307179586 / 65536.0);
}
inline double japanese_coast_x(std::uint64_t seed, double z) noexcept {
    return -780.0 + 135.0 * std::sin(z / 1700.0 + japanese_coast_phase(seed, 0)) +
        42.0 * std::sin(z / 530.0 + japanese_coast_phase(seed, 16));
}
inline double japanese_coast_beach_width(std::uint64_t seed, double z) noexcept {
    return 70.0 + 14.0 * std::sin(z / 310.0 + japanese_coast_phase(seed, 32));
}
inline TerrainAuthoredSurfaceSample japanese_coast_sample(
    const TerrainConfig& config, double x, double z) noexcept {
    if (!std::isfinite(x) || !std::isfinite(z)) return {};
    const auto ease=[](double a,double b,double v) {
        const double t=std::clamp((v-a)/(b-a),0.0,1.0);
        return t*t*(3.0-2.0*t);
    };
    const double distance=x-japanese_coast_x(config.seed,z);
    const double width=japanese_coast_beach_width(config.seed,z);
    double h=0.0;
    // Match the dry beach gradient at the waterline. A slope discontinuity
    // makes a coarse seabed triangle cross the water several metres inland.
    if(distance<0.0) h=2.3*std::tanh(distance/width)-45.0*ease(80.0,1200.0,-distance);
    else {
        // Sand rises gently to a low foredune, then a level buildable plain.
        h=2.3*std::min(distance/width,1.0)+
            3.2*ease(width,width+110.0,distance)+
            1.4*std::sin(z/125.0+japanese_coast_phase(config.seed,8))*
                ease(width,width+45.0,distance)*(1.0-ease(220.0,450.0,distance));
        const double inland=ease(1900.0,6500.0,distance);
        const double ridges=.55+.25*std::sin(z/1900.0+x/2800.0)+
            .20*std::sin(z/710.0-x/1600.0+japanese_coast_phase(config.seed,24));
        h+=inland*(80.0+340.0*ridges*ridges);
    }
    const bool water=distance<=0.0;
    const auto cover=water?TerrainLandCover::Water:
        distance<width+16.0?TerrainLandCover::OpenLand:
        distance<500.0?TerrainLandCover::Forest:
        distance<1800.0?TerrainLandCover::Grassland:TerrainLandCover::Forest;
    return {true,water,water || distance<600.0?TerrainWaterKind::Ocean:TerrainWaterKind::None,
        h+config.water_level,config.water_level,
        distance<width?.22:.52,distance<1800.0?TerrainLandform::Terrace:TerrainLandform::Foothill,
        cover,distance};
}
} // namespace metroplex::terrain

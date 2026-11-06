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
// V20's broad, occasional tidal inlet is part of the same continuous ocean
// shoreline as the beach. It is salt water, not an independent river mesh.
inline double japanese_coast_x_for_config(const TerrainConfig& config, double z) noexcept {
    const double legacy=japanese_coast_x(config.seed,z);
    if (config.generator_version != terrain_generator_japanese_coast_v20_version) return legacy;
    constexpr double period=6200.0;
    const double centre=1800.0+280.0*std::sin(japanese_coast_phase(config.seed,40));
    const double along=z-centre-period*std::floor((z-centre)/period+.5);
    const double inlet=230.0*std::exp(-(along*along)/(150.0*150.0));
    return legacy+9.0*std::sin(z/185.0+japanese_coast_phase(config.seed,12))+inlet;
}
// These terms depend only on the sample row. Page generation can reuse
// them for every x while retaining the exact same recipe calculations.
struct JapaneseCoastRow {
    double z = 0.0;
    double coast_x = 0.0;
    double beach_width = 0.0;
};
inline JapaneseCoastRow japanese_coast_row(const TerrainConfig& config, double z) noexcept {
    if (!std::isfinite(z)) return {z, 0.0, 0.0};
    return {z, japanese_coast_x_for_config(config,z),
        japanese_coast_beach_width(config.seed,z)};
}
inline TerrainAuthoredSurfaceSample japanese_coast_sample_on_row(
    const TerrainConfig& config, double x, const JapaneseCoastRow& row) noexcept {
    const double z = row.z;
    if (!std::isfinite(x) || !std::isfinite(z)) return {};
    const auto ease=[](double a,double b,double v) {
        const double t=std::clamp((v-a)/(b-a),0.0,1.0);
        return t*t*(3.0-2.0*t);
    };
    const double distance=x-row.coast_x;
    const double width=row.beach_width;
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
    auto cover=water?TerrainLandCover::Water:
        distance<width+16.0?TerrainLandCover::OpenLand:
        distance<500.0?TerrainLandCover::Forest:
        distance<1800.0?TerrainLandCover::Grassland:TerrainLandCover::Forest;
    if (config.generator_version == terrain_generator_japanese_coast_v20_version && !water) {
        // Rounded foredune hummocks, with the wet shoreline and starting area
        // kept smooth. Several scales prevent a uniform wall along the beach.
        const double dune_envelope=ease(width*.45,width+30.0,distance)*
            (1.0-ease(220.0,390.0,distance));
        const double dunes=.50+.26*std::sin(z/68.0+x/87.0+japanese_coast_phase(config.seed,16))+
            .24*std::sin(z/137.0-x/56.0+japanese_coast_phase(config.seed,32));
        h+=3.8*dune_envelope*dunes*dunes;
        // Leave a generous level area around the player start, then introduce
        // quiet rolling farmland and wooded islands before the distant hills.
        const double start_protection=ease(260.0,650.0,std::hypot(x,z));
        const double lowland=ease(580.0,900.0,distance)*
            (1.0-ease(1600.0,2300.0,distance))*start_protection;
        h+=lowland*(3.2*std::sin(x/360.0+z/510.0)+
            1.8*std::sin(z/210.0-x/480.0+japanese_coast_phase(config.seed,24)));
        const double edge=width+35.0+20.0*std::sin(z/120.0+japanese_coast_phase(config.seed,8))+
            11.0*std::sin(z/47.0+japanese_coast_phase(config.seed,24));
        const double back=480.0+95.0*std::sin(z/265.0+japanese_coast_phase(config.seed,32));
        const double islands=std::sin(x/280.0+z/480.0+japanese_coast_phase(config.seed,16))+
            .55*std::sin(z/180.0-x/220.0+japanese_coast_phase(config.seed,40))+
            .25*std::sin(x/95.0+z/135.0+japanese_coast_phase(config.seed,8));
        cover=distance<edge ? TerrainLandCover::OpenLand :
            distance<back ? TerrainLandCover::Forest :
            distance<1800.0 ? (islands>.90 ? TerrainLandCover::Forest : TerrainLandCover::Grassland) :
            TerrainLandCover::Forest;
    }
    return {true,water,water || distance<600.0?TerrainWaterKind::Ocean:TerrainWaterKind::None,
        h+config.water_level,config.water_level,
        distance<width?.22:.52,distance<1800.0?TerrainLandform::Terrace:TerrainLandform::Foothill,
        cover,distance};
}
inline TerrainAuthoredSurfaceSample japanese_coast_sample(
    const TerrainConfig& config, double x, double z) noexcept {
    if (!std::isfinite(x) || !std::isfinite(z)) return {};
    return japanese_coast_sample_on_row(config,x,japanese_coast_row(config,z));
}
} // namespace metroplex::terrain

#pragma once
#include "engine/terrain/terrain_heightfield.h"
#include <array>
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstdint>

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
// World-anchored value noise for the inland woodland mosaic. Summed sines
// tiled the plain with identical round groves and ring-shaped clearings.
inline double japanese_coast_lattice(std::uint64_t seed, std::int64_t x, std::int64_t z) noexcept {
    std::uint64_t h = seed ^ (static_cast<std::uint64_t>(x) * 0x9E3779B97F4A7C15ULL) ^
        (static_cast<std::uint64_t>(z) * 0xC2B2AE3D27D4EB4FULL);
    h ^= h >> 30U; h *= 0xBF58476D1CE4E5B9ULL;
    h ^= h >> 27U; h *= 0x94D049BB133111EBULL; h ^= h >> 31U;
    return static_cast<double>(h >> 11U) * (1.0 / 9007199254740992.0);
}
inline double japanese_coast_value_noise(std::uint64_t seed, double x, double z, double scale) noexcept {
    const double gx = x / scale, gz = z / scale;
    const double fx = std::floor(gx), fz = std::floor(gz);
    const auto ix = static_cast<std::int64_t>(fx), iz = static_cast<std::int64_t>(fz);
    double tx = gx - fx, tz = gz - fz;
    tx = tx * tx * (3.0 - 2.0 * tx); tz = tz * tz * (3.0 - 2.0 * tz);
    const double a = japanese_coast_lattice(seed, ix, iz), b = japanese_coast_lattice(seed, ix + 1, iz);
    const double c = japanese_coast_lattice(seed, ix, iz + 1), d = japanese_coast_lattice(seed, ix + 1, iz + 1);
    return (a + (b - a) * tx) * (1.0 - tz) + (c + (d - c) * tx) * tz;
}
// 0..1 woodland suitability: domain-warped fBm, so groves have lobed,
// elongated outlines of many sizes, plus a few small copses and hedges.
inline double japanese_coast_woodland_field(std::uint64_t seed, double x, double z) noexcept {
    const double wx = x + (japanese_coast_value_noise(seed ^ 0x57415250580000ULL, x, z, 480.0) - .5) * 380.0;
    const double wz = z + (japanese_coast_value_noise(seed ^ 0x575241505A0000ULL, x, z, 480.0) - .5) * 380.0;
    return japanese_coast_value_noise(seed ^ 0x57444C4E440001ULL, wx, wz, 340.0) * .50 +
        japanese_coast_value_noise(seed ^ 0x57444C4E440002ULL, wx, wz, 150.0) * .30 +
        japanese_coast_value_noise(seed ^ 0x57444C4E440003ULL, wx, wz, 60.0) * .20;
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
// Settlement layer of the coast map: villages on the coastal plain, each
// with the paddy farmland that sustains it. The layer is authored for every
// world and kept only when the new-world map content includes settlements.
struct FarmlandArea {
    std::array<std::array<double, 2>, 8> vertices{};
    std::uint32_t vertex_count = 0;
    double minimum_x = 0, minimum_z = 0, maximum_x = 0, maximum_z = 0;
    // Field grid frame: the first edge's direction, anchored at its vertex.
    double origin_x = 0, origin_z = 0, angle = 0;
    std::uint32_t salt = 0;
    [[nodiscard]] bool contains(double x, double z) const noexcept {
        if (x < minimum_x || x > maximum_x || z < minimum_z || z > maximum_z) return false;
        bool inside = false;
        for (std::uint32_t i = 0, j = vertex_count - 1U; i < vertex_count; j = i++) {
            const auto& a = vertices[i];
            const auto& b = vertices[j];
            if ((a[1] > z) != (b[1] > z) &&
                x < (b[0] - a[0]) * (z - a[1]) / (b[1] - a[1]) + a[0]) inside = !inside;
        }
        return inside;
    }
};
inline std::vector<FarmlandArea> japanese_coast_generate_farmland(const TerrainConfig& config) {
    std::vector<FarmlandArea> areas;
    if (config.generator_version != terrain_generator_japanese_coast_v20_version ||
        config.map_content != TerrainMapContent::Settlements) return areas;
    const auto draw = [&](std::int64_t site, std::uint64_t salt) {
        return japanese_coast_lattice(config.seed ^ 0x534554544C454D45ULL ^ salt, site, 17);
    };
    for (std::int64_t site = -3; site <= 3; ++site) {
        // Villages sit on the farm plain between the pine belt and the hills.
        double z = static_cast<double>(site) * 1650.0 + (draw(site, 1U) - .5) * 520.0;
        double x = japanese_coast_x_for_config(config, z) + 820.0 + (draw(site, 2U) - .5) * 300.0;
        // Keep the player's starting ground open; the village is its neighbour.
        if (std::hypot(x, z) < 650.0) z += z < 0.0 ? -520.0 : 520.0;
        const double heading = (draw(site, 3U) - .5) * .70;
        const double c = std::cos(heading), s = std::sin(heading);
        // Farmland on both sides of the village street, never across it.
        for (int side = -1; side <= 1; side += 2) {
            const double width = 340.0 + draw(site, 10U + side) * 220.0;   // across the street
            const double length = 460.0 + draw(site, 20U + side) * 300.0;  // along the street
            const double gap = 70.0;
            const double u0 = side < 0 ? -gap - width : gap, u1 = side < 0 ? -gap : gap + width;
            const double v0 = -length * .5, v1 = length * .5;
            // A rectangle with jittered corners and one or two cut corners:
            // fields follow old property lines, not a perfect box.
            std::array<std::array<double, 2>, 8> local{};
            std::uint32_t n = 0;
            const auto jitter = [&](std::uint64_t k) { return (draw(site, 40U + k + 16U * (side + 1)) - .5) * 60.0; };
            const bool cut_a = draw(site, 30U + side) > .35, cut_b = draw(site, 32U + side) > .55;
            const double cut = 70.0 + draw(site, 34U + side) * 90.0;
            local[n++] = {u0 + jitter(0), v0 + jitter(1)};
            if (cut_a) { local[n++] = {u1 - cut, v0 + jitter(2)}; local[n++] = {u1 + jitter(3), v0 + cut}; }
            else local[n++] = {u1 + jitter(2), v0 + jitter(3)};
            if (cut_b) { local[n++] = {u1 + jitter(4), v1 - cut}; local[n++] = {u1 - cut, v1 + jitter(5)}; }
            else local[n++] = {u1 + jitter(4), v1 + jitter(5)};
            local[n++] = {u0 + jitter(6), v1 + jitter(7)};
            FarmlandArea area;
            area.vertex_count = n;
            area.minimum_x = area.minimum_z = 1.0e300;
            area.maximum_x = area.maximum_z = -1.0e300;
            for (std::uint32_t i = 0; i < n; ++i) {
                // u runs along the coast-normal (east), v along the coast.
                const double wx = x + local[i][0] * c - local[i][1] * s;
                const double wz = z + local[i][0] * s + local[i][1] * c;
                area.vertices[i] = {wx, wz};
                area.minimum_x = std::min(area.minimum_x, wx); area.maximum_x = std::max(area.maximum_x, wx);
                area.minimum_z = std::min(area.minimum_z, wz); area.maximum_z = std::max(area.maximum_z, wz);
            }
            area.origin_x = area.vertices[0][0];
            area.origin_z = area.vertices[0][1];
            // Fields run along the street (v), 30 m wide across it.
            area.angle = heading;
            area.salt = static_cast<std::uint32_t>(draw(site, 60U + side) * 4294967295.0);
            areas.push_back(area);
        }
    }
    return areas;
}
// Per-thread cache: land cover is sampled millions of times during paging.
inline const std::vector<FarmlandArea>& japanese_coast_farmland(const TerrainConfig& config) {
    struct Cache { std::uint64_t seed = 0; std::uint32_t version = 0; TerrainMapContent content{}; bool valid = false; std::vector<FarmlandArea> areas; };
    thread_local Cache cache;
    if (!cache.valid || cache.seed != config.seed || cache.version != config.generator_version ||
        cache.content != config.map_content) {
        cache.areas = japanese_coast_generate_farmland(config);
        cache.seed = config.seed; cache.version = config.generator_version;
        cache.content = config.map_content; cache.valid = true;
    }
    return cache.areas;
}
inline bool japanese_coast_farmland_contains(const TerrainConfig& config, double x, double z) {
    for (const auto& area : japanese_coast_farmland(config)) if (area.contains(x, z)) return true;
    return false;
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
        // Farmland between the pine belt and the hills is a mosaic: woods
        // thicken toward both wooded margins, the start area stays mostly
        // open, and every grove has a sparse rim of scattered trees.
        const double woods=japanese_coast_woodland_field(config.seed,x,z);
        const double inland_edge=1800.0+(japanese_coast_value_noise(config.seed^0x494E4C414E44ULL,x,z,700.0)-.5)*700.0;
        const double bias=.14*(1.0-ease(back,back+260.0,distance))+
            .34*ease(inland_edge-900.0,inland_edge+500.0,distance)-
            .10*(1.0-ease(300.0,800.0,std::hypot(x,z)));
        const double suitability=woods+bias;
        cover=distance<edge ? TerrainLandCover::OpenLand :
            distance<back ? TerrainLandCover::Forest :
            distance>2900.0 ? TerrainLandCover::Forest :
            suitability>.645 ? TerrainLandCover::Forest :
            suitability>.60 ? TerrainLandCover::SparseForest :
            TerrainLandCover::Grassland;
        // Settlement farmland is cleared, open ground whatever grew before.
        if(distance>=edge && japanese_coast_farmland_contains(config,x,z)) cover=TerrainLandCover::Grassland;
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

#pragma once
#include "engine/terrain/terrain_heightfield.h"
#include <array>
#include <cstdint>
#include <cmath>
#include <algorithm>

namespace metroplex::graphics {
// Shared, stable species IDs are stored with each world tree. Colours are
// summer base foliage; the renderer's seasonal lighting can tint them later.
struct ForestSpecies {
    const char* name;
    unsigned architecture;
    float height, width, taper;
    std::array<float,4> lower, upper;
    float wet, upland;
};
inline constexpr std::array<ForestSpecies,20> forest_species{{
    {"Japanese black pine",0,1.00f,1.00f,0.00f,{.065f,.19f,.07f,1},{.10f,.28f,.10f,1},.5f,.8f},
    {"Japanese cedar",1,1.00f,.90f,.75f,{.055f,.19f,.09f,1},{.10f,.28f,.14f,1},.8f,.7f},
    {"Japanese maple",2,.80f,1.00f,.00f,{.12f,.24f,.07f,1},{.20f,.34f,.10f,1},.7f,.5f},
    {"Wild cherry",3,.87f,.95f,.00f,{.17f,.25f,.10f,1},{.30f,.37f,.17f,1},.7f,.5f},
    {"Japanese fir",1,1.00f,.93f,.90f,{.045f,.17f,.08f,1},{.075f,.25f,.12f,1},.6f,1.0f},
    {"Japanese cypress",1,.97f,.82f,.70f,{.07f,.22f,.10f,1},{.13f,.31f,.15f,1},.7f,.8f},
    {"Japanese larch",1,.97f,.88f,.65f,{.14f,.25f,.08f,1},{.22f,.34f,.12f,1},.4f,1.0f},
    {"Red pine",0,.95f,.88f,.12f,{.07f,.20f,.07f,1},{.11f,.29f,.10f,1},.3f,.9f},
    {"Japanese beech",3,1.00f,1.00f,.00f,{.10f,.25f,.07f,1},{.17f,.35f,.11f,1},.7f,.7f},
    {"Mizunara oak",3,.96f,1.00f,.00f,{.08f,.23f,.06f,1},{.14f,.32f,.09f,1},.6f,.8f},
    {"Konara oak",3,.89f,.96f,.00f,{.11f,.24f,.06f,1},{.17f,.32f,.09f,1},.4f,.7f},
    {"Japanese zelkova",3,1.00f,.90f,.00f,{.09f,.25f,.08f,1},{.15f,.34f,.12f,1},.8f,.4f},
    {"Camphor",3,.96f,1.00f,.00f,{.055f,.22f,.09f,1},{.09f,.31f,.13f,1},.7f,.4f},
    {"Japanese chestnut",3,.88f,.98f,.00f,{.10f,.23f,.06f,1},{.16f,.31f,.09f,1},.5f,.7f},
    {"Japanese hornbeam",2,.86f,.88f,.00f,{.10f,.25f,.07f,1},{.16f,.34f,.10f,1},.6f,.6f},
    {"Japanese birch",3,.94f,.75f,.00f,{.14f,.27f,.09f,1},{.23f,.37f,.14f,1},.6f,.9f},
    {"Alder",3,.88f,.82f,.00f,{.08f,.25f,.10f,1},{.14f,.34f,.14f,1},1.0f,.2f},
    {"Willow",2,.77f,1.00f,.00f,{.13f,.25f,.10f,1},{.21f,.35f,.15f,1},1.0f,.1f},
    {"Mountain maple",2,.72f,.88f,.00f,{.12f,.23f,.06f,1},{.21f,.33f,.09f,1},.7f,.8f},
    {"Flowering cherry",3,.78f,.90f,.00f,{.19f,.25f,.10f,1},{.34f,.36f,.17f,1},.7f,.4f}
}};
inline constexpr std::uint32_t terrain_vegetation_species_shift=10U;
inline constexpr std::uint32_t terrain_vegetation_species_mask=31U<<terrain_vegetation_species_shift;

inline bool forest_woodland_cover(terrain::TerrainLandCover cover) noexcept {
    return cover == terrain::TerrainLandCover::Forest ||
        cover == terrain::TerrainLandCover::SparseForest ||
        cover == terrain::TerrainLandCover::RiparianForest;
}

// Mixed ages retain a closed upper canopy while adding real rooted saplings.
// The draw belongs to a world tree, never to its current camera or LOD.
inline double forest_age_scale(double draw) noexcept {
    draw=std::clamp(draw,0.0,1.0);
    if(draw<.15) return .30 + draw/.15*.30;
    if(draw<.32) return .60 + (draw-.15)/.17*.35;
    return .95 + (draw-.32)/.68*.39;
}

// Coverage is evaluated before placement exclusions, and is independent of
// camera and LOD. Sparse woodland contains dense patches and open clearings.
inline double forest_site_density(terrain::TerrainLandCover cover, double moisture,
    double patch, terrain::TerrainLandform landform) noexcept {
    const auto smooth=[](double value) {
        const double t=std::clamp(value,0.0,1.0);
        return t*t*(3.0-2.0*t);
    };
    // Forest interiors should contain overlapping crowns. SparseForest is a
    // mosaic of locally dense groves and open gaps rather than an even dusting
    // of isolated trees; the same world-space patch drives every LOD.
    const double wetness = smooth((moisture - 0.16) / 0.64);
    const double grove = smooth((patch + (wetness - 0.5) * 0.10 - 0.37) / 0.22);
    const double upland = landform == terrain::TerrainLandform::Ridge ? 0.90 :
        landform == terrain::TerrainLandform::Mountain ? 0.94 :
        landform == terrain::TerrainLandform::TerraceScarp ? 0.95 : 1.0;
    double near_density = 0.0;
    switch (cover) {
    case terrain::TerrainLandCover::Water: return 0.0;
    case terrain::TerrainLandCover::Wetland: near_density = 0.025 + moisture * 0.035; break;
    case terrain::TerrainLandCover::OpenLand: near_density = 0.002; break;
    case terrain::TerrainLandCover::Grassland: near_density = 0.008; break;
    case terrain::TerrainLandCover::RiparianForest:
        near_density = (0.82 + 0.14 * grove) * upland; break;
    case terrain::TerrainLandCover::Forest:
        near_density = (0.88 + 0.10 * grove) * (0.94 + 0.06 * wetness) * upland; break;
    case terrain::TerrainLandCover::SparseForest:
        near_density = (0.08 + 0.88 * grove) * upland; break;
    case terrain::TerrainLandCover::Rock: near_density = 0.001; break;
    }
    if (cover != terrain::TerrainLandCover::Forest &&
        cover != terrain::TerrainLandCover::SparseForest &&
        cover != terrain::TerrainLandCover::RiparianForest)
        near_density *= 0.75 + patch * 0.50;
    return std::clamp(near_density, 0.0, 0.98);
}

// Weighted lottery responds continuously to moisture and topography while
// retaining rare associates in mixed stands. Inputs are stable world samples.
inline unsigned forest_species_for_site(double lottery, double moisture,
    terrain::TerrainLandform landform, terrain::TerrainLandCover cover) noexcept {
    moisture=std::clamp(moisture,0.0,1.0);
    const double upland=(landform==terrain::TerrainLandform::Mountain ||
        landform==terrain::TerrainLandform::Ridge) ? 1.0 : .25;
    const bool riparian=cover==terrain::TerrainLandCover::RiparianForest ||
        cover==terrain::TerrainLandCover::Wetland;
    std::array<double,20> weights{};
    double sum=0;
    for(unsigned i=0;i<weights.size();++i) {
        const auto& s=forest_species[i];
        weights[i]=.12 + (1.0-std::abs(moisture-s.wet))*.55 +
            (1.0-std::abs(upland-s.upland))*.35;
        if(riparian) weights[i]*=(i==16 || i==17) ? 3.0 : (i==1 || i==11 ? 1.5 : .55);
        if(upland>.5 && (i==4 || i==6 || i==8 || i==15)) weights[i]*=1.8;
        sum+=weights[i];
    }
    double target=std::clamp(lottery,0.0,1.0)*sum;
    for(unsigned i=0;i<weights.size();++i) {
        target-=weights[i];
        if(target<=0) return i;
    }
    return static_cast<unsigned>(weights.size()-1);
}
// A stand shares dominant species over a smooth world field; secondary and
// individual selections preserve mixed woodland and never depend on camera.
inline unsigned forest_species_for_stand(double member, double primary,
    double secondary, double individual, double moisture,
    terrain::TerrainLandform landform, terrain::TerrainLandCover cover) noexcept {
    const double lottery = member < .67 ? primary : member < .85 ? secondary : individual;
    return forest_species_for_site(lottery, moisture, landform, cover);
}

// Dry lake banks provide a real signed shore distance. Other generators may
// use river_bank_distance for unrelated purposes, so do not infer a lake bank
// from that field alone. This only reduces existing tree acceptance.
inline double forest_lake_shore_factor(terrain::TerrainWaterKind kind,
    double distance) noexcept {
    if (kind != terrain::TerrainWaterKind::Lake || !std::isfinite(distance)) return 1.0;
    const double t=std::clamp((distance-8.0)/48.0,0.0,1.0);
    return t*t*(3.0-2.0*t);
}
} // namespace metroplex::graphics

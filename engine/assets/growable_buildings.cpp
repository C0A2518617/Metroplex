#include "engine/assets/reference_batch/registry_impl.h"
#include "engine/assets/growable_buildings.h"
#include "engine/assets/procgen/procgen_contract.h"
#include "engine/core/log.h"
#include "engine/assets/first4_pass1/photo_house_0.h"
#include "engine/assets/first4_pass1/industrial_small.h"
#include "engine/assets/first4_pass1/grocery_market_finish.h"
#include "engine/assets/first4_baseline/photo_house_0.h"
#include "engine/assets/first4_baseline/industrial_small.h"
#include "engine/assets/first4_baseline/grocery_market_finish.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include "engine/assets/urban_building_details.h"
#include "engine/assets/product_building_details.h"
#include "engine/assets/japan_commercial_buildings.h"
#include "engine/assets/kansa_building_rebuild.h"
#include "engine/assets/urban_block_buildings.h"
#include "engine/assets/urban_architectural_expression.h"
#include "engine/assets/business_identity.h"
#include "engine/assets/metropolitan_buildings.h"
#include "engine/assets/japan_large_facilities.h"
#include "engine/assets/daily_shops.h"
#include "engine/assets/low_commercial_refinement.h"
#include "engine/assets/medium_commercial.h"
#include "engine/assets/high_commercial.h"
#include "engine/assets/greengrocer.h"
#include "engine/assets/grocery_rebuild.h"
#include "engine/assets/grocery_operations.h"
#include "engine/assets/grocery_wear.h"
#include "engine/assets/grocery_merchandising.h"
#include "engine/assets/grocery_market_finish.h"
#include "engine/assets/retro_cafe.h"
#include "engine/assets/cafe_refinement.h"
#include "engine/assets/japanese_home_life.h"
#include "engine/assets/two_tone_house_refinement.h"
#include "engine/assets/piloti_house.h"
#include "engine/assets/older_neighborhood.h"
#include "engine/assets/photo_detached_houses.h"
#include "engine/assets/photo_house_0.h"
#include "engine/assets/photo_house_2.h"
#include "engine/assets/photo_house_36.h"
#include "engine/assets/photo_house_3.h"
#include "engine/assets/photo_house_4.h"
#include "engine/assets/residential_rebuilds.h"
#include "engine/assets/industrial_rebuilds.h"
#include "engine/assets/low_office_rebuilds.h"
#include "engine/assets/medium_office_rebuilds.h"
#include "engine/assets/high_office_rebuilds.h"

namespace metroplex::assets {
namespace {

struct SeedDefinition {
    const char* name;
    GrowableBuildingUse use;
    GrowableBuildingDensity density;
    std::uint8_t level;
    float width;
    float depth;
    float height;
    const char* facade;
    const char* roof;
    std::array<float, 4> tint;
    std::uint8_t detail;
};

constexpr std::array<SeedDefinition, 58> definitions{{
    {"Maple Detached", GrowableBuildingUse::Residential, GrowableBuildingDensity::Low, 1, 4.0F, 6.0F, 5.0F, "wall_mortar_light_01", "tile-roof", {0.92F,0.82F,0.70F,1}, 0},
    {"Cedar Cottage", GrowableBuildingUse::Residential, GrowableBuildingDensity::Low, 1, 4.5F, 6.5F, 5.5F, "wall_siding_lap_white_01", "roof_metal_faded_corrugated_01", {0.82F,0.88F,0.80F,1}, 1},
    {"Canal Row House", GrowableBuildingUse::Residential, GrowableBuildingDensity::Low, 1, 5.0F, 7.0F, 6.0F, "wall_siding_masonry_white_01", "tile-roof", {0.84F,0.72F,0.62F,1}, 2},
    {"Sakura Walkup", GrowableBuildingUse::Residential, GrowableBuildingDensity::Medium, 2, 6.0F, 8.0F, 13.0F, "window01_light", "concrete001", {0.90F,0.82F,0.78F,1}, 1},
    {"Riverside Flats", GrowableBuildingUse::Residential, GrowableBuildingDensity::Medium, 2, 6.5F, 8.5F, 15.0F, "window02_light", "concrete001", {0.75F,0.82F,0.88F,1}, 2},
    {"Garden Court", GrowableBuildingUse::Residential, GrowableBuildingDensity::Medium, 2, 7.0F, 8.5F, 17.0F, "window03_light", "marble-wonder", {0.86F,0.86F,0.78F,1}, 3},
    {"Metro Residence", GrowableBuildingUse::Residential, GrowableBuildingDensity::High, 3, 13.0F, 10.0F, 30.0F, "window02_dark", "concrete001", {0.72F,0.78F,0.86F,1}, 2},
    {"Skyline Apartments", GrowableBuildingUse::Residential, GrowableBuildingDensity::High, 3, 15.5F, 10.0F, 38.0F, "window04_dark", "granite_brown", {0.68F,0.72F,0.80F,1}, 3},

    {"Corner Grocery", GrowableBuildingUse::Commercial, GrowableBuildingDensity::Low, 1, 4.5F, 6.0F, 4.5F, "window01_light", "totan", {0.88F,0.72F,0.50F,1}, 1},
    {"Neighborhood Cafe", GrowableBuildingUse::Commercial, GrowableBuildingDensity::Low, 1, 5.0F, 6.5F, 5.0F, "window03_light", "totan", {0.76F,0.66F,0.54F,1}, 2},
    {"Market Arcade", GrowableBuildingUse::Commercial, GrowableBuildingDensity::Low, 1, 5.5F, 7.0F, 6.0F, "window04_light", "concrete001", {0.80F,0.78F,0.68F,1}, 3},
    {"Central Shops", GrowableBuildingUse::Commercial, GrowableBuildingDensity::Medium, 2, 6.5F, 8.0F, 13.0F, "window01_dark", "concrete001", {0.72F,0.76F,0.78F,1}, 2},
    {"Station Mall", GrowableBuildingUse::Commercial, GrowableBuildingDensity::Medium, 2, 7.0F, 8.5F, 16.0F, "window03_dark", "totan", {0.66F,0.72F,0.76F,1}, 3},
    {"Commerce Plaza", GrowableBuildingUse::Commercial, GrowableBuildingDensity::High, 3, 14.0F, 10.0F, 28.0F, "window01_dark", "concrete001", {0.60F,0.68F,0.76F,1}, 2},
    {"Grand Department", GrowableBuildingUse::Commercial, GrowableBuildingDensity::High, 3, 16.0F, 10.0F, 34.0F, "window04_dark", "marble-wonder", {0.74F,0.70F,0.66F,1}, 3},

    {"Repair Workshop", GrowableBuildingUse::Industrial, GrowableBuildingDensity::Low, 1, 8.0F, 12.0F, 4.5F, "totan_damaged", "totan", {0.62F,0.60F,0.54F,1}, 1},
    {"Light Fabrication", GrowableBuildingUse::Industrial, GrowableBuildingDensity::Low, 1, 9.0F, 13.5F, 5.0F, "totan", "totan", {0.58F,0.66F,0.62F,1}, 2},
    {"Local Warehouse", GrowableBuildingUse::Industrial, GrowableBuildingDensity::Low, 1, 10.0F, 15.0F, 5.5F, "wall_concrete_stained_01", "roof_metal_folded_factory_01", {0.68F,0.66F,0.60F,1}, 3},
    {"Assembly Works", GrowableBuildingUse::Industrial, GrowableBuildingDensity::Medium, 2, 9.5F, 13.5F, 9.0F, "totan", "totan", {0.56F,0.62F,0.66F,1}, 2},
    {"Freight Processing", GrowableBuildingUse::Industrial, GrowableBuildingDensity::Medium, 2, 11.0F, 15.5F, 11.0F, "wall_concrete_stained_01", "roof_metal_faded_corrugated_01", {0.62F,0.62F,0.58F,1}, 3},
    {"Metro Foundry", GrowableBuildingUse::Industrial, GrowableBuildingDensity::High, 3, 14.5F, 10.0F, 17.0F, "totan_damaged", "totan", {0.50F,0.54F,0.56F,1}, 2},
    {"Automated Plant", GrowableBuildingUse::Industrial, GrowableBuildingDensity::High, 3, 16.0F, 10.0F, 20.0F, "window01_dark", "totan", {0.54F,0.60F,0.64F,1}, 3},

    {"Startup Studio", GrowableBuildingUse::Office, GrowableBuildingDensity::Low, 1, 4.5F, 6.5F, 6.0F, "window02_light", "concrete001", {0.74F,0.80F,0.84F,1}, 1},
    {"Civic Accountants", GrowableBuildingUse::Office, GrowableBuildingDensity::Low, 1, 5.0F, 7.0F, 7.0F, "window03_light", "concrete001", {0.80F,0.78F,0.72F,1}, 2},
    {"Design House", GrowableBuildingUse::Office, GrowableBuildingDensity::Low, 1, 5.5F, 7.5F, 8.0F, "window04_light", "marble-wonder", {0.78F,0.82F,0.80F,1}, 3},
    {"Metro Business Center", GrowableBuildingUse::Office, GrowableBuildingDensity::Medium, 2, 6.0F, 8.0F, 16.0F, "window01_dark", "concrete001", {0.62F,0.70F,0.78F,1}, 1},
    {"Harbor Offices", GrowableBuildingUse::Office, GrowableBuildingDensity::Medium, 2, 6.5F, 8.5F, 19.0F, "window02_dark", "granite_brown", {0.66F,0.70F,0.72F,1}, 2},
    {"Crescent Tech", GrowableBuildingUse::Office, GrowableBuildingDensity::Medium, 2, 7.0F, 8.5F, 22.0F, "window04_dark", "concrete001", {0.58F,0.68F,0.76F,1}, 3},
    {"Metroplex Tower", GrowableBuildingUse::Office, GrowableBuildingDensity::High, 3, 30.0F, 26.0F, 84.0F, "window02_dark", "marble-wonder", {0.54F,0.64F,0.74F,1}, 2},
    {"Aurora Corporate", GrowableBuildingUse::Office, GrowableBuildingDensity::High, 3, 15.5F, 10.0F, 44.0F, "window04_dark", "granite_brown", {0.50F,0.60F,0.70F,1}, 3},

    // High-density districts need more than two silhouettes per use. These
    // Residential entries now use calm slabs; commercial/office retain
    // the stepped and paired-volume contracts.
    {"Terrace Residence", GrowableBuildingUse::Residential, GrowableBuildingDensity::High, 3, 13.0F, 11.0F, 27.0F, "window01_dark", "roof_waterproof_concrete_01", {0.72F,0.68F,0.62F,1}, 1},
    {"Twin Court", GrowableBuildingUse::Residential, GrowableBuildingDensity::High, 3, 15.0F, 11.0F, 35.0F, "window03_dark", "roof_waterproof_concrete_01", {0.68F,0.66F,0.62F,1}, 0},
    {"Railway Galleria", GrowableBuildingUse::Commercial, GrowableBuildingDensity::High, 3, 13.0F, 11.0F, 25.0F, "window02_dark", "roof_waterproof_concrete_01", {0.66F,0.62F,0.56F,1}, 1},
    {"Civic Market Tower", GrowableBuildingUse::Commercial, GrowableBuildingDensity::High, 3, 36.0F, 28.0F, 58.0F, "window03_dark", "roof_waterproof_concrete_01", {0.60F,0.66F,0.62F,1}, 0},
    {"Civic Step Offices", GrowableBuildingUse::Office, GrowableBuildingDensity::High, 3, 13.0F, 11.0F, 31.0F, "window01_dark", "roof_waterproof_concrete_01", {0.58F,0.66F,0.74F,1}, 1},
    {"Gateway Twin Offices", GrowableBuildingUse::Office, GrowableBuildingDensity::High, 3, 15.0F, 11.0F, 40.0F, "window03_dark", "roof_waterproof_concrete_01", {0.56F,0.64F,0.72F,1}, 0},

    // Additional low-rise combinations keep long residential frontages from
    // repeating the same three roof/annex contracts. Their narrow footprints
    // remain compatible with ordinary Japanese 5--7 m street lots.
    {"Machiya Shop House", GrowableBuildingUse::Residential, GrowableBuildingDensity::Low, 1, 4.6F, 7.8F, 7.0F, "wall_siding_masonry_white_01", "tile-roof", {0.78F,0.70F,0.62F,1}, 2},
    {"Compact Hipped House", GrowableBuildingUse::Residential, GrowableBuildingDensity::Low, 1, 5.4F, 6.8F, 5.8F, "wall_tile_beige_01", "roof_metal_faded_corrugated_01", {0.82F,0.78F,0.70F,1}, 0},
    {"Narrow Mono House", GrowableBuildingUse::Residential, GrowableBuildingDensity::Low, 1, 4.2F, 7.4F, 6.6F, "wall_siding_lap_white_01", "roof_metal_folded_factory_01", {0.76F,0.80F,0.78F,1}, 1},

    // Append new contracts so every existing built-in keeps its stable index,
    // UUID seed, palette choice, and deterministic massing grammar.
    {"Corner Passage", GrowableBuildingUse::Commercial, GrowableBuildingDensity::Medium, 2, 7.5F, 9.0F, 18.0F, "window02_dark", "roof_waterproof_concrete_01", {0.70F,0.74F,0.72F,1}, 1},

    // Three compact transition-zone buildings break the repeated medium-rise
    // slab silhouette around stations and CBD edges. They deliberately reuse
    // detail 0, which was previously absent from all medium-density families,
    // so existing asset IDs and authored grammars remain stable.
    {"Alley Court Flats", GrowableBuildingUse::Residential, GrowableBuildingDensity::Medium, 2, 6.2F, 8.2F, 14.5F, "window04_light", "roof_waterproof_concrete_01", {0.82F,0.76F,0.70F,1}, 0},
    {"Terrace Exchange", GrowableBuildingUse::Commercial, GrowableBuildingDensity::Medium, 2, 6.5F, 8.0F, 15.0F, "window03_dark", "roof_waterproof_concrete_01", {0.74F,0.70F,0.62F,1}, 0},
    {"Split Atrium Offices", GrowableBuildingUse::Office, GrowableBuildingDensity::Medium, 2, 6.2F, 8.0F, 17.0F, "window01_dark", "roof_waterproof_concrete_01", {0.64F,0.72F,0.78F,1}, 0},
    // Append only: existing published IDs and saved bindings remain stable.
    {"Roof Terrace House", GrowableBuildingUse::Residential, GrowableBuildingDensity::Low, 1, 5.4F, 7.0F, 5.4F, "wall_mortar_light_01", "roof_waterproof_concrete_01", {0.87F,0.86F,0.80F,1}, 0},
    {"Two Tone Townhouse", GrowableBuildingUse::Residential, GrowableBuildingDensity::Low, 1, 4.6F, 7.4F, 6.6F, "wall_siding_lap_white_01", "roof_metal_folded_factory_01", {0.89F,0.88F,0.83F,1}, 1},
    // Append-only IDs. Plain street walls counterbalance the existing stepped
    // landmarks: not every ordinary tenant building needs a sculpted crown.
    {"Ekimae Tenant Building", GrowableBuildingUse::Commercial, GrowableBuildingDensity::High, 3, 11.0F, 10.0F, 26.0F, "wall_microtile_warm_02", "roof_waterproof_concrete_01", {.78F,.77F,.71F,1}, 4},
    {"Shopping Street Block", GrowableBuildingUse::Commercial, GrowableBuildingDensity::High, 3, 16.0F, 10.0F, 20.0F, "wall_mortar_light_01", "roof_waterproof_concrete_01", {.81F,.77F,.68F,1}, 5},
    {"Station Side Offices", GrowableBuildingUse::Office, GrowableBuildingDensity::High, 3, 11.0F, 10.0F, 34.0F, "wall_mortar_light_01", "roof_waterproof_concrete_01", {.72F,.78F,.80F,1}, 4},
    {"Business Street Slab", GrowableBuildingUse::Office, GrowableBuildingDensity::High, 3, 16.0F, 10.0F, 24.0F, "wall_concrete_stained_01", "roof_waterproof_concrete_01", {.78F,.80F,.76F,1}, 5},
    // Ordinary centre-city street walls: human-scale masses, not miniature towers.
    {"Shotengai Terrace", GrowableBuildingUse::Commercial, GrowableBuildingDensity::Medium, 2, 7.2F, 8.5F, 11.5F, "wall_microtile_warm_02", "roof_waterproof_concrete_01", {.82F,.79F,.70F,1}, 4},
    {"Corner Clinic Shops", GrowableBuildingUse::Commercial, GrowableBuildingDensity::Medium, 2, 8.0F, 9.0F, 15.0F, "wall_mortar_light_01", "roof_waterproof_concrete_01", {.76F,.80F,.78F,1}, 5},
    {"Local Business House", GrowableBuildingUse::Office, GrowableBuildingDensity::Medium, 2, 6.8F, 8.5F, 13.0F, "wall_mortar_light_01", "roof_waterproof_concrete_01", {.80F,.80F,.75F,1}, 4},
    {"Rail Side Studio", GrowableBuildingUse::Office, GrowableBuildingDensity::Medium, 2, 8.0F, 9.0F, 17.5F, "wall_concrete_stained_01", "roof_waterproof_concrete_01", {.69F,.76F,.79F,1}, 5},
    // Broad street walls fit shallow lots without stretching a narrow tower.
    {"Civic Terrace Block", GrowableBuildingUse::Commercial, GrowableBuildingDensity::Medium, 2, 14.0F, 10.0F, 15.0F, "wall_microtile_warm_02", "roof_waterproof_concrete_01", {.76F,.66F,.52F,1}, 4},
    {"Canal Office Block", GrowableBuildingUse::Office, GrowableBuildingDensity::Medium, 2, 14.0F, 10.0F, 18.0F, "wall_mortar_light_01", "roof_waterproof_concrete_01", {.67F,.76F,.77F,1}, 4},
    {"Neighbourhood Court Block", GrowableBuildingUse::Residential, GrowableBuildingDensity::Medium, 2, 14.0F, 10.0F, 16.0F, "wall_mortar_light_01", "roof_waterproof_concrete_01", {.79F,.73F,.64F,1}, 4},
    {"Shopping Street Hall", GrowableBuildingUse::Commercial, GrowableBuildingDensity::Low, 1, 12.0F, 9.0F, 7.0F, "wall_microtile_warm_02", "roof_waterproof_concrete_01", {.74F,.65F,.53F,1}, 2},
    {"Neighbourhood Clinic", GrowableBuildingUse::Office, GrowableBuildingDensity::Low, 1, 12.0F, 9.0F, 7.8F, "wall_mortar_light_01", "roof_waterproof_concrete_01", {.78F,.81F,.78F,1}, 1},
}};

// Six narrow-lot Japanese homes retain their catalog IDs and selection sizes.
// Roof shells use the existing document OBJ path; fittings remain array-backed
// Asset Builder primitives. No second copy of the published kawara house.
AssetDocument make_low_residential_document(const SeedDefinition& d, std::size_t index) {
    const bool roof_terrace = index == 43U;
    const bool two_tone = index == 44U;
    const std::size_t style = roof_terrace ? 4U : two_tone ? 5U :
        index < 3U ? index : index - 33U;
    constexpr std::array<const char*, 6> roofs{
        "maple", "cedar", "canal", "machiya", "compact", "narrow"};
    constexpr std::array<float, 6> eaves{3.10F, 3.50F, 4.90F, 5.30F, 4.65F, 5.30F};
    constexpr std::array<float, 6> rises{1.55F, 1.40F, 0.95F, 1.25F, 1.05F, 0.95F};
    const float w = d.width - 0.70F, depth = d.depth - 1.20F;
    const float back = -0.25F - depth * 0.5F, front = -0.25F + depth * 0.5F;
    const float eave = eaves.at(style);
    const bool two_storey = style >= 2U;
    const bool row = style == 2U, machiya = style == 3U;
    AssetDocument doc;
    doc.id = make_test_asset_uuid(0x47524F5741424C45ULL + index);
    doc.name = d.name;
    doc.provenance = "Metroplex Japanese narrow-lot homes v1; original project-authored geometry";
    doc.asset_type = AssetBuilderType::Building;
    doc.growable = {true, d.use, d.density, d.level, d.width, d.depth,
        d.width, 0.75F, 1.25F, "japan"};
    doc.mesh_path = std::string("models/houses/") + roofs[style] + "_roof.obj";
    // Imported OBJ coordinates are metre-authored, not scaled by its proxy
    // object's dimensions. The wider two-tone house needs its matching shell.
    if(two_tone) doc.mesh_path="models/houses/two_tone_roof.obj";
    doc.materials = {
        {"Roof", style == 1U || style == 5U ? "roof_metal_folded_factory_01" : "kawara",
            .08F,.72F,0.0F,{.60F,.62F,.64F,1},1.0F},
        {"Facade", style == 3U ? "wall_mortar_light_01" : d.facade,
            .02F,.88F,0.0F,d.tint,1.3F},
        {"Foundation", "wall_concrete_stained_01",.02F,.94F,0.0F,{.75F,.74F,.70F,1},1.3F},
        {"Timber", "wooddeck_used",.04F,.80F,0.0F,{.58F,.40F,.25F,1},.7F},
        {"Sash", "",.28F,.46F,0.0F,{.68F,.65F,.57F,1},1.0F},
        {"Glass", "window01_dark",.18F,.35F,1.0F,{.66F,.76F,.83F,1},1.15F},
        {"Metal", "",.18F,.62F,0.0F,{.33F,.36F,.37F,1},1.0F},
        {"Gravel", "ground_gravel_mixed_01",.01F,.96F,0.0F,{.73F,.70F,.63F,1},1.0F},
    };
    if (style == 1U) doc.materials[0].base_color = {.48F,.38F,.30F,1};
    if (style == 3U) doc.materials[4].base_color = {.35F,.25F,.16F,1};
    if (style == 4U) doc.materials[0].base_color = {.47F,.53F,.57F,1};
    if (style == 5U) doc.materials[0].base_color = {.65F,.67F,.65F,1};
    const auto box = [&](std::string name, std::array<float,3> p,
        std::array<float,3> size, std::uint16_t mat,
        std::array<std::uint32_t,3> count = {1U,1U,1U},
        std::array<float,3> spacing = {0,0,0}) {
        AssetObject o;
        o.id = static_cast<std::uint32_t>(doc.objects.size() + 1U);
        o.name = std::move(name); o.position = p; o.dimensions = size;
        o.face_materials.fill(mat); o.array_count = count; o.array_spacing = spacing;
        doc.objects.push_back(std::move(o));
    };
    box("Site gravel", {0,.04F,0}, {d.width-.04F,.08F,d.depth-.04F},7);
    box("House foundation", {0,.12F,-.25F}, {w+.08F,.16F,depth+.08F},2);
    // Keep the opaque room core behind the recessed glass. The outer wall
    // shell is emitted around the actual openings below, not across them.
    box("House", {0,(eave+.18F)*.5F,-.25F}, {w-.40F,eave-.18F,depth-.40F},1);
    box(style == 1U || style == 4U ? "Hip roof closed shell" :
        style == 5U ? "Mono-pitch roof closed shell" : "Gable roof closed shell",
        {0,eave+rises[style]*.5F,-.25F}, {w+.36F,rises[style],depth+.36F},0);
    doc.objects.back().kind = AssetObjectKind::ImportedMesh;
    if (style == 0U || style == 2U || style == 3U) {
        // Recess the prism below the OBJ slopes; coincident side faces flicker.
        box("Gable roof wall infill",{0,eave+rises[style]/3.0F-.06F,-.25F},
            {(w+.36F)*1.15470054F,depth,rises[style]*4.0F/3.0F},0);
        auto& infill = doc.objects.back();
        infill.kind = AssetObjectKind::Cylinder;
        infill.segments = 3U;
        infill.rotation_degrees[0] = -90.0F;
        infill.face_materials[4] = 1U;
        infill.face_materials[5] = 1U;
    }
    box("Residential roof ridge or high-edge cap",
        {style == 5U ? w*.5F+.16F : 0.0F,eave+rises[style]+.015F,-.25F},
        {.09F,.06F,style == 1U || style == 4U ? depth-w : depth+.36F},0);
    if(style==5U) {
        // Same six instantiated trim boxes as the other roofs. A mono-pitch
        // roof cannot share an equal-height pair of fascia/soffit arrays.
        const float slope=rises[style]/(w+.36F);
        for(float side:{-1.F,1.F}) {
            const float fx=side*(w*.5F+.10F),sx=side*(w*.5F+.065F);
            box("Residential eave fascia",{fx,eave+slope*(fx+w*.5F+.18F)-.055F,-.25F},
                {.10F,.16F,depth+.36F},6);
            box("Residential eave soffit",{sx,eave+slope*(sx+w*.5F+.18F)-.11F,-.25F},
                {.22F,.055F,depth+.30F},1);
            doc.objects.back().rotation_degrees[2]=std::atan(slope)*57.2957795F;
        }
        box("Residential end fascia",{0,eave+rises[style]*.5F-.055F,back-.13F},
            {(w+.30F)*std::sqrt(1+slope*slope),.16F,.10F},6,{1,1,2},{0,0,depth+.26F});
        doc.objects.back().rotation_degrees[2]=std::atan(slope)*57.2957795F;
    } else {
        box("Residential eave fascia", {-w*.5F-.10F,eave-.055F,-.25F},
            {.10F,.16F,depth+.36F},6,{2,1,1},{w+.20F,0,0});
        box("Residential end fascia",{0,eave-.055F,back-.13F},
            {w+.30F,.16F,.10F},6,{1,1,2},{0,0,depth+.26F});
        box("Residential eave soffit",{-w*.5F-.065F,eave-.11F,-.25F},
            {.22F,.055F,depth+.30F},1,{2,1,1},{w+.13F,0,0});
    }
    // Explicit roof geometry supplies its own ridge/high edge and closed ends.
    box("Foundation drip edge", {-w*.5F-.025F,.26F,-.25F},
        {.05F,.045F,depth},4,{2,1,1},{w+.05F,0,0});
    const float door_x = row ? -w*.25F : -w*.28F;
    const float door_width=roof_terrace ? .94F : row ? .68F : .78F;
    const float entrance_lift=two_tone?.24F:0.F;
    box("Timber entrance door", {door_x,1.17F+entrance_lift,front-.09F},
        {door_width,1.98F,.075F},3,{row ? 2U : 1U,1,1},{w*.5F,0,0});
    box("Entrance door pull", {door_x+.22F,1.22F+entrance_lift,front-.03F},
        {.04F,.32F,.06F},4,{row ? 2U : 1U,1,1},{w*.5F,0,0});
    box("Entrance step", {door_x,.13F,front+.35F},
        {row ? .88F : 1.02F,.14F,.60F},2,{row ? 2U : 1U,1,1},{w*.5F,0,0});
    box("Entrance raised threshold",{door_x,.215F,front+.09F},
        {door_width+.08F,.07F,.24F},2,{row ? 2U : 1U,1,1},{w*.5F,0,0});
    for(unsigned entrance=0;entrance<(row ? 2U : 1U);++entrance) {
        const float dx=door_x+entrance*w*.5F;
        box("Entrance reveal jambs",{dx-door_width*.5F-.025F,1.20F+entrance_lift,front-.025F},
            {.05F,2.10F,.19F},4,{2,1,1},{door_width+.05F,0,0});
        box("Entrance reveal head",{dx,2.205F+entrance_lift,front-.025F},
            {door_width,.09F,.19F},4);
    }
    box("Entrance canopy", {door_x,2.28F+entrance_lift,front+.24F},
        {row ? 1.02F : 1.15F,.14F,.52F},0,{row ? 2U : 1U,1,1},{w*.5F,0,0});
    box("Entrance canopy underside",{door_x,2.20F+entrance_lift,front+.23F},
        {row ? .92F : 1.05F,.035F,.44F},4,{row ? 2U : 1U,1,1},{w*.5F,0,0});
    // 5 cm joinery, 13 cm reveal: the glass is behind the wall's outer face.
    const auto front_window = [&](std::string name, float x, float y, float width,
        float height, float z, bool rear = false) {
        const float outward = rear ? -1.0F : 1.0F;
        box(name+" surround jambs",{x-width*.5F-.025F,y,z-outward*.035F},
            {.05F,height+.10F,.17F},4,{2,1,1},{width+.05F,0,0});
        box(name+" surround rails",{x,y-height*.5F-.025F,z-outward*.035F},
            {width,.05F,.17F},4,{1,2,1},{0,height+.05F,0});
        box(name+" glazing",{x,y,z-outward*.095F},{width,height,.025F},5);
        box(name+" meeting rail",{x,y,z-outward*.025F},{.035F,height,.04F},4);
        box(name+" sill",{x,y-height*.5F-.045F,z+outward*.075F},
            {width+.18F,.06F,.19F},4);
    };
    if (!row) front_window(machiya ? "Ground-floor storefront" : "Living room window",
        w*.22F,1.42F,w*(machiya ? .54F : .39F),1.08F,front);
    if (style <= 1U) {
        // Older single-storey houses get visible rain-shutter storage and a
        // low timber window hood, not the same bare facade as the newer homes.
        box("Cottage rain shutter pocket",{w*.43F,1.42F,front+.10F},
            {w*.16F,1.22F,.15F},3);
        box("Cottage window hood",{w*.22F,2.08F,front+.19F},
            {w*.53F,.08F,.36F},0);
        box("Cottage shutter slats",{w*.43F,.94F,front+.18F},
            {w*.145F,.035F,.018F},6,{1,9,1},{0,.12F,0});
    }
    if (two_storey) {
        front_window("Upper front left",-w*.25F,eave-1.02F,w*.32F,1.10F,front);
        front_window("Upper front right",w*.25F,eave-1.02F,w*.32F,1.10F,front);
    }
    front_window("Rear kitchen window",w*.15F,1.66F,w*.38F,.65F,back,true);
    if (two_storey) front_window("Rear upper window",0,eave-1.02F,w*.50F,1.02F,back,true);
    const std::uint32_t floors = two_storey ? 2U : 1U;
    const float floor_spacing = two_storey ? eave-2.52F : 0.0F;
    for(const float side : {-1.F,1.F}) {
        box("Side window surround jambs",{side*(w*.5F-.035F),1.5F,-depth*.25F-.725F},
            {.17F,1.0F,.05F},4,{1,floors,2},{0,floor_spacing,.95F});
        box("Side window rear surround jambs",{side*(w*.5F-.035F),1.5F,depth*.25F-.725F},
            {.17F,1.0F,.05F},4,{1,floors,2},{0,floor_spacing,.95F});
        for(const float level : {1.025F,1.975F})
            box("Side window surround rails",{side*(w*.5F-.035F),level,-depth*.25F-.25F},
                {.17F,.05F,.90F},4,{1,floors,2},{0,floor_spacing,depth*.5F});
    }
    box("Side window glazing",{-w*.5F+.095F,1.5F,-depth*.25F-.25F},
        {.025F,.90F,.90F},5,{2,floors,2},{w-.190F,floor_spacing,depth*.5F});
    box("Side window meeting rails",{-w*.5F+.025F,1.5F,-depth*.25F-.25F},
        {.04F,.90F,.035F},4,{2,floors,2},{w-.05F,floor_spacing,depth*.5F});
    box("Side window sills",{-w*.5F-.06F,.98F,-depth*.25F-.25F},
        {.20F,.06F,1.12F},4,{2,floors,2},{w+.12F,floor_spacing,depth*.5F});
    box("Rain downpipes",{-w*.5F-.07F,eave*.5F,back+.14F},
        {.07F,eave-.16F,.07F},6,{2,1,1},{w+.14F,0,0});
    box("Condenser",{w*.5F+.16F,.45F,back+.64F},{.28F,.58F,.74F},4);
    box("Condenser grille",{w*.5F+.308F,.23F,back+.64F},
        {.012F,.018F,.60F},6,{1,8,1},{0,.055F,0});
    box("Utility meter",{-w*.5F-.075F,1.15F,front-.30F},{.12F,.26F,.18F},4);
    box("Post box",{door_x-.35F,1.40F,front+.10F},{.16F,.22F,.14F},6);
    if (row) box("Party wall pier",{0,eave*.5F,front+.07F},{.12F,eave,.14F},1);
    if (machiya) {
        box("Machiya timber lattice",{w*.02F,1.42F,front+.13F},
            {.04F,1.10F,.045F},3,{9,1,1},{w*.05F,0,0});
        box("Machiya continuous eave",{0,2.48F,front+.23F},{w+.12F,.12F,.52F},0);
        box("Machiya timber posts",{-w*.5F+.08F,eave*.5F,front+.065F},
            {.12F,eave,.13F},3,{2,1,1},{w-.16F,0,0});
    }
    if (style == 4U) {
        box("Compact balcony floor",{0,2.85F,front+.26F},{w*.76F,.10F,.50F},2);
        box("Compact balcony rail",{0,3.64F,front+.48F},{w*.76F,.055F,.055F},6);
        box("Compact balcony balusters",{-w*.36F,3.23F,front+.48F},
            {.035F,.80F,.035F},6,{13,1,1},{w*.06F,0,0});
    }
    if (style == 5U) box("Narrow house vertical accent",{w*.41F,eave*.5F,front+.03F},
        {.23F,eave,.05F},3);
    // A Japanese narrow lot has a deliberate boundary, not an unbroken lawn.
    // Stay inside the declared envelope and leave the entrance side open.
    const bool modern_boundary=index==37U || index==38U || roof_terrace || two_tone;
    const auto boundary_material=static_cast<std::uint16_t>(doc.materials.size());
    doc.materials.push_back({modern_boundary?"Clean residential boundary":"Weathered residential boundary",
        modern_boundary?"wall_mortar_light_01":"wall_concrete_stained_01",
        .02F,.88F,0,modern_boundary?std::array<float,4>{.84F,.83F,.79F,1}:
        std::array<float,4>{.83F,.81F,.76F,1},1.3F});
    box("House side boundary wall",{d.width*.5F-.09F,modern_boundary?.24F:.42F,0},
        {.12F,modern_boundary?.36F:.72F,d.depth-.12F},boundary_material);
    box("House boundary coping",{d.width*.5F-.09F,modern_boundary?.45F:.80F,0},
        {.17F,.06F,d.depth-.12F},boundary_material);
    if (style % 2U == 0U) {
        // Narrow houses already own their complete site boundary, so outside
        // parcel dressing cannot safely add a fence here. Attach the grid to
        // the authored wall instead of overlapping the house clearance box.
        const float side = d.width * .5F - .09F;
        const float run = d.depth - .36F;
        const float fence_drop=modern_boundary?.32F:0.F;
        box("House boundary fence posts", {side, 1.12F-fence_drop, -run * .5F},
            {.065F,.66F,.065F},6,{1,1,3},{0,0,run*.5F});
        box("House boundary fence rails", {side, .87F-fence_drop, 0},
            {.035F,.03F,run},6,{1,2,1},{0,.52F,0});
        box("House boundary fence pickets", {side, 1.13F-fence_drop, -run * .5F + .10F},
            {.025F,.52F,.025F},6,{1,1,18},{0,0,(run-.20F)/17.0F});
    }
    box("House front garden wall",{w*.24F,modern_boundary?.25F:.43F,d.depth*.5F-.10F},
        {w*.43F,modern_boundary?.34F:.70F,.13F},boundary_material);
    box("House front garden coping",{w*.24F,modern_boundary?.45F:.81F,d.depth*.5F-.10F},
        {w*.45F,.06F,.18F},boundary_material);
    // Aerials and rainwater pipes supply fine silhouettes without textures.
    box("House downpipe",{-w*.5F-.045F,eave*.5F,back+.08F},
        {.065F,eave,.065F},6);
    if (style%2==0) {
        box("House TV mast",{w*.23F,eave+rises[style]+.52F,-depth*.20F},
            {.045F,1.05F,.045F},6);
        box("House TV aerial boom",{w*.23F,eave+rises[style]+.99F,-depth*.20F},
            {.045F,.045F,.88F},6);
        box("House TV aerial elements",{w*.23F,eave+rises[style]+1.01F,-depth*.20F-.34F},
            {.62F,.028F,.028F},6,{1,1,4},{0,0,.22F});
    }
    if (roof_terrace) {
        // Reuse the narrow-lot fittings, but replace the pitched shell with a
        // usable-looking roof terrace. All new geometry remains inside the
        // original growable envelope; no extra lot clearance is assumed.
        std::erase_if(doc.objects, [](const auto& o) {
            return o.kind == AssetObjectKind::ImportedMesh ||
                o.name == "Residential roof ridge or high-edge cap" ||
                o.name.starts_with("House TV");
        });
        // Re-number after erasure before box() allocates the next object ID.
        for (std::size_t i = 0; i < doc.objects.size(); ++i)
            doc.objects[i].id = static_cast<std::uint32_t>(i + 1U);
        doc.mesh_path.clear();
        doc.materials[0].texture = "roof_waterproof_concrete_01";
        doc.materials[0].base_color = {.70F,.71F,.69F,1};
        box("Roof terrace slab",{0,eave+.06F,-.25F},{w+.12F,.12F,depth+.12F},0);
        box("Roof terrace side parapets",{-w*.5F,eave+.36F,-.25F},
            {.12F,.48F,depth+.12F},1,{2,1,1},{w,0,0});
        box("Roof terrace end parapets",{0,eave+.36F,back},
            {w-.12F,.48F,.12F},1,{1,1,2},{0,0,depth});
        box("Roof terrace timber deck",{0,eave+.14F,-.25F},
            {w*.72F,.04F,depth*.67F},3);
        box("Roof terrace access hatch",{-w*.26F,eave+.20F,back+.70F},
            {.75F,.16F,1.10F},6);
    }
    if (two_tone) {
        // Inset dark lower cladding leaves window surrounds and the entrance
        // proud of the skin instead of painting over the glazing.
        doc.materials[2].base_color = {.39F,.42F,.43F,1};
        box("Two tone storey band",{0,2.51F,front+.04F},{w,.07F,.08F},6);
    }
    if(machiya || roof_terrace) {
        std::erase_if(doc.objects,[&](const auto& o) {
            return (machiya && (o.name=="Entrance canopy" || o.name=="Entrance canopy underside")) ||
                (roof_terrace && o.name=="House downpipe");
        });
        for(std::size_t object_index=0;object_index<doc.objects.size();++object_index)
            doc.objects[object_index].id=static_cast<std::uint32_t>(object_index+1U);
    }
    if(index==0U) {
        // One shallow continuous lean-to replaces the two unrelated porch and
        // window hoods. The original underside becomes its full-width soffit.
        std::erase_if(doc.objects,[](const auto& o){return o.name=="Cottage window hood";});
        for(auto& o:doc.objects) {
            if(o.name=="Entrance canopy" || o.name=="Entrance canopy underside") {
                const bool underside=o.name=="Entrance canopy underside";
                o.position={0,underside?2.325F:2.40F,front+.20F};
                o.dimensions={w+.12F,underside?.035F:.12F,underside?.57F:.62F};
                o.rotation_degrees[0]=8.F;
            }
            if(o.name=="Residential eave fascia") {
                o.position[0]=-w*.5F-.22F;o.array_spacing[0]=w+.44F;
            }
            if(o.name=="Residential end fascia") o.dimensions[0]=w+.54F;
            if(o.name=="Residential eave soffit") {
                o.position[0]=-w*.5F-.13F;o.dimensions[0]=.36F;o.array_spacing[0]=w+.26F;
            }
            if(o.name=="Gable roof closed shell") o.dimensions[0]=w+.54F;
        }
        for(std::size_t object_index=0;object_index<doc.objects.size();++object_index)
            doc.objects[object_index].id=static_cast<std::uint32_t>(object_index+1U);
    }
    if(index==1U) {
        constexpr float porch_recess=.30F;
        for(auto& o:doc.objects) {
            if(o.name=="House") {
                // The opaque core must end BEHIND the relocated door, not
                // merely behind the original front window plane.
                o.dimensions[2]-=porch_recess;o.position[2]-=porch_recess*.5F;
            }
            if(o.name=="Timber entrance door" || o.name=="Entrance door pull")
                o.position[2]-=porch_recess;
            if(o.name=="Entrance reveal jambs" || o.name=="Entrance reveal head") {
                o.position[2]-=porch_recess*.5F;o.dimensions[2]+=porch_recess;
            }
            if(o.name=="Entrance raised threshold") {
                o.position[2]-=porch_recess*.5F;o.dimensions[2]+=porch_recess;
            }
        }
    }
    // Partition each wall around its real apertures. Four independent planes
    // preserve the catalogue envelope; no full opaque board crosses the glass.
    struct Opening { float lo,hi,bottom,top; };
    std::array<std::vector<Opening>,4> openings;
    for(const auto& o:doc.objects) {
        if(o.name.find("glazing")==std::string::npos) continue;
        for(unsigned x=0;x<o.array_count[0];++x)
        for(unsigned y=0;y<o.array_count[1];++y)
        for(unsigned z=0;z<o.array_count[2];++z) {
            const std::array<float,3> p{o.position[0]+x*o.array_spacing[0],
                o.position[1]+y*o.array_spacing[1],o.position[2]+z*o.array_spacing[2]};
            const bool side=o.name=="Side window glazing";
            const unsigned face=side ? (p[0]<0?2U:3U) : (p[2]<-.25F?1U:0U);
            const float u=side?p[2]+.25F:p[0], half=o.dimensions[side?2:0]*.5F+.05F;
            openings[face].push_back({u-half,u+half,p[1]-o.dimensions[1]*.5F-.05F,
                p[1]+o.dimensions[1]*.5F+.05F});
        }
    }
    for(unsigned entrance=0;entrance<(row?2U:1U);++entrance) {
        const float x=door_x+entrance*w*.5F;
        openings[0].push_back({x-door_width*.5F-.05F,x+door_width*.5F+.05F,.18F+entrance_lift,2.25F+entrance_lift});
    }
    const auto wall=[&](unsigned face,float bottom,float top,float thickness,float offset,
                        std::uint16_t material,const char* name) {
        const float half=(face<2?w:depth)*.5F;
        std::vector<float> cuts{bottom,top};
        for(const auto& h:openings[face]) {
            cuts.push_back(std::clamp(h.bottom,bottom,top));
            cuts.push_back(std::clamp(h.top,bottom,top));
        }
        std::sort(cuts.begin(),cuts.end());
        cuts.erase(std::unique(cuts.begin(),cuts.end()),cuts.end());
        for(std::size_t band=1;band<cuts.size();++band) {
            const float low=cuts[band-1],high=cuts[band],mid=(low+high)*.5F;
            if(high-low<.001F) continue;
            std::vector<std::array<float,2>> blocked;
            for(const auto& h:openings[face]) if(mid>h.bottom && mid<h.top)
                blocked.push_back({std::clamp(h.lo,-half,half),std::clamp(h.hi,-half,half)});
            std::sort(blocked.begin(),blocked.end());
            const auto panel=[&](float a,float b) {
                if(b-a<.001F) return;
                const float u=(a+b)*.5F,sign=(face==1||face==2)?-1.F:1.F;
                if(face<2) box(name,{u,mid,-.25F+sign*(depth*.5F+offset)},
                    {b-a,high-low,thickness},material);
                else box(name,{sign*(w*.5F+offset),mid,u-.25F},
                    {thickness,high-low,b-a},material);
            };
            float cursor=-half;
            for(const auto& h:blocked) {panel(cursor,h[0]);cursor=std::max(cursor,h[1]);}
            panel(cursor,half);
        }
    };
    for(unsigned face=0;face<4;++face) {
        wall(face,.18F,eave,.16F,-.08F,1,face<2?"Residential aperture wall":"Residential aperture wall side");
        if(two_tone) wall(face,.28F,2.46F,.012F,.008F,2,
            face==0?"Two tone lower front cladding":face==1?"Two tone lower rear cladding":"Two tone lower side cladding");
    }
    return doc;
}

AssetDocument make_document(const SeedDefinition& definition, std::size_t index) {
    if (definition.use == GrowableBuildingUse::Residential &&
        definition.density == GrowableBuildingDensity::Low) {
        auto home=make_low_residential_document(definition,index);
        detail_product_building(home);
        detail_japanese_home_life(home,index);
        if(index==44U) refine_two_tone_house(home);
        return home;
    }
    AssetDocument document;
    document.id = make_test_asset_uuid(0x47524F5741424C45ULL + index);
    document.name = definition.name;
    document.provenance = "Metroplex built-in growable set v9";
    document.asset_type = AssetBuilderType::Building;
    // The growable footprint is the visible building envelope, not an
    // imaginary minimum lot. Treating a 4x6 m detached house as 7x9 m made the
    // selector shrink its already-small mesh and produced the miniature-box
    // look. Parcel dimensions continue to provide the actual lot contract.
    const auto lot_width = definition.width;
    const auto lot_depth = definition.depth;
    document.growable = {true, definition.use, definition.density, definition.level,
        lot_width, lot_depth, lot_width, 0.75F, 1.25F, "metroplex"};
    const bool window_facade = std::string_view(definition.facade).starts_with("window");
    const bool light_facade = std::string_view(definition.facade).ends_with("_light");
    auto facade_tint = definition.tint;
    if (window_facade) {
        // The source window photography is already dark.  Preserve the authored
        // hue without multiplying it into an almost black daytime facade.
        for (std::size_t channel = 0U; channel < 3U; ++channel)
            facade_tint[channel] = 0.80F + facade_tint[channel] * 0.20F;
    }

    const auto frontage_texture = [&definition]() -> const char* {
        switch (definition.use) {
        case GrowableBuildingUse::Residential: return "window02_light";
        case GrowableBuildingUse::Commercial: return "window04_light";
        case GrowableBuildingUse::Industrial: return "iron_plate";
        case GrowableBuildingUse::Office: return "window03_light";
        default: return "concrete001";
        }
    }();
    const auto accent_texture = [&definition, index]() -> const char* {
        switch (definition.use) {
        case GrowableBuildingUse::Residential:
            return index % 2U == 0U ? "brick001" : "wooddeck_used";
        case GrowableBuildingUse::Commercial:
            return index % 2U == 0U ? "granite_brown" : "terracotta_tile_dark";
        case GrowableBuildingUse::Industrial:
            return "wall_corrugated_zinc_bluegrey_02";
        case GrowableBuildingUse::Office:
            return index % 2U == 0U ? "marble-wonder" : "concrete001";
        default: return "concrete001";
        }
    }();
    const bool lit_frontage = definition.use != GrowableBuildingUse::Industrial;
    const bool structured_urban = definition.density != GrowableBuildingDensity::Low &&
        (definition.use == GrowableBuildingUse::Residential ||
            definition.use == GrowableBuildingUse::Commercial ||
            definition.use == GrowableBuildingUse::Office);
    const bool low_business = definition.density == GrowableBuildingDensity::Low &&
        (definition.use == GrowableBuildingUse::Commercial ||
            definition.use == GrowableBuildingUse::Office);
    const bool readable_wall_facade = structured_urban || low_business;
    // Keep the authored dark window facade as a readable accent, but give
    // high-density masses a light concrete/tile secondary wall. This prevents
    // an aerial view from collapsing each tower into a single black slab.
    const bool secondary_window_facade = window_facade && !readable_wall_facade;
    constexpr std::array<const char*, 4> upper_window_textures{
        "window01_dark", "window02_dark", "window03_dark", "window04_dark"};
    const auto structured_facade_texture = [&definition, index]() -> const char* {
        switch (definition.use) {
        case GrowableBuildingUse::Residential:
            return index % 3U == 0U ? "wall_microtile_warm_02" :
                (index % 3U == 1U ? "wall_siding_masonry_white_01" : "wall_tile_beige_01");
        case GrowableBuildingUse::Commercial:
            return index % 2U == 0U ? "wall_microtile_warm_02" : "wall_concrete_stained_01";
        case GrowableBuildingUse::Office:
            return index % 2U == 0U ? "wall_mortar_light_01" : "wall_microtile_warm_02";
        default: return "concrete001";
        }
    }();
    const auto upper_facade_texture = readable_wall_facade ?
        structured_facade_texture : window_facade ?
        upper_window_textures[(index + 1U) % upper_window_textures.size()] : accent_texture;
    const auto industrial_roof_texture = [&definition, index]() -> const char* {
        if (definition.use != GrowableBuildingUse::Industrial) return definition.roof;
        switch (index % 3U) {
        case 0U: return "roof_metal_folded_factory_01";   // pale standing-seam bays
        case 1U: return "roof_metal_faded_corrugated_01"; // aged long-span hall
        default: return "roof_waterproof_concrete_01";    // monitor/clerestory roof
        }
    }();
    auto upper_tint = facade_tint;
    if (readable_wall_facade) {
        // Window photography drives facade_tint close to white. Reusing that
        // value made every station tower converge to the same chalk-white
        // slab. Use restrained Japanese concrete/tile families instead: warm
        // housing and retail, cool office walls, without adding materials.
        switch (definition.use) {
        case GrowableBuildingUse::Residential:
            upper_tint = index % 2U == 0U ?
                std::array<float, 4>{0.84F, 0.79F, 0.72F, 1.0F} :
                std::array<float, 4>{0.80F, 0.77F, 0.71F, 1.0F};
            break;
        case GrowableBuildingUse::Commercial:
            // Brick is an accent family, not the default colour of every shop
            // tower. Limestone, warm tile and light mortar hold a calmer street.
            switch (index % 4U) {
            case 0U: upper_tint={.78F,.74F,.66F,1}; break;
            case 1U: upper_tint={.74F,.71F,.65F,1}; break;
            case 2U: upper_tint={.62F,.49F,.41F,1}; break;
            default: upper_tint={.70F,.72F,.69F,1}; break;
            }
            break;
        case GrowableBuildingUse::Office:
            upper_tint = index % 2U == 0U ?
                std::array<float, 4>{0.68F, 0.74F, 0.82F, 1.0F} :
                std::array<float, 4>{0.72F, 0.76F, 0.80F, 1.0F};
            break;
        default: break;
        }
    } else {
        upper_tint[0] = std::clamp(upper_tint[0] * 0.90F + 0.06F, 0.0F, 1.0F);
        upper_tint[1] = std::clamp(upper_tint[1] * 0.94F + 0.04F, 0.0F, 1.0F);
        upper_tint[2] = std::clamp(upper_tint[2] * 1.04F, 0.0F, 1.0F);
    }
    const auto facade_scale = 2.85F + static_cast<float>(index % 4U) * 0.28F;
    const auto roof_tint = [&definition, index]() -> std::array<float, 4> {
        const auto variation = static_cast<float>(index % 3U) * 0.035F;
        switch (definition.use) {
        case GrowableBuildingUse::Residential:
            if (definition.density == GrowableBuildingDensity::Low) {
                // Detached roofs must remain distinguishable after their
                // geometry has collapsed to an aerial silhouette.  Six
                // restrained Japanese roof families provide a dark/light and
                // warm/cool mosaic without adding a material or texture.
                const auto family = index % 3U + (index >= 3U ? 3U : 0U);
                switch (family) {
                case 0U: return {0.40F, 0.41F, 0.42F, 1.0F}; // charcoal tile
                case 1U: return {0.47F, 0.39F, 0.34F, 1.0F}; // brown tile
                case 2U: return {0.42F, 0.49F, 0.55F, 1.0F}; // blue-grey metal
                case 3U: return {0.46F, 0.52F, 0.47F, 1.0F}; // green-grey metal
                case 4U: return {0.55F, 0.43F, 0.36F, 1.0F}; // faded brown metal
                default: return {0.64F, 0.66F, 0.65F, 1.0F}; // aged zinc
                }
            }
            return {0.68F + variation, 0.70F + variation,
                0.72F + variation, 1.0F};
        case GrowableBuildingUse::Commercial:
            return {0.62F + variation, 0.61F + variation, 0.58F + variation, 1.0F};
        case GrowableBuildingUse::Industrial:
            switch (index % 3U) {
            // Industrial roofs must separate the district from the pale
            // concrete city at the product camera.  Keep the families muted
            // and credible for Japanese long-span buildings, but use enough
            // blue/green/aged-zinc chroma to survive aerial downsampling.
            case 0U: return {0.46F + variation, 0.56F + variation,
                0.62F + variation, 1.0F};
            case 1U: return {0.42F + variation, 0.52F + variation,
                0.48F + variation, 1.0F};
            default: return {0.58F + variation, 0.60F + variation,
                0.57F + variation, 1.0F};
            }
        case GrowableBuildingUse::Office:
            return {0.62F + variation, 0.67F + variation, 0.74F + variation, 1.0F};
        default: return {0.70F, 0.72F, 0.74F, 1.0F};
        }
    }();
    const auto daytime_glazing_tint = [&definition, index]() ->
        std::array<float, 4> {
        const auto variation = static_cast<float>(index & 1U) * 0.025F;
        switch (definition.use) {
        case GrowableBuildingUse::Residential:
            return {0.38F + variation, 0.43F + variation,
                0.45F + variation, 1.0F};
        case GrowableBuildingUse::Commercial:
            return {0.34F + variation, 0.40F + variation,
                0.39F + variation, 1.0F};
        case GrowableBuildingUse::Office:
            return {0.32F + variation, 0.40F + variation,
                0.47F + variation, 1.0F};
        default:
            return {0.37F, 0.42F, 0.44F, 1.0F};
        }
    }();
    document.materials = {
        {"Facade", definition.facade, window_facade ? 0.16F : 0.08F,
            window_facade ? 0.46F : 0.65F,
            window_facade ? (light_facade ? 0.74F : 0.58F) : 0.0F,
            facade_tint, facade_scale},
        {"Roof", industrial_roof_texture, 0.04F, 0.82F, 0.0F, roof_tint, 3.0F},
        {"Foundation", "concrete001", 0.02F, 0.90F, 0.0F, {0.48F,0.50F,0.52F,1.0F}, 2.0F},
        {"Road frontage", frontage_texture, lit_frontage ? 0.16F : 0.18F,
            lit_frontage ? 0.38F : 0.58F, lit_frontage ? 0.78F : 0.0F,
            {0.94F,0.94F,0.92F,1.0F}, 3.0F},
        {"Architectural accent", accent_texture,
            definition.use == GrowableBuildingUse::Industrial ? 0.20F : 0.07F,
            definition.use == GrowableBuildingUse::Industrial ? 0.52F : 0.76F,
            0.0F, definition.use == GrowableBuildingUse::Industrial ?
                std::array<float, 4>{0.30F,0.36F,0.38F,1.0F} :
                std::array<float, 4>{0.78F,0.80F,0.82F,1.0F}, 2.8F},
        {"Secondary facade", upper_facade_texture,
            secondary_window_facade ? 0.18F : 0.08F,
            secondary_window_facade ? 0.42F : 0.70F,
            secondary_window_facade ? 0.62F : 0.0F, upper_tint, facade_scale * 1.08F},
        // The source window photographs are intentionally near-black night
        // interiors. On a narrow projected window bay they collapse into a
        // black slit in the daytime store camera. Structured urban buildings
        // therefore use texture-free blue-grey glazing for their repeated
        // openings. Ground-floor frontages retain photographed interiors.
        {"Daytime glazing", "", 0.24F, 0.30F, 0.16F,
            daytime_glazing_tint, 2.6F},
    };

    std::uint32_t next_id = 1U;
    const auto add_box = [&document, &next_id](std::string name,
        std::array<float, 3> position, std::array<float, 3> dimensions,
        std::uint16_t front, std::uint16_t sides, std::uint16_t top,
        std::uint16_t bottom) {
        AssetObject object;
        object.id = next_id++;
        object.name = std::move(name);
        object.position = position;
        object.dimensions = dimensions;
        object.face_materials = {front, sides, sides, sides, top, bottom};
        document.objects.push_back(std::move(object));
    };
    const auto add_cylinder = [&document, &next_id](std::string name,
        std::array<float, 3> position, std::array<float, 3> dimensions,
        std::uint16_t material, std::uint32_t segments = 10U,
        std::uint16_t top = 1U, std::uint16_t bottom = 2U) {
        AssetObject object;
        object.id = next_id++;
        object.kind = AssetObjectKind::Cylinder;
        object.name = std::move(name);
        object.position = position;
        object.dimensions = dimensions;
        object.face_materials.fill(material);
        object.face_materials[4] = top;
        object.face_materials[5] = bottom;
        object.segments = segments;
        document.objects.push_back(std::move(object));
    };
    // A small number of eight-sided cores gives medium/high density buildings
    // a rounded stair/elevator silhouette without making every lot look alike.
    // Keep the core attached to the upper mass so it remains visible at both
    // the street and the aerial camera, while staying inside the lot contract.
    const auto add_round_stairwell = [&](std::array<float, 3> position,
        float diameter, float bottom, float height) {
        add_cylinder("Cylindrical stairwell", {position[0], bottom + height * 0.5F,
            position[2]}, {diameter, height, diameter}, 5U, 8U, 1U, 2U);
    };
    const auto add_roof_equipment = [&]() {
        add_box("Roof equipment",
            {definition.width * (index % 2U == 0U ? 0.18F : -0.18F),
                definition.height + 0.42F, -definition.depth * 0.08F},
            {std::max(0.9F, definition.width * 0.24F), 0.84F,
                std::max(0.9F, definition.depth * 0.20F)}, 1U, 1U, 1U, 1U);
    };
    const auto add_frontage = [&](std::string name, float width_scale,
        float height, float projection) {
        add_box(std::move(name), {0.0F, height * 0.5F,
            definition.depth * 0.5F + projection * 0.5F},
            {definition.width * width_scale, height, projection}, 3U, 4U, 4U, 2U);
    };
    const auto add_canopy = [&](float width_scale, float height, float depth) {
        add_box("Entrance canopy", {0.0F, height,
            definition.depth * 0.5F + depth * 0.42F},
            {definition.width * width_scale, 0.18F, depth}, 4U, 4U, 1U, 4U);
    };
    const auto add_low_rise_roof_coping = [&]() {
        // Flat low-rise roofs otherwise collapse into an unbounded grey plate
        // from the product camera. Two array-backed edge objects establish a
        // real parapet shadow without changing the building footprint.
        constexpr float coping_height = 0.22F;
        constexpr float coping_depth = 0.16F;
        add_box("Low-rise roof coping front/rear",
            {0.0F, definition.height + coping_height * 0.5F,
                -definition.depth * 0.5F + coping_depth * 0.5F},
            {definition.width, coping_height, coping_depth}, 1U, 1U, 1U, 1U);
        document.objects.back().array_count = {1U, 1U, 2U};
        document.objects.back().array_spacing = {
            0.0F, 0.0F, definition.depth - coping_depth};
        add_box("Low-rise roof coping sides",
            {-definition.width * 0.5F + coping_depth * 0.5F,
                definition.height + coping_height * 0.5F, 0.0F},
            {coping_depth, coping_height,
                std::max(0.2F, definition.depth - coping_depth * 2.0F)},
            1U, 1U, 1U, 1U);
        document.objects.back().array_count = {2U, 1U, 1U};
        document.objects.back().array_spacing = {
            definition.width - coping_depth, 0.0F, 0.0F};
    };
    const auto variant_offset = (static_cast<float>(index % 3U) - 1.0F) *
        definition.width * 0.08F;
    // Alternate which broad tower plane carries the dark window material.
    // The other plane stays on the light secondary wall so adjacent towers
    // read as structured facades instead of repeated black boards.
    const std::uint16_t urban_mass_front = structured_urban ? 5U : 0U;
    const auto add_setback_terrace = [&](std::string name, float width, float depth,
        float height) {
        add_box(std::move(name), {variant_offset, height, -definition.depth * 0.08F},
            {width, 0.30F, depth}, 5U, 5U, 1U, 2U);
    };
    const auto add_sawtooth_roof = [&](float hall_height) {
        AssetObject valley;
        valley.id = next_id++;
        valley.name = "Sawtooth roof valley";
        valley.position = {-definition.width * 0.30F, hall_height + 0.12F, 0.0F};
        valley.dimensions = {definition.width * 0.27F, 0.18F, definition.depth * 0.90F};
        valley.face_materials.fill(1U);
        valley.array_count = {3U, 1U, 1U};
        valley.array_spacing = {definition.width * 0.29F, 0.0F, 0.0F};
        document.objects.push_back(std::move(valley));
        AssetObject ridge;
        ridge.id = next_id++;
        ridge.name = "Sawtooth roof ridge";
        ridge.position = {-definition.width * 0.155F, hall_height + 0.62F, 0.0F};
        ridge.dimensions = {definition.width * 0.17F, 0.26F, definition.depth * 0.94F};
        ridge.face_materials.fill(1U);
        ridge.array_count = {2U, 1U, 1U};
        ridge.array_spacing = {definition.width * 0.29F, 0.0F, 0.0F};
        document.objects.push_back(std::move(ridge));
    };
    const auto add_long_span_roof = [&](float hall_height) {
        add_box("Long-span roof", {-definition.width * 0.08F, hall_height + 0.16F, 0.0F},
            {definition.width * 0.98F, 0.30F, definition.depth * 1.02F},
            1U, 1U, 1U, 1U);
    };
    const auto add_clerestory_roof = [&](float hall_height) {
        add_box("Clerestory long roof", {-definition.width * 0.04F,
            hall_height + 0.16F, 0.0F},
            {definition.width * 0.96F, 0.28F, definition.depth * 1.02F},
            1U, 1U, 1U, 1U);
        add_box("Clerestory roof monitor", {-definition.width * 0.04F,
            hall_height + 0.54F, -definition.depth * 0.04F},
            {definition.width * 0.34F, 0.52F, definition.depth * 0.64F},
            1U, 1U, 1U, 1U);
    };

    switch (definition.use) {
    case GrowableBuildingUse::Residential: {
        // Calm apartment slabs; one aligned ground floor and one upper body.
        // Leave the street recess for a continuous balcony, not another wing.
        constexpr float podium_height = 3.2F;
        const float body_width = definition.width * (0.88F + .02F * (index % 3U));
        const float body_depth = definition.depth - 1.2F;
        add_box("Residential podium", {0, podium_height*.5F, 0},
            {definition.width,podium_height,definition.depth},5U,5U,1U,2U);
        add_box(definition.density == GrowableBuildingDensity::Medium ?
                "Apartment wing" : "Residential tower",
            {0,podium_height+(definition.height-podium_height)*.5F,-.6F},
            {body_width,definition.height-podium_height,body_depth},
            5U,5U,1U,2U);
        add_frontage("Residential entrance bay",.34F,2.65F,.20F);
        add_canopy(.40F,2.75F,.85F);
        add_roof_equipment();
        break;
    }
    case GrowableBuildingUse::Commercial:
        if (definition.detail >= 4U ||
            (definition.density == GrowableBuildingDensity::Medium && definition.detail == 2U)) {
            add_box("Retail podium", {0,1.65F,0},
                {definition.width,3.3F,definition.depth},5U,5U,1U,2U);
            add_box("Commercial upper floors", {0,(definition.height+3.3F)*.5F,-.22F},
                {definition.width*.94F,definition.height-3.3F,definition.depth*.94F},5U,5U,1U,2U);
            add_frontage("Continuous shopfront",.92F,2.5F,.22F);
            add_canopy(.94F,2.85F,.72F);
            add_roof_equipment();
        } else if (definition.density == GrowableBuildingDensity::Low) {
            add_box("Shop block", {0.0F, definition.height * 0.5F, 0.0F},
                {definition.width, definition.height, definition.depth}, 5U, 5U, 1U, 2U);
            add_frontage("Shopfront", 0.90F, std::min(2.8F, definition.height * 0.58F), 0.24F);
            add_canopy(0.96F, std::min(3.0F, definition.height * 0.64F), 0.95F);
            add_box("Parapet sign band", {0.0F, definition.height - 0.18F,
                definition.depth * 0.5F + 0.08F},
                {definition.width * 0.98F, 0.36F, 0.16F}, 4U, 4U, 4U, 4U);
            add_low_rise_roof_coping();
            add_roof_equipment();
        } else {
            const auto podium_height = definition.density == GrowableBuildingDensity::High ? 5.0F : 4.0F;
            const auto crown_height = definition.density == GrowableBuildingDensity::High ?
                definition.height * 0.18F : 0.0F;
            const auto upper_height = definition.height - podium_height - crown_height;
            add_box("Retail podium", {0.0F, podium_height * 0.5F, 0.0F},
                {definition.width, podium_height, definition.depth}, 3U, 5U, 1U, 2U);
            const bool medium_commercial =
                definition.density == GrowableBuildingDensity::Medium;
            const bool stepped_medium_commercial =
                medium_commercial && definition.detail == 0U;
            const bool rounded_medium_commercial =
                medium_commercial && definition.detail == 1U;
            const bool l_shaped_commercial = medium_commercial && definition.detail >= 3U;
            const auto commercial_x = rounded_medium_commercial ?
                -definition.width * 0.14F : l_shaped_commercial ?
                    -definition.width * 0.10F : medium_commercial ? 0.0F : variant_offset;
            const auto commercial_z = medium_commercial ?
                (rounded_medium_commercial ? -definition.depth * 0.10F :
                    l_shaped_commercial ? -definition.depth * 0.08F :
                        -definition.depth * 0.18F) : -definition.depth * 0.07F;
            const auto commercial_width = definition.width *
                (medium_commercial ? (rounded_medium_commercial ? 0.70F :
                    l_shaped_commercial ? 0.62F : 0.92F) : 0.66F);
            const auto commercial_depth = definition.depth *
                (medium_commercial ? (rounded_medium_commercial ? 0.72F :
                    l_shaped_commercial ? 0.76F : 0.58F) : 0.80F);
            const auto stepped_high = definition.density == GrowableBuildingDensity::High &&
                definition.detail == 1U;
            const auto paired_high = definition.density == GrowableBuildingDensity::High &&
                definition.detail == 0U;
            const auto main_upper_height = (stepped_high || stepped_medium_commercial) ?
                upper_height * 0.62F : upper_height;
            const auto main_commercial_width = paired_high ?
                definition.width * 0.42F : commercial_width;
            const auto main_commercial_x = paired_high ?
                -definition.width * 0.22F : commercial_x;
            add_box("Commercial upper floors", {main_commercial_x,
                podium_height + main_upper_height * 0.5F, commercial_z},
                {main_commercial_width, main_upper_height, commercial_depth},
                urban_mass_front, 5U, 1U, 2U);
            if (stepped_medium_commercial) {
                const auto upper_tier_height = upper_height - main_upper_height;
                add_box("Commercial medium upper setback", {definition.width * 0.13F,
                    podium_height + main_upper_height + upper_tier_height * 0.5F,
                    -definition.depth * 0.13F},
                    {definition.width * 0.52F, upper_tier_height,
                        definition.depth * 0.54F}, 5U, 5U, 1U, 2U);
            } else if (rounded_medium_commercial) {
                const auto low_wing_height = upper_height * 0.42F;
                add_box("Commercial low side wing", {definition.width * 0.18F,
                    podium_height + low_wing_height * 0.5F,
                    -definition.depth * 0.15F},
                    {definition.width * 0.46F, low_wing_height,
                        definition.depth * 0.42F}, 5U, 5U, 1U, 2U);
                // One eight-sided attached core supplies a rounded street
                // corner without introducing a high-segment unique mesh.
                add_cylinder("Commercial rounded corner core",
                    {definition.width * 0.30F,
                        podium_height + upper_height * 0.36F,
                        definition.depth * 0.13F},
                    {definition.width * 0.30F, upper_height * 0.72F,
                        definition.depth * 0.30F}, 5U, 8U, 1U, 2U);
            } else if (l_shaped_commercial) {
                add_box("Commercial medium side wing", {definition.width * 0.28F,
                    podium_height + upper_height * 0.35F, definition.depth * 0.15F},
                    {definition.width * 0.34F, upper_height * 0.70F,
                        definition.depth * 0.46F}, 5U, 5U, 1U, 2U);
            } else if (stepped_high) {
                const auto upper_tier_height = upper_height - main_upper_height;
                add_box("Commercial upper setback", {definition.width * 0.12F,
                    podium_height + main_upper_height + upper_tier_height * 0.5F,
                    -definition.depth * 0.14F},
                    {definition.width * 0.50F, upper_tier_height,
                        definition.depth * 0.58F}, 5U, 5U, 1U, 2U);
            } else if (paired_high) {
                add_box("Commercial paired wing", {definition.width * 0.23F,
                    podium_height + upper_height * 0.38F, definition.depth * 0.01F},
                    {definition.width * 0.40F, upper_height * 0.76F,
                        definition.depth * 0.66F}, 5U, 0U, 1U, 2U);
            }

            if (!stepped_high && !paired_high && (definition.detail >= 3U ||
                (definition.density == GrowableBuildingDensity::High && index % 2U == 0U)))
                add_setback_terrace("Retail setback terrace",
                    definition.width * (definition.density == GrowableBuildingDensity::High ? 0.72F : 0.86F),
                    definition.depth * 0.82F, podium_height + upper_height * 0.58F);
            if (crown_height > 0.0F) {
                const auto wing_height = upper_height * 0.54F;
                const auto wing_side = index % 2U == 0U ? -1.0F : 1.0F;
                if (stepped_high || paired_high) {
                    // Their upper tier/paired wing is already the secondary
                    // silhouette; do not add the legacy street wing as noise.
                } else if (definition.detail >= 3U) {
                    // Grand Department uses a round corner core in place of
                    // the usual side wing; this is a deliberate silhouette
                    // change, not a material-only variant.
                    add_cylinder("Commercial round corner core",
                        {definition.width * 0.31F * wing_side,
                            podium_height + wing_height * 0.5F, definition.depth * 0.08F},
                        {definition.width * 0.30F, wing_height, definition.depth * 0.60F},
                        5U, 8U, 1U, 2U);
                } else {
                    add_box("Commercial side wing", {definition.width * 0.31F * wing_side,
                        podium_height + wing_height * 0.5F, definition.depth * 0.08F},
                        {definition.width * 0.30F, wing_height, definition.depth * 0.60F},
                        5U, 0U, 1U, 2U);
                }
                add_box("Commercial crown", {-variant_offset * 0.5F,
                    definition.height - crown_height * 0.5F, -definition.depth * 0.10F},
                    {definition.width * 0.66F, crown_height, definition.depth * 0.64F},
                    5U, 5U, 1U, 2U);
            }
            add_frontage("Continuous shopfront", 0.92F, 3.0F, 0.22F);
            add_canopy(0.96F, 3.2F, 0.9F);
            add_roof_equipment();
        }
        break;
    case GrowableBuildingUse::Industrial: {
        const auto hall_height = definition.density == GrowableBuildingDensity::Low ?
            definition.height : definition.height * 0.62F;
        const auto hall_width = std::max(definition.width * 0.94F, lot_width * 0.65F);
        const auto hall_depth = std::max(definition.depth * 0.96F, lot_depth * 0.82F);
        add_box("Production hall", {-definition.width * 0.08F,
            hall_height * 0.5F, 0.0F},
            {hall_width, hall_height, hall_depth},
            0U, 0U, 1U, 2U);
        switch (index % 3U) {
        case 0U: add_sawtooth_roof(hall_height); break;
        case 1U: add_long_span_roof(hall_height); break;
        default: add_clerestory_roof(hall_height); break;
        }
        const auto annex_width = definition.width * 0.42F;
        add_box("Service annex", {definition.width * 0.31F,
            std::min(2.2F, hall_height * 0.42F), definition.depth * 0.29F},
            {annex_width, std::min(4.4F, hall_height * 0.84F), definition.depth * 0.42F},
            3U, 4U, 1U, 2U);
        add_box("Loading canopy", {definition.width * 0.18F, 2.6F,
            definition.depth * 0.5F + 0.42F},
            {definition.width * 0.62F, 0.26F, 1.20F}, 4U, 4U, 1U, 4U);
        // The old frontage stopped at a canopy and a low dock slab, so the
        // building still read as an office-like grey box from above. One
        // array-backed row gives every factory two to four full-height roller
        // doors without spending a separate object or draw contract per bay.
        // The row stays within the production hall width and uses the dark
        // non-emissive metal accent rather than a painted road marking.
        // Reserve the right-hand frontage for the administration annex.
        const auto loading_width = hall_width * 0.64F;
        const auto loading_center = -definition.width * 0.08F - hall_width * 0.18F;
        const auto loading_bay_count = static_cast<std::uint32_t>(std::clamp(
            std::floor(loading_width / 3.5F), 2.0F, 4.0F));
        const auto loading_bay_width = std::min(2.65F,
            loading_width / (static_cast<float>(loading_bay_count) + 0.82F));
        const auto loading_bay_spacing = loading_bay_width + 0.30F;
        const auto loading_bay_span = loading_bay_spacing *
            static_cast<float>(loading_bay_count - 1U);
        for (auto& object : document.objects) {
            if (object.name=="Loading canopy") {
                object.position[0]=loading_center;
                object.position[2]=hall_depth*.5F+.52F;
                object.dimensions[0]=loading_width+.12F;
            }
        }
        add_box("Loading bay door row", {loading_center -
            loading_bay_span * 0.5F, 1.34F, hall_depth * 0.5F + 0.09F},
            {loading_bay_width, 2.68F, 0.18F}, 4U, 4U, 4U, 4U);
        document.objects.back().array_count = {loading_bay_count, 1U, 1U};
        document.objects.back().array_spacing = {
            loading_bay_spacing, 0.0F, 0.0F};
        if (definition.density != GrowableBuildingDensity::Low) {
            const auto process_height = definition.height - hall_height * 0.30F;
            add_box("Processing block", {-definition.width * 0.14F,
                hall_height * 0.30F + process_height * 0.5F, -definition.depth * 0.13F},
                {definition.width * 0.48F, process_height, definition.depth * 0.48F},
                0U, 4U, 1U, 2U);
        }
        if (definition.detail >= 2U) {
            const auto tank_height = std::min(7.5F, std::max(4.0F, hall_height * 0.55F));
            const auto tank_bottom = hall_height * 0.66F;
            const auto tank_diameter = std::clamp(definition.width * 0.13F, 1.6F, 2.4F);
            add_cylinder("Process tank", {definition.width * 0.25F,
                tank_bottom + tank_height * 0.5F, -definition.depth * 0.24F},
                {tank_diameter, tank_height, tank_diameter}, 4U, 12U);
        }
        const auto stack_height = std::max(2.2F, definition.height * 0.22F);
        add_cylinder("Exhaust stack", {definition.width * 0.10F,
            hall_height + stack_height * 0.5F, -definition.depth * 0.42F},
            {0.68F, stack_height, 0.68F}, 4U);
        break;
    }
    case GrowableBuildingUse::Office:
        if (definition.detail >= 4U ||
            (definition.density == GrowableBuildingDensity::Medium && definition.detail >= 2U)) {
            // Ordinary offices use a continuous street wall. Reserve paired
            // or sculpted silhouettes for the remaining accent families.
            add_box("Office podium", {0,1.9F,0},
                {definition.width,3.8F,definition.depth},5U,5U,1U,2U);
            add_box("Office tower", {0,(definition.height+3.8F)*.5F,-.20F},
                {definition.width*.94F,definition.height-3.8F,definition.depth*.94F},5U,5U,1U,2U);
            add_frontage("Office lobby",.48F,2.9F,.22F);
            add_canopy(.54F,3.05F,.80F);
            add_roof_equipment();
        } else if (definition.density == GrowableBuildingDensity::Low) {
            add_box("Office block", {0.0F, definition.height * 0.5F, 0.0F},
                {definition.width, definition.height, definition.depth}, 5U, 5U, 1U, 2U);
            add_frontage("Office lobby", 0.64F, 2.9F, 0.22F);
            add_canopy(0.52F, 3.05F, 0.82F);

            add_low_rise_roof_coping();
            add_roof_equipment();
        } else {
            const auto podium_height = 3.8F;
            const auto crown_height = definition.density == GrowableBuildingDensity::High ?
                definition.height * 0.20F : definition.height * 0.12F;
            const auto tower_height = definition.height - podium_height - crown_height;
            add_box("Office podium", {0.0F, podium_height * 0.5F, 0.0F},
                {definition.width, podium_height, definition.depth}, 5U, 5U, 1U, 2U);
            const bool medium_office =
                definition.density == GrowableBuildingDensity::Medium;
            const bool paired_medium_office =
                medium_office && definition.detail == 0U;
            const bool stepped_high = definition.density == GrowableBuildingDensity::High &&
                definition.detail == 1U;
            const bool paired_high = definition.density == GrowableBuildingDensity::High &&
                definition.detail == 0U;
            const auto tower_width_scale = medium_office ?
                (paired_medium_office ? 0.42F : definition.detail == 1U ? 0.72F :
                    definition.detail == 2U ? 0.68F : 0.78F) :
                (stepped_high ? 0.82F : paired_high ? 0.42F :
                    (index % 2U == 0U ? 0.56F : 0.68F));
            const auto tower_depth_scale = medium_office ?
                (paired_medium_office ? 0.82F : definition.detail == 1U ? 0.90F :
                    definition.detail == 2U ? 0.78F : 0.78F) :
                (stepped_high ? 0.72F : paired_high ? 0.82F :
                    (index % 2U == 0U ? 0.86F : 0.68F));
            const auto tower_x = medium_office ?
                (paired_medium_office ? -definition.width * 0.23F :
                    definition.detail == 1U ? -definition.width * 0.16F :
                    definition.detail == 2U ? -definition.width * 0.13F :
                        -definition.width * 0.06F) :
                paired_high ? -definition.width * 0.23F : variant_offset;
            const auto main_tower_height =
                (medium_office && definition.detail >= 3U) || stepped_high ?
                    tower_height * 0.62F : tower_height;
            add_box("Office tower", {tower_x,
                podium_height + main_tower_height * 0.5F, -definition.depth * 0.08F},
                {definition.width * tower_width_scale, main_tower_height,
                    definition.depth * tower_depth_scale},
                urban_mass_front, 5U, 1U, 2U);
            if (stepped_high) {
                const auto upper_height = tower_height - main_tower_height;
                add_box("Office high upper setback", {definition.width * 0.12F,
                    podium_height + main_tower_height + upper_height * 0.5F,
                    -definition.depth * 0.14F},
                    {definition.width * 0.48F, upper_height,
                        definition.depth * 0.54F}, 5U, 5U, 1U, 2U);
            } else if (paired_high) {
                add_box("Office paired wing", {definition.width * 0.23F,
                    podium_height + tower_height * 0.37F, definition.depth * 0.02F},
                    {definition.width * 0.40F, tower_height * 0.74F,
                        definition.depth * 0.70F}, 5U, 0U, 1U, 2U);
            } else if (paired_medium_office) {
                add_box("Office medium paired wing", {definition.width * 0.23F,
                    podium_height + tower_height * 0.36F, definition.depth * 0.03F},
                    {definition.width * 0.40F, tower_height * 0.72F,
                        definition.depth * 0.68F}, 5U, 0U, 1U, 2U);
            } else if (medium_office && definition.detail == 1U) {
                add_cylinder("Office service spine", {definition.width * 0.19F,
                    podium_height + tower_height * 0.43F, -definition.depth * 0.11F},
                    {definition.width * 0.24F, tower_height * 0.86F,
                        definition.width * 0.24F}, 5U, 8U, 1U, 2U);
            } else if (medium_office && definition.detail == 2U) {
                add_box("Office medium side wing", {definition.width * 0.27F,
                    podium_height + tower_height * 0.34F, definition.depth * 0.16F},
                    {definition.width * 0.34F, tower_height * 0.68F,
                        definition.depth * 0.46F}, 5U, 5U, 1U, 2U);
            } else if (medium_office && definition.detail >= 3U) {
                const auto upper_height = tower_height - main_tower_height;
                add_box("Office upper setback", {definition.width * 0.12F,
                    podium_height + main_tower_height + upper_height * 0.5F,
                    -definition.depth * 0.13F},
                    {definition.width * 0.48F, upper_height,
                        definition.depth * 0.58F}, 5U, 5U, 1U, 2U);
            }

            if ((!stepped_high && !paired_high &&
                    definition.density == GrowableBuildingDensity::High) ||
                (medium_office && definition.detail >= 3U))
                add_setback_terrace("Office setback terrace",
                    definition.width * tower_width_scale * 1.08F,
                    definition.depth * tower_depth_scale * 1.08F,
                    podium_height + tower_height * 0.56F);
            if (definition.density == GrowableBuildingDensity::High &&
                !stepped_high && !paired_high) {
                const auto wing_height = tower_height * 0.56F;
                const auto wing_side = index % 2U == 0U ? -1.0F : 1.0F;
                add_cylinder("Office rounded street wing",
                    {definition.width * 0.30F * wing_side,
                        podium_height + wing_height * 0.5F, definition.depth * 0.10F},
                    {definition.width * 0.28F, wing_height, definition.depth * 0.58F},
                    5U, 8U, 1U, 2U);
            }
            const auto crown_x = medium_office && definition.detail >= 3U ?
                definition.width * 0.12F : -variant_offset * 0.60F;
            add_box("Office crown", {crown_x,
                definition.height - crown_height * 0.5F, -definition.depth * 0.11F},
                {definition.width * (medium_office && definition.detail >= 3U ?
                    0.42F : 0.60F), crown_height,
                    definition.depth * (medium_office && definition.detail >= 3U ?
                        0.50F : 0.58F)},
                5U, 5U, 1U, 2U);
            add_frontage("Office lobby",
                0.40F + 0.04F * static_cast<float>(definition.detail % 3U),
                3.0F, 0.22F);
            add_canopy(0.54F, 3.15F, 0.86F);
            add_roof_equipment();
        }
        break;
    default:
        add_box("Main block", {0.0F, definition.height * 0.5F, 0.0F},
            {definition.width, definition.height, definition.depth}, 0U, 0U, 1U, 2U);
        break;
    }
    if (definition.detail >= 4U) {
        document.materials[5].base_color = definition.tint;
        document.materials[5].texture = definition.facade;
        document.materials[5].texture_scale_m = 2.0F;
    }
    if (structured_urban || low_business || index == 21U)
        detail_urban_building(document,index);
    if (index >= 15U && index <= 21U) detail_industrial_building(document);
    detail_product_building(document);
    document.preview.camera = "orbit:32,24,32";
    return document;
}

std::uint64_t mix64(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

void apply_urban_surface_materials(AssetDocument& document) {
    // Preserve the individually approved small houses, including their roofs.
    if (document.growable.use==GrowableBuildingUse::Residential &&
        document.growable.density==GrowableBuildingDensity::Low) return;
    for (auto& material:document.materials) {
        // The department store authors large limestone/ceramic panels at a
        // measured scale. Do not replace them with the generic dark microtile.
        if (material.name.starts_with("Department limestone") ||
            material.name.starts_with("Department ivory ceramic")) continue;
        if (material.texture=="wall_mortar_light_01") {
            material.texture="wall_sprayed_mortar_japan_02";
            material.texture_scale_m=2.4F;
        } else if (material.texture=="wall_microtile_warm_02" ||
                   material.texture=="wall_tile_beige_01") {
            material.texture="wall_small_tile_japan_02";
            // About nine 95 mm units plus 5 mm joints span this atlas: keep the
            // facade at Japanese small-mosaic scale, not 260 mm blockwork.
            material.texture_scale_m=.90F;
        } else if (material.texture=="roof_waterproof_concrete_01") {
            // Only existing flat mineral roofs opt in. Approved detached
            // homes returned above; kawara and industrial metal stay intact.
            material.texture="roof_waterproof_japan_02";
            material.texture_scale_m=4.0F;
        }
    }
}

void apply_metropolitan_material_expression(AssetDocument& document) {
    // The tower glazing is an untextured pane. Below 0.05 emission the
    // authored shader treats it as opaque paint and loses its sky reflection.
    // This value also leaves the existing per-room night schedule in charge.
    auto& tower_glass=document.materials[6];
    tower_glass.emission=.12F;

    // A separate, warm ground-floor pane makes the recessed public arcade
    // legible after dusk without lighting the full height of every tower.
    auto lobby_glass=tower_glass;
    lobby_glass.name="Metropolitan lobby glazing";
    lobby_glass.base_color={.55F,.41F,.29F,1};
    lobby_glass.emission=.48F;
    const auto lobby_slot=static_cast<std::uint16_t>(document.materials.size());
    document.materials.push_back(std::move(lobby_glass));
    for(auto& object:document.objects) {
        if(object.name!="Ground floor shop glazing [face +Z]" &&
            object.name!="Rounded corner entrance drum") continue;
        for(auto& face:object.face_materials)
            if(face==6U) face=lobby_slot;
    }
}

void apply_builtin_appearance_presets(AssetDocument& document) {
    // Preserve the approved detached-home palettes and roofs. Structured
    // urban buildings share these complete, named material sets; no per-face
    // random tint may pull the wall, roof, glazing and trim apart at runtime.
    if (document.growable.use==GrowableBuildingUse::Residential &&
        document.growable.density==GrowableBuildingDensity::Low) return;
    if (document.materials.empty()) return;
    struct Palette {
        const char* id; const char* name; float weight;
        std::array<float,4> primary,secondary,roof,glass,trim,accent,podium;
    };
    constexpr std::array<Palette,5> urban_palettes{{
        {"ivory-teal","Ivory and teal",1.0F,
            {.89F,.87F,.77F,1},{.58F,.75F,.76F,1},{.43F,.53F,.55F,1},
            {.24F,.40F,.46F,1},{.46F,.61F,.61F,1},{.18F,.46F,.49F,1},
            {.86F,.82F,.70F,1}},
        {"terra-cream","Terracotta and cream",.85F,
            {.75F,.48F,.35F,1},{.92F,.84F,.69F,1},{.36F,.38F,.36F,1},
            {.26F,.36F,.39F,1},{.66F,.58F,.46F,1},{.83F,.68F,.48F,1},
            {.91F,.84F,.70F,1}},
        {"charcoal-champagne","Charcoal and champagne",.70F,
            {.38F,.41F,.42F,1},{.82F,.75F,.59F,1},{.64F,.63F,.57F,1},
            {.23F,.33F,.40F,1},{.82F,.73F,.56F,1},{.86F,.73F,.50F,1},
            {.86F,.79F,.65F,1}},
        {"sage-offwhite","Sage and off-white",1.0F,
            {.62F,.73F,.64F,1},{.90F,.89F,.80F,1},{.44F,.50F,.46F,1},
            {.29F,.42F,.44F,1},{.62F,.70F,.61F,1},{.73F,.80F,.67F,1},
            {.88F,.88F,.77F,1}},
        {"pale-blue-brick","Pale blue and brick",.80F,
            {.70F,.81F,.84F,1},{.71F,.49F,.39F,1},{.35F,.42F,.47F,1},
            {.26F,.39F,.47F,1},{.58F,.68F,.72F,1},{.80F,.52F,.36F,1},
            {.83F,.86F,.81F,1}},
    }};
    // Factories keep painted steel, zinc and weathered concrete families;
    // ceramic urban accent colors would read as implausible factory cladding.
    constexpr std::array<Palette,5> industrial_palettes{{
        {"blue-steel","Blue steel",1.0F,
            {.57F,.68F,.72F,1},{.77F,.81F,.78F,1},{.37F,.48F,.56F,1},
            {.28F,.39F,.43F,1},{.35F,.48F,.52F,1},{.34F,.55F,.61F,1},
            {.76F,.81F,.80F,1}},
        {"oxidized-clay","Oxidized metal",.80F,
            {.69F,.55F,.43F,1},{.82F,.78F,.68F,1},{.48F,.43F,.38F,1},
            {.29F,.35F,.37F,1},{.48F,.43F,.37F,1},{.68F,.47F,.31F,1},
            {.78F,.74F,.66F,1}},
        {"charcoal-zinc","Charcoal zinc",.75F,
            {.48F,.52F,.53F,1},{.75F,.77F,.74F,1},{.35F,.38F,.39F,1},
            {.25F,.33F,.38F,1},{.43F,.46F,.46F,1},{.62F,.66F,.62F,1},
            {.75F,.77F,.74F,1}},
        {"sage-cladding","Sage cladding",.90F,
            {.59F,.69F,.61F,1},{.83F,.84F,.75F,1},{.40F,.49F,.43F,1},
            {.28F,.39F,.41F,1},{.40F,.52F,.43F,1},{.62F,.72F,.55F,1},
            {.83F,.84F,.75F,1}},
        {"sand-concrete","Sand concrete",.75F,
            {.79F,.75F,.64F,1},{.55F,.62F,.65F,1},{.48F,.53F,.54F,1},
            {.30F,.39F,.43F,1},{.52F,.54F,.49F,1},{.70F,.64F,.48F,1},
            {.79F,.75F,.64F,1}},
    }};
    const auto lower=[](std::string text) {
        std::transform(text.begin(),text.end(),text.begin(),[](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        return text;
    };
    const auto& palettes=document.growable.use==GrowableBuildingUse::Industrial ?
        industrial_palettes : urban_palettes;
    for (const auto& palette:palettes) {
        AssetAppearanceVariant variant;
        variant.id=palette.id;
        variant.name=palette.name;
        variant.weight=palette.weight;
        for (std::size_t slot=0U;slot<document.materials.size();++slot) {
            const auto& base=document.materials[slot];
            const auto name=lower(base.name);
            const auto has=[&name](std::string_view token) {
                return name.find(token)!=std::string::npos;
            };
            if (has("sign") || has("brand") || has("letter") ||
                has("advert") || has("lobby glazing")) continue;
            // Business identity and the deliberately warm street lobby stay
            // authored; the main mass still follows its coherent palette.
            const std::array<float,4>* color=nullptr;
            if (has("podium stone")) color=&palette.podium;
            else if (has("roof") || has("waterproof")) color=&palette.roof;
            else if (has("frame") || has("sash") || has("mullion")) color=&palette.trim;
            else if (has("glass") || has("glazing") || has("window")) color=&palette.glass;
            else if (has("secondary") && (has("facade") || has("wall") ||
                has("cladding"))) color=&palette.secondary;
            else if (has("facade") || has("wall") || has("cladding") ||
                has("brick")) color=&palette.primary;
            else if (has("accent") || has("ceramic")) color=&palette.accent;
            else if (has("trim") || has("metal")) color=&palette.trim;
            if (color==nullptr) continue;
            auto material=base;
            const float blend=has("accent") || has("ceramic") ? .45F : 1.0F;
            for (unsigned channel=0U;channel<3U;++channel)
                material.base_color[channel]=std::lerp(base.base_color[channel],
                    (*color)[channel],blend);
            variant.overrides.push_back({static_cast<std::uint16_t>(slot),
                std::move(material)});
        }
        if (!variant.overrides.empty())
            document.appearances.push_back(std::move(variant));
    }
}

} // namespace

static std::vector<PublishedBuildingAsset> make_legacy_builtin_buildings() {
    std::vector<PublishedBuildingAsset> result;
    result.reserve(definitions.size()+24U);
    for (std::size_t index = 0U; index < definitions.size(); ++index) {
        auto document = make_document(definitions[index], index);
        if (index == 8U) {
            rebuild_greengrocer(document);
            result.push_back({{document.id, 1U}, std::move(document)});
            continue;
        }
        if (index == 9U) {
            rebuild_retro_cafe(document);
            result.push_back({{document.id, 1U}, std::move(document)});
            continue;
        }
        if (is_japan_large_facility(index)) {
            rebuild_japan_large_facility(document, index);
            apply_urban_surface_materials(document);
            result.push_back({{document.id, 1U}, std::move(document)});
            continue;
        }
        rebuild_kansa_building(document, index);
        detail_urban_sidewalls(document,index);
        detail_urban_expression(document,index);
        apply_urban_surface_materials(document);
        apply_business_identity(document,index);
        result.push_back({{document.id, 1U}, std::move(document)});
    }
    for(std::size_t index=58U;index<=60U;++index) {
        auto document=make_japan_commercial_anchor(index);
        rebuild_kansa_building(document, index);
        detail_urban_expression(document,index);
        apply_urban_surface_materials(document);
        apply_business_identity(document,index);
        result.push_back({{document.id,1U},std::move(document)});
    }
    for(std::size_t index=61U;index<=72U;++index) {
        auto document=make_urban_block_building(index);
        detail_urban_expression(document,index);
        apply_urban_surface_materials(document);
        apply_business_identity(document,index);
        result.push_back({{document.id,1U},std::move(document)});
    }
    for(std::size_t index=73U;index<=80U;++index) {
        auto document=make_metropolitan_building(index);
        apply_urban_surface_materials(document);
        apply_metropolitan_material_expression(document);
        result.push_back({{document.id,1U},std::move(document)});
    }
    {
        auto document=piloti_house::document();
        result.push_back({{document.id,1U},std::move(document)});
    }
    for (auto& asset:result)
        if (asset.document.name != "Corner Grocery" && !piloti_house::owns_lot(asset.document))
            apply_builtin_appearance_presets(asset.document);
    return result;
}

static void replace_photo_detached_buildings(std::vector<PublishedBuildingAsset>& assets) {
    // Reuse the four stable slots/UUIDs with a new immutable revision. In
    // particular, do not grow old occupied parcels to the new site dimensions.
    for(const auto index:photo_detached_houses::indices) {
        auto document=photo_detached_houses::document(index);
        assets[index]={{document.id,3U},std::move(document)};
    }
    auto kawara=first4_baseline_house::document();
    assets[0]={{kawara.id,2U},std::move(kawara)};
    auto colonnade=photo_house_2::document();
    assets[2]={{colonnade.id,2U},std::move(colonnade)};
    auto ochre=photo_house_36::document();
    assets[36]={{ochre.id,2U},std::move(ochre)};
    auto eaves_villa=photo_house_3::document();
    assets[3]={{eaves_villa.id,3U},std::move(eaves_villa)};
    auto tile_estate=photo_house_4::document();
    assets[4]={{tile_estate.id,3U},std::move(tile_estate)};
}

static void append_older_neighborhood_buildings(std::vector<PublishedBuildingAsset>& catalog) {
    for(const auto slot:older_neighborhood::indices) {
        auto document=older_neighborhood::document(slot);
        catalog.push_back({{document.id,1U},std::move(document)});
    }
}

static void replace_residential_buildings(std::vector<PublishedBuildingAsset>& catalog) {
    for(const auto slot:residential_rebuilds::indices) {
        auto document=residential_rebuilds::document(slot);
        catalog[slot]={{document.id,2U},std::move(document)};
    }
}

static void rebuild_industrial_buildings(std::vector<PublishedBuildingAsset>& catalog) {
    for(const auto slot:industrial_rebuilds::indices) {
        auto document=slot==15?industrial_rebuilds::with_appearances(first4_baseline_industrial::document(slot)):industrial_rebuilds::document(slot);
        PublishedBuildingAsset asset{{document.id,slot==15?4U:slot<84?3U:2U},std::move(document)};
        if(slot<84)catalog[slot]=std::move(asset);
        else catalog.push_back(std::move(asset));
    }
}

static void rebuild_low_office_buildings(std::vector<PublishedBuildingAsset>& catalog) {
    for(const auto slot:low_office_rebuilds::indices) {
        auto document=low_office_rebuilds::document(slot);
        catalog[slot]={{document.id,2U},std::move(document)};
    }
}

static void rebuild_medium_office_buildings(std::vector<PublishedBuildingAsset>& catalog) {
    for(const auto slot:medium_office_rebuilds::indices) {
        auto document=medium_office_rebuilds::document(slot);
        catalog[slot]={{document.id,2U},std::move(document)};
    }
}

static void rebuild_high_office_buildings(std::vector<PublishedBuildingAsset>& catalog) {
    for(const auto slot:high_office_rebuilds::indices) {
        auto document=high_office_rebuilds::document(slot);
        catalog[slot]={{document.id,2U},std::move(document)};
    }
}

static void rebuild_grocery_building(std::vector<PublishedBuildingAsset>& catalog) {
    auto document=catalog[8].document;
    grocery_rebuild::rebuild(document);
    catalog[8]={{document.id,2U},std::move(document)};
}

static void rebuild_grocery_operations(std::vector<PublishedBuildingAsset>& catalog) {
    auto document=catalog[8].document;
    grocery_operations::rebuild(document);
    catalog[8]={{document.id,3U},std::move(document)};
}

static void rebuild_grocery_wear(std::vector<PublishedBuildingAsset>& catalog) {
    auto document=catalog[8].document;
    grocery_wear::rebuild(document);
    catalog[8]={{document.id,4U},std::move(document)};
}

static void rebuild_grocery_merchandising(std::vector<PublishedBuildingAsset>& catalog) {
    auto document=catalog[8].document;
    grocery_merchandising::rebuild(document);
    catalog[8]={{document.id,5U},std::move(document)};
}

static void rebuild_grocery_market_finish(std::vector<PublishedBuildingAsset>& catalog) {
    auto document=catalog[8].document;
    first4_baseline_grocery::rebuild(document);
    catalog[8]={{document.id,6U},std::move(document)};
}

static void rebuild_cafe_refinement(std::vector<PublishedBuildingAsset>& catalog) {
    auto document=catalog[9].document;
    cafe_refinement::rebuild(document);
    catalog[9]={{document.id,2U},std::move(document)};
}

static void rebuild_daily_shops(std::vector<PublishedBuildingAsset>& catalog) {
    for(const auto slot:daily_shops::indices) {
        auto document=daily_shops::document(slot);
        if(slot==catalog.size())catalog.push_back({{document.id,daily_shops::revision(slot)},std::move(document)});
        else catalog[slot]={{document.id,daily_shops::revision(slot)},std::move(document)};
    }
}

static void rebuild_medium_commercial(std::vector<PublishedBuildingAsset>& catalog) {
    for(const auto slot:medium_commercial::indices) {
        auto document=medium_commercial::document(slot);
        catalog[slot]={{document.id,medium_commercial::revision(slot)},std::move(document)};
    }
}

static void rebuild_high_commercial(std::vector<PublishedBuildingAsset>& catalog) {
    for(const auto slot:high_commercial::indices) {
        auto document=high_commercial::document(slot);
        catalog[slot]={{document.id,high_commercial::revision(slot)},std::move(document)};
    }
}

static void apply_first4_pass1_buildings(std::vector<PublishedBuildingAsset>& catalog) {
    auto house=first4_pass1_house::document();
    house.provenance += "; first4 reference house v1";
    catalog[0]={{house.id,3U},std::move(house)};
    auto grocery=first4_pass1_grocery::document();
    catalog[8]={{grocery.id,8U},std::move(grocery)};
    auto workshop=industrial_rebuilds::with_appearances(first4_pass1_industrial::document(15));
    catalog[15]={{workshop.id,5U},std::move(workshop)};
}
static void apply_first4_reference_buildings(std::vector<PublishedBuildingAsset>& catalog) {
    auto house=photo_house_0::document();
    house.provenance += "; first4 reference house v1; first4 reference pass2";
    catalog[0]={{house.id,4U},std::move(house)};
    auto grocery=grocery_market_finish::document();
    grocery.provenance += "; first4 reference pass2";
    catalog[8]={{grocery.id,9U},std::move(grocery)};
    auto workshop=industrial_rebuilds::with_appearances(industrial_small::document(15));
    workshop.provenance += "; first4 reference pass2";
    catalog[15]={{workshop.id,6U},std::move(workshop)};
}

// Archive hooks run at the same construction boundaries as the original reset
// path. Palette-only construction skips the historical grocery refinement and
// first4 pass1: both are superseded before the returned palette is published.
static void archive_original_builtin_revisions(
    const std::vector<PublishedBuildingAsset>& assets,
    std::vector<PublishedBuildingAsset>& legacy_revisions) {
    for(const auto slot:high_commercial::indices)legacy_revisions.push_back(assets[slot]);
    auto galleria_revision2=high_commercial::revision2_document(32);
    legacy_revisions.push_back({{galleria_revision2.id,2U},std::move(galleria_revision2)});
    auto ekimae_revision2=high_commercial::revision2_document(45);
    legacy_revisions.push_back({{ekimae_revision2.id,2U},std::move(ekimae_revision2)});
    for(const auto slot:medium_commercial::indices)legacy_revisions.push_back(assets[slot]);
    for(const auto slot:daily_shops::indices)if(slot<assets.size())legacy_revisions.push_back(assets[slot]);
    legacy_revisions.push_back(assets[9]); // Frozen cafe revision1, including palettes.
    legacy_revisions.push_back(assets[8]);
    for(const auto slot:high_office_rebuilds::indices)legacy_revisions.push_back(assets[slot]);
    for(const auto slot:medium_office_rebuilds::indices)legacy_revisions.push_back(assets[slot]);
    for(const auto slot:low_office_rebuilds::indices)legacy_revisions.push_back(assets[slot]);
    for(const auto slot:industrial_rebuilds::replaced_indices)legacy_revisions.push_back(assets[slot]);
    auto workshop_revision2=industrial_rebuilds::with_appearances(industrial_small::revision2_workshop_document());
    legacy_revisions.push_back({{workshop_revision2.id,2U},std::move(workshop_revision2)});
    auto workshop_revision3=industrial_rebuilds::with_appearances(industrial_small::revision3_workshop_document());
    legacy_revisions.push_back({{workshop_revision3.id,3U},std::move(workshop_revision3)});
    for(const auto slot:industrial_rebuilds::indices)if(slot!=15) {
        auto previous=industrial_rebuilds::previous_document(slot);
        legacy_revisions.push_back({{previous.id,slot<84?2U:1U},std::move(previous)});
    }
    for(const auto slot:residential_rebuilds::indices)legacy_revisions.push_back(assets[slot]);
    legacy_revisions.push_back(assets[0]);
    legacy_revisions.push_back(assets[2]);
    legacy_revisions.push_back(assets[36]);
    legacy_revisions.push_back(assets[3]);
    legacy_revisions.push_back(assets[4]);
    auto eaves_revision2=photo_house_3::revision2::document();
    legacy_revisions.push_back({{eaves_revision2.id,2U},std::move(eaves_revision2)});
    auto yamate_revision2=photo_house_4::revision2::document();
    legacy_revisions.push_back({{yamate_revision2.id,2U},std::move(yamate_revision2)});
    for(const auto index:photo_detached_houses::indices) {
        legacy_revisions.push_back(assets[index]);
        auto charcoal=photo_detached_houses::revision2_document(index);
        legacy_revisions.push_back({{charcoal.id,2U},std::move(charcoal)});
    }
}

static void archive_previous_commercial_revisions(
    std::vector<PublishedBuildingAsset>& legacy_revisions) {
    for(const auto slot:daily_shops::indices)if(daily_shops::revision(slot)>daily_shops::previous_revision(slot)){
        auto old=daily_shops::previous_document(slot);
        legacy_revisions.push_back({{old.id,daily_shops::previous_revision(slot)},std::move(old)});
    }
    for(const auto slot:medium_commercial::indices)if(medium_commercial::revision(slot)>2U){
        auto old=medium_commercial::document_revision2(slot);
        legacy_revisions.push_back({{old.id,2U},std::move(old)});
    }
    for(const auto slot:high_commercial::indices)if(high_commercial::reference_improved(slot)){
        auto old=high_commercial::previous_document(slot);
        legacy_revisions.push_back({{old.id,high_commercial::previous_revision(slot)},std::move(old)});
    }
}

static std::vector<PublishedBuildingAsset> register_builtin_buildings(
    BuiltinBuildingRevisions revisions,
    std::vector<PublishedBuildingAsset>* legacy_revisions = nullptr,
    GeneratedBuildingMode requested_mode = GeneratedBuildingMode::Environment) {
    auto result=make_legacy_builtin_buildings();
    const auto archive_slot=[&](std::size_t slot) {
        if(legacy_revisions)legacy_revisions->push_back(result[slot]);
    };
    if(legacy_revisions)archive_original_builtin_revisions(result,*legacy_revisions);
    replace_photo_detached_buildings(result);
    replace_residential_buildings(result);
    append_older_neighborhood_buildings(result);
    archive_slot(82);
    rebuild_industrial_buildings(result);
    rebuild_low_office_buildings(result);
    rebuild_medium_office_buildings(result);
    rebuild_high_office_buildings(result);
    rebuild_grocery_building(result);
    archive_slot(8); // Frozen revision 2 geometry, materials and lot.
    rebuild_grocery_operations(result);
    archive_slot(8); // Frozen revision 3 operations and materials.
    rebuild_grocery_wear(result);
    archive_slot(8); // Frozen revision 4 surface wear and operations.
    rebuild_grocery_merchandising(result);
    archive_slot(8); // Frozen revision 5 merchandising.
    rebuild_grocery_market_finish(result);
    rebuild_cafe_refinement(result);
    for(const std::size_t slot:{8U,9U}) {
        // Grocery revision 7 belongs only to the archived construction path.
        // Both paths feed the successor the same frozen cafe revision 3.
        if(slot==8U && !legacy_revisions)continue;
        archive_slot(slot);
        low_commercial_refinement::rebuild(result[slot].document,slot);
        ++result[slot].revision.revision;
    }
    if(legacy_revisions)archive_previous_commercial_revisions(*legacy_revisions);
    rebuild_daily_shops(result);
    rebuild_medium_commercial(result);
    if(legacy_revisions) {
        auto minamo_revision3=high_commercial::reference_document(46);
        legacy_revisions->push_back({{minamo_revision3.id,3U},std::move(minamo_revision3)});
        auto gojo_revision3=high_commercial::previous_document(45);
        legacy_revisions->push_back({{gojo_revision3.id,3U},std::move(gojo_revision3)});
    }
    rebuild_high_commercial(result);
    if(legacy_revisions) {
        for(const std::size_t slot:{0U,8U,15U})archive_slot(slot);
        apply_first4_pass1_buildings(result);
        for(const std::size_t slot:{0U,8U,15U})archive_slot(slot);
    }
    apply_first4_reference_buildings(result);
    if(revisions==BuiltinBuildingRevisions::Current)
        reference_batch::apply_catalog(result,legacy_revisions);
    if(revisions==BuiltinBuildingRevisions::Current) {
        std::string mode;
#ifdef _MSC_VER
        char* raw=nullptr; std::size_t length=0;
        if(_dupenv_s(&raw,&length,"METROPLEX_GENERATED_BUILDINGS")==0 && raw) { mode=raw; std::free(raw); }
#else
        if(const char* raw=std::getenv("METROPLEX_GENERATED_BUILDINGS")) mode=raw;
#endif
        if(requested_mode != GeneratedBuildingMode::Environment) {
            mode = requested_mode == GeneratedBuildingMode::Off ? "off" :
                requested_mode == GeneratedBuildingMode::Mix ? "mix" : "only";
        }
        if(!mode.empty() && mode!="off" && mode!="mix" && mode!="only")
            core::log(core::LogLevel::Warning,"Unknown METROPLEX_GENERATED_BUILDINGS value; using only");
        if(mode!="off") {
            std::vector<PublishedBuildingAsset> generated;
            std::vector<procgen::ValidationIssue> issues;
            const auto specs=procgen::load_builtin_specs(&issues);
            for(const auto& issue:issues) core::log(core::LogLevel::Warning,"Procedural building spec "+issue.path+": "+issue.message);
            for(const auto& family:specs) {
              for(unsigned variant=0;variant<family.variants_count;++variant) {
                const auto& spec=variant==0 ? family : family.resolved_variants.at(variant-1U);
                auto document=procgen::generate_building(spec);
                const AssetRevision rev{document.id,spec.revision};
                const auto collides=[&](const PublishedBuildingAsset& old){return old.revision.id==rev.id;};
                if(std::any_of(result.begin(),result.end(),collides) ||
                    (legacy_revisions && std::any_of(legacy_revisions->begin(),legacy_revisions->end(),collides)) ||
                    std::any_of(generated.begin(),generated.end(),collides))
                    throw std::runtime_error("procedural building UUID collision: "+spec.id);
                generated.push_back({rev,std::move(document)});
              }
            }
            if(mode!="mix") {
                auto is_replaced=[&](const PublishedBuildingAsset& old) {
                    const auto& g=old.document.growable;
                    return std::any_of(generated.begin(),generated.end(),[&](const auto& next) {
                        const auto& n=next.document.growable;
                        return g.enabled && n.use==g.use && n.density==g.density && n.level==g.level;
                    });
                };
                if(legacy_revisions) for(const auto& old:result) if(is_replaced(old)) legacy_revisions->push_back(old);
                result.erase(std::remove_if(result.begin(),result.end(),is_replaced),result.end());
            }
            result.insert(result.end(),std::make_move_iterator(generated.begin()),std::make_move_iterator(generated.end()));
        }
        if (legacy_revisions) {
            for (const auto& family : procgen::load_archived_specs()) {
                const auto add_revision = [&](const procgen::BuildingSpec& spec) {
                    auto document = procgen::generate_building(spec);
                    const AssetRevision revision{document.id, spec.revision};
                    legacy_revisions->push_back({revision, std::move(document)});
                };
                add_revision(family);
                for (const auto& variant : family.resolved_variants) add_revision(variant);
            }
        }
    }
    return result;
}

std::vector<PublishedBuildingAsset> make_builtin_growable_buildings(BuiltinBuildingRevisions revisions) {
    return register_builtin_buildings(revisions);
}

std::vector<PublishedBuildingAsset> make_builtin_growable_buildings(
    BuiltinBuildingRevisions revisions, GeneratedBuildingMode mode) {
    return register_builtin_buildings(revisions, nullptr, mode);
}

void GrowableBuildingCatalog::reset_to_builtins(BuiltinBuildingRevisions revisions) {
    reset_to_builtins(revisions, GeneratedBuildingMode::Environment);
}

void GrowableBuildingCatalog::reset_to_builtins(BuiltinBuildingRevisions revisions, GeneratedBuildingMode mode) {
    auto next=std::make_shared<Data>();
    next->assets=register_builtin_buildings(revisions,&next->legacy_revisions,mode);
    rebuild_revision_index(*next);
    data_=std::move(next);
}

void GrowableBuildingCatalog::append(const PublishedAssetCatalog& catalog) {
    auto next=std::make_shared<Data>(data());
    auto& assets_=next->assets;
    auto& legacy_revisions_=next->legacy_revisions;
    for (const auto revision : catalog.revisions()) {
        const auto* document = catalog.resolve(revision);
        if (document == nullptr || !document->growable.enabled) continue;
        const auto historical=std::find_if(legacy_revisions_.begin(),legacy_revisions_.end(),
            [&](const auto& item){return item.revision==revision;});
        if(historical!=legacy_revisions_.end()) {
            historical->document=*document;
            continue;
        }
        const auto existing = std::find_if(assets_.begin(), assets_.end(), [&](const auto& item) {
            return item.revision == revision;
        });
        if (existing == assets_.end()) assets_.push_back({revision, *document});
        else existing->document = *document;
    }
    reference_batch::apply_published(assets_,legacy_revisions_);
    rebuild_revision_index(*next);
    data_=std::move(next);
}

static bool revision_less(const AssetRevision& left, const AssetRevision& right) noexcept {
    if (left.id.words != right.id.words) return left.id.words < right.id.words;
    return left.revision < right.revision;
}

void GrowableBuildingCatalog::rebuild_revision_index(Data& data) {
    const auto& assets_=data.assets;
    auto& revision_index_=data.revision_index;
    revision_index_.resize(assets_.size());
    for (std::size_t i = 0; i < assets_.size(); ++i) revision_index_[i] = i;
    std::stable_sort(revision_index_.begin(), revision_index_.end(), [&](auto left, auto right) {
        return revision_less(assets_[left].revision, assets_[right].revision);
    });
}

std::optional<GrowableBuildingSelection> GrowableBuildingCatalog::select(
    GrowableBuildingUse use, GrowableBuildingDensity density, std::uint8_t level,
    float site_width, float site_depth, std::uint64_t variation_seed,
    float site_x, float site_z) const {
    const auto& assets_=data().assets;
    struct Candidate { const PublishedBuildingAsset* asset; float scale; };
    const bool located = std::isfinite(site_x) && std::isfinite(site_z);
    std::vector<Candidate> candidates;
    for (const auto& asset : assets_) {
        const auto& metadata = asset.document.growable;
        if (!metadata.enabled || metadata.use != use || metadata.density != density ||
            metadata.level != level ||
            metadata.road_frontage * metadata.minimum_scale > site_width) continue;
        const auto fit_scale = std::min(site_width / metadata.footprint_width,
            site_depth / metadata.footprint_depth);
        if (!std::isfinite(fit_scale) || fit_scale < metadata.minimum_scale)
            continue;
        // A site larger than the maximum authored scale is still a valid site:
        // keep a yard/setback around the building instead of rejecting it.
        const auto scale = std::min(fit_scale, metadata.maximum_scale);
        candidates.push_back({&asset, scale});
    }
    if (candidates.empty()) return {};
    if ((density == GrowableBuildingDensity::Medium ||
            (located && density == GrowableBuildingDensity::High) ||
            (density == GrowableBuildingDensity::Low &&
                (use == GrowableBuildingUse::Commercial || use == GrowableBuildingUse::Office))) &&
        (site_width > site_depth * 1.10F ||
            (located && (density == GrowableBuildingDensity::Medium ||
                density == GrowableBuildingDensity::High)))) {
        const auto occupied_area = [](const Candidate& c) {
            const auto& g = c.asset->document.growable;
            return g.footprint_width * g.footprint_depth * c.scale * c.scale;
        };
        float best_area = 0.0F;
        for (const auto& candidate : candidates)
            best_area = std::max(best_area, occupied_area(candidate));
        // Keep variation among similarly fitting assets, not a narrow plan
        // leaving half an urban lot empty. Square/deep station plots need the
        // same fit comparison as broad plots: a slender plan can otherwise
        // consume a whole authoritative lot while occupying only one axis.
        // Existing bindings stay saved; authored maximum scales still apply.
        candidates.erase(std::remove_if(candidates.begin(), candidates.end(),
            [&](const Candidate& c) {
                // Retain a bounded accent population of slender high-rise
                // families. The other seven addresses prefer a full site;
                // even an accent must occupy half the best compatible plan.
                const bool slender_accent = located && density == GrowableBuildingDensity::High &&
                    (mix64(variation_seed ^ 0x534C454E444552ULL) & 7U) == 0U;
                return occupied_area(c) < best_area * (slender_accent ? .50F : located ? .84F : .78F);
            }),
            candidates.end());
    }
    std::sort(candidates.begin(), candidates.end(), [](const auto& left, const auto& right) {
        if (left.asset->revision.id.words != right.asset->revision.id.words)
            return left.asset->revision.id.words < right.asset->revision.id.words;
        return left.asset->revision.revision < right.asset->revision.revision;
    });
    // Stable address phases favour different families on nearby frontages.
    // Every compatible candidate keeps a nonzero ticket weight: rare authored
    // shops remain reachable, even at one fixed address across world seeds.
    // Incommensurate cell sizes avoid aliasing with common 10/15/20 m lots.
    const auto pool_count = std::min<std::size_t>(3U, candidates.size());
    const auto phase = located && pool_count > 1U ? static_cast<std::size_t>(
        (static_cast<std::uint64_t>(static_cast<std::int64_t>(
            std::floor(static_cast<double>(site_x) / 7.0))) +
            2U * static_cast<std::uint64_t>(static_cast<std::int64_t>(
            std::floor(static_cast<double>(site_z) / 11.0)))) % pool_count) : 0U;
    // Most ordinary mid-rise frontages should read as a continuous street
    // wall. Keep sculpted/paired/stepped families available as accents instead
    // of giving every silhouette equal visual prominence. Existing bindings
    // remain authoritative; only newly selected assets use these weights.
    // Stable neighbourhoods prefer one of several silhouette families, while
    // the parcel seed keeps adjacent buildings from becoming a copied row.
    // These coordinates choose a persisted asset binding without altering lots.
    const auto district_key = located ? mix64(
        static_cast<std::uint64_t>(static_cast<std::int64_t>(
            std::floor(static_cast<double>(site_x) / 180.0))) *
            0x9E3779B97F4A7C15ULL ^
        static_cast<std::uint64_t>(static_cast<std::int64_t>(
            std::floor(static_cast<double>(site_z) / 180.0))) *
            0xBF58476D1CE4E5B9ULL) : 0U;
    const auto neighbourhood = static_cast<unsigned>(district_key % 3U);
    const auto street_weight = [density, site_width, site_depth, neighbourhood, located](
        const Candidate& candidate) -> std::size_t {
        if (!located && density != GrowableBuildingDensity::Medium) return 1U;
        const auto& g = candidate.asset->document.growable;
        const float occupied_width = g.footprint_width * candidate.scale;
        const float occupied_depth = g.footprint_depth * candidate.scale;
        const float coverage = occupied_width * occupied_depth /
            std::max(1.0F, site_width * site_depth);
        const bool broad = occupied_width >= 12.0F &&
            occupied_width >= occupied_depth * 1.08F;
        if (density == GrowableBuildingDensity::High) {
            if (neighbourhood == 0U) return broad ? 5U : 2U;
            if (neighbourhood == 1U) return broad ? 3U : 4U;
            return coverage >= .60F ? 5U : 1U;
        }
        if (density != GrowableBuildingDensity::Medium) return 1U;
        const auto& objects=candidate.asset->document.objects;
        const auto has=[&objects](const char* name) {
            return std::any_of(objects.begin(),objects.end(),[name](const auto& object) {
                return object.name==name;
            });
        };
        const bool calm_commercial=has("Continuous shopfront") &&
            !has("Commercial medium upper setback") &&
            !has("Commercial rounded corner core") && !has("Commercial medium side wing");
        const bool calm_office=has("Office tower") && !has("Office crown") &&
            !has("Office medium paired wing") && !has("Office service spine");
        if (located && neighbourhood == 0U && broad) return 6U;
        if (located && neighbourhood == 2U && coverage >= .60F) return 5U;
        return calm_commercial || calm_office ? 4U : 1U;
    };
    const auto selection_weight = [&](const Candidate& candidate,
        std::size_t index) -> std::size_t {
        const bool metropolitan_landmark = located &&
            density == GrowableBuildingDensity::High &&
            candidate.asset->document.provenance.starts_with(
                "Metroplex metropolitan architecture ");
        // The eight metropolitan models are named landmarks. Their broad
        // footprints and the ordinary address-phase bonus together make an
        // identical brand repeat on adjacent CBD lots. Keep each compatible
        // model reachable with one ticket; give the street-wall bonus only to
        // unbranded buildings that can fill the rest of the grid.
        if (metropolitan_landmark) return 1U;
        return street_weight(candidate) *
            (located && index % pool_count == phase ? 6U : 1U);
    };
    std::size_t total_weight=0U;
    for (std::size_t index=0U; index<candidates.size(); ++index)
        total_weight += selection_weight(candidates[index],index);
    auto ticket=static_cast<std::size_t>(mix64(variation_seed)%total_weight);
    const Candidate* selected_candidate=&candidates.back();
    for (std::size_t index=0U; index<candidates.size(); ++index) {
        const auto& candidate=candidates[index];
        const auto weight=selection_weight(candidate,index);
        if (ticket<weight) { selected_candidate=&candidate; break; }
        ticket-=weight;
    }
    const auto& selected=*selected_candidate;
    return GrowableBuildingSelection{selected.asset->revision, selected.scale};
}

const AssetDocument* GrowableBuildingCatalog::resolve(const AssetRevision& revision) const noexcept {
    const auto& values=data();
    const auto& assets_=values.assets;
    const auto& legacy_revisions_=values.legacy_revisions;
    const auto& revision_index_=values.revision_index;
    const auto found = std::lower_bound(revision_index_.begin(), revision_index_.end(), revision,
        [&](std::size_t index, const AssetRevision& key) {
        return revision_less(assets_[index].revision, key);
    });
    if(found!=revision_index_.end() && assets_[*found].revision==revision)
        return &assets_[*found].document;
    const auto historical=std::find_if(legacy_revisions_.begin(),legacy_revisions_.end(),
        [&](const auto& item){return item.revision==revision;});
    return historical==legacy_revisions_.end()?nullptr:&historical->document;
}

} // namespace metroplex::assets

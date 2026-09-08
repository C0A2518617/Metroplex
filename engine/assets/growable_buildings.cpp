#include "engine/assets/growable_buildings.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>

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

constexpr std::array<SeedDefinition, 43> definitions{{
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
    {"Metroplex Tower", GrowableBuildingUse::Office, GrowableBuildingDensity::High, 3, 13.5F, 10.0F, 36.0F, "window02_dark", "marble-wonder", {0.54F,0.64F,0.74F,1}, 2},
    {"Aurora Corporate", GrowableBuildingUse::Office, GrowableBuildingDensity::High, 3, 15.5F, 10.0F, 44.0F, "window04_dark", "granite_brown", {0.50F,0.60F,0.70F,1}, 3},

    // High-density districts need more than two silhouettes per use. These
    // six assets deliberately use the unused detail 0/1 massing contracts:
    // one stepped form and one paired-volume form for each urban use.
    {"Terrace Residence", GrowableBuildingUse::Residential, GrowableBuildingDensity::High, 3, 13.0F, 11.0F, 27.0F, "window01_dark", "roof_waterproof_concrete_01", {0.72F,0.68F,0.62F,1}, 1},
    {"Twin Court", GrowableBuildingUse::Residential, GrowableBuildingDensity::High, 3, 15.0F, 11.0F, 35.0F, "window03_dark", "roof_waterproof_concrete_01", {0.68F,0.66F,0.62F,1}, 0},
    {"Railway Galleria", GrowableBuildingUse::Commercial, GrowableBuildingDensity::High, 3, 13.0F, 11.0F, 25.0F, "window02_dark", "roof_waterproof_concrete_01", {0.66F,0.62F,0.56F,1}, 1},
    {"Civic Market Tower", GrowableBuildingUse::Commercial, GrowableBuildingDensity::High, 3, 15.0F, 11.0F, 32.0F, "window03_dark", "roof_waterproof_concrete_01", {0.60F,0.66F,0.62F,1}, 0},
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
}};

// Six narrow-lot Japanese homes retain their catalog IDs and selection sizes.
// Roof shells use the existing document OBJ path; fittings remain array-backed
// Asset Builder primitives. No second copy of the published kawara house.
AssetDocument make_low_residential_document(const SeedDefinition& d, std::size_t index) {
    const std::size_t style = index < 3U ? index : index - 33U;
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
    box("House", {0,(eave+.18F)*.5F,-.25F}, {w,eave-.18F,depth},1);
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
    box("Residential eave fascia", {-w*.5F-.10F,eave-.035F,-.25F},
        {.10F,.10F,depth+.36F},6,{2,1,1},{w+.20F,0,0});
    // Explicit roof geometry supplies its own ridge/high edge and closed ends.
    box("Foundation drip edge", {-w*.5F-.025F,.26F,-.25F},
        {.05F,.045F,depth},4,{2,1,1},{w+.05F,0,0});
    const float door_x = row ? -w*.25F : -w*.28F;
    box("Timber entrance door", {door_x,1.17F,front+.025F},
        {row ? .68F : .78F,1.98F,.075F},3,{row ? 2U : 1U,1,1},{w*.5F,0,0});
    box("Entrance door pull", {door_x+.22F,1.22F,front+.08F},
        {.04F,.32F,.06F},4,{row ? 2U : 1U,1,1},{w*.5F,0,0});
    box("Entrance step", {door_x,.13F,front+.35F},
        {row ? .88F : 1.02F,.14F,.60F},2,{row ? 2U : 1U,1,1},{w*.5F,0,0});
    box("Entrance canopy", {door_x,2.28F,front+.24F},
        {row ? 1.02F : 1.15F,.09F,.52F},0,{row ? 2U : 1U,1,1},{w*.5F,0,0});
    // Each opening has a shallow surround, glass and a physical meeting rail.
    const auto front_window = [&](std::string name, float x, float y, float width,
        float height, float z, bool rear = false) {
        const float outward = rear ? -1.0F : 1.0F;
        box(name+" surround",{x,y,z+outward*.025F},{width+.12F,height+.12F,.07F},4);
        box(name+" glazing",{x,y,z+outward*.068F},{width,height,.025F},5);
        box(name+" meeting rail",{x,y,z+outward*.09F},{.045F,height,.03F},4);
        box(name+" sill",{x,y-height*.5F-.045F,z+outward*.075F},
            {width+.18F,.06F,.19F},4);
    };
    if (!row) front_window(machiya ? "Ground-floor storefront" : "Living room window",
        w*.22F,1.42F,w*(machiya ? .54F : .39F),1.08F,front);
    if (two_storey) {
        front_window("Upper front left",-w*.25F,eave-1.02F,w*.32F,1.10F,front);
        front_window("Upper front right",w*.25F,eave-1.02F,w*.32F,1.10F,front);
    }
    front_window("Rear kitchen window",w*.15F,1.66F,w*.38F,.65F,back,true);
    if (two_storey) front_window("Rear upper window",0,eave-1.02F,w*.50F,1.02F,back,true);
    const std::uint32_t floors = two_storey ? 2U : 1U;
    const float floor_spacing = two_storey ? eave-2.52F : 0.0F;
    box("Side window surrounds",{-w*.5F-.025F,1.5F,-depth*.25F-.25F},
        {.075F,1.02F,1.02F},4,{2,floors,2},{w+.05F,floor_spacing,depth*.5F});
    box("Side window glazing",{-w*.5F-.068F,1.5F,-depth*.25F-.25F},
        {.025F,.90F,.90F},5,{2,floors,2},{w+.136F,floor_spacing,depth*.5F});
    box("Side window meeting rails",{-w*.5F-.09F,1.5F,-depth*.25F-.25F},
        {.025F,.90F,.04F},4,{2,floors,2},{w+.18F,floor_spacing,depth*.5F});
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
    return doc;
}

AssetDocument make_document(const SeedDefinition& definition, std::size_t index) {
    if (definition.use == GrowableBuildingUse::Residential &&
        definition.density == GrowableBuildingDensity::Low)
        return make_low_residential_document(definition, index);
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
            upper_tint = index % 2U == 0U ?
                std::array<float, 4>{0.79F, 0.72F, 0.64F, 1.0F} :
                std::array<float, 4>{0.72F, 0.76F, 0.70F, 1.0F};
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
    const auto add_window_bays = [&](std::string name, float center_x,
        float base_y, float center_z, float width, float height, float depth) {
        // The window photographs are intentionally dark, but assigning them to
        // a complete tower face turns the aerial silhouette into a black board.
        // Keep one array-backed object, but vary the opening grammar between
        // horizontal ribbons, short vertical bays, and a punched-window grid.
        // This removes the repeated full-height barcode without introducing a
        // new material or per-window entity/draw call.
        const auto row_count = static_cast<std::uint32_t>(std::clamp(
            std::floor(height / 3.0F), 2.0F, 7.0F));
        const float row_span = std::max(0.0F, height - 2.30F);
        const float row_spacing = row_count > 1U ?
            row_span / static_cast<float>(row_count - 1U) : 0.0F;
        const auto window_grammar = index % 3U;
        constexpr std::uint16_t daytime_glazing = 6U;
        if (window_grammar == 0U) {
            add_box(std::move(name), {center_x, base_y + 1.15F,
                center_z + depth * 0.5F + 0.075F},
                {width * 0.72F, 0.48F, 0.15F}, daytime_glazing, 5U, 5U, 5U);
            document.objects.back().array_count = {1U, row_count, 1U};
            document.objects.back().array_spacing = {0.0F, row_spacing, 0.0F};
        } else if (window_grammar == 1U) {
            add_box(std::move(name), {center_x - width * 0.23F,
                base_y + height * 0.50F,
                center_z + depth * 0.5F + 0.075F},
                {width * 0.16F, height * 0.58F, 0.15F},
                daytime_glazing, 5U, 5U, 5U);
            document.objects.back().array_count = {2U, 1U, 1U};
            document.objects.back().array_spacing = {width * 0.46F, 0.0F, 0.0F};
        } else {
            add_box(std::move(name), {center_x - width * 0.24F,
                base_y + 1.15F, center_z + depth * 0.5F + 0.075F},
                {width * 0.15F, 0.62F, 0.15F}, daytime_glazing, 5U, 5U, 5U);
            document.objects.back().array_count = {2U, row_count, 1U};
            document.objects.back().array_spacing = {width * 0.48F, row_spacing, 0.0F};
        }

        // Oblique city cameras expose the side walls much more often than the
        // authored +Z frontage. Give roughly two thirds of the structured
        // urban set a low-cost side treatment, while deliberately leaving the
        // remainder plain so the skyline does not become a uniform barcode.
        // A single X-array-backed object serves both side walls: only its +/-X
        // faces use the existing window material, so this adds no material or
        // texture and keeps the authored footprint unchanged.
        constexpr float side_projection = 0.15F;
        const auto side_grammar = index % 3U;
        if (index % 6U >= 4U) {
            // A party-wall/service elevation need not pretend to have a full
            // window grid, but leaving the complete oblique face blank creates
            // the giant featureless slabs visible in Hero and Station. Four
            // shallow vertical piers add scale and a shadow break without
            // changing the authored footprint or collision envelope.
            add_box("Side service pilasters",
                {center_x - width * 0.5F - side_projection * 0.5F,
                    base_y + height * 0.49F, center_z - depth * 0.24F},
                {side_projection, height * 0.64F, depth * 0.10F},
                5U, 5U, 5U, 5U);
            auto& side_pilasters = document.objects.back();
            // Keep the same wall material on the exposed faces. The shallow
            // projection and its shadow are the cue; a contrasting texture
            // turned these into giant decorative stripes at overview scale.
            side_pilasters.face_materials[2] = 5U;
            side_pilasters.face_materials[3] = 5U;
            side_pilasters.array_count = {2U, 1U, 2U};
            side_pilasters.array_spacing = {
                width + side_projection, 0.0F, depth * 0.48F};
            return;
        }
        if (side_grammar == 0U) {
            const auto side_rows = static_cast<std::uint32_t>(std::clamp(
                std::floor(height / 4.2F), 2.0F, 4.0F));
            const auto side_span = std::max(0.0F, height - 2.60F);
            const auto side_spacing = side_rows > 1U ?
                side_span / static_cast<float>(side_rows - 1U) : 0.0F;
            add_box("Side window bays horizontal ribbons",
                {center_x - width * 0.5F - side_projection * 0.5F,
                    base_y + 1.30F, center_z - depth * 0.04F},
                {side_projection, 0.38F, depth * 0.62F}, 5U, 5U, 5U, 5U);
            auto& side_bays = document.objects.back();
            side_bays.face_materials[2] = daytime_glazing;
            side_bays.face_materials[3] = daytime_glazing;
            side_bays.array_count = {2U, side_rows, 1U};
            side_bays.array_spacing = {width + side_projection, side_spacing, 0.0F};
        } else if (side_grammar == 1U) {
            add_box("Side window bays vertical strips",
                {center_x - width * 0.5F - side_projection * 0.5F,
                    base_y + height * 0.50F, center_z - depth * 0.14F},
                {side_projection, height * 0.58F, depth * 0.18F},
                5U, 5U, 5U, 5U);
            auto& side_bays = document.objects.back();
            side_bays.face_materials[2] = daytime_glazing;
            side_bays.face_materials[3] = daytime_glazing;
            side_bays.array_count = {2U, 1U, 1U};
            side_bays.array_spacing = {width + side_projection, 0.0F, 0.0F};
        } else {
            const auto side_spacing_y = height * 0.36F;
            add_box("Side window bays punched pairs",
                {center_x - width * 0.5F - side_projection * 0.5F,
                    base_y + height * 0.32F, center_z - depth * 0.22F},
                {side_projection, 0.56F, depth * 0.18F}, 5U, 5U, 5U, 5U);
            auto& side_bays = document.objects.back();
            side_bays.face_materials[2] = daytime_glazing;
            side_bays.face_materials[3] = daytime_glazing;
            side_bays.array_count = {2U, 2U, 2U};
            side_bays.array_spacing = {
                width + side_projection, side_spacing_y, depth * 0.44F};
        }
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
    case GrowableBuildingUse::Residential:
        if (definition.density == GrowableBuildingDensity::Medium) {
            constexpr float podium_height = 3.2F;
            add_box("Residential podium", {0.0F, podium_height * 0.5F, 0.0F},
                {definition.width, podium_height, definition.depth}, 5U, 5U, 1U, 2U);
            const auto upper_height = definition.height - podium_height;
            if (definition.detail == 0U) {
                // Two unequal wings leave a readable notch in the roof line.
                // Both masses sit on one street-facing podium, so this remains
                // a single building and does not create a fake internal road.
                const auto tall_x = -definition.width * 0.22F;
                add_box("Apartment courtyard wing", {tall_x,
                    podium_height + upper_height * 0.5F, -definition.depth * 0.10F},
                    {definition.width * 0.46F, upper_height,
                        definition.depth * 0.78F}, urban_mass_front, 5U, 1U, 2U);
                add_box("Apartment courtyard side wing", {definition.width * 0.22F,
                    podium_height + upper_height * 0.34F, definition.depth * 0.08F},
                    {definition.width * 0.38F, upper_height * 0.68F,
                        definition.depth * 0.58F}, 5U, 5U, 1U, 2U);
                add_window_bays("Apartment courtyard window bays", tall_x,
                    podium_height, -definition.depth * 0.10F,
                    definition.width * 0.46F, upper_height,
                    definition.depth * 0.78F);
            } else if (definition.detail == 1U) {
                // A broad, shallow walk-up slab reads differently from the
                // taller L and stepped variants even when the facade palette
                // converges at metropolitan distance.
                add_box("Apartment wing", {0.0F,
                    podium_height + upper_height * 0.5F, -definition.depth * 0.14F},
                    {definition.width * 0.92F, upper_height, definition.depth * 0.66F},
                    urban_mass_front, 5U, 1U, 2U);
                add_window_bays("Apartment slab window bays", 0.0F,
                    podium_height, -definition.depth * 0.14F,
                    definition.width * 0.92F, upper_height, definition.depth * 0.66F);
            } else if (definition.detail == 2U) {
                const auto main_x = -definition.width * 0.12F;
                add_box("Apartment wing", {main_x,
                    podium_height + upper_height * 0.5F, -definition.depth * 0.09F},
                    {definition.width * 0.60F, upper_height, definition.depth * 0.84F},
                    urban_mass_front, 5U, 1U, 2U);
                add_box("Apartment side wing", {definition.width * 0.27F,
                    podium_height + upper_height * 0.35F, definition.depth * 0.15F},
                    {definition.width * 0.36F, upper_height * 0.70F,
                        definition.depth * 0.48F}, 5U, 5U, 1U, 2U);
                add_window_bays("Apartment L-wing window bays", main_x,
                    podium_height, -definition.depth * 0.09F,
                    definition.width * 0.60F, upper_height, definition.depth * 0.84F);
            } else {
                const auto lower_height = upper_height * 0.60F;
                const auto upper_tier_height = upper_height - lower_height;
                const auto lower_x = -definition.width * 0.06F;
                add_box("Apartment lower wing", {lower_x,
                    podium_height + lower_height * 0.5F, -definition.depth * 0.03F},
                    {definition.width * 0.88F, lower_height, definition.depth * 0.82F},
                    urban_mass_front, 5U, 1U, 2U);
                add_box("Apartment wing", {definition.width * 0.10F,
                    podium_height + lower_height + upper_tier_height * 0.5F,
                    -definition.depth * 0.12F},
                    {definition.width * 0.58F, upper_tier_height,
                        definition.depth * 0.62F}, 5U, 5U, 1U, 2U);
                add_window_bays("Apartment stepped window bays", lower_x,
                    podium_height, -definition.depth * 0.03F,
                    definition.width * 0.88F, lower_height, definition.depth * 0.82F);
            }
            if (definition.detail >= 2U)
                add_round_stairwell({definition.width * 0.31F, 0.0F,
                    -definition.depth * 0.13F}, 1.9F, podium_height, upper_height * 0.76F);
            add_frontage("Residential entrance bay",
                0.30F + 0.04F * static_cast<float>(definition.detail % 4U),
                2.65F, 0.20F);
            add_canopy(0.40F, 2.75F, 0.85F);
            add_roof_equipment();
        } else {
            const auto podium_height = 4.0F;
            const auto crown_height = definition.height * 0.20F;
            const auto tower_height = definition.height - podium_height - crown_height;
            add_box("Residential podium", {0.0F, podium_height * 0.5F, 0.0F},
                {definition.width, podium_height, definition.depth}, 5U, 5U, 1U, 2U);
            const auto stepped_high = definition.detail == 1U;
            const auto paired_high = definition.detail == 0U;
            const auto main_height = stepped_high ? tower_height * 0.62F : tower_height;
            const auto main_width = definition.width *
                (stepped_high ? 0.84F : paired_high ? 0.40F : 0.62F);
            const auto main_x = paired_high ? -definition.width * 0.23F : variant_offset;
            add_box("Residential tower", {main_x,
                podium_height + main_height * 0.5F, -definition.depth * 0.08F},
                {main_width, main_height, definition.depth * 0.78F},
                urban_mass_front, 5U, 1U, 2U);
            add_window_bays("Residential tower window bays", main_x,
                podium_height, -definition.depth * 0.08F,
                main_width, main_height, definition.depth * 0.78F);
            if (stepped_high) {
                const auto upper_height = tower_height - main_height;
                add_box("Residential upper setback", {definition.width * 0.12F,
                    podium_height + main_height + upper_height * 0.5F,
                    -definition.depth * 0.15F},
                    {definition.width * 0.50F, upper_height,
                        definition.depth * 0.56F}, 5U, 5U, 1U, 2U);
            } else if (paired_high) {
                add_box("Residential paired wing", {definition.width * 0.23F,
                    podium_height + tower_height * 0.37F, definition.depth * 0.02F},
                    {definition.width * 0.38F, tower_height * 0.74F,
                        definition.depth * 0.68F}, 5U, 0U, 1U, 2U);
            } else {
                const auto wing_height = tower_height * 0.58F;
                const auto wing_side = index % 2U == 0U ? -1.0F : 1.0F;
                add_box("Residential street wing", {definition.width * 0.30F * wing_side,
                    podium_height + wing_height * 0.5F, definition.depth * 0.10F},
                    {definition.width * 0.30F, wing_height, definition.depth * 0.58F},
                    5U, 0U, 1U, 2U);
            }
            add_box("Setback crown", {-variant_offset * 0.45F,
                definition.height - crown_height * 0.5F, -definition.depth * 0.12F},
                {definition.width * 0.62F, crown_height, definition.depth * 0.62F},
                5U, 5U, 1U, 2U);
            if (!stepped_high && !paired_high)
                add_round_stairwell({definition.width * 0.31F, 0.0F,
                    definition.depth * 0.16F}, 2.2F, podium_height,
                    tower_height * 0.84F);
            add_frontage("Residential entrance bay",
                0.34F + 0.04F * static_cast<float>(definition.detail % 4U),
                3.0F, 0.22F);
            add_canopy(0.38F, 3.15F, 0.9F);
            add_roof_equipment();
        }
        break;
    case GrowableBuildingUse::Commercial:
        if (definition.density == GrowableBuildingDensity::Low) {
            add_box("Shop block", {0.0F, definition.height * 0.5F, 0.0F},
                {definition.width, definition.height, definition.depth}, 5U, 5U, 1U, 2U);
            add_frontage("Shopfront", 0.90F, std::min(2.8F, definition.height * 0.58F), 0.24F);
            add_canopy(0.96F, std::min(3.0F, definition.height * 0.64F), 0.95F);
            add_box("Parapet sign band", {0.0F, definition.height - 0.18F,
                definition.depth * 0.5F + 0.08F},
                {definition.width * 0.98F, 0.36F, 0.16F}, 4U, 4U, 4U, 4U);
            // Keep the photographic shopfront at street level, but use the
            // texture-free glazing material for the two oblique display bays.
            add_box("Shop side display bays",
                {-definition.width * 0.5F - 0.04F,
                    std::min(1.55F, definition.height * 0.35F),
                    -definition.depth * 0.10F},
                {0.08F, std::min(1.35F, definition.height * 0.30F),
                    definition.depth * 0.34F}, 5U, 5U, 5U, 5U);
            document.objects.back().face_materials[2] = 6U;
            document.objects.back().face_materials[3] = 6U;
            document.objects.back().array_count = {2U, 1U, 1U};
            document.objects.back().array_spacing = {
                definition.width + 0.08F, 0.0F, 0.0F};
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
            add_window_bays("Commercial vertical window bays", main_commercial_x,
                podium_height, commercial_z, main_commercial_width, main_upper_height,
                commercial_depth);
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
        const auto loading_bay_count = static_cast<std::uint32_t>(std::clamp(
            std::floor(hall_width / 3.5F), 2.0F, 4.0F));
        const auto loading_bay_width = std::min(2.65F,
            hall_width / (static_cast<float>(loading_bay_count) + 0.82F));
        const auto loading_bay_spacing = loading_bay_width + 0.30F;
        const auto loading_bay_span = loading_bay_spacing *
            static_cast<float>(loading_bay_count - 1U);
        add_box("Loading bay door row", {-definition.width * 0.08F -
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
            add_cylinder("Process tank", {definition.width * 0.34F,
                tank_bottom + tank_height * 0.5F, -definition.depth * 0.24F},
                {tank_diameter, tank_height, tank_diameter}, 4U, 12U);
        }
        const auto stack_height = std::max(2.2F, definition.height * 0.22F);
        add_cylinder("Exhaust stack", {definition.width * 0.28F,
            hall_height + stack_height * 0.5F, -definition.depth * 0.28F},
            {0.68F, stack_height, 0.68F}, 4U);
        break;
    }
    case GrowableBuildingUse::Office:
        if (definition.density == GrowableBuildingDensity::Low) {
            add_box("Office block", {0.0F, definition.height * 0.5F, 0.0F},
                {definition.width, definition.height, definition.depth}, 5U, 5U, 1U, 2U);
            add_frontage("Office lobby", 0.64F, 2.9F, 0.22F);
            add_canopy(0.52F, 3.05F, 0.82F);
            const auto upper_base = 2.80F;
            add_window_bays("Low office window bays", 0.0F, upper_base,
                0.0F, definition.width * 0.88F,
                std::max(2.4F, definition.height - upper_base),
                definition.depth * 0.96F);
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
            add_window_bays("Office vertical window bays", tower_x,
                podium_height, -definition.depth * 0.08F,
                definition.width * tower_width_scale, main_tower_height,
                definition.depth * tower_depth_scale);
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
    document.preview.camera = "orbit:32,24,32";
    return document;
}

std::uint64_t mix64(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

} // namespace

std::vector<PublishedBuildingAsset> make_builtin_growable_buildings() {
    std::vector<PublishedBuildingAsset> result;
    result.reserve(definitions.size());
    for (std::size_t index = 0U; index < definitions.size(); ++index) {
        auto document = make_document(definitions[index], index);
        result.push_back({{document.id, 1U}, std::move(document)});
    }
    return result;
}

void GrowableBuildingCatalog::reset_to_builtins() {
    assets_ = make_builtin_growable_buildings();
}

void GrowableBuildingCatalog::append(const PublishedAssetCatalog& catalog) {
    for (const auto revision : catalog.revisions()) {
        const auto* document = catalog.resolve(revision);
        if (document == nullptr || !document->growable.enabled) continue;
        const auto existing = std::find_if(assets_.begin(), assets_.end(), [&](const auto& item) {
            return item.revision == revision;
        });
        if (existing == assets_.end()) assets_.push_back({revision, *document});
        else existing->document = *document;
    }
}

std::optional<GrowableBuildingSelection> GrowableBuildingCatalog::select(
    GrowableBuildingUse use, GrowableBuildingDensity density, std::uint8_t level,
    float site_width, float site_depth, std::uint64_t variation_seed) const {
    struct Candidate { const PublishedBuildingAsset* asset; float scale; };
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
    std::sort(candidates.begin(), candidates.end(), [](const auto& left, const auto& right) {
        if (left.asset->revision.id.words != right.asset->revision.id.words)
            return left.asset->revision.id.words < right.asset->revision.id.words;
        return left.asset->revision.revision < right.asset->revision.revision;
    });
    const auto& selected = candidates[static_cast<std::size_t>(mix64(variation_seed) % candidates.size())];
    return GrowableBuildingSelection{selected.asset->revision, selected.scale};
}

const AssetDocument* GrowableBuildingCatalog::resolve(const AssetRevision& revision) const noexcept {
    const auto found = std::find_if(assets_.begin(), assets_.end(), [&](const auto& item) {
        return item.revision == revision;
    });
    return found == assets_.end() ? nullptr : &found->document;
}

} // namespace metroplex::assets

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

constexpr std::array<SeedDefinition, 30> definitions{{
    {"Maple Detached", GrowableBuildingUse::Residential, GrowableBuildingDensity::Low, 1, 4.0F, 6.0F, 5.0F, "brick001", "tile-roof", {0.92F,0.82F,0.70F,1}, 0},
    {"Cedar Cottage", GrowableBuildingUse::Residential, GrowableBuildingDensity::Low, 1, 4.5F, 6.5F, 5.5F, "wooddeck_whity", "kawara", {0.82F,0.88F,0.80F,1}, 1},
    {"Canal Row House", GrowableBuildingUse::Residential, GrowableBuildingDensity::Low, 1, 5.0F, 7.0F, 6.0F, "terracotta_tile_light", "tile-roof", {0.84F,0.72F,0.62F,1}, 2},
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

    {"Repair Workshop", GrowableBuildingUse::Industrial, GrowableBuildingDensity::Low, 1, 5.0F, 7.0F, 4.5F, "totan_damaged", "totan", {0.62F,0.60F,0.54F,1}, 1},
    {"Light Fabrication", GrowableBuildingUse::Industrial, GrowableBuildingDensity::Low, 1, 5.5F, 7.5F, 5.0F, "totan", "totan", {0.58F,0.66F,0.62F,1}, 2},
    {"Local Warehouse", GrowableBuildingUse::Industrial, GrowableBuildingDensity::Low, 1, 6.0F, 8.0F, 5.5F, "concrete001", "totan", {0.68F,0.66F,0.60F,1}, 3},
    {"Assembly Works", GrowableBuildingUse::Industrial, GrowableBuildingDensity::Medium, 2, 6.5F, 8.5F, 9.0F, "totan", "totan", {0.56F,0.62F,0.66F,1}, 2},
    {"Freight Processing", GrowableBuildingUse::Industrial, GrowableBuildingDensity::Medium, 2, 7.0F, 9.0F, 11.0F, "concrete001", "totan_damaged", {0.62F,0.62F,0.58F,1}, 3},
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
}};

AssetDocument make_document(const SeedDefinition& definition, std::size_t index) {
    AssetDocument document;
    document.id = make_test_asset_uuid(0x47524F5741424C45ULL + index);
    document.name = definition.name;
    document.provenance = "Metroplex built-in growable set v3";
    document.asset_type = AssetBuilderType::Building;
    const auto lot_width = std::max(7.0F, definition.width);
    const auto lot_depth = std::max(9.0F, definition.depth);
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
        case GrowableBuildingUse::Industrial: return "iron_plate";
        case GrowableBuildingUse::Office:
            return index % 2U == 0U ? "marble-wonder" : "concrete001";
        default: return "concrete001";
        }
    }();
    const bool lit_frontage = definition.use != GrowableBuildingUse::Industrial;
    constexpr std::array<const char*, 4> upper_window_textures{
        "window01_dark", "window02_dark", "window03_dark", "window04_dark"};
    const auto upper_facade_texture = window_facade ?
        upper_window_textures[(index + 1U) % upper_window_textures.size()] : accent_texture;
    auto upper_tint = facade_tint;
    upper_tint[0] = std::clamp(upper_tint[0] * 0.90F + 0.06F, 0.0F, 1.0F);
    upper_tint[1] = std::clamp(upper_tint[1] * 0.94F + 0.04F, 0.0F, 1.0F);
    upper_tint[2] = std::clamp(upper_tint[2] * 1.04F, 0.0F, 1.0F);
    const auto facade_scale = 2.85F + static_cast<float>(index % 4U) * 0.28F;
    const auto roof_tint = [&definition, index]() -> std::array<float, 4> {
        const auto variation = static_cast<float>(index % 3U) * 0.035F;
        switch (definition.use) {
        case GrowableBuildingUse::Residential:
            return definition.density == GrowableBuildingDensity::Low ?
                std::array<float, 4>{0.58F + variation, 0.52F + variation,
                    0.48F + variation, 1.0F} :
                std::array<float, 4>{0.68F + variation, 0.70F + variation,
                    0.72F + variation, 1.0F};
        case GrowableBuildingUse::Commercial:
            return {0.62F + variation, 0.61F + variation, 0.58F + variation, 1.0F};
        case GrowableBuildingUse::Industrial:
            return {0.50F + variation, 0.53F + variation, 0.56F + variation, 1.0F};
        case GrowableBuildingUse::Office:
            return {0.62F + variation, 0.67F + variation, 0.74F + variation, 1.0F};
        default: return {0.70F, 0.72F, 0.74F, 1.0F};
        }
    }();
    document.materials = {
        {"Facade", definition.facade, window_facade ? 0.16F : 0.08F,
            window_facade ? 0.46F : 0.65F,
            window_facade ? (light_facade ? 0.74F : 0.58F) : 0.0F,
            facade_tint, facade_scale},
        {"Roof", definition.roof, 0.04F, 0.82F, 0.0F, roof_tint, 3.0F},
        {"Foundation", "concrete001", 0.02F, 0.90F, 0.0F, {0.48F,0.50F,0.52F,1.0F}, 2.0F},
        {"Road frontage", frontage_texture, lit_frontage ? 0.16F : 0.18F,
            lit_frontage ? 0.38F : 0.58F, lit_frontage ? 0.78F : 0.0F,
            {0.94F,0.94F,0.92F,1.0F}, 3.0F},
        {"Architectural accent", accent_texture,
            definition.use == GrowableBuildingUse::Industrial ? 0.20F : 0.07F,
            definition.use == GrowableBuildingUse::Industrial ? 0.52F : 0.76F,
            0.0F, {0.78F,0.80F,0.82F,1.0F}, 2.8F},
        {"Secondary facade", upper_facade_texture,
            window_facade ? 0.18F : 0.08F, window_facade ? 0.42F : 0.70F,
            window_facade ? 0.62F : 0.0F, upper_tint, facade_scale * 1.08F},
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
        std::uint16_t material, std::uint32_t segments = 10U) {
        AssetObject object;
        object.id = next_id++;
        object.kind = AssetObjectKind::Cylinder;
        object.name = std::move(name);
        object.position = position;
        object.dimensions = dimensions;
        object.face_materials.fill(material);
        object.segments = segments;
        document.objects.push_back(std::move(object));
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

    const auto variant_offset = (static_cast<float>(index % 3U) - 1.0F) *
        definition.width * 0.08F;
    switch (definition.use) {
    case GrowableBuildingUse::Residential:
        if (definition.density == GrowableBuildingDensity::Low) {
            const auto wall_height = definition.height - 0.24F;
            add_box("House", {0.0F, wall_height * 0.5F, 0.0F},
                {definition.width, wall_height, definition.depth}, 0U, 0U, 1U, 2U);
            add_box("Roof eave", {0.0F, definition.height - 0.12F, 0.0F},
                {definition.width + 0.28F, 0.24F, definition.depth + 0.32F},
                1U, 1U, 1U, 1U);
            document.objects.back().rotation_degrees[2] =
                index % 3U == 0U ? 7.0F : index % 3U == 1U ? -6.0F : 0.0F;
            if (definition.detail >= 1U) {
                const auto annex_width = definition.width * 0.34F;
                add_box("Side annex", {definition.width * 0.36F,
                    definition.height * 0.25F, -definition.depth * 0.12F},
                    {annex_width, definition.height * 0.50F, definition.depth * 0.52F},
                    4U, 4U, 1U, 2U);
            }
            add_frontage("Front door and windows", 0.42F,
                std::min(2.6F, definition.height * 0.48F), 0.18F);
            if (definition.detail >= 2U) add_canopy(0.48F, 2.45F, 0.75F);
        } else if (definition.density == GrowableBuildingDensity::Medium) {
            constexpr float podium_height = 3.2F;
            add_box("Residential podium", {0.0F, podium_height * 0.5F, 0.0F},
                {definition.width, podium_height, definition.depth}, 3U, 4U, 1U, 2U);
            const auto upper_height = definition.height - podium_height;
            add_box("Apartment wing", {variant_offset,
                podium_height + upper_height * 0.5F, -definition.depth * 0.08F},
                {definition.width * (definition.detail >= 3U ? 0.76F : 0.86F),
                    upper_height, definition.depth * 0.82F}, 0U, 5U, 1U, 2U);
            add_canopy(0.40F, 2.75F, 0.85F);
            add_roof_equipment();
        } else {
            const auto podium_height = 4.0F;
            const auto crown_height = definition.height * 0.20F;
            const auto tower_height = definition.height - podium_height - crown_height;
            add_box("Residential podium", {0.0F, podium_height * 0.5F, 0.0F},
                {definition.width, podium_height, definition.depth}, 3U, 4U, 1U, 2U);
            add_box("Residential tower", {variant_offset,
                podium_height + tower_height * 0.5F, -definition.depth * 0.08F},
                {definition.width * 0.62F, tower_height, definition.depth * 0.78F},
                0U, 5U, 1U, 2U);
            const auto wing_height = tower_height * 0.58F;
            const auto wing_side = index % 2U == 0U ? -1.0F : 1.0F;
            add_box("Residential street wing", {definition.width * 0.30F * wing_side,
                podium_height + wing_height * 0.5F, definition.depth * 0.10F},
                {definition.width * 0.30F, wing_height, definition.depth * 0.58F},
                5U, 0U, 1U, 2U);
            add_box("Setback crown", {-variant_offset * 0.45F,
                definition.height - crown_height * 0.5F, -definition.depth * 0.12F},
                {definition.width * 0.62F, crown_height, definition.depth * 0.62F},
                5U, 5U, 1U, 2U);
            add_canopy(0.38F, 3.15F, 0.9F);
            add_roof_equipment();
        }
        break;
    case GrowableBuildingUse::Commercial:
        if (definition.density == GrowableBuildingDensity::Low) {
            add_box("Shop block", {0.0F, definition.height * 0.5F, 0.0F},
                {definition.width, definition.height, definition.depth}, 0U, 4U, 1U, 2U);
            add_frontage("Shopfront", 0.90F, std::min(2.8F, definition.height * 0.58F), 0.24F);
            add_canopy(0.96F, std::min(3.0F, definition.height * 0.64F), 0.95F);
            add_box("Parapet sign band", {0.0F, definition.height - 0.18F,
                definition.depth * 0.5F + 0.08F},
                {definition.width * 0.98F, 0.36F, 0.16F}, 4U, 4U, 4U, 4U);
        } else {
            const auto podium_height = definition.density == GrowableBuildingDensity::High ? 5.0F : 4.0F;
            const auto crown_height = definition.density == GrowableBuildingDensity::High ?
                definition.height * 0.18F : 0.0F;
            const auto upper_height = definition.height - podium_height - crown_height;
            add_box("Retail podium", {0.0F, podium_height * 0.5F, 0.0F},
                {definition.width, podium_height, definition.depth}, 3U, 4U, 1U, 2U);
            add_box("Commercial upper floors", {variant_offset,
                podium_height + upper_height * 0.5F, -definition.depth * 0.07F},
                {definition.width * (definition.density == GrowableBuildingDensity::High ?
                    0.66F : 0.82F), upper_height, definition.depth * 0.80F},
                0U, 5U, 1U, 2U);
            if (crown_height > 0.0F) {
                const auto wing_height = upper_height * 0.54F;
                const auto wing_side = index % 2U == 0U ? -1.0F : 1.0F;
                add_box("Commercial side wing", {definition.width * 0.31F * wing_side,
                    podium_height + wing_height * 0.5F, definition.depth * 0.08F},
                    {definition.width * 0.30F, wing_height, definition.depth * 0.60F},
                    5U, 0U, 1U, 2U);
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
        add_box("Production hall", {-definition.width * 0.08F,
            hall_height * 0.5F, 0.0F},
            {definition.width * 0.80F, hall_height, definition.depth},
            0U, 0U, 1U, 2U);
        const auto annex_width = definition.width * 0.34F;
        add_box("Service annex", {definition.width * 0.31F,
            std::min(2.2F, hall_height * 0.42F), definition.depth * 0.29F},
            {annex_width, std::min(4.4F, hall_height * 0.84F), definition.depth * 0.34F},
            3U, 4U, 1U, 2U);
        add_box("Loading canopy", {definition.width * 0.18F, 2.6F,
            definition.depth * 0.5F + 0.42F},
            {definition.width * 0.50F, 0.22F, 0.90F}, 4U, 4U, 1U, 4U);
        if (definition.density != GrowableBuildingDensity::Low) {
            const auto process_height = definition.height - hall_height * 0.30F;
            add_box("Processing block", {-definition.width * 0.14F,
                hall_height * 0.30F + process_height * 0.5F, -definition.depth * 0.13F},
                {definition.width * 0.48F, process_height, definition.depth * 0.48F},
                0U, 4U, 1U, 2U);
        }
        if (definition.detail >= 2U) {
            const auto tank_height = std::min(5.2F, std::max(3.2F, hall_height * 0.68F));
            add_cylinder("Process tank", {definition.width * 0.34F,
                tank_height * 0.5F, -definition.depth * 0.24F},
                {1.25F, tank_height, 1.25F}, 4U, 12U);
        }
        const auto stack_height = std::max(2.2F, definition.height * 0.22F);
        add_cylinder("Exhaust stack", {definition.width * 0.28F,
            hall_height + stack_height * 0.5F, -definition.depth * 0.28F},
            {0.52F, stack_height, 0.52F}, 4U);
        break;
    }
    case GrowableBuildingUse::Office:
        if (definition.density == GrowableBuildingDensity::Low) {
            add_box("Office block", {0.0F, definition.height * 0.5F, 0.0F},
                {definition.width, definition.height, definition.depth}, 0U, 5U, 1U, 2U);
            add_frontage("Office lobby", 0.64F, 2.9F, 0.22F);
            add_canopy(0.52F, 3.05F, 0.82F);
            add_roof_equipment();
        } else {
            const auto podium_height = 3.8F;
            const auto crown_height = definition.density == GrowableBuildingDensity::High ?
                definition.height * 0.20F : definition.height * 0.12F;
            const auto tower_height = definition.height - podium_height - crown_height;
            const auto tower_width_scale = definition.density == GrowableBuildingDensity::High ?
                (index % 2U == 0U ? 0.56F : 0.68F) :
                (index % 2U == 0U ? 0.64F : 0.80F);
            const auto tower_depth_scale = index % 2U == 0U ? 0.86F : 0.68F;
            add_box("Office podium", {0.0F, podium_height * 0.5F, 0.0F},
                {definition.width, podium_height, definition.depth}, 3U, 4U, 1U, 2U);
            add_box("Office tower", {variant_offset,
                podium_height + tower_height * 0.5F, -definition.depth * 0.08F},
                {definition.width * tower_width_scale, tower_height,
                    definition.depth * tower_depth_scale},
                0U, 5U, 1U, 2U);
            if (definition.density == GrowableBuildingDensity::High) {
                const auto wing_height = tower_height * 0.56F;
                const auto wing_side = index % 2U == 0U ? -1.0F : 1.0F;
                add_box("Office street wing", {definition.width * 0.30F * wing_side,
                    podium_height + wing_height * 0.5F, definition.depth * 0.10F},
                    {definition.width * 0.28F, wing_height, definition.depth * 0.58F},
                    5U, 0U, 1U, 2U);
            }
            add_box("Office crown", {-variant_offset * 0.60F,
                definition.height - crown_height * 0.5F, -definition.depth * 0.11F},
                {definition.width * 0.60F, crown_height, definition.depth * 0.58F},
                5U, 5U, 1U, 2U);
            add_frontage("Office lobby", 0.68F, 3.0F, 0.22F);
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
            metadata.level != level || metadata.road_frontage > site_width) continue;
        const auto scale = std::min(site_width / metadata.footprint_width,
            site_depth / metadata.footprint_depth);
        if (!std::isfinite(scale) || scale < metadata.minimum_scale ||
            scale > metadata.maximum_scale) continue;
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

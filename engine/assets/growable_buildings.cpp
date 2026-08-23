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
    {"Metro Residence", GrowableBuildingUse::Residential, GrowableBuildingDensity::High, 3, 7.0F, 9.0F, 30.0F, "window02_dark", "concrete001", {0.72F,0.78F,0.86F,1}, 2},
    {"Skyline Apartments", GrowableBuildingUse::Residential, GrowableBuildingDensity::High, 3, 7.5F, 9.0F, 38.0F, "window04_dark", "granite_brown", {0.68F,0.72F,0.80F,1}, 3},

    {"Corner Grocery", GrowableBuildingUse::Commercial, GrowableBuildingDensity::Low, 1, 4.5F, 6.0F, 4.5F, "window01_light", "totan", {0.88F,0.72F,0.50F,1}, 1},
    {"Neighborhood Cafe", GrowableBuildingUse::Commercial, GrowableBuildingDensity::Low, 1, 5.0F, 6.5F, 5.0F, "window03_light", "totan", {0.76F,0.66F,0.54F,1}, 2},
    {"Market Arcade", GrowableBuildingUse::Commercial, GrowableBuildingDensity::Low, 1, 5.5F, 7.0F, 6.0F, "window04_light", "concrete001", {0.80F,0.78F,0.68F,1}, 3},
    {"Central Shops", GrowableBuildingUse::Commercial, GrowableBuildingDensity::Medium, 2, 6.5F, 8.0F, 13.0F, "window01_dark", "concrete001", {0.72F,0.76F,0.78F,1}, 2},
    {"Station Mall", GrowableBuildingUse::Commercial, GrowableBuildingDensity::Medium, 2, 7.0F, 8.5F, 16.0F, "window03_dark", "totan", {0.66F,0.72F,0.76F,1}, 3},
    {"Commerce Plaza", GrowableBuildingUse::Commercial, GrowableBuildingDensity::High, 3, 7.0F, 9.0F, 28.0F, "window01_dark", "concrete001", {0.60F,0.68F,0.76F,1}, 2},
    {"Grand Department", GrowableBuildingUse::Commercial, GrowableBuildingDensity::High, 3, 7.5F, 9.0F, 34.0F, "window04_dark", "marble-wonder", {0.74F,0.70F,0.66F,1}, 3},

    {"Repair Workshop", GrowableBuildingUse::Industrial, GrowableBuildingDensity::Low, 1, 5.0F, 7.0F, 4.5F, "totan_damaged", "totan", {0.62F,0.60F,0.54F,1}, 1},
    {"Light Fabrication", GrowableBuildingUse::Industrial, GrowableBuildingDensity::Low, 1, 5.5F, 7.5F, 5.0F, "totan", "totan", {0.58F,0.66F,0.62F,1}, 2},
    {"Local Warehouse", GrowableBuildingUse::Industrial, GrowableBuildingDensity::Low, 1, 6.0F, 8.0F, 5.5F, "concrete001", "totan", {0.68F,0.66F,0.60F,1}, 3},
    {"Assembly Works", GrowableBuildingUse::Industrial, GrowableBuildingDensity::Medium, 2, 6.5F, 8.5F, 9.0F, "totan", "totan", {0.56F,0.62F,0.66F,1}, 2},
    {"Freight Processing", GrowableBuildingUse::Industrial, GrowableBuildingDensity::Medium, 2, 7.0F, 9.0F, 11.0F, "concrete001", "totan_damaged", {0.62F,0.62F,0.58F,1}, 3},
    {"Metro Foundry", GrowableBuildingUse::Industrial, GrowableBuildingDensity::High, 3, 7.0F, 9.0F, 17.0F, "totan_damaged", "totan", {0.50F,0.54F,0.56F,1}, 2},
    {"Automated Plant", GrowableBuildingUse::Industrial, GrowableBuildingDensity::High, 3, 7.5F, 9.0F, 20.0F, "window01_dark", "totan", {0.54F,0.60F,0.64F,1}, 3},

    {"Startup Studio", GrowableBuildingUse::Office, GrowableBuildingDensity::Low, 1, 4.5F, 6.5F, 6.0F, "window02_light", "concrete001", {0.74F,0.80F,0.84F,1}, 1},
    {"Civic Accountants", GrowableBuildingUse::Office, GrowableBuildingDensity::Low, 1, 5.0F, 7.0F, 7.0F, "window03_light", "concrete001", {0.80F,0.78F,0.72F,1}, 2},
    {"Design House", GrowableBuildingUse::Office, GrowableBuildingDensity::Low, 1, 5.5F, 7.5F, 8.0F, "window04_light", "marble-wonder", {0.78F,0.82F,0.80F,1}, 3},
    {"Metro Business Center", GrowableBuildingUse::Office, GrowableBuildingDensity::Medium, 2, 6.0F, 8.0F, 16.0F, "window01_dark", "concrete001", {0.62F,0.70F,0.78F,1}, 1},
    {"Harbor Offices", GrowableBuildingUse::Office, GrowableBuildingDensity::Medium, 2, 6.5F, 8.5F, 19.0F, "window02_dark", "granite_brown", {0.66F,0.70F,0.72F,1}, 2},
    {"Crescent Tech", GrowableBuildingUse::Office, GrowableBuildingDensity::Medium, 2, 7.0F, 8.5F, 22.0F, "window04_dark", "concrete001", {0.58F,0.68F,0.76F,1}, 3},
    {"Metroplex Tower", GrowableBuildingUse::Office, GrowableBuildingDensity::High, 3, 7.0F, 9.0F, 36.0F, "window02_dark", "marble-wonder", {0.54F,0.64F,0.74F,1}, 2},
    {"Aurora Corporate", GrowableBuildingUse::Office, GrowableBuildingDensity::High, 3, 7.5F, 9.0F, 44.0F, "window04_dark", "granite_brown", {0.50F,0.60F,0.70F,1}, 3},
}};

AssetDocument make_document(const SeedDefinition& definition, std::size_t index) {
    AssetDocument document;
    document.id = make_test_asset_uuid(0x47524F5741424C45ULL + index);
    document.name = definition.name;
    document.provenance = "Metroplex built-in growable set v1";
    document.asset_type = AssetBuilderType::Building;
    const auto lot_width = std::max(7.0F, definition.width);
    const auto lot_depth = std::max(9.0F, definition.depth);
    document.growable = {true, definition.use, definition.density, definition.level,
        lot_width, lot_depth, lot_width, 0.75F, 1.25F, "metroplex"};
    const bool window_facade = std::string_view(definition.facade).starts_with("window");
    document.materials = {
        {"Facade", definition.facade, window_facade ? 0.18F : 0.08F,
            window_facade ? 0.42F : 0.65F, window_facade ? 0.82F : 0.0F,
            definition.tint, 3.0F},
        {"Roof", definition.roof, 0.04F, 0.82F, 0.0F, {0.72F,0.74F,0.76F,1.0F}, 3.0F},
        {"Foundation", "concrete001", 0.02F, 0.90F, 0.0F, {0.48F,0.50F,0.52F,1.0F}, 2.0F},
    };
    AssetObject body;
    body.id = 1U;
    body.name = "Main block";
    body.position = {0.0F, definition.height * 0.5F, 0.0F};
    body.dimensions = {definition.width, definition.height, definition.depth};
    body.face_materials = {0U,0U,0U,0U,1U,2U};
    document.objects.push_back(body);
    if (definition.detail >= 1U) {
        AssetObject rooftop;
        rooftop.id = 2U;
        rooftop.name = "Roof equipment";
        rooftop.position = {definition.width * 0.18F, definition.height + 0.45F, 0.0F};
        rooftop.dimensions = {std::max(1.0F, definition.width * 0.28F), 0.9F,
            std::max(1.0F, definition.depth * 0.24F)};
        rooftop.face_materials.fill(1U);
        document.objects.push_back(rooftop);
    }
    if (definition.detail >= 2U) {
        AssetObject entrance;
        entrance.id = 3U;
        entrance.name = "Entrance canopy";
        entrance.position = {0.0F, 1.6F, definition.depth * 0.5F + 0.35F};
        entrance.dimensions = {definition.width * 0.45F, 0.35F, 0.7F};
        entrance.face_materials.fill(1U);
        document.objects.push_back(entrance);
    }
    if (definition.detail >= 3U) {
        AssetObject wing;
        wing.id = 4U;
        wing.name = "Setback wing";
        wing.position = {-definition.width * 0.20F, definition.height * 0.72F, 0.0F};
        wing.dimensions = {definition.width * 0.48F, definition.height * 0.44F,
            definition.depth * 0.72F};
        wing.face_materials = {0U,0U,0U,0U,1U,2U};
        document.objects.push_back(wing);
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

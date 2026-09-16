#include "engine/assets/asset_command.h"
#include "engine/assets/growable_buildings.h"

#include <iostream>
#include <set>
#include <string>

namespace {

#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "asset command check failed: " << #expression << '\n'; return 1; \
} } while (false)

constexpr auto create_building = R"json(
{
  "version": 1,
  "commands": [
    {"op":"new", "id":"00000001-00000002-00000003-00000004",
     "name":"AI Office", "asset_type":"building", "provenance":"AI command test"},
    {"op":"set_building", "enabled":true, "use":"office", "density":"medium",
     "level":2, "footprint":[10,8], "road_frontage":10,
     "scale_range":[0.8,1.2], "theme":"metroplex"},
    {"op":"upsert_material", "name":"Facade", "texture":"window01_dark",
     "reflectivity":0.08, "roughness":0.62, "color":[1,1,1,1], "texture_scale_m":4,
     "alpha_mode":"mask", "alpha_cutoff":0.42, "double_sided":true},
    {"op":"upsert_material", "name":"Roof", "texture":"totan", "roughness":0.8},
    {"op":"upsert_material", "name":"Foundation", "texture":"concrete001"},
    {"op":"upsert_object", "name":"Building mass", "kind":"box",
     "position":[0,6,0], "dimensions":[10,12,8],
     "array_count":[1,1,1], "array_spacing":[0,0,0],
     "materials":{"sides":"Facade", "top":"Roof", "bottom":"Foundation"}},
    {"op":"upsert_object", "name":"Roof equipment", "kind":"cylinder",
     "position":[0,12.5,0], "dimensions":[2,1,2], "segments":8,
     "materials":"Roof"}
  ]
})json";

} // namespace

int main() {
    using namespace metroplex::assets;
    AssetDocument document;
    AssetCommandReport report;
    std::string error;
    CHECK(apply_asset_command_json(create_building, document, &report, &error));
    CHECK(error.empty() && report.commands_applied == 7U);
    CHECK(document.name == "AI Office" && document.asset_type == AssetBuilderType::Building);
    CHECK(document.growable.enabled && document.growable.use == GrowableBuildingUse::Office &&
        document.growable.density == GrowableBuildingDensity::Medium &&
        document.growable.level == 2U && document.growable.footprint_width == 10.0F);
    CHECK(document.materials.size() == 3U && document.objects.size() == 2U);
    CHECK(document.materials[0].alpha_mode == AssetAlphaMode::Mask &&
        document.materials[0].alpha_cutoff == 0.42F && document.materials[0].double_sided);
    CHECK(document.objects[0].id == 1U && document.objects[1].id == 2U);
    CHECK((document.objects[0].face_materials ==
        std::array<std::uint16_t, 6>{0U, 0U, 0U, 0U, 1U, 2U}));
    CHECK(document.objects[1].kind == AssetObjectKind::Cylinder &&
        document.objects[1].segments == 8U);
    CHECK(validate(document, &error));

    constexpr auto patch = R"json({
      "version":1,
      "commands":[
        {"op":"set_asset", "name":"\u90fd\u5fc3 AI Office", "orientation":15},
        {"op":"upsert_material", "name":"Facade", "emission":0.25},
        {"op":"upsert_object", "id":1, "dimensions":[12,16,10],
         "array_count":[2,1,1], "array_spacing":[14,0,0]},
        {"op":"delete_object", "name":"Roof equipment"}
      ]
    })json";
    CHECK(apply_asset_command_json(patch, document, &report, &error));
    CHECK(report.commands_applied == 4U && document.name == "都心 AI Office");
    CHECK(document.materials[0].emission == 0.25F && document.objects.size() == 1U);
    CHECK(document.objects[0].dimensions[1] == 16.0F &&
        document.objects[0].array_count[0] == 2U);

    const auto stable_hash = deterministic_hash(document);
    const auto stable_name = document.name;
    constexpr auto missing_material = R"json({"version":1,"commands":[
      {"op":"upsert_object","id":1,"materials":{"top":"Does not exist"}}
    ]})json";
    CHECK(!apply_asset_command_json(missing_material, document, nullptr, &error));
    CHECK(error.find("unknown material") != std::string::npos);
    CHECK(deterministic_hash(document) == stable_hash && document.name == stable_name);

    constexpr auto invalid_final = R"json({"version":1,"commands":[
      {"op":"upsert_object","id":1,"dimensions":[12,0,10]}
    ]})json";
    CHECK(!apply_asset_command_json(invalid_final, document, nullptr, &error));
    CHECK(error.find("final asset validation failed") != std::string::npos);
    CHECK(deterministic_hash(document) == stable_hash);

    constexpr auto duplicate_key = R"json({"version":1,"version":1,"commands":[]})json";
    CHECK(!apply_asset_command_json(duplicate_key, document, nullptr, &error));
    CHECK(error.find("duplicate JSON key") != std::string::npos);

    constexpr auto unknown_field = R"json({"version":1,"commands":[
      {"op":"set_asset","naem":"typo"}
    ]})json";
    CHECK(!apply_asset_command_json(unknown_field, document, nullptr, &error));
    CHECK(error.find("unknown command field") != std::string::npos);

    AssetDocument empty;
    constexpr auto missing_new = R"json({"version":1,"commands":[
      {"op":"upsert_material","name":"Facade"}
    ]})json";
    CHECK(!apply_asset_command_json(missing_new, empty, nullptr, &error));
    CHECK(empty.id == AssetUuid{} && error.find("first command") != std::string::npos);

    GrowableBuildingCatalog growables;
    growables.reset_to_builtins();
    CHECK(growables.size() == 58U);
    GrowableBuildingCatalog empty_catalog;
    CHECK(empty_catalog.resolve({}) == nullptr);
    auto copied_catalog = growables;
    auto moved_catalog = std::move(copied_catalog);
    for (std::size_t i = 0; i < growables.size(); ++i) {
        const auto revision = growables.assets()[i].revision;
        CHECK(growables.resolve(revision) == &growables.assets()[i].document);
        CHECK(moved_catalog.resolve(revision) == &moved_catalog.assets()[i].document);
        auto missing = revision;
        ++missing.revision;
        CHECK(growables.resolve(missing) == nullptr);
    }
    moved_catalog.append(PublishedAssetCatalog{});
    moved_catalog.reset_to_builtins();
    for (const auto& asset : moved_catalog.assets())
        CHECK(moved_catalog.resolve(asset.revision) == &asset.document);
    for (const auto use : {GrowableBuildingUse::Commercial, GrowableBuildingUse::Office}) {
        for (std::uint64_t seed = 0; seed < 64U; ++seed) {
            const auto pick = growables.select(use, GrowableBuildingDensity::Low, 1U, 15.0F, 11.0F, seed);
            CHECK(pick.has_value());
            const auto* asset = growables.resolve(pick->revision);
            CHECK(asset != nullptr);
            const auto& g = asset->growable;
            CHECK(g.footprint_width * g.footprint_depth * pick->scale * pick->scale > 120.0F);
        }
    }
    std::array<std::array<std::size_t, 3>, 4> coverage{};
    for (const auto& asset : growables.assets()) {
        CHECK(asset.revision.revision == 1U && validate(asset.document, &error));
        const auto use = asset.document.growable.use == GrowableBuildingUse::Residential ? 0U :
            asset.document.growable.use == GrowableBuildingUse::Commercial ? 1U :
            asset.document.growable.use == GrowableBuildingUse::Industrial ? 2U : 3U;
        const auto density = static_cast<std::size_t>(asset.document.growable.density) - 1U;
        ++coverage[use][density];
    }
    for (const auto& uses : coverage) for (const auto count : uses) CHECK(count >= 2U);
    const auto selected = growables.select(GrowableBuildingUse::Office,
        GrowableBuildingDensity::Medium, 2U, 7.0F, 9.0F, 42U);
    const auto repeated = growables.select(GrowableBuildingUse::Office,
        GrowableBuildingDensity::Medium, 2U, 7.0F, 9.0F, 42U);
    CHECK(selected.has_value() && repeated.has_value() &&
        selected->revision == repeated->revision && selected->scale == repeated->scale);
    CHECK(!growables.select(GrowableBuildingUse::Office,
        GrowableBuildingDensity::High, 3U, 3.0F, 3.0F, 42U).has_value());
    // A 13 m central frontage must be able to use every high-density office
    // and commercial family through the authored 0.75 minimum scale. The old
    // unscaled frontage pre-filter left only one stepped asset per use and
    // produced the repeated station/CBD "comb" skyline.
    std::set<std::string> narrow_high_office_assets;
    std::set<std::string> narrow_high_commercial_assets;
    for (std::uint64_t seed = 0U; seed < 512U; ++seed) {
        const auto office = growables.select(GrowableBuildingUse::Office,
            GrowableBuildingDensity::High, 3U, 13.0F, 11.0F, seed);
        const auto commercial = growables.select(GrowableBuildingUse::Commercial,
            GrowableBuildingDensity::High, 3U, 13.0F, 11.0F, seed);
        CHECK(office.has_value() && commercial.has_value());
        const auto* office_asset = growables.resolve(office->revision);
        const auto* commercial_asset = growables.resolve(commercial->revision);
        CHECK(office_asset != nullptr && commercial_asset != nullptr);
        narrow_high_office_assets.insert(office_asset->name);
        narrow_high_commercial_assets.insert(commercial_asset->name);
        CHECK(office->scale >= 0.75F && commercial->scale >= 0.75F);
    }
    CHECK(narrow_high_office_assets.size() == 6U);
    CHECK(narrow_high_commercial_assets.size() == 6U);
    // Both existing and new street-wall assets must fit ordinary narrow lots.
    for (const auto use : {GrowableBuildingUse::Commercial, GrowableBuildingUse::Office}) {
        std::set<std::string> streets;
        for (std::uint64_t seed=0;seed<512;++seed) {
            const auto pick=growables.select(use,GrowableBuildingDensity::Medium,2U,7.0F,9.0F,seed);
            CHECK(pick.has_value());
            streets.insert(growables.resolve(pick->revision)->name);
        }
        CHECK(streets.size()==6U);
        // Keep all six families, but ordinary continuous street walls must
        // form the majority; sculptural accents must not become the city.
        std::size_t calm=0U;
        for (std::uint64_t seed=0;seed<1024;++seed) {
            const auto pick=growables.select(use,GrowableBuildingDensity::Medium,2U,7.0F,9.0F,seed);
            const auto* street_document=growables.resolve(pick->revision);
            const auto has=[&](const char* name) {
                return std::any_of(street_document->objects.begin(),street_document->objects.end(),
                    [name](const auto& object) { return object.name==name; });
            };
            if ((has("Continuous shopfront") && !has("Commercial medium upper setback") &&
                !has("Commercial rounded corner core") && !has("Commercial medium side wing")) || (has("Office tower") &&
                !has("Office crown") && !has("Office medium paired wing") &&
                !has("Office service spine"))) ++calm;
        }
        std::cout << "Medium street-wall selection use=" << static_cast<unsigned>(use)
            << " calm=" << calm << "/1024\n";
        CHECK(calm>640U && calm<960U);
    }
    // Broad, shallow sites must select a fitting street wall, not a narrow
    // tower that only fits the depth. This also checks all new use families.
    for (const auto use : {GrowableBuildingUse::Commercial, GrowableBuildingUse::Office,
            GrowableBuildingUse::Residential}) {
        for (std::uint64_t seed = 0; seed < 32; ++seed) {
            const auto choice = growables.select(use, GrowableBuildingDensity::Medium,
                2U, 14.0F, 10.0F, seed);
            CHECK(choice.has_value());
            const auto& metadata = growables.resolve(choice->revision)->growable;
            CHECK(metadata.footprint_width * metadata.footprint_depth *
                choice->scale * choice->scale >= 140.0F * .78F);
        }
    }
    return 0;
}

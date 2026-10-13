#include "engine/assets/low_office_rebuilds.h"
#include "engine/assets/medium_office_rebuilds.h"
#include "engine/assets/high_office_rebuilds.h"
#include "engine/assets/high_commercial.h"
#include "engine/assets/asset_command.h"
#include "engine/assets/growable_buildings.h"
#include "engine/assets/residential_rebuilds.h"
#include "engine/assets/industrial_rebuilds.h"
#include "tools/asset_cli/export_builtin.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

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

    const auto legacy_hash = deterministic_hash(document);
    AssetAppearanceVariant dusk{"dusk", "Evening brick and slate", 2.0F, {}};
    auto brick = document.materials[0];
    brick.texture = "brick001";
    brick.base_color = {0.72F, 0.35F, 0.27F, 1.0F};
    dusk.overrides.push_back({0U, brick});
    auto slate = document.materials[1];
    slate.texture = "tile_roof";
    slate.base_color = {0.18F, 0.25F, 0.31F, 1.0F};
    dusk.overrides.push_back({1U, slate});
    AssetAppearanceVariant pearl{"pearl", "Pale wall and metal", 1.0F, {}};
    auto pale = document.materials[0];
    pale.base_color = {0.87F, 0.86F, 0.78F, 1.0F};
    pearl.overrides.push_back({0U, pale});
    document.appearances = {dusk, pearl};
    CHECK(validate(document, &error));
    CHECK(deterministic_hash(document) != legacy_hash);
    const auto picked = select_asset_appearance(document, 0x12345678ULL);
    CHECK(picked && select_asset_appearance(document, 0x12345678ULL)->id == picked->id);
    auto reordered = document;
    std::reverse(reordered.appearances.begin(), reordered.appearances.end());
    CHECK(select_asset_appearance(reordered, 0x12345678ULL)->id == picked->id);
    const auto resolved = resolve_asset_appearance(document, 0x12345678ULL);
    CHECK(resolved.id == picked->id && resolved.document.appearances.empty());
    CHECK(resolved.document.materials[0].base_color == picked->overrides[0].material.base_color);
    const auto project_path = std::filesystem::temp_directory_path() /
        "metroplex_asset_appearance_command_test.massetproj";
    CHECK(save_document(project_path, document, &error));
    AssetDocument restored;
    CHECK(load_document(project_path, restored, &error));
    CHECK(deterministic_hash(restored) == deterministic_hash(document));
    std::filesystem::remove(project_path);
    AssetRevision appearance_revision{document.id, 1U};
    std::vector<std::byte> encoded;
    CHECK(encode_runtime(document, appearance_revision, encoded, &error));
    CHECK(std::string(reinterpret_cast<const char*>(encoded.data()), encoded.size())
        .starts_with("MPLX_RUNTIME 6\n"));
    AssetDocument runtime_document;
    AssetRevision decoded_revision;
    CHECK(decode_runtime(encoded, runtime_document, decoded_revision, &error));
    CHECK(decoded_revision == appearance_revision &&
        deterministic_hash(runtime_document) == deterministic_hash(document));
    auto invalid_appearance = document;
    invalid_appearance.appearances[1].id = "dusk";
    CHECK(!validate(invalid_appearance, &error));
    invalid_appearance = document;
    invalid_appearance.appearances[0].weight = 0.0F;
    CHECK(!validate(invalid_appearance, &error));
    invalid_appearance = document;
    invalid_appearance.appearances[0].overrides[0].slot = 100U;
    CHECK(!validate(invalid_appearance, &error));
    invalid_appearance = document;
    invalid_appearance.appearances[0].overrides.push_back(invalid_appearance.appearances[0].overrides[0]);
    CHECK(!validate(invalid_appearance, &error));
    document.appearances.clear();
    CHECK(deterministic_hash(document) == legacy_hash);
    CHECK(encode_runtime(document, appearance_revision, encoded, &error));
    CHECK(std::string(reinterpret_cast<const char*>(encoded.data()), encoded.size())
        .starts_with("MPLX_RUNTIME 5\n"));

    GrowableBuildingCatalog growables;
    growables.reset_to_builtins();
    CHECK(growables.size() == 93U);
    CHECK(!metroplex::asset_cli::editable_builtin(growables, growables.size()));
    for (std::size_t index = 73U; index <= 80U; ++index) {
        const auto& original = growables.assets()[index];
        const auto editable = metroplex::asset_cli::editable_builtin(growables, index);
        CHECK(editable.has_value());
        CHECK(editable->id != original.revision.id);
        CHECK(editable->revision == 0U);
        CHECK(editable->name == original.document.name);
        CHECK(editable->provenance == original.document.provenance);
        CHECK(!editable->appearances.empty());
        CHECK(validate(*editable, &error));
        const auto export_path = std::filesystem::temp_directory_path() /
            ("metroplex_builtin_export_" + std::to_string(index) + ".massetproj");
        CHECK(save_document(export_path, *editable, &error));
        AssetDocument reloaded_export;
        CHECK(load_document(export_path, reloaded_export, &error));
        CHECK(reloaded_export.id == editable->id);
        CHECK(reloaded_export.id != original.revision.id);
        CHECK(reloaded_export.provenance == original.document.provenance);
        CHECK(reloaded_export.appearances.size() == editable->appearances.size());
        CHECK(deterministic_hash(reloaded_export) == deterministic_hash(*editable));
        std::filesystem::remove(export_path);
    }
    // The three commercial anchors are append-only. Existing saves bind the
    // first 58 built-ins by UUID, so prove those identities did not move while
    // also checking the new catalog tail rather than accepting any size-61 list.
    for(std::size_t index=0U;index<58U;++index)
        CHECK(growables.assets()[index].revision.id==
            make_test_asset_uuid(0x47524F5741424C45ULL+index));
    constexpr std::array<std::string_view,3U> commercial_anchor_names{
        "Mitsuba Department Store","Family Restaurant Hoshino",
        "Hikari Camera & Electronics"};
    for(std::size_t offset=0U;offset<commercial_anchor_names.size();++offset) {
        const auto index=58U+offset;
        const auto& anchor=growables.assets()[index];
        CHECK(anchor.revision.id==make_test_asset_uuid(
            0x47524F5741424C45ULL+index));
        if(index==60U) CHECK(anchor.revision.revision==2U);
        else CHECK(anchor.revision.revision==1U);
        CHECK(anchor.document.name==commercial_anchor_names[offset]);
        CHECK(anchor.document.growable.use==GrowableBuildingUse::Commercial);
    }
    GrowableBuildingCatalog empty_catalog;
    CHECK(empty_catalog.resolve({}) == nullptr);
    auto copied_catalog = growables;
    // Palette updates keep their UUID and expose only revision3 in the picker;
    // exact revision1/2 documents remain resolvable for existing saved bindings.
    struct ArchivedHouse {std::size_t index;std::array<std::uint64_t,2> hashes;};
    // Revision2 hashes captured from unmodified 060a1a9 before palette edits.
    constexpr std::array<ArchivedHouse,4> archived_houses{{
        {1U,{6387909984142891562ULL,5895486130984675465ULL}},
        {37U,{14406818115872951891ULL,17101151481054151630ULL}},
        {38U,{13062094649383375358ULL,4252795690468855582ULL}},
        {43U,{16145363173018888701ULL,18137321280000089508ULL}}}};
    for(const auto& archive:archived_houses) {
        const auto current=growables.assets()[archive.index].revision;
        CHECK(current.revision==3U && current.id==make_test_asset_uuid(0x47524F5741424C45ULL+archive.index));
        for(std::size_t r=0;r<archive.hashes.size();++r) {
            const AssetRevision previous{current.id,r+1U};
            const auto* legacy=growables.resolve(previous);
            const auto* copied_legacy=copied_catalog.resolve(previous);
            CHECK(legacy && copied_legacy && legacy!=copied_legacy && validate(*legacy,&error));
            CHECK(deterministic_hash(*legacy)==archive.hashes[r] && deterministic_hash(*copied_legacy)==archive.hashes[r]);
            CHECK(std::none_of(growables.assets().begin(),growables.assets().end(),
                [&](const auto& asset){return asset.revision==previous;}));
        }
    }
    auto moved_catalog = std::move(copied_catalog);
    for(const auto& archive:archived_houses)for(std::size_t r=0;r<archive.hashes.size();++r) {
        const auto* legacy=moved_catalog.resolve({growables.assets()[archive.index].revision.id,r+1U});
        CHECK(legacy && deterministic_hash(*legacy)==archive.hashes[r]);
    }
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
    for(const auto& archive:archived_houses)for(std::size_t r=0;r<archive.hashes.size();++r) {
        const auto* legacy=moved_catalog.resolve({growables.assets()[archive.index].revision.id,r+1U});
        CHECK(legacy && deterministic_hash(*legacy)==archive.hashes[r]);
    }
    for (const auto use : {GrowableBuildingUse::Commercial, GrowableBuildingUse::Office}) {
        for (std::uint64_t seed = 0; seed < 64U; ++seed) {
            const auto pick = growables.select(use, GrowableBuildingDensity::Low, 1U, 15.0F, use==GrowableBuildingUse::Office?16.0F:11.0F, seed);
            CHECK(pick.has_value());
            const auto* asset = growables.resolve(pick->revision);
            CHECK(asset != nullptr);
            const auto& g = asset->growable;
            CHECK(g.footprint_width * g.footprint_depth * pick->scale * pick->scale > 120.0F);
        }
    }
    std::array<std::array<std::size_t, 3>, 4> coverage{};
    for (std::size_t index=0;index<growables.size();++index) {
        const auto& asset=growables.assets()[index];
        const bool replaced_house=index==1U || index==37U || index==38U || index==43U;
        const bool photo_v2_house=index==0U || index==2U || index==36U;
        const bool revised_estate=index==3U || index==4U;
        const bool revised_residence=high_commercial::owns_lot(asset.document) || high_office_rebuilds::owns_lot(asset.document) || medium_office_rebuilds::owns_lot(asset.document) || low_office_rebuilds::owns_lot(asset.document) || residential_rebuilds::owns_lot(asset.document) || (industrial_rebuilds::owns_lot(asset.document) && index<84);
        CHECK(asset.revision.revision == (index==8U?6U:index==15U?4U:industrial_rebuilds::contains(index)?(index<84U?3U:2U):replaced_house || revised_estate?3U:photo_v2_house || revised_residence?2U:1U) && validate(asset.document, &error));
        const auto use = asset.document.growable.use == GrowableBuildingUse::Residential ? 0U :
            asset.document.growable.use == GrowableBuildingUse::Commercial ? 1U :
            asset.document.growable.use == GrowableBuildingUse::Industrial ? 2U : 3U;
        const auto density = static_cast<std::size_t>(asset.document.growable.density) - 1U;
        ++coverage[use][density];
    }
    for (const auto& uses : coverage) for (const auto count : uses) CHECK(count >= 2U);
    for(const auto& archive:archived_houses) {
        const auto& lot=growables.assets()[archive.index].document.growable;
        bool current_selected=false;
        for(std::uint64_t seed=0;seed<1024;++seed) {
            const auto selected=growables.select(lot.use,lot.density,lot.level,
                lot.footprint_width,lot.footprint_depth,seed);
            CHECK(selected.has_value());
            for(const auto& photo:archived_houses) {
                if(selected->revision.id==growables.assets()[photo.index].revision.id)
                    CHECK(selected->revision.revision==3U && selected->scale==1.F);
            }
            current_selected|=selected->revision==growables.assets()[archive.index].revision;
        }
        CHECK(current_selected);
    }
    const auto selected = growables.select(GrowableBuildingUse::Office,
        GrowableBuildingDensity::Medium, 2U, 16.0F, 18.0F, 42U);
    const auto repeated = growables.select(GrowableBuildingUse::Office,
        GrowableBuildingDensity::Medium, 2U, 16.0F, 18.0F, 42U);
    CHECK(selected.has_value() && repeated.has_value() &&
        selected->revision == repeated->revision && selected->scale == repeated->scale);
    CHECK(!growables.select(GrowableBuildingUse::Office,
        GrowableBuildingDensity::High, 3U, 3.0F, 3.0F, 42U).has_value());
    // The old street-wall shape and weighting contracts still apply to saved
    // revision 1 offices; keep these fixtures on an explicit legacy catalog.
    const auto legacy_office_root=std::filesystem::temp_directory_path()/
        "metroplex_office_legacy_selection";
    std::filesystem::remove_all(legacy_office_root);
    PublishedAssetCatalog legacy_office_documents;
    std::vector<std::size_t> legacy_office_slots(medium_office_rebuilds::indices.begin(),
        medium_office_rebuilds::indices.end());
    legacy_office_slots.insert(legacy_office_slots.end(),high_office_rebuilds::indices.begin(),
        high_office_rebuilds::indices.end());
    for(const auto slot:legacy_office_slots) {
        const AssetRevision old{growables.assets()[slot].revision.id,1U};
        const auto* archived=growables.resolve(old);
        CHECK(archived!=nullptr);
        AssetRevision published;
        CHECK(legacy_office_documents.publish(*archived,legacy_office_root,published,&error));
        CHECK(published==old);
    }
    GrowableBuildingCatalog legacy_offices;
    legacy_offices.append(legacy_office_documents);
    std::filesystem::remove_all(legacy_office_root);
    // Saved revision 1: a 13 m central frontage must be able to use every compact high-density
    // office and commercial family through the authored 0.75 minimum scale. The old
    // unscaled frontage pre-filter left only one stepped asset per use and
    // produced the repeated station/CBD "comb" skyline.
    std::set<std::string> narrow_high_office_assets;
    std::set<std::string> narrow_high_commercial_assets;
    for (std::uint64_t seed = 0U; seed < 512U; ++seed) {
        const auto office = legacy_offices.select(GrowableBuildingUse::Office,
            GrowableBuildingDensity::High, 3U, 13.0F, 11.0F, seed);
        const auto commercial = growables.select(GrowableBuildingUse::Commercial,
            GrowableBuildingDensity::High, 3U, 13.0F, 11.0F, seed);
        CHECK(office.has_value() && commercial.has_value());
        const auto* office_asset = legacy_offices.resolve(office->revision);
        const auto* commercial_asset = growables.resolve(commercial->revision);
        CHECK(office_asset != nullptr && commercial_asset != nullptr);
        narrow_high_office_assets.insert(office_asset->name);
        narrow_high_commercial_assets.insert(commercial_asset->name);
        CHECK(office->scale >= 0.75F && commercial->scale >= 0.75F);
    }
    // The two large facilities moved to genuinely wider sites. Keep the
    // remaining compact families available instead of squeezing them back in.
    CHECK(narrow_high_office_assets.size() == 5U);
    CHECK(narrow_high_office_assets.count("Metroplex Tower") == 0U);
    // Three reviewed successors now reserve complete original-scale sites.
    // The remaining three old compact families still fit this narrow frontage.
    CHECK(narrow_high_commercial_assets.size() == 3U);
    CHECK(narrow_high_commercial_assets.count("Civic Market Tower") == 0U);
    CHECK(narrow_high_commercial_assets.count("Hikari Camera & Electronics") == 0U);
    // Existing commercial and archived office street walls fit narrow lots.
    for (const auto use : {GrowableBuildingUse::Commercial, GrowableBuildingUse::Office}) {
        const auto& catalog=use==GrowableBuildingUse::Office?legacy_offices:growables;
        std::set<std::string> streets;
        for (std::uint64_t seed=0;seed<512;++seed) {
            const auto pick=catalog.select(use,GrowableBuildingDensity::Medium,2U,7.0F,9.0F,seed);
            CHECK(pick.has_value());
            streets.insert(catalog.resolve(pick->revision)->name);
        }
        CHECK(streets.size()==6U);
        // Keep all six families, but ordinary continuous street walls must
        // form the majority; sculptural accents must not become the city.
        std::size_t calm=0U;
        for (std::uint64_t seed=0;seed<1024;++seed) {
            const auto pick=catalog.select(use,GrowableBuildingDensity::Medium,2U,7.0F,9.0F,seed);
            const auto* street_document=catalog.resolve(pick->revision);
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
    // Every current office must grow on its complete authored site at scale 1.
    for(std::size_t i=0;i<medium_office_rebuilds::indices.size();++i) {
        const auto slot=medium_office_rebuilds::indices[i];
        const auto& current=growables.assets()[slot];
        const auto& g=current.document.growable;
        CHECK(current.revision.revision==2U && g.use==GrowableBuildingUse::Office &&
            g.density==GrowableBuildingDensity::Medium && g.level==2U);
        CHECK(g.footprint_width==medium_office_rebuilds::footprints[i][0] &&
            g.footprint_depth==medium_office_rebuilds::footprints[i][1]);
        CHECK(g.minimum_scale==1.F && g.maximum_scale==1.F);
        bool selected_current=false;
        for(std::uint64_t seed=0;seed<1024;++seed) {
            const auto pick=growables.select(g.use,g.density,g.level,
                g.footprint_width,g.footprint_depth,seed);
            CHECK(pick.has_value() && pick->scale==1.F && pick->revision.revision==2U);
            const auto* picked=growables.resolve(pick->revision);
            CHECK(picked && picked->growable.footprint_width<=g.footprint_width &&
                picked->growable.footprint_depth<=g.footprint_depth);
            selected_current|=pick->revision==current.revision;
        }
        CHECK(selected_current);
    }
    CHECK(!growables.select(GrowableBuildingUse::Office,
        GrowableBuildingDensity::Medium,2U,7.F,9.F,42U));
    // Every current office must grow on its complete authored site at scale 1.
    for(std::size_t i=0;i<high_office_rebuilds::indices.size();++i) {
        const auto slot=high_office_rebuilds::indices[i];
        const auto& current=growables.assets()[slot];
        const auto& g=current.document.growable;
        CHECK(current.revision.revision==2U && g.use==GrowableBuildingUse::Office &&
            g.density==GrowableBuildingDensity::High && g.level==3U);
        CHECK(g.footprint_width==high_office_rebuilds::footprints[i][0] &&
            g.footprint_depth==high_office_rebuilds::footprints[i][1]);
        CHECK(g.minimum_scale==1.F && g.maximum_scale==1.F);
        bool selected_current=false;
        for(std::uint64_t seed=0;seed<1024;++seed) {
            const auto pick=growables.select(g.use,g.density,g.level,
                g.footprint_width,g.footprint_depth,seed);
            CHECK(pick.has_value() && pick->scale==1.F && pick->revision.revision==2U);
            const auto* picked=growables.resolve(pick->revision);
            CHECK(picked && picked->growable.footprint_width<=g.footprint_width &&
                picked->growable.footprint_depth<=g.footprint_depth);
            selected_current|=pick->revision==current.revision;
        }
        CHECK(selected_current);
    }
    CHECK(!growables.select(GrowableBuildingUse::Office,
        GrowableBuildingDensity::High,3U,13.F,11.F,42U));
    // Broad, shallow sites must select a fitting street wall, not a narrow
    // tower that only fits the depth. Completed office and apartment sites require their
    // whole authored reservation and must reject this undersized parcel.
    for (const auto use : {GrowableBuildingUse::Commercial, GrowableBuildingUse::Office,
            GrowableBuildingUse::Residential}) {
        for (std::uint64_t seed = 0; seed < 32; ++seed) {
            const auto choice = growables.select(use, GrowableBuildingDensity::Medium,
                2U, 14.0F, 10.0F, seed);
            if(use==GrowableBuildingUse::Residential || use==GrowableBuildingUse::Office) {
                CHECK(!choice.has_value());
                continue;
            }
            CHECK(choice.has_value());
            const auto& metadata = growables.resolve(choice->revision)->growable;
            CHECK(metadata.footprint_width * metadata.footprint_depth *
                choice->scale * choice->scale >= 140.0F * .78F);
        }
    }
    // Saved revision 1 runtime sites pass a position. The same address must be stable across
    // catalog copies and seeds, while adjacent frontage pools should not
    // repeatedly resolve to one identical high-rise design.
    const auto legacy_offices_copy=legacy_offices;
    std::size_t adjacent_repeats = 0U;
    std::array<std::map<std::string, std::size_t>, 3U> neighbourhood_families{};
    std::size_t broad_family_picks = 0U;
    for (std::uint64_t seed = 0U; seed < 96U; ++seed) {
        const auto a = legacy_offices.select(GrowableBuildingUse::Office,
            GrowableBuildingDensity::High, 3U, 13.0F, 11.0F, seed, 100.0F, 100.0F);
        const auto repeated_a = legacy_offices_copy.select(GrowableBuildingUse::Office,
            GrowableBuildingDensity::High, 3U, 13.0F, 11.0F, seed, 100.0F, 100.0F);
        CHECK(a && repeated_a);
        CHECK(a->revision == repeated_a->revision && a->scale == repeated_a->scale);
        for (const float offset : {10.0F, 15.0F, 20.0F}) {
            const auto b = legacy_offices.select(GrowableBuildingUse::Office,
                GrowableBuildingDensity::High, 3U, 13.0F, 11.0F,
                seed, 100.0F + offset, 100.0F);
            CHECK(b);
            adjacent_repeats += a->revision == b->revision;
        }
        for (std::size_t district = 0U; district < 3U; ++district) {
            const float position = 100.0F + static_cast<float>(district) * 185.0F;
            const auto pick = legacy_offices.select(GrowableBuildingUse::Office,
                GrowableBuildingDensity::High, 3U, 13.0F, 11.0F,
                seed, position, 100.0F);
            CHECK(pick);
            ++neighbourhood_families[district][legacy_offices.resolve(pick->revision)->name];
        }
        const auto broad = legacy_offices.select(GrowableBuildingUse::Office,
            GrowableBuildingDensity::High, 3U, 18.0F, 12.0F,
            seed, 100.0F + static_cast<float>(seed % 6U) * 5.0F, 100.0F);
        CHECK(broad);
        broad_family_picks += legacy_offices.resolve(broad->revision)->name ==
            "Business Garden Court";
    }
    // Unpositioned selection repeats 288/288 with this same-seed comparison.
    CHECK(adjacent_repeats < 216U);
    CHECK(neighbourhood_families[0U] != neighbourhood_families[1U] ||
        neighbourhood_families[1U] != neighbourhood_families[2U]);
    CHECK(broad_family_picks > 0U);
    return 0;
}

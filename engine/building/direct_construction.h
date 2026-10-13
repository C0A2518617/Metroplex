#pragma once
#include "engine/assets/growable_buildings.h"
#include "engine/assets/piloti_house.h"
#include "engine/assets/photo_building_sites.h"
#include "engine/building/parcel_building.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>

namespace metroplex::building {
struct DirectBuildingSpec {
    assets::AssetRevision revision{};
    BuildingUse use{};
    DevelopmentDensity density{};
    double width = 0, depth = 0;
    std::uint16_t floors = 0;
    double base_cost = 0;
    bool completed_townhouse = false;
    bool completed_piloti = false;
    int completed_photo_detached = -1; // actual built-in slot, not an ordinal
    bool photo_palette_variation = false; // weighted materials on complete photographic sites
    float offset_x = 0, offset_z = 0;
    std::uint64_t household_seed = 0;
};
inline std::string direct_building_key(const assets::AssetRevision& revision) {
    return assets::to_string(revision.id) + ":" + std::to_string(revision.revision);
}
inline std::optional<DirectBuildingSpec> direct_building_spec(const assets::PublishedBuildingAsset& asset) {
    const auto& m = asset.document.growable;
    if (!m.enabled || asset.document.asset_type != assets::AssetBuilderType::Building ||
        !std::isfinite(m.footprint_width) || !std::isfinite(m.footprint_depth) ||
        m.footprint_width <= 0 || m.footprint_depth <= 0) return {};
    DirectBuildingSpec s; s.revision = asset.revision;
    switch (m.use) {
    case assets::GrowableBuildingUse::Residential: s.use = BuildingUse::Residential; break;
    case assets::GrowableBuildingUse::Commercial: s.use = BuildingUse::Commercial; break;
    case assets::GrowableBuildingUse::Industrial: s.use = BuildingUse::Industrial; break;
    case assets::GrowableBuildingUse::Office: s.use = BuildingUse::Office; break;
    default: return {}; // No invented use for unsupported or mixed metadata.
    }
    s.density = m.density == assets::GrowableBuildingDensity::High ? DevelopmentDensity::High :
        m.density == assets::GrowableBuildingDensity::Medium ? DevelopmentDensity::Medium : DevelopmentDensity::Low;
    s.floors = s.density == DevelopmentDensity::High ? 12 : s.density == DevelopmentDensity::Medium ? 5 : 2;
    // Metres; preserve the authored body at scale 1 inside a minimum 120 m² lot.
    s.width = std::max(10.0, double(m.footprint_width));
    s.depth = std::max(12.0, double(m.footprint_depth));
    // Existing finished house44 study: real-size house, full property bounds,
    // left-aligned body and cycling household. Existing bindings persist these
    // values; older placed houses retain their previous geometry and seed.
    s.completed_townhouse = s.use == BuildingUse::Residential && s.density == DevelopmentDensity::Low &&
        asset.revision.id == assets::make_test_asset_uuid(0x47524F5741424C45ULL + 44ULL) &&
        asset.document.provenance.find("townhouse frontage v1") != std::string::npos &&
        std::abs(m.footprint_width - 4.6) < .001 && std::abs(m.footprint_depth - 7.4) < .001;
    if (s.completed_townhouse) {
        s.width = s.depth = 8.2; s.offset_x = -1.15F; s.offset_z = .4F;
        s.household_seed = 45; // nonzero, family 0 (bicycle), persisted verbatim
    }
    s.completed_piloti = assets::piloti_house::owns_lot(asset.document) &&
        s.use == BuildingUse::Residential && s.density == DevelopmentDensity::Low &&
        std::abs(m.footprint_width-assets::piloti_house::lot_width)<.001 &&
        std::abs(m.footprint_depth-assets::piloti_house::lot_depth)<.001 &&
        m.minimum_scale==1 && m.maximum_scale==1;
    if (s.completed_piloti) {
        s.width=assets::piloti_house::lot_width;s.depth=assets::piloti_house::lot_depth;
        s.household_seed=81;
        // Existing economic defaults count the two residential levels; the
        // parking storey does not introduce a new capacity/save parameter.
    }
    const auto photo_index=assets::photo_building_sites::index(asset.document);
    if (photo_index>=0 && asset.revision.revision>=assets::photo_building_sites::minimum_revision(photo_index) && asset.revision.id==asset.document.id &&
        (s.use==BuildingUse::Residential || s.use==BuildingUse::Commercial || s.use==BuildingUse::Industrial || s.use==BuildingUse::Office) &&
        m.minimum_scale==1 && m.maximum_scale==1) {
        // Canonical complete sites are reserved at original scale. Older saved
        // revisions keep their original occupancy through catalog resolution.
        for (std::size_t i=0;i<assets::photo_building_sites::indices.size();++i) {
            if (assets::photo_building_sites::indices[i]!=static_cast<std::size_t>(photo_index))continue;
            const auto dimensions=assets::photo_building_sites::footprints[i];
            s.completed_photo_detached=photo_index;
            s.photo_palette_variation=(photo_index>=82 || asset.revision.revision>=3 ||
                assets::residential_rebuilds::owns_lot(asset.document) ||
                assets::industrial_rebuilds::owns_lot(asset.document) ||
                assets::low_office_rebuilds::owns_lot(asset.document) ||
                assets::medium_office_rebuilds::owns_lot(asset.document) ||
                assets::high_office_rebuilds::owns_lot(asset.document) ||
                assets::grocery_rebuild::owns_lot(asset.document) ||
                assets::grocery_operations::owns_lot(asset.document) ||
                assets::grocery_wear::owns_lot(asset.document) ||
                assets::grocery_merchandising::owns_lot(asset.document) ||
                assets::grocery_market_finish::owns_lot(asset.document) ||
                assets::cafe_refinement::owns_lot(asset.document) || assets::daily_shops::owns_lot(asset.document) || assets::medium_commercial::owns_lot(asset.document) || assets::high_commercial::owns_lot(asset.document)) && asset.document.appearances.size()>1;
            s.width=dimensions[0];s.depth=dimensions[1];
            s.household_seed=static_cast<std::uint64_t>(photo_index);
            break;
        }
    }
    // Same floor-area/density cost model as natural development, at neutral
    // materials availability. Units: game currency per m² of floor area.
    // Runtime applies the existing difficulty/event/economy multipliers once.
    s.base_cost = s.width * s.depth * .55 * s.floors * (1.0 + double(s.density) * .35);
    return s;
}
// The same pure identity function is used at card selection and by callers
// which place immediately. Revision 1/2 and every other asset keep their seeds.
inline std::uint64_t direct_building_variation_seed(const DirectBuildingSpec& spec,
    BuildingId next_building_id) noexcept {
    if(!spec.photo_palette_variation)return spec.household_seed;
    const auto mix=[](std::uint64_t value) {
        value+=0x9E3779B97F4A7C15ULL;
        value=(value^(value>>30U))*0xBF58476D1CE4E5B9ULL;
        value=(value^(value>>27U))*0x94D049BB133111EBULL;
        return value^(value>>31U);
    };
    auto seed=mix(next_building_id^0x50484F544F50414CULL);
    for(const auto word:spec.revision.id.words)seed=mix(seed^word);
    return seed ? seed : 1U; // zero has legacy fallback semantics in create_building
}
inline std::optional<DirectBuildingSpec> find_direct_building(
    const assets::GrowableBuildingCatalog& catalog, const std::string& key) {
    for (const auto& asset : catalog.assets())
        if (direct_building_key(asset.revision) == key) return direct_building_spec(asset);
    return {};
}
// Stage world mutation before charging. Validation and charge are supplied by
// the authoritative application, never the Web UI. A failed charge discards it.
template<class Validate, class Charge>
BuildingReference commit_direct_building(ParcelBuildingSystem& world,
    const assets::GrowableBuildingCatalog& catalog, const std::string& key,
    const ParcelFootprint& footprint, std::uint32_t chunk, regional::MunicipalityId municipality,
    transport::RoadSegmentId road, double multiplier, double quoted_cost, double cash,
    std::uint64_t tick, Validate&& validate, Charge&& charge, std::uint64_t visual_seed=0) {
    const auto spec = find_direct_building(catalog, key);
    if (!spec || !std::isfinite(multiplier) || multiplier <= 0) return {};
    const double cost = spec->base_cost * multiplier;
    if (!std::isfinite(cost) || !std::isfinite(quoted_cost) || !std::isfinite(cash) ||
        std::abs(cost - quoted_cost) > 1e-6 || cash + 1e-6 < cost ||
        footprint.width != spec->width || footprint.depth != spec->depth || !validate()) return {};
    auto staged = world;
    const auto result = staged.create_direct_building(chunk, municipality, footprint, road, spec->revision, cost, tick, visual_seed);
    if (!result.id || !charge(cost)) return {};
    static_assert(std::is_nothrow_move_assignable_v<ParcelBuildingSystem>);
    world = std::move(staged);
    return result;
}
} // namespace metroplex::building

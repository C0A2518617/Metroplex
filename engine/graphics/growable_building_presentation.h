#pragma once

#include "engine/assets/growable_buildings.h"
#include "engine/building/parcel_building.h"

#include <cstdlib>
#include <algorithm>
#include <cmath>
#include <optional>
#include <string>

namespace metroplex::graphics {

[[nodiscard]] inline bool is_procedural_building(const assets::AssetDocument& document) noexcept {
    return document.provenance.starts_with("Metroplex procedural building: ");
}

// Match the catalogue's default and unknown-value handling.
inline bool generated_buildings_only() {
    static const bool only = [] {
        std::string mode;
#ifdef _MSC_VER
        char* raw = nullptr; std::size_t length = 0;
        if (_dupenv_s(&raw, &length, "METROPLEX_GENERATED_BUILDINGS") == 0 && raw) {
            mode = raw; std::free(raw);
        }
#else
        if (const char* raw = std::getenv("METROPLEX_GENERATED_BUILDINGS")) mode = raw;
#endif
        return mode != "off" && mode != "mix";
    }();
    return only;
}

[[nodiscard]] inline std::optional<building::BuildingAssetBinding> resolve_presentation_binding(
    const assets::GrowableBuildingCatalog& catalog, const building::BuildingEntity& entity,
    const building::ParcelRecord& parcel, const building::BuildingAssetBinding* binding, bool only) {
    std::optional<building::BuildingAssetBinding> result;
    if (binding) result=*binding;
    const auto* old = binding ? catalog.resolve(binding->revision) : nullptr;
    if (!only || (old && (!old->growable.enabled || is_procedural_building(*old)))) return result;
    assets::GrowableBuildingUse use = assets::GrowableBuildingUse::None;
    switch (entity.land_use) {
    case building::BuildingUse::Residential: use = assets::GrowableBuildingUse::Residential; break;
    case building::BuildingUse::Commercial: use = assets::GrowableBuildingUse::Commercial; break;
    case building::BuildingUse::Industrial: use = assets::GrowableBuildingUse::Industrial; break;
    case building::BuildingUse::Office: use = assets::GrowableBuildingUse::Office; break;
    case building::BuildingUse::Mixed: break;
    }
    assets::GrowableBuildingDensity density = assets::GrowableBuildingDensity::Unspecified;
    switch (entity.development_level) {
    case building::DevelopmentDensity::Low: density = assets::GrowableBuildingDensity::Low; break;
    case building::DevelopmentDensity::Medium: density = assets::GrowableBuildingDensity::Medium; break;
    case building::DevelopmentDensity::High: density = assets::GrowableBuildingDensity::High; break;
    }
    const auto level = static_cast<std::uint8_t>(entity.development_level) + 1U;
    const auto selection = catalog.select(use, density, static_cast<std::uint8_t>(level),
        static_cast<float>(parcel.footprint.width), static_cast<float>(parcel.footprint.depth),
        entity.variation_seed, static_cast<float>(parcel.footprint.center_x),
        static_cast<float>(parcel.footprint.center_z));
    auto chosen=selection;
    if (!chosen || !catalog.resolve(chosen->revision) || !is_procedural_building(*catalog.resolve(chosen->revision))) {
        // Rescue slightly undersized lots only. Shrinking a house below 70%
        // would make doors and floors implausibly small in street view.
        float best_area=0.F;
        for (const auto& item:catalog.assets()) {
            const auto& g=item.document.growable;
            if (!is_procedural_building(item.document) || !g.enabled || g.use!=use || g.density!=density || g.level!=level ||
                g.footprint_width<=0.F || g.footprint_depth<=0.F) continue;
            // Include frontage in the fit itself. Multiplying the rounded
            // float scale back into a double-width parcel can reject an
            // otherwise exact fit by a few ulps.
            const float frontage_scale=g.road_frontage>0.F ?
                static_cast<float>(parcel.footprint.width)/g.road_frontage : g.maximum_scale;
            const float scale=std::min({static_cast<float>(parcel.footprint.width)/g.footprint_width,
                static_cast<float>(parcel.footprint.depth)/g.footprint_depth,frontage_scale,g.maximum_scale});
            if (!std::isfinite(scale) || scale<.70F) continue;
            const float area=g.footprint_width*g.footprint_depth*scale*scale;
            if (area>best_area) { best_area=area; chosen=assets::GrowableBuildingSelection{item.revision,scale}; }
        }
    }
    if (!chosen) return result;
    const auto* replacement = catalog.resolve(chosen->revision);
    if (!replacement || !is_procedural_building(*replacement)) return result;
    if (!result) result=building::BuildingAssetBinding{entity.id};
    result->revision = chosen->revision;
    result->scale = chosen->scale;
    result->offset_x = 0.F;
    result->offset_z = 0.F;
    return result;
}

[[nodiscard]] inline building::BuildingAssetBinding resolve_presentation_revision(
    const assets::GrowableBuildingCatalog& catalog, const building::BuildingEntity& entity,
    const building::ParcelRecord& parcel, const building::BuildingAssetBinding& binding, bool only) {
    return *resolve_presentation_binding(catalog,entity,parcel,&binding,only);
}

} // namespace metroplex::graphics

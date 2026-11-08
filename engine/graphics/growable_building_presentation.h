#pragma once

#include "engine/assets/growable_buildings.h"
#include "engine/building/parcel_building.h"

#include <cstdlib>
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

[[nodiscard]] inline building::BuildingAssetBinding resolve_presentation_revision(
    const assets::GrowableBuildingCatalog& catalog, const building::BuildingEntity& entity,
    const building::ParcelRecord& parcel, const building::BuildingAssetBinding& binding, bool only) {
    auto result = binding;
    const auto* old = catalog.resolve(binding.revision);
    if (!only || !old || !old->growable.enabled ||
        is_procedural_building(*old)) return result;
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
    if (!selection) return result;
    const auto* replacement = catalog.resolve(selection->revision);
    if (!replacement || !is_procedural_building(*replacement)) return result;
    result.revision = selection->revision;
    result.scale = selection->scale;
    result.offset_x = 0.F;
    result.offset_z = 0.F;
    return result;
}

} // namespace metroplex::graphics

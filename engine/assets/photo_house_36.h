#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace metroplex::assets::photo_house_36 {
inline constexpr float lot_width=12.0F,lot_depth=12.8F;
inline AssetUuid id() {return make_test_asset_uuid(0x47524F5741424C45ULL+36ULL);}
inline bool owns_lot(const AssetDocument& d) {
    return d.id==id() && d.provenance.starts_with("Metroplex photo ochre louver v2") &&
        d.growable.enabled && d.growable.use==GrowableBuildingUse::Residential &&
        d.growable.density==GrowableBuildingDensity::Low &&
        d.growable.minimum_scale==1 && d.growable.maximum_scale==1 &&
        std::abs(d.growable.footprint_width-lot_width)<.001F &&
        std::abs(d.growable.footprint_depth-lot_depth)<.001F;
}
AssetDocument document();
AssetDocument distant_document(const AssetDocument& source);
} // namespace metroplex::assets::photo_house_36

#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace metroplex::assets::first4_baseline_house {
inline constexpr float lot_width=12.6F,lot_depth=13.8F;
inline AssetUuid id() {return make_test_asset_uuid(0x47524F5741424C45ULL);}
inline bool owns_lot(const AssetDocument& d) {
    return d.id==id() && d.provenance.starts_with("Metroplex photo kawara v2") &&
        d.growable.enabled && d.growable.use==GrowableBuildingUse::Residential &&
        d.growable.density==GrowableBuildingDensity::Low &&
        d.growable.minimum_scale==1 && d.growable.maximum_scale==1 &&
        std::abs(d.growable.footprint_width-lot_width)<.001F &&
        std::abs(d.growable.footprint_depth-lot_depth)<.001F;
}
AssetDocument document();
AssetDocument distant_document(const AssetDocument& source);
} // namespace metroplex::assets::first4_baseline_house

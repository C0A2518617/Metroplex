#pragma once
#include "engine/assets/photo_house_37.h"
#include "engine/assets/photo_house_1.h"
#include "engine/assets/photo_house_38.h"
#include "engine/assets/photo_house_43.h"
#include "engine/assets/photo_detached_palettes.h"
#include <array>
#include <cmath>

namespace metroplex::assets::photo_detached_houses {
inline constexpr std::array<std::size_t,4> indices{37,1,38,43};
inline constexpr std::array<std::array<double,2>,4> footprints{{
    {9.2,13.4},{6.4,10.2},{5.8,9.4},{5.4,9.4}}};
// Revision-2 and later documents carry this provenance and fixed, complete site.
// Archived revision-1 geometry retains its original dimensions and fitting.
inline int index(const AssetDocument& doc) {
    if(doc.asset_type!=AssetBuilderType::Building ||
        doc.provenance.find("photo detached v2")==std::string::npos ||
        !doc.growable.enabled || doc.growable.use!=GrowableBuildingUse::Residential ||
        doc.growable.density!=GrowableBuildingDensity::Low ||
        doc.growable.minimum_scale!=1 || doc.growable.maximum_scale!=1)return -1;
    for(std::size_t i=0;i<indices.size();++i)
        if(doc.id==make_test_asset_uuid(0x47524F5741424C45ULL+indices[i]) &&
            std::abs(doc.growable.footprint_width-footprints[i][0])<.001F &&
            std::abs(doc.growable.footprint_depth-footprints[i][1])<.001F)
            return static_cast<int>(indices[i]);
    return -1;
}
inline bool owns_lot(const AssetDocument& doc) { return index(doc)>=0; }
inline AssetDocument revision2_document(std::size_t slot) {
    switch(slot) {
    case 37:return photo_house_37::document();
    case 1:return photo_house_1::document();
    case 38:return photo_house_38::document();
    case 43:return photo_house_43::document();
    default:return {};
    }
}
inline AssetDocument document(std::size_t slot) {
    auto doc=revision2_document(slot);
    if(index(doc)>=0)photo_detached_palettes::apply(doc,slot);
    return doc;
}
inline AssetDocument distant_document(const AssetDocument& doc) {
    switch(index(doc)) {
    case 37:return photo_house_37::distant_document(doc);
    case 1:return photo_house_1::distant_document(doc);
    case 38:return photo_house_38::distant_document(doc);
    case 43:return photo_house_43::distant_document(doc);
    default:return doc;
    }
}
} // namespace metroplex::assets::photo_detached_houses

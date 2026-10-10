#pragma once
#include "engine/assets/asset_builder.h"
#include <cmath>

namespace metroplex::assets::industrial_medium {
inline constexpr std::array<std::size_t,5> indices{18,19,85,86,87};
inline constexpr std::array<std::array<double,2>,5> footprints{{{24,26},{30,28},{24,24},{28,28},{26,28}}};
inline AssetUuid id(std::size_t slot) { return make_test_asset_uuid(0x47524F5741424C45ULL+slot); }
inline int index(const AssetDocument& doc) {
    if(doc.asset_type!=AssetBuilderType::Building || !doc.growable.enabled ||
       !doc.provenance.starts_with("Metroplex industrial medium v2") ||
       doc.growable.use!=GrowableBuildingUse::Industrial ||
       doc.growable.minimum_scale!=1 || doc.growable.maximum_scale!=1 ||
       doc.transform.size!=1 || doc.transform.ground_offset!=0 || doc.transform.orientation_degrees!=0)return -1;
    for(std::size_t i=0;i<indices.size();++i) {
        const bool timber=indices[i]==87;
        if(doc.id==id(indices[i]) && doc.growable.level==(timber?1:2) &&
           doc.growable.density==(timber?GrowableBuildingDensity::Low:GrowableBuildingDensity::Medium) &&
           std::abs(doc.growable.footprint_width-footprints[i][0])<.001 &&
           std::abs(doc.growable.footprint_depth-footprints[i][1])<.001 &&
           std::abs(doc.growable.road_frontage-footprints[i][0])<.001)return static_cast<int>(indices[i]);
    }
    return -1;
}
inline bool owns_lot(const AssetDocument& doc) {return index(doc)>=0;}
AssetDocument document(std::size_t slot);
AssetDocument previous_document(std::size_t slot);
AssetDocument distant_document(const AssetDocument& source);
}

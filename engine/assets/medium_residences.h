#pragma once
#include "engine/assets/asset_builder.h"
#include <cmath>
#include <string_view>

namespace metroplex::assets::medium_residences {
inline constexpr std::array<std::size_t,6> indices{5,40,55,61,62,63};
inline constexpr std::array<std::array<double,2>,6> footprints{{
    {16,16},{9,14},{28,16},{20,15},{19,18},{24,22}}};
inline AssetUuid id(std::size_t slot) {return make_test_asset_uuid(0x47524F5741424C45ULL+slot);}
inline int index(const AssetDocument& doc) {
    if(doc.asset_type!=AssetBuilderType::Building || !doc.growable.enabled ||
       !doc.provenance.starts_with("Metroplex residential medium v2") ||
       doc.growable.use!=GrowableBuildingUse::Residential ||
       doc.growable.density!=GrowableBuildingDensity::Medium || doc.growable.level!=2 ||
       doc.growable.minimum_scale!=1 || doc.growable.maximum_scale!=1)return -1;
    for(std::size_t i=0;i<indices.size();++i)
        if(doc.id==id(indices[i]) && std::abs(doc.growable.footprint_width-footprints[i][0])<.001 &&
           std::abs(doc.growable.footprint_depth-footprints[i][1])<.001 &&
           std::abs(doc.growable.road_frontage-footprints[i][0])<.001)return static_cast<int>(indices[i]);
    return -1;
}
inline bool owns_lot(const AssetDocument& doc) {return index(doc)>=0;}
AssetDocument document(std::size_t slot);
AssetDocument distant_document(const AssetDocument& source);
}

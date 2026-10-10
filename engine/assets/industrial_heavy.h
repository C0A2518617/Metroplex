#pragma once
#include "engine/assets/asset_builder.h"
#include <cmath>

namespace metroplex::assets::industrial_heavy {
inline constexpr std::array<std::size_t,5> indices{20,21,88,89,90};
inline constexpr std::array<std::array<double,2>,5> footprints{{{28,28},{30,28},{18,22},{30,28},{28,28}}};
inline AssetUuid id(std::size_t slot){return make_test_asset_uuid(0x47524F5741424C45ULL+slot);}
inline int index(const AssetDocument& d){
    if(d.asset_type!=AssetBuilderType::Building || !d.growable.enabled ||
       !d.provenance.starts_with("Metroplex industrial heavy v2") ||
       d.growable.use!=GrowableBuildingUse::Industrial || d.growable.minimum_scale!=1 || d.growable.maximum_scale!=1 ||
       d.transform.size!=1 || d.transform.ground_offset!=0 || d.transform.orientation_degrees!=0)return -1;
    for(std::size_t i=0;i<indices.size();++i)if(d.id==id(indices[i]) &&
        d.growable.density==(indices[i]==88?GrowableBuildingDensity::Medium:GrowableBuildingDensity::High) &&
        d.growable.level==(indices[i]==88?2:3) &&
        std::abs(d.growable.footprint_width-footprints[i][0])<.001 &&
        std::abs(d.growable.footprint_depth-footprints[i][1])<.001 &&
        std::abs(d.growable.road_frontage-footprints[i][0])<.001)return static_cast<int>(indices[i]);
    return -1;
}
inline bool owns_lot(const AssetDocument& d){return index(d)>=0;}
AssetDocument previous_document(std::size_t slot);
AssetDocument document(std::size_t slot);
AssetDocument distant_document(const AssetDocument& source);
}

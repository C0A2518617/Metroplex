#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cmath>
#include <string_view>
#include <span>

namespace metroplex::assets::older_neighborhood {
inline constexpr std::array<std::size_t,2> indices{82,83};
inline constexpr std::array<std::array<double,2>,2> footprints{{{8.6,8.6},{10.4,8.6}}};
inline AssetUuid id(std::size_t slot) { return make_test_asset_uuid(0x47524F5741424C45ULL+slot); }
inline int index(const AssetDocument& doc) {
    if(doc.asset_type!=AssetBuilderType::Building || !doc.growable.enabled ||
       doc.provenance.find("older neighborhood v1")==std::string::npos ||
       doc.growable.density!=GrowableBuildingDensity::Low ||
       doc.growable.minimum_scale!=1 || doc.growable.maximum_scale!=1)return -1;
    for(std::size_t i=0;i<indices.size();++i)
        if(doc.id==id(indices[i]) && doc.growable.use==(i==0?GrowableBuildingUse::Commercial:GrowableBuildingUse::Residential) &&
           std::abs(doc.growable.footprint_width-footprints[i][0])<.001 &&
           std::abs(doc.growable.footprint_depth-footprints[i][1])<.001)return static_cast<int>(indices[i]);
    return -1;
}

AssetDocument document(std::size_t slot);
AssetDocument distant_document(const AssetDocument& source);
} // namespace metroplex::assets::older_neighborhood

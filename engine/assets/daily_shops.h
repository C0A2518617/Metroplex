#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>

namespace metroplex::assets::daily_shops {
// Published successors only. The original generators remain immutable.
inline constexpr std::array<std::size_t,4> indices{10,56,66,67};
inline constexpr std::array<std::array<double,2>,4> footprints{{{10,10},{7,9},{10,11},{16,10}}};
inline AssetUuid id(std::size_t slot){return make_test_asset_uuid(0x47524F5741424C45ULL+slot);}
inline bool contains(std::size_t slot){return std::find(indices.begin(),indices.end(),slot)!=indices.end();}
inline int index(const AssetDocument& d){
 if(!d.provenance.starts_with("Metroplex daily shops v2;") || d.asset_type!=AssetBuilderType::Building ||
    !d.growable.enabled || d.growable.use!=GrowableBuildingUse::Commercial ||
    d.growable.density!=GrowableBuildingDensity::Low || d.growable.level!=1 ||
    d.growable.minimum_scale!=1 || d.growable.maximum_scale!=1 ||
    d.transform.size!=1 || d.transform.ground_offset!=0 || d.transform.orientation_degrees!=0)return -1;
 for(std::size_t i=0;i<indices.size();++i)if(d.id==id(indices[i]) &&
    d.growable.footprint_width==float(footprints[i][0]) && d.growable.footprint_depth==float(footprints[i][1]) &&
    d.growable.road_frontage==float(footprints[i][0]))return int(indices[i]);
 return -1;
}
inline unsigned ordinal(const AssetDocument& d){const auto slot=index(d);for(unsigned i=0;i<indices.size();++i)if(int(indices[i])==slot)return i;return 0;}
inline bool owns_lot(const AssetDocument& d){return index(d)>=0;}
inline unsigned schedule(const AssetDocument& d){return index(d)==10?3U:0U;}
AssetDocument document(std::size_t slot);
AssetDocument distant_document(const AssetDocument& source);
} // namespace metroplex::assets::daily_shops

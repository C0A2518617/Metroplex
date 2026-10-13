#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>

namespace metroplex::assets::daily_shops {
// Published successors only. The original generators remain immutable.
inline constexpr std::array<std::size_t,9> indices{10,56,66,67,91,92,59,93,82};
inline constexpr std::array<std::array<double,2>,9> footprints{{{10,10},{7,9},{10,11},{16,10},{6.4,8.4},{6,8},{18,20},{7,9},{8.6,8.6}}};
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
inline unsigned schedule(const AssetDocument& d){const auto slot=index(d);return slot==10?3U:(slot==59||slot==93)?2U:0U;}
inline unsigned revision(std::size_t slot){return slot>=91?2U:3U;}
struct Layout {float half,back,front,eave,entry;};
inline Layout layout(int slot){switch(slot){
 case 10:return {4,-3.8F,3.2F,3.1F,2.6F};
 case 56:return {2.7F,-3.4F,2.8F,3.F,1.75F};
 case 66:return {4,-4.1F,3.1F,3.5F,2.65F};
 case 67:return {7.2F,-3.7F,3.3F,3.24F,1.2F};
 case 91:return {2.4F,-3.2F,2.6F,3.F,1.45F};
 case 92:return {2.25F,-2.9F,2.5F,3.2F,1.35F};
 case 59:return {7,-7.F,3.F,3.75F,5.5F};
 case 93:return {2.7F,-3.5F,2.9F,3.25F,1.75F};
 case 82:return {3.5F,-3.51F,2.91F,3.04F,.47F};
 default:return {};}}
AssetDocument document(std::size_t slot);
// Snapshot of the published pre-Gemini-loop revision. Keep its generators
// immutable so saved towns can resolve their original geometry and materials.
inline unsigned previous_revision(std::size_t slot){return slot>=91?1U:2U;}
AssetDocument previous_document(std::size_t slot);
AssetDocument distant_document(const AssetDocument& source);
} // namespace metroplex::assets::daily_shops

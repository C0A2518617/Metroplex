#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::medium_commercial {
// Add only completed, reviewed successors here. Never reinterpret revision1.
inline constexpr std::array<std::size_t,2> indices{49,50};
inline constexpr std::array<std::array<double,2>,2> footprints{{{12,15},{16,19}}};
inline AssetUuid id(std::size_t slot){return make_test_asset_uuid(0x47524F5741424C45ULL+slot);}
inline bool contains(std::size_t slot){return std::find(indices.begin(),indices.end(),slot)!=indices.end();}
inline int index(const AssetDocument& d){
 if(!d.provenance.starts_with("Metroplex medium commercial v2;") || !d.growable.enabled ||
 d.growable.use!=GrowableBuildingUse::Commercial || d.growable.density!=GrowableBuildingDensity::Medium ||
 d.growable.level!=2 || d.growable.minimum_scale!=1 || d.growable.maximum_scale!=1 ||
 d.transform.size!=1 || d.transform.ground_offset!=0 || d.transform.orientation_degrees!=0)return -1;
 for(std::size_t i=0;i<indices.size();++i)if(d.id==id(indices[i]) &&
 d.growable.footprint_width==float(footprints[i][0]) && d.growable.footprint_depth==float(footprints[i][1]) &&
 d.growable.road_frontage==float(footprints[i][0]))return int(indices[i]);
 return -1;
}
inline bool owns_lot(const AssetDocument& d){return index(d)>=0;}
inline unsigned revision(std::size_t){return 2;}
inline unsigned schedule(const AssetDocument&){return 0;}
struct Layout {float half,back,front,eave,entry;};
inline Layout layout(int slot){return slot==49?Layout{5,-5,5,3.3F,1.6F}:Layout{7,-6,6,3.6F,2.F};}
AssetDocument document(std::size_t slot);
AssetDocument distant_document(const AssetDocument& source);
}

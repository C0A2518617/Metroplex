#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::medium_commercial {
// Add only completed, reviewed successors here. Never reinterpret revision1.
inline constexpr std::array<std::size_t,11> indices{49,50,11,39,73,53,58,12,68,41,75};
inline constexpr std::array<std::array<double,2>,11> footprints{{{12,15},{16,19},{10,13},{9,14},{12,14},{24,26},{24,24},{28,24},{28,26},{18,22},{16,20}}};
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
// Only Gemini-reviewed successors enter the current catalog. Revision2 remains
// available verbatim for old save bindings and before/after comparisons.
inline constexpr std::array<std::size_t,11> improved_indices{49,50,11,39,73,53,58,12,68,41,75};
inline bool improved(std::size_t slot){return std::find(improved_indices.begin(),improved_indices.end(),slot)!=improved_indices.end();}
inline unsigned revision(std::size_t slot){return improved(slot)?3U:2U;}
inline unsigned schedule(const AssetDocument& d){return index(d)==41?3U:(index(d)==73 || index(d)==53 || index(d)==75)?2U:0U;}
// Ordinal15 is a shared ground-floor light region, not a building ID. Keep0..10 immutable.
inline bool broad_site(int slot){return slot==53 || slot==58 || slot==12;}
inline bool final_site(int slot){return slot==68 || slot==41 || slot==75;}
inline unsigned lighting_region(const AssetDocument& d){return index(d)==49?9U:index(d)==50?10U:(broad_site(index(d)) || index(d)==68)?14U:(index(d)==41 || index(d)==75)?13U:15U;}
// Published Near documents stay immutable. Only these reviewed Compact policies change.
inline bool refined_lod(const AssetDocument& d){const int slot=index(d);return slot==11 || slot==39 || slot==73 || broad_site(slot) || final_site(slot);}
inline bool near_only(const AssetDocument& d,std::string_view name){return (refined_lod(d) || d.provenance.find("Gemini successor v3;")!=std::string::npos) &&
 ((name.starts_with("Interior ") && name!="Interior flush ground floor") || name.starts_with("Shop bounded ") || name.starts_with("Detail "));}
inline bool flat_compact_window(const AssetDocument& d,std::string_view name){return refined_lod(d) &&
 (name.starts_with("Recessed opening ") || name.find("room proxy")!=std::string_view::npos);}

inline unsigned object_schedule(const AssetDocument& d,const std::string& name){
 if(name.starts_with("Upper residential") || name.starts_with("Common ") || name.starts_with("Independent "))return 3U;
 if(name.find("[hours:late]")!=std::string::npos)return 1U;
 if(name.find("[hours:extended]")!=std::string::npos)return 2U;
 if(name.find("[hours:day]")!=std::string::npos)return 0U;
 return schedule(d);
}
struct Layout {float half,back,front,eave,entry;};
inline Layout layout(int slot){return slot==68?Layout{11,-10,8,4.F,-5}:slot==41?Layout{7,-8,6,3.8F,-4}:slot==75?Layout{6,-7,6,4.2F,-4}:slot==53?Layout{10,-10,8,3.8F,-5}:slot==58?Layout{10,-8,8,4.2F,-5}:slot==12?Layout{12,-10,8,4.F,-5}:slot==11?Layout{4,-4.5F,4.5F,3.2F,.65F}:slot==39?Layout{3.4F,-4.5F,4.5F,3.1F,.65F}:slot==73?Layout{4.8F,-4.5F,4.5F,3.5F,.65F}:slot==49?Layout{5,-5,5,3.3F,1.6F}:Layout{7,-6,6,3.6F,2.F};}
AssetDocument document(std::size_t slot);
AssetDocument document_revision2(std::size_t slot);
AssetDocument distant_document(const AssetDocument& source);
}

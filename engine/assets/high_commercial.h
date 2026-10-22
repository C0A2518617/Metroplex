#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::high_commercial {
// Only completed successors. Revision1 stays in the catalog archive.
inline constexpr std::array<std::size_t,10> indices{14,32,60,13,46,76,69,74,33,45};
inline constexpr std::array<std::array<double,2>,10> footprints{{{44,36},{32,32},{32,30},{44,38},{40,32},{42,36},{44,38},{32,32},{48,44},{14,20}}};
inline constexpr std::array<std::size_t,9> reference_indices{14,60,69,32,13,74,76,33,46};
inline bool reference_improved(std::size_t slot){return std::find(reference_indices.begin(),reference_indices.end(),slot)!=reference_indices.end();}
inline unsigned previous_revision(std::size_t slot){return slot==32 || slot==45?3U:2U;}
inline unsigned revision(std::size_t slot){return (slot==45 || slot==46)?4U:previous_revision(slot)+(reference_improved(slot)?1U:0U);}
inline AssetUuid id(std::size_t slot){return make_test_asset_uuid(0x47524F5741424C45ULL+slot);}
inline bool contains(std::size_t slot){return std::find(indices.begin(),indices.end(),slot)!=indices.end();}
inline int index(const AssetDocument& d){
 if(!d.provenance.starts_with("Metroplex high commercial v2;") || !d.growable.enabled ||
 d.growable.use!=GrowableBuildingUse::Commercial || d.growable.density!=GrowableBuildingDensity::High ||
 d.growable.level!=3 || d.growable.minimum_scale!=1 || d.growable.maximum_scale!=1 ||
 d.transform.size!=1 || d.transform.ground_offset!=0 || d.transform.orientation_degrees!=0)return -1;
 for(std::size_t i=0;i<indices.size();++i)if(d.id==id(indices[i]) && d.growable.footprint_width==float(footprints[i][0]) &&
 d.growable.footprint_depth==float(footprints[i][1]) && d.growable.road_frontage==float(footprints[i][0]))return int(indices[i]);
 return -1;
}
inline bool owns_lot(const AssetDocument& d){return index(d)>=0;}
inline bool minamo_operational(const AssetDocument& d){return index(d)==46 && d.mesh_path=="models/high_commercial/46_letters_polish_v4.obj";}
inline unsigned schedule(const AssetDocument& d){return index(d)==74?1U:index(d)==32 || index(d)==33 || index(d)==45 || index(d)==13 || index(d)==76?2U:0U;}
inline unsigned object_schedule(const AssetDocument& d,const std::string& n){
 if(n.starts_with("Common ") || n.find("[hours:always]")!=std::string::npos)return 3;
 if(n.find("[hours:night]")!=std::string::npos)return 1;
 if(n.find("[hours:extended]")!=std::string::npos)return 2;
 if(n.find("[hours:day]")!=std::string::npos)return 0;
 if(index(d)==13 && (n.starts_with("Interior ") || n.starts_with("Ground ") || n.starts_with("Entrance ") || n.starts_with("Display ")))return 3;
 if(index(d)==33 && (n.starts_with("Display ") || n.starts_with("Interior supported display") || n.starts_with("Interior display")))return 0;
 if(index(d)==76 && (n.starts_with("Display ") || n.starts_with("Interior supported display") || n.starts_with("Interior display")))return 0;
 return schedule(d);
}
inline unsigned lighting_region(const AssetDocument& d){return index(d)==45?15U:14U;}
inline bool near_only(const AssetDocument& d,std::string_view n){return owns_lot(d) &&
 (n.starts_with("Detail ") || (n.starts_with("Interior ") && n!="Interior flush ground floor"));}
inline bool flat_compact_window(const AssetDocument& d,std::string_view n){return owns_lot(d) &&
 (n.starts_with("Opening ") || n.find("room proxy")!=std::string_view::npos);}
struct Layout{float half,back,front,eave,entry;};
inline Layout layout(int s){return s==33?Layout{20,-14,8,4.8F,-5}:s==45?Layout{4,-7,5,3.6F,-1}:s==69?Layout{19,-14,8,4.8F,-5}:s==74?Layout{12,-10,8,4.8F,-5}:s==13?Layout{19,-12,8,4.8F,-5}:s==46?Layout{17,-11,8,4.8F,-5}:s==76?Layout{18,-13,8,4.8F,-5}:s==14?Layout{19,-14,8,4.8F,-5}:s==32?Layout{12,-12,8,4.8F,-5}:Layout{12,-10,8,4.8F,-5};}
AssetDocument revision2_document(std::size_t slot);
AssetDocument previous_document(std::size_t slot);
AssetDocument reference_document(std::size_t slot);
AssetDocument document(std::size_t slot);
AssetDocument distant_document(const AssetDocument& source);
}

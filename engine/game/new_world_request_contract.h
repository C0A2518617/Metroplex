#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace metroplex::game::new_world_request {

// Pure request vocabulary and constraints shared by UI ingress and the app.
// Terrain application and creation admission stay with their runtime owners.
struct Preset { std::string_view id, name; };
inline constexpr std::array presets{
    Preset{"Japan","日本 / Japan (DEM)"},Preset{"JapanFull","日本 1:1 / Japan"},
    Preset{"Flat","Flat"},Preset{"Rolling","Rolling"},Preset{"Ridge","Ridge"},Preset{"Coastal","Coastal"},
    Preset{"RiverTerrace","河岸段丘（日本） / River Terrace"},
    Preset{"MountainBasin","山間盆地（日本） / Mountain Basin"},
    Preset{"LakesideBasin","湖岸盆地（日本） / Lakeside Basin"},
    Preset{"NaturalTerrainV1","自然地形（実験版） / Natural terrain (Experimental)"},
    Preset{"JapaneseCoast","日本の砂浜と松林 / Japanese Coast"}};
inline std::optional<std::size_t> preset_index(std::string_view id) {
    for(std::size_t i=0;i<presets.size();++i)if(presets[i].id==id)return i;
    return std::nullopt;
}
struct Request {
    std::string request_id,city_name,preset_id,difficulty,start_preset;
    std::optional<bool> tutorial_enabled;
    bool infinite_funds=false,unlock_all=false;
    // Map content layers kept by this world: Wild, Connections or Settlements.
    std::string map_content="Connections";
    friend bool operator==(const Request&,const Request&)=default;
};
inline bool valid_map_content(std::string_view value) {
    return value=="Wild" || value=="Connections" || value=="Settlements";
}
inline bool valid_name(std::string_view name) {
    // Keep existing city-name byte/control bounds; also reject blank input.
    return !name.empty() && name.size()<=96 &&
        std::any_of(name.begin(),name.end(),[](unsigned char c){return c!=' ';}) &&
        std::none_of(name.begin(),name.end(),[](unsigned char c){return c<0x20 || c==0x7f;});
}
inline bool valid_request_id(std::string_view id) {
    return !id.empty() && id.size()<=64 && std::all_of(id.begin(),id.end(),[](unsigned char c){
        return (c>='a'&&c<='z') || (c>='A'&&c<='Z') || (c>='0'&&c<='9') || c=='_' || c=='.' || c==':' || c=='-';});
}

} // namespace metroplex::game::new_world_request

#pragma once
#include "engine/terrain/terrain_heightfield.h"
#include "engine/game/new_world_request_contract.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace metroplex::app::new_world {
using game::new_world_request::Preset;
using game::new_world_request::presets;
using game::new_world_request::preset_index;
using game::new_world_request::Request;
using game::new_world_request::valid_name;
using game::new_world_request::valid_request_id;

// Shared by the native selector and its portable tests; IDs are append-only.
inline std::size_t terrain_preset_index(const terrain::TerrainConfig& config) {
    using namespace terrain;
    if(terrain_generator_is_japanese_coast(config.generator_version))return 10;
    if(config.fixture==TerrainFixture::Natural)return 9;
    if(config.fixture==TerrainFixture::Japan)return 0;
    if(config.fixture==TerrainFixture::JapanFull)return 1;
    if(config.fixture==TerrainFixture::RiverValley) {
        if(config.blueprint_preset==TerrainBlueprintPreset::LakesideBasin)return 8;
        if(config.blueprint_preset==TerrainBlueprintPreset::MountainBasin)return 7;
        return 6;
    }
    return static_cast<std::size_t>(config.fixture)+2;
}
inline bool select_terrain_preset(terrain::TerrainConfig& config,std::string_view id,std::uint64_t user_seed) {
    const auto index=preset_index(id);
    if(!index)return false;
    using namespace terrain;
    const bool leaving_japan=terrain_fixture_is_japan(config.fixture);
    const auto value=*index;
    config.blueprint_preset=TerrainBlueprintPreset::RiverTerrace;
    if(value<2) {
        config.fixture=value==0?TerrainFixture::Japan:TerrainFixture::JapanFull;
        config.generator_version=value==0?terrain_generator_japan_dem_version:terrain_generator_japan_full_version;
        config.water_level=0.0;
        config.seed=value==0?0x4A4150414E44454DULL:0x4A4150414E46554CULL;
    } else if(value==10) {
        config.fixture=TerrainFixture::Coastal;
        config.generator_version=terrain_generator_japanese_coast_v20_version;
        config.water_level=0.0;
        config.seed=user_seed;
    } else if(value==9) {
        config.fixture=TerrainFixture::Natural;
        config.generator_version=terrain_generator_natural_version;
        config.water_level=0.0;
        config.seed=user_seed;
    } else if(value<=5) {
        config.fixture=static_cast<TerrainFixture>(value-2);
        config.generator_version=terrain_generator_current_version;
    } else {
        config.fixture=TerrainFixture::RiverValley;
        config.generator_version=terrain_generator_dramatic_blueprint_version;
        config.blueprint_preset=value==8?TerrainBlueprintPreset::LakesideBasin:
            value==7?TerrainBlueprintPreset::MountainBasin:TerrainBlueprintPreset::RiverTerrace;
    }
    if(config.fixture==TerrainFixture::Flat)config.water_level=-100.0;
    else if(config.water_level<=-99.0)config.water_level=0.0;
    if(leaving_japan&&!terrain_fixture_is_japan(config.fixture))config.seed=user_seed;
    return true;
}
enum class Error { None,InvalidName,InvalidPreset,InvalidSettings,InvalidRequest,NotInSetup,Conflict,CreateFailed };
inline std::string_view error_name(Error e) {
    constexpr std::array names{"None","InvalidName","InvalidPreset","InvalidSettings","InvalidRequest","NotInSetup","Conflict","CreateFailed"};
    return names[static_cast<unsigned>(e)];
}
struct Status {
    std::string request_id,state="idle",message,city_id;
    Error error=Error::None;
    std::uint64_t revision=0;
};
enum class Admission { Start,Replay,Rejected };
class Creation {
public:
    const Status& status()const noexcept{return status_;}
    bool creating()const noexcept{return creating_;}
    void reset_status(){ status_={};status_.revision=++revision_; }
    void reject(std::string id,Error error,std::string message){
        status_={std::move(id),"error",std::move(message),{},error,++revision_};
    }
    Admission begin(const Request& request,bool in_setup) {
        if(last_ && request.request_id==last_->request_id) {
            if(request==*last_) {status_=cached_;return Admission::Replay;}
            reject(request.request_id,Error::Conflict,"This creation request was already used");return Admission::Rejected;
        }
        if(creating_) {
            if(active_ && request==*active_) {
                status_={request.request_id,"creating","Creating world",{},Error::None,++revision_};
                return Admission::Replay;
            }
            reject(request.request_id,Error::Conflict,"World creation is already in progress");return Admission::Rejected;
        }
        Error error=Error::None;std::string message;
        if(!in_setup){error=Error::NotInSetup;message="Open New World before creating a city";}
        else if(!valid_request_id(request.request_id)){error=Error::InvalidRequest;message="Invalid creation request";}
        else if(!valid_name(request.city_name)){error=Error::InvalidName;message="Enter a city name of at most96UTF8bytes without control characters";}
        else if(!preset_index(request.preset_id)){error=Error::InvalidPreset;message="Select a valid map";}
        else if((request.difficulty!="Easy"&&request.difficulty!="Normal"&&request.difficulty!="Hard") ||
            (request.start_preset!="Empty"&&request.start_preset!="RailReady") || !request.tutorial_enabled.has_value() ||
            !game::new_world_request::valid_map_content(request.map_content)) {
            error=Error::InvalidSettings;message="Select valid world settings";
        }
        if(error!=Error::None){reject(request.request_id,error,std::move(message));return Admission::Rejected;}
        active_=request;creating_=true;
        status_={request.request_id,"creating","Creating world",{},Error::None,++revision_};
        return Admission::Start;
    }
    void succeed(std::string city_id){finish(Error::None,"World created",std::move(city_id));}
    void fail(){finish(Error::CreateFailed,"Unable to create world",{});}
private:
    void finish(Error error,std::string message,std::string city_id){
        if(!active_)return;
        status_={active_->request_id,error==Error::None?"success":"error",std::move(message),std::move(city_id),error,++revision_};
        last_=active_;cached_=status_;active_.reset();creating_=false;
    }
    Status status_{},cached_{};
    std::optional<Request> active_,last_;
    std::uint64_t revision_=0;
    bool creating_=false;
};
} // namespace metroplex::app::new_world

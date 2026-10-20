#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace metroplex::app::new_world {
struct Preset { std::string_view id, name; };
inline constexpr std::array presets{
    Preset{"Japan","日本 / Japan (DEM)"},Preset{"JapanFull","日本 1:1 / Japan"},
    Preset{"Flat","Flat"},Preset{"Rolling","Rolling"},Preset{"Ridge","Ridge"},Preset{"Coastal","Coastal"},
    Preset{"RiverTerrace","河岸段丘（日本） / River Terrace"},
    Preset{"MountainBasin","山間盆地（日本） / Mountain Basin"},
    Preset{"LakesideBasin","湖岸盆地（日本） / Lakeside Basin"}};
inline std::optional<std::size_t> preset_index(std::string_view id) {
    for(std::size_t i=0;i<presets.size();++i)if(presets[i].id==id)return i;
    return std::nullopt;
}
enum class Error { None,InvalidName,InvalidPreset,InvalidSettings,InvalidRequest,NotInSetup,Conflict,CreateFailed };
inline std::string_view error_name(Error e) {
    constexpr std::array names{"None","InvalidName","InvalidPreset","InvalidSettings","InvalidRequest","NotInSetup","Conflict","CreateFailed"};
    return names[static_cast<unsigned>(e)];
}
struct Request {
    std::string request_id,city_name,preset_id,difficulty,start_preset;
    std::optional<bool> tutorial_enabled;
    friend bool operator==(const Request&,const Request&)=default;
};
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
            (request.start_preset!="Empty"&&request.start_preset!="RailReady") || !request.tutorial_enabled.has_value()) {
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

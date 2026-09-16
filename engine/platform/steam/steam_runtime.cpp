#include "engine/platform/steam/steam_runtime.h"
#include "engine/platform/steam/achievement_sync.h"
#include <chrono>
#ifdef METROPLEX_STEAM_SDK
#include <steam/steam_api.h>
#endif

namespace metroplex::platform::steam {
struct Runtime::Impl {
    bool initialized=false;
    bool writes_enabled=false;
    bool account_changed=false;
    AchievementSync achievements;
    std::string status="Steam disabled (standalone mode)";
#ifdef METROPLEX_STEAM_SDK
    CSteamID account; // In-memory guard only; never persisted or logged.
    CCallbackManual<Impl, UserStatsStored_t> stored_callback;
    void on_stored(UserStatsStored_t* result) {
        if (result->m_nGameID != app_id || !writes_enabled || account_changed || !achievements.awaiting_ack() ||
            !SteamUser() || SteamUser()->GetSteamID()!=account) return;
        achievements.acknowledge(result->m_eResult==k_EResultOK);
        status=result->m_eResult==k_EResultOK ? "Steam achievements saved" : "Steam achievement save failed; retry pending";
    }
    bool ensure(std::string_view name) {
        bool unlocked=false;
        const std::string api(name);
        if (!SteamUserStats()->GetAchievement(api.c_str(), &unlocked)) {
            status="Steam achievement unavailable: "+api+" (registration or connection pending)";
            return false;
        }
        // Already-set client cache still needs a StoreStats acknowledgement.
        return unlocked || SteamUserStats()->SetAchievement(api.c_str());
    }
    bool store() {
        const bool accepted=SteamUserStats()->StoreStats();
        status=accepted ? "Steam achievement save pending" : "Steam achievement save unavailable; retry pending";
        return accepted;
    }
#endif
    ~Impl() {
#ifdef METROPLEX_STEAM_SDK
        if(initialized) { stored_callback.Unregister(); SteamAPI_Shutdown(); }
#endif
    }
};
Runtime::Runtime():impl_(std::make_unique<Impl>()) {}
Runtime::~Runtime()=default;
bool Runtime::connected() const noexcept {return impl_->initialized;}
const std::string& Runtime::status() const noexcept {return impl_->status;}
bool Runtime::start(bool enabled) {
    if(impl_->initialized)return true;
    if(!enabled)return false;
#ifdef METROPLEX_STEAM_SDK
    SteamErrMsg error{};
    if(SteamAPI_InitEx(&error)!=k_ESteamAPIInitResult_OK) {
        impl_->status="Steam unavailable: "+std::string(error);
        return false;
    }
    // Reject a development launch using another application's ID (e.g. 480).
    if(!SteamUtils() || SteamUtils()->GetAppID()!=app_id || !SteamApps() ||
        !SteamApps()->BIsSubscribed() || !SteamUserStats() || !SteamUser()) {
        SteamAPI_Shutdown();
        impl_->status="Steam unavailable: expected App ID 5143900 and a licensed account";
        return false;
    }
    impl_->initialized=true;
    impl_->account=SteamUser()->GetSteamID();
    impl_->stored_callback.Register(impl_.get(), &Impl::on_stored);
    impl_->status="Steam connected: App ID 5143900; achievements read-only";
    return true;
#else
    impl_->status="Steam SDK not enabled in this build";
    return false;
#endif
}
void Runtime::pump() {
#ifdef METROPLEX_STEAM_SDK
    if(!impl_->initialized) return;
    if(SteamUser()->GetSteamID()!=impl_->account) {
        impl_->account_changed=true;
        impl_->writes_enabled=false;
        impl_->status="Steam account changed; restart before syncing achievements";
    }
    SteamAPI_RunCallbacks();
    if(impl_->writes_enabled && SteamUser()->BLoggedOn()) {
        const double now=std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        impl_->achievements.pump(now,*impl_);
    }
#endif
}
void Runtime::enable_achievement_writes() {
    if(impl_->initialized && !impl_->account_changed && !impl_->writes_enabled) {
        impl_->writes_enabled=true;
        impl_->status="Steam connected: normal gameplay achievements enabled";
    }
}
void Runtime::submit_achievements(std::uint64_t earned) {
    if(impl_->writes_enabled) impl_->achievements.submit(earned);
}
std::uint32_t Runtime::achievement_count() const {
#ifdef METROPLEX_STEAM_SDK
    if(impl_->initialized)return SteamUserStats()->GetNumAchievements();
#endif
    return 0;
}
AchievementState Runtime::achievement_state(std::string_view api_name) const {
    if(!impl_->initialized || api_name.empty() || api_name.size()>=128 ||
        api_name.find('\0')!=std::string_view::npos)return AchievementState::Unavailable;
#ifdef METROPLEX_STEAM_SDK
    bool unlocked=false;
    if(SteamUserStats()->GetAchievement(std::string(api_name).c_str(),&unlocked))
        return unlocked?AchievementState::Unlocked:AchievementState::Locked;
#endif
    return AchievementState::Unavailable;
}
}

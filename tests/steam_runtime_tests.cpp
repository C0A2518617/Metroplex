#include "engine/platform/steam/steam_runtime.h"
#include <iostream>
int main() {
    using namespace metroplex::platform::steam;
    // Never connects to Steam or changes account state in automated tests.
    Runtime runtime;
    if(app_id!=5143900 || runtime.connected() || runtime.start(false))return 1;
    runtime.enable_achievement_writes();
    runtime.submit_achievements(~std::uint64_t{0});
    runtime.pump();
    if(runtime.achievement_count()!=0)return 2;
    for(const auto* name:{"", "UNREGISTERED"})
        if(runtime.achievement_state(name)!=AchievementState::Unavailable)return 3;
    if(runtime.status().empty())return 4;
#ifdef METROPLEX_TEST_STEAM_STUB
    if(runtime.start(true) || runtime.connected() ||
        runtime.status()!="Steam SDK not enabled in this build")return 5;
#endif
    std::cout<<"Steam disabled lifecycle and unavailable achievements passed\n";
}

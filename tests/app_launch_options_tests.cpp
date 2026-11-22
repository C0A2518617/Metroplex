#include "engine/app/launch_options.h"

#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
template<class Action> void rejects(Action action) {
    bool rejected = false;
    try { action(); } catch (const std::runtime_error&) { rejected = true; }
    require(rejected, "invalid launch options were accepted");
}
}

int main() {
    try {
        using metroplex::app::LaunchArguments;
        const LaunchArguments quoted(L"--capture=\"C:/city shots --seed=999/night.png\" --other--seed=888 --wind-hdr-v1 --wind-hdr-emission=3");
        require(quoted.value(L"--capture=") == L"C:/city shots --seed=999/night.png", "quoted path lost spaces");
        require(quoted.value(L"--seed=").empty(), "substring inside quoted path or suffix matched --seed=");
        require(quoted.value(L"--absent=").empty(), "absent value was invented");
        require(!LaunchArguments(L"--no-wind-hdr-v1 --wind-hdr-v1-extra").has_exact_flag(L"--wind-hdr-v1"),
            "diagnostic substring enabled an exact flag");
        require(LaunchArguments(L"\"--wind-hdr-v1\"").has_exact_flag(L"--wind-hdr-v1"), "quoted exact flag lost");
        const auto wind = quoted.wind_hdr_options();
        require(wind.enabled && wind.explicitly_enabled && wind.emission_override == 3.F, "wind overrides changed");
        require(!LaunchArguments(L"--no-wind-hdr-v1").wind_hdr_options().enabled, "wind disable lost");
        require(LaunchArguments(L"").wind_hdr_options().enabled, "shipping wind default changed");
        rejects([] { (void)LaunchArguments(L"--wind-hdr-v1 --no-wind-hdr-v1").wind_hdr_options(); });
        rejects([] { (void)LaunchArguments(L"--wind-hdr-emission=1").wind_hdr_options(); });
        rejects([] { (void)LaunchArguments(L"--wind-hdr-v1 --wind-hdr-emission=1.0").wind_hdr_options(); });
        rejects([] { (void)LaunchArguments(L"--wind-hdr-normal-fixture=unknown").wind_hdr_options(); });
        const auto steam = LaunchArguments(L"--steam --borderless").steam_policy();
        require(steam.requested &&
                steam.achievement_gameplay == metroplex::app::steam_achievements_enabled_for_release &&
                !steam.probe,
            "ordinary Steam policy changed");
        for (const auto* token : {L"--play-city=100000", L"--unknown", L"--diagnostic-city-keys", L"--steam-probe"}) {
            const auto policy = LaunchArguments(std::wstring(L"--steam ") + token).steam_policy();
            require(policy.requested && !policy.achievement_gameplay, "diagnostic launch could submit achievements");
        }
        require(LaunchArguments(L"--steam-probe").steam_policy().probe, "Steam probe flag lost");
        require(LaunchArguments(L"--diagnostic-city-keys").steam_policy().diagnostic_city_keys, "city diagnostic flag lost");
        require(LaunchArguments(L"--play-city=shinkyo").city_options().playable == L"shinkyo", "city selection changed");
        rejects([] { (void)LaunchArguments(L"--play-city=shinkyo --benchmark-city=100000").city_options(); });
        require(!metroplex::app::SteamLaunchPolicy{}.achievement_gameplay,
            "default Steam policy must fail closed");
        require(!LaunchArguments(L"").steam_policy().achievement_gameplay,
            "non-Steam launch could submit achievements");
        std::cout << "launch option contracts passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}

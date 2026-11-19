#include "engine/app/launch_options.h"

#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace metroplex::app {

LaunchArguments::LaunchArguments(std::wstring arguments) : arguments_(std::move(arguments)) {}

bool LaunchArguments::has_exact_flag(std::wstring_view wanted) const {
    std::wistringstream stream(arguments_);
    for (std::wstring token; stream >> std::quoted(token);)
        if (token == wanted) return true;
    return false;
}

std::wstring LaunchArguments::value(std::wstring_view key) const {
    const auto position = arguments_.find(key);
    if (position == std::wstring::npos) return {};
    auto result = arguments_.substr(position + key.size());
    if (!result.empty() && result.front() == L'"') {
        result.erase(0, 1);
        const auto end = result.find(L'"');
        if (end != std::wstring::npos) result.resize(end);
        return result;
    }
    const auto end = result.find(L' ');
    if (end != std::wstring::npos) result.resize(end);
    return result;
}

SteamLaunchPolicy LaunchArguments::steam_policy() const {
    SteamLaunchPolicy result;
    // Retain the shipping allowlist: quoted or unknown launch tokens fail
    // closed for remote achievements, independently of diagnostic parsing.
    bool unsafe = false;
    std::wistringstream stream(arguments_);
    for (std::wstring token; stream >> token;) {
        result.requested = result.requested || token == L"--steam";
        result.probe = result.probe || token == L"--steam-probe";
        result.diagnostic_city_keys = result.diagnostic_city_keys || token == L"--diagnostic-city-keys";
        if (token != L"--steam" && token != L"--borderless") unsafe = true;
    }
    result.achievement_gameplay = result.requested && !unsafe;
    return result;
}

WindHdrLaunchOptions LaunchArguments::wind_hdr_options() const {
    WindHdrLaunchOptions result;
    result.explicitly_enabled = has_exact_flag(L"--wind-hdr-v1");
    const bool disabled = has_exact_flag(L"--no-wind-hdr-v1");
    if (result.explicitly_enabled && disabled)
        throw std::runtime_error("wind HDR ON/OFF flags conflict");
    result.enabled = !disabled;
    result.normal_fixture = value(L"--wind-hdr-normal-fixture=");
    if (!result.normal_fixture.empty() && result.normal_fixture != L"small" &&
        result.normal_fixture != L"large" && result.normal_fixture != L"both")
        throw std::runtime_error("wind-hdr-normal-fixture must be small,large,or both");
    const auto emission = value(L"--wind-hdr-emission=");
    if (!emission.empty()) {
        if (!result.explicitly_enabled || (emission != L"1" && emission != L"3"))
            throw std::runtime_error("wind-hdr-emission requires wind-hdr-v1 and exact1 or3");
        result.emission_override = emission == L"1" ? 1.F : 3.F;
    }
    return result;
}

CityLaunchOptions LaunchArguments::city_options() const {
    CityLaunchOptions result{value(L"--benchmark-city="), value(L"--play-city=")};
    if (!result.benchmark.empty() && !result.playable.empty())
        throw std::runtime_error("benchmark-city and play-city cannot be combined");
    return result;
}

} // namespace metroplex::app

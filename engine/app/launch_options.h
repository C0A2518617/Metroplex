#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace metroplex::app {

// Steam achievements are postponed from the initial launch scope (docs/方針.md).
inline constexpr bool steam_achievements_enabled_for_release = false;

struct SteamLaunchPolicy {
    bool requested = false;
    bool probe = false;
    bool diagnostic_city_keys = false;
    // Unknown/test/fixture switches and non-Steam launches fail closed for remote achievements.
    bool achievement_gameplay = false;
};

struct WindHdrLaunchOptions {
    bool explicitly_enabled = false;
    bool enabled = true;
    std::wstring normal_fixture;
    std::optional<float> emission_override;
};

struct CityLaunchOptions {
    std::wstring benchmark;
    std::wstring playable;
    [[nodiscard]] bool is_playable() const noexcept { return !playable.empty(); }
};

// Launch interpretation has no platform, renderer, filesystem or Steam side
// effects. The desktop entry point applies the returned policy in startup order.
class LaunchArguments final {
public:
    explicit LaunchArguments(std::wstring arguments);
    [[nodiscard]] const std::wstring& raw() const noexcept { return arguments_; }
    [[nodiscard]] bool has_exact_flag(std::wstring_view wanted) const;
    [[nodiscard]] std::wstring value(std::wstring_view key) const;
    [[nodiscard]] SteamLaunchPolicy steam_policy() const;
    [[nodiscard]] WindHdrLaunchOptions wind_hdr_options() const;
    [[nodiscard]] CityLaunchOptions city_options() const;
private:
    std::wstring arguments_;
};

} // namespace metroplex::app

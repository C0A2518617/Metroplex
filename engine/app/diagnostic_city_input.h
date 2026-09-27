#pragma once

#include "engine/platform/windows/win32_window.h"

#include <cstdint>

namespace metroplex::app {

struct DiagnosticCityInputContext {
    bool explicitly_enabled = false;
    bool achievements_eligible = false;
    bool game_active = false;
    bool world_input_allowed = false;
    bool city_screen = false;
    bool simulation_paused = false;
    bool control_down = false;
};

enum class DiagnosticCityAction : std::uint8_t {
    None,
    PlacePowerGenerator,
    IgniteSelectedBuilding,
    PlaceSewageTreatment,
};

inline DiagnosticCityAction consume_diagnostic_city_action(
    platform::windows::Win32Window& window,
    const DiagnosticCityInputContext& context) noexcept {
    const bool i_pressed = window.consume_key('I');
    const bool k_pressed = window.consume_key('K');
    if (!context.explicitly_enabled || context.achievements_eligible ||
        !context.game_active || !context.world_input_allowed ||
        !context.city_screen || context.simulation_paused || context.control_down)
        return DiagnosticCityAction::None;
    if (i_pressed)
        return window.key_down(VK_SHIFT) ? DiagnosticCityAction::IgniteSelectedBuilding :
            DiagnosticCityAction::PlacePowerGenerator;
    if (k_pressed) return DiagnosticCityAction::PlaceSewageTreatment;
    return DiagnosticCityAction::None;
}

} // namespace metroplex::app

#ifdef _WIN32
#include "engine/app/diagnostic_city_input.h"
#endif
#include "engine/ui/web_message_contract.h"

#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {

#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "input experience check failed: " << #expression << '\n'; return 1; \
} } while (false)

bool valid(std::string_view json) {
    return metroplex::ui::validate_web_message(json).accepted;
}

#ifdef _WIN32
using metroplex::app::DiagnosticCityAction;
using metroplex::app::DiagnosticCityInputContext;

DiagnosticCityAction press_diagnostic_key(std::uint8_t key,
    const DiagnosticCityInputContext& context, bool shift = false) {
    metroplex::platform::windows::Win32Window window;
    if (shift) window.inject_key(VK_SHIFT, true);
    window.inject_key(key, true);
    const auto action = metroplex::app::consume_diagnostic_city_action(window, context);
    if (metroplex::app::consume_diagnostic_city_action(window, context) !=
        DiagnosticCityAction::None)
        throw std::runtime_error("diagnostic key was not consumed exactly once");
    return action;
}
#endif

} // namespace

int main() {
    CHECK(valid(R"({"type":"uiInputCapture","modal":true,"text":false,"pointer":true})"));
    CHECK(valid(R"({"type":"uiInputCapture","modal":false,"text":true,"pointer":false})"));
    CHECK(!valid(R"({"type":"uiInputCapture","modal":true,"text":false})"));
    CHECK(!valid(R"({"type":"uiInputCapture","modal":1,"text":false,"pointer":false})"));
    CHECK(!valid(R"({"type":"uiInputCapture","modal":false,"text":false,"pointer":false,"sidePanel":true})"));
    CHECK(valid(R"({"type":"worldHover","active":true})"));
    CHECK(valid(R"({"type":"worldHover","active":false})"));
    CHECK(!valid(R"({"type":"worldHover","active":1})"));
    CHECK(!valid(R"({"type":"worldHover"})"));

#ifdef _WIN32
    DiagnosticCityInputContext city{
        .explicitly_enabled = true,
        .game_active = true,
        .world_input_allowed = true,
        .city_screen = true,
    };
    CHECK(press_diagnostic_key('I', city) == DiagnosticCityAction::PlacePowerGenerator);
    CHECK(press_diagnostic_key('I', city, true) == DiagnosticCityAction::IgniteSelectedBuilding);
    CHECK(press_diagnostic_key('K', city) == DiagnosticCityAction::PlaceSewageTreatment);
    city.explicitly_enabled = false;
    CHECK(press_diagnostic_key('I', city) == DiagnosticCityAction::None);
    CHECK(press_diagnostic_key('I', city, true) == DiagnosticCityAction::None);
    CHECK(press_diagnostic_key('K', city) == DiagnosticCityAction::None);
    city.explicitly_enabled = true;
    city.achievements_eligible = true;
    CHECK(press_diagnostic_key('I', city) == DiagnosticCityAction::None);
    CHECK(press_diagnostic_key('K', city) == DiagnosticCityAction::None);
    city.achievements_eligible = false;
    city.world_input_allowed = false;
    CHECK(press_diagnostic_key('I', city) == DiagnosticCityAction::None);
    CHECK(press_diagnostic_key('K', city) == DiagnosticCityAction::None);
    city.world_input_allowed = true;
    city.city_screen = false;
    CHECK(press_diagnostic_key('I', city, true) == DiagnosticCityAction::None);
    CHECK(press_diagnostic_key('K', city) == DiagnosticCityAction::None);
    city.city_screen = true;
    city.simulation_paused = true;
    CHECK(press_diagnostic_key('I', city) == DiagnosticCityAction::None);
    CHECK(press_diagnostic_key('K', city) == DiagnosticCityAction::None);
    city.simulation_paused = false;
    city.control_down = true;
    CHECK(press_diagnostic_key('I', city) == DiagnosticCityAction::None);
    CHECK(press_diagnostic_key('K', city) == DiagnosticCityAction::None);
    city.control_down = false;
    city.game_active = false;
    CHECK(press_diagnostic_key('I', city) == DiagnosticCityAction::None);
    CHECK(press_diagnostic_key('K', city) == DiagnosticCityAction::None);
#endif
    return 0;
}

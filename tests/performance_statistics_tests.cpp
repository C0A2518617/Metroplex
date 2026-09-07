#include "engine/app/performance_statistics.h"
#include <cmath>
#include "engine/game/simulation_clock.h"
#include "engine/ui/player_ui.h"
int main() {
    const auto unequal = metroplex::app::performance_statistics({10, 90});
    if (std::abs(unequal.fps - 20) > 1e-9 || unequal.p95_ms != 90 || unequal.p99_ms != 90 ||
        std::abs(unequal.one_percent_low - 1000.0/90) > 1e-9) return 1;
    std::vector<double> values(100, 10); values.back() = 100;
    const auto result = metroplex::app::performance_statistics(values);
    if (result.p99_ms != 10 || result.one_percent_low != 10) return 2;
    if (metroplex::app::performance_statistics({}).fps != 0) return 3;
    using namespace metroplex::ui;
    for (auto screen : {UiScreen::City, UiScreen::Finance, UiScreen::Statistics, UiScreen::RailServices, UiScreen::Notifications, UiScreen::Municipalities})
        if (!screen_allows_simulation(screen)) return 4;
    for (auto screen : {UiScreen::PauseMenu, UiScreen::Settings, UiScreen::MainMenu, UiScreen::ExitMenu, UiScreen::NewGameSetup, UiScreen::DemoEnding})
        if (screen_allows_simulation(screen)) return 5;
    using metroplex::game::simulation_time_budget;
    if (std::abs(simulation_time_budget(0, .8, 1, .05, 64) - .8) > 1e-9) return 6;
    if (std::abs(simulation_time_budget(0, .8, 100, .05, 64) - 3.2) > 1e-9) return 7;
    if (simulation_time_budget(1, .8, 0, .05, 64) != 0) return 8;
    return 0;
}

#include "engine/app/performance_statistics.h"
#include "engine/app/performance_scene_readiness.h"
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
    metroplex::app::SimulationSpeedMeter meter;
    meter.update(0, 0, 100, .05);
    if (meter.ready()) return 9;
    meter.update(1, 768, 100, .05);
    if (!meter.ready() || std::abs(meter.effective()-38.4)>1e-9 ||
        std::abs(meter.percent()-38.4)>1e-9) return 10;
    meter.update(1.5, 1000, 1, .05); // speed change discards old x100 window
    if (meter.ready()) return 11;
    meter.update(2.5, 1020, 1, .05);
    if (meter.effective()!=1 || meter.percent()!=100) return 12;
    meter.update(5, 1020, 1, .05); // stalled wall time is not clamped away
    if (meter.effective()!=0 || !meter.ready()) return 13;
    meter.update(5.1, 1020, 0, .05);
    if (!meter.ready() || meter.effective()!=0 || meter.percent()!=0) return 14;
    meter.update(10, 1020, 10, .05);
    if (meter.ready()) return 15;
    meter.update(11, 1120, 10, .05);
    if (meter.effective()!=5 || meter.percent()!=50) return 16;
    meter.update(12, 10, 10, .05); // rollback / new world
    if (meter.ready()) return 17;
    meter.reset(); // forward-time save loads are explicitly reset, too
    meter.update(13, 100000, 10, .05);
    if (meter.ready()) return 18;
    meter.update(14, 100240, 10, .05); // honest catch-up, no artificial 100% cap
    if (meter.effective()!=12 || meter.percent()!=120) return 19;
    metroplex::graphics::AsyncRoadActivityMetrics worker;
    metroplex::graphics::RoadActivityMetrics activity;
    using metroplex::app::performance_empty_actor_view_ready;
    if (performance_empty_actor_view_ready(worker, activity, 0, false, 0)) return 20;
    worker.completed = 1;
    worker.published_tick = 42;
    if (!performance_empty_actor_view_ready(worker, activity, 0, false, 42)) return 21;
    if (performance_empty_actor_view_ready(worker, activity, 0, false, 43) ||
        performance_empty_actor_view_ready(worker, activity, 0, true, 42) ||
        performance_empty_actor_view_ready(worker, activity, 1, false, 42)) return 22;
    worker.running = 1;
    if (performance_empty_actor_view_ready(worker, activity, 0, false, 42)) return 23;
    worker.running = 0; worker.queued = 1;
    if (performance_empty_actor_view_ready(worker, activity, 0, false, 42)) return 24;
    worker.queued = 0; activity.considered_segments = 1;
    if (performance_empty_actor_view_ready(worker, activity, 0, false, 42)) return 25;
    activity.considered_segments = 0; activity.candidate_vehicle_count = 1;
    if (performance_empty_actor_view_ready(worker, activity, 0, false, 42)) return 26;
    activity.candidate_vehicle_count = 0; activity.resident_local_actor_count = 1;
    if (performance_empty_actor_view_ready(worker, activity, 0, false, 42)) return 27;
    activity.resident_local_actor_count = 0; worker.last_vertices = 3;
    if (performance_empty_actor_view_ready(worker, activity, 0, false, 42)) return 28;
    return 0;
}

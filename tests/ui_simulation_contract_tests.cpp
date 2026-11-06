#include "engine/ui/road_focus.h"
#include "engine/ui/city_demand.h"
#include "engine/ui/player_ui.h"
#include "engine/transport/road_preview.h"
#include "engine/game/game_session.h"
#include <array>
#include <cmath>
#include <iostream>
#include <optional>
#include <string>

namespace {
int failures = 0;
void check(bool condition, const char* expression, int line) {
    if (condition) return;
    std::cerr << "line " << line << ": " << expression << " failed\n";
    ++failures;
}
#define CHECK(expression) check((expression), #expression, __LINE__)
}
int main() {
    // A preview is local to command dispatch. The returned/measured result and
    // the notification must retain its diagnostic after that preview changes
    // and is destroyed, for both short and heap-backed messages.
    for (const std::string& diagnostic : {std::string{"SlopeTooSteep"},
            std::string{"CustomCorridorConflictWithExistingInfrastructure"}}) {
        std::optional<metroplex::ui::PlayerCommandResult> measured;
        {
            metroplex::transport::RoadPlacementPreview preview;
            preview.reason = diagnostic;
            metroplex::ui::PlayerCommandResult result;
            result.code = metroplex::ui::CommandResultCode::InvalidGeometry;
            result.message_key = preview.reason;
            preview.reason.assign(preview.reason.size(), 'x');
            CHECK(result.message_key == diagnostic);
            measured = result;
        }
        CHECK(measured && measured->message_key == diagnostic);
        if (measured) {
            metroplex::ui::NotificationFeed feed;
            CHECK(feed.push(measured->message_key,metroplex::ui::NotificationSeverity::Warning,1));
            CHECK(!feed.visible().empty() && feed.visible().front().message_key == diagnostic);
        }
    }
    // Calendar progress uses authoritative ticks, not the presentation solar clock.
    metroplex::game::GameRules calendar_rules;
    calendar_rules.ticks_per_month = 100;
    calendar_rules.events_enabled = false;
    metroplex::game::GameSession calendar_session(calendar_rules);
    CHECK(calendar_session.month_progress() == 0.0);
    calendar_session.tick(50, {});
    CHECK(calendar_session.month_progress() == 0.5);
    calendar_session.tick(50, {}); // Paused / duplicate snapshot.
    CHECK(calendar_session.month_progress() == 0.5);
    calendar_session.tick(99, {});
    CHECK(calendar_session.month_progress() == 0.99);
    calendar_session.tick(100, {});
    CHECK(calendar_session.calendar().month == 2);
    CHECK(calendar_session.month_progress() == 0.0);
    calendar_session.tick(1250, {}); // Accelerated multi-month jump / year rollover.
    CHECK(calendar_session.calendar().year == 1951);
    CHECK(calendar_session.month_progress() == 0.5);
    calendar_rules.ticks_per_month = 0;
    metroplex::game::GameSession minimum_month(calendar_rules);
    minimum_month.tick(1, {});
    CHECK(std::isfinite(minimum_month.month_progress()));
    CHECK(minimum_month.month_progress() >= 0 && minimum_month.month_progress() < 1);
    // No parcels at all: underlying regional demand must remain visible.
    std::array<metroplex::building::ParcelDevelopmentInput,2> regions{};
    regions[0].demand={.8,.4,.6,.9,.2};
    regions[1].demand={.6,.2,.4,.9,.4};
    const auto demand=metroplex::ui::city_demand_values(regions);
    CHECK(std::abs(demand[0]-.7)<1e-9);
    CHECK(std::abs(demand[1]-.3)<1e-9);
    CHECK(std::abs(demand[2]-.5)<1e-9);
    CHECK(std::abs(demand[3]-.3)<1e-9); // Office, not mixed use.
    CHECK(metroplex::ui::city_demand_values({})[0]==0);
    metroplex::transport::RoadNetworkSource roads;
    CHECK(roads.add_node({1,{0,0},{}}));
    CHECK(roads.add_node({2,{100,0},{}}));
    metroplex::transport::RoadSourceSegment segment;
    segment.id=99;segment.from_node=1;segment.to_node=2;
    CHECK(roads.add_segment(segment));
    auto target=metroplex::ui::road_focus_target(roads,99);
    CHECK(target && std::abs(target->x-50)<.001 && std::abs(target->z)<.001);
    CHECK(target && std::abs(target->view_height-180)<.001);
    CHECK(roads.remove_segment(99));
    CHECK(!metroplex::ui::road_focus_target(roads,99));
    // Follow the actual bend, not the straight midpoint between endpoints.
    segment.geometry={{0,0},{0,100},{100,100},{100,0}};
    CHECK(roads.add_segment(segment));
    target=metroplex::ui::road_focus_target(roads,99);
    CHECK(target && std::abs(target->x-50)<.001 && std::abs(target->z-100)<.001);
    CHECK(!metroplex::ui::road_focus_target(roads,1234567));
    if (failures != 0) return 1;
    std::cout << "UI simulation contracts passed\n";
    return 0;
}

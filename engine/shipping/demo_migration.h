#pragma once

#include "engine/shipping/city_save.h"

namespace metroplex::shipping {

enum class DemoMigrationResult { RejectedEdition, Unchanged, ConvertedDemo };

// The Demo executable may only resume Demo saves. A Full executable converts
// the session rules on load while leaving all world and progress data intact.
inline DemoMigrationResult adapt_city_save_for_build(CitySaveState& city,
    bool demo_build) noexcept {
    auto& session = city.session;
    if (demo_build)
        return session.rules.mode == game::GameMode::Demo ?
            DemoMigrationResult::Unchanged : DemoMigrationResult::RejectedEdition;
    if (session.rules.mode != game::GameMode::Demo)
        return DemoMigrationResult::Unchanged;
    const bool demo_ended = session.demo_state == game::DemoState::Ending ||
        session.demo_state == game::DemoState::Ended;
    session.rules.mode = game::GameMode::Standard;
    session.rules.maximum_elapsed_ticks = 0U;
    session.rules.auto_pause_critical = true;
    session.demo_state = game::DemoState::NotApplicable;
    session.demo_play_microseconds = 0U;
    if (demo_ended) session.paused_for_critical = false;
    session.achievements_eligible = false;
    session.achievements_earned = 0U;
    return DemoMigrationResult::ConvertedDemo;
}

} // namespace metroplex::shipping

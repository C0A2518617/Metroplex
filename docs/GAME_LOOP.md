# Game Loop

`metroplex::game::GameSession` is the authoritative session layer above the existing simulation systems. A new game is created from `GameRules` and `StartConfiguration`, then started with `start_new_game()`. Each simulation step calls `tick(simulation_tick, ProgressMetrics)` after economy, utilities, buildings, finance, civic and rail systems have updated.

The calendar uses deterministic ticks (24 ticks/month, 12 months/year by default). Session state owns the mode, difficulty, city metadata, milestones, unlocks, objectives, events, tutorial, failure state and critical-pause flag; simulation systems remain responsible for world truth. `capture_persistent_state()` and `restore_persistent_state()` provide the save/load boundary and validate collection sizes, finite modifiers, enums and calendar values before replacing live state.

Standard starts with local road, residential/commercial zoning and basic utilities. Sandbox starts with every unlock, disables events and never enters failure. The application wires the live economy, building floor area, utility coverage, finance, congestion and rail metrics into this loop, and routes newly spawned events to the notification feed.

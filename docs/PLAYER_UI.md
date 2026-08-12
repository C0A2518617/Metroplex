# Player UI

## Architecture

Player input is converted into `ui::PlayerCommand` values and placed in `ui::PlayerCommandQueue`. The command contains a stable sequence number and a typed payload. Validation returns a stable `CommandResultCode` such as `InvalidGeometry`, `InvalidLocation`, `ZoningConflict`, or `CapacityConstraint`; the UI does not use ad-hoc error strings to decide whether an action succeeded.

The main loop consumes commands in sequence order and calls the existing simulation APIs for road placement/removal, zoning, civic placement, tax/funding controls, and simulation speed state. This keeps cost, validation, mutation, and deterministic ordering in the command boundary. A failed command creates a deduplicated notification and never partially mutates the target system.

`PlayerUiState` contains only transient interaction state: active category/tool, overlay, pause/speed selection, capture/confirmation state, and a selection generation. It is not part of world persistence. `PlayerHudSnapshot` is a read-only view model for municipal cash, population, speed, revenue, expenses, fiscal stress, warning count, active tool, and overlay. Its hash is deterministic and can be used for UI regression checks.

## Current player-facing surface

- Roads, zoning, utilities, civic, demolition, and data categories map onto the existing keyboard/mouse tools.
- Space queues a pause/resume command; Escape cancels the current construction preview and selection.
- Road construction, road removal, zoning, and civic placement are queued before simulation mutation.
- The window title exposes the minimum HUD at the current renderer boundary: cash, population, speed, active tool, overlay, and warning count.
- Existing heatmap meshes provide land/development, transportation, utilities, civic, economy, freight, housing, migration, and outcome views.
- F-key/debug shortcuts remain available as developer input, but they are represented separately from `PlayerUiState` and are not saved as simulation state.

The title HUD is a temporary text-only presentation because the current DX12 renderer has no text/font pass. A later UI rendering phase can consume the same `PlayerHudSnapshot` and notification feed without changing command semantics.

## Determinism and lifetime rules

Commands are drained in sequence order. UI timing, hover state, and frame rate are not included in simulation hashes. Selection references carry a generation and are invalidated on cancel or source rebuild, preventing stale inspection panels from dereferencing removed entities. Notifications deduplicate by message, severity, and optional location, then expire by simulation tick rather than wall-clock frame count.

UI state is intentionally not serialized. Save/load restores simulation state, after which the view model and visual projections are rebuilt. The command queue should be drained before a save request; queued commands are not silently serialized.

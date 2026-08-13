# Player UI

## Architecture

Player input is converted into `ui::PlayerCommand` values and placed in `ui::PlayerCommandQueue`. The command contains a stable sequence number and a typed payload. Validation returns a stable `CommandResultCode` such as `InvalidGeometry`, `InvalidLocation`, `ZoningConflict`, or `CapacityConstraint`; the UI does not use ad-hoc error strings to decide whether an action succeeded.

The main loop consumes commands in sequence order and calls the existing simulation APIs for road placement/removal, zoning, civic placement, tax/funding controls, and simulation speed state. This keeps cost, validation, mutation, and deterministic ordering in the command boundary. A failed command creates a deduplicated notification and never partially mutates the target system.

`PlayerUiState` contains only transient interaction state: active category/tool, overlay, pause/speed selection, capture/confirmation state, and a selection generation. It is not part of world persistence. `PlayerHudSnapshot` is a read-only view model for municipal cash, population, speed, revenue, expenses, fiscal stress, warning count, active tool, and overlay. Its hash is deterministic and can be used for UI regression checks.

## Screen layout

The DirectX 12 renderer has a dedicated screen-space UI pass. It is depth independent and alpha blended, and draws after terrain, roads, previews, and buildings. A compact 5x7 vector font keeps the first playable UI self-contained; no operating-system font state or texture atlas changes simulation behavior.

- The left rail contains the six stable categories: roads, zoning, utilities, civic, demolition, and data views.
- The lower HUD contains pause/speed controls, cash, population, operating balance, warning count, active tool, preview feedback, and estimated road cost.
- The top nav hosts screen tabs plus a Release-oriented perf overlay (FPS, CPU/GPU/sim, draws, triangles, uploads, visible pages).
- The lower-right contextual panel contains the choices for the active category. Data views include a labelled low-to-high legend.
- The upper-right alert card displays up to three deduplicated notifications without interrupting simulation.

The same `PlayerUiLayout` describes rendering and hit testing. Empty panel space captures the click, so clicking a UI background cannot accidentally place a road or facility. Layout scale is clamped and tested at 1280x720, 1920x1080, 2560x1440, and 3840x2160. The Win32 host declares Per-Monitor V2 DPI awareness and resizes on `WM_DPICHANGED`, keeping rendered and mouse coordinates aligned at 150% and other display scales.

## Player-facing controls

- Roads: Local Street, Collector, Arterial, and Highway. Two world clicks commit through `BuildRoadCommand`.
- Zoning: Residential, Commercial, Industrial, Mixed Use, and Clear Zone.
- Utilities: Water, Sewage, and Power use the existing two-click line interaction.
- Civic: Fire, Police, Healthcare, and Education place through `PlaceCivicCommand`.
- Demolition: selecting the tool and clicking a road queues `RemoveRoadCommand`.
- Data: Development, Land Value, Transportation, Freight, Utilities, Civic, and Economy switch existing snapshot-backed overlays.
- Pause, 1x, 2x, and 4x use `SetSimulationSpeedCommand`. Space and Escape remain consistent shortcuts.

Developer hotkeys remain available, but ordinary construction and data-view selection no longer depends on them.

## Determinism and lifetime rules

Commands are drained in sequence order. UI timing, hover state, and frame rate are not included in simulation hashes. Selection references carry a generation and are invalidated on cancel or source rebuild, preventing stale inspection panels from dereferencing removed entities. Notifications deduplicate by message, severity, and optional location, then expire by simulation tick rather than wall-clock frame count.

UI state is intentionally not serialized. Save/load restores simulation state, after which the view model and visual projections are rebuilt. The command queue should be drained before a save request; queued commands are not silently serialized.

## Current UX limits

This pass does not invent simulation values that do not exist. Building, facility, gateway, finance-detail, tax, save/load, pause-menu, and new-game panels still need dedicated view models and command connections. Vector glyphs are readable but are not a localized production font, and hover tooltips/keyboard focus are not implemented yet.

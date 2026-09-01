# Player UI

## Architecture

Player input is converted into `ui::PlayerCommand` values and placed in `ui::PlayerCommandQueue`. The command contains a stable sequence number and a typed payload. Validation returns a stable `CommandResultCode` such as `InvalidGeometry`, `InvalidLocation`, `ZoningConflict`, or `CapacityConstraint`; the UI does not use ad-hoc error strings to decide whether an action succeeded.

The main loop consumes commands in sequence order and calls the existing simulation APIs for road placement/removal, zoning, civic placement, tax/funding controls, and simulation speed state. This keeps cost, validation, mutation, and deterministic ordering in the command boundary. A failed command creates a deduplicated notification and never partially mutates the target system.

`PlayerUiState` contains only transient interaction state: active category/tool, overlay, open data/context panels, pause/speed selection, capture/confirmation state, and a selection generation. It is not part of world persistence. `PlayerHudSnapshot` is a read-only view model for municipal cash, population, speed, revenue, expenses, fiscal stress, warning count, active tool, and overlay. Its hash is deterministic and can be used for UI regression checks.

## Screen layout

The DirectX 12 renderer has a dedicated screen-space UI pass. It is depth independent and alpha blended, and draws after terrain, roads, previews, and buildings. The visual layout follows the compact city-operations reference: translucent navy acrylic cards, cyan selection, amber warnings, red critical alerts, corner shortcuts, a centered service strip, and a five-block bottom dock. Typography is supplied by the shared DirectWrite system-font atlas; operating-system font selection and atlas generation do not change simulation behavior.

- The upper-left corner opens the data-view panel or toggles the metropolitan camera overview. The upper-right corner provides quick save and the pause/settings menu.
- The centered service strip summarizes twelve live systems: power, water, sewage, fire, police, healthcare, education, roads, housing, employment, finance, and rail.
- The five-block bottom dock presents city/date, residential-commercial-industrial demand, cash/population/operating balance, nine main tools, and pause/1x/2x/4x controls.
- Selecting a construction category opens a centered contextual card above the dock. Data views use a separate upper-left slide panel and retain the authoritative low-to-high legend.
- The right-side city feed combines command feedback, advisor recommendations, and city news without inventing local events.
- Statistics, finance, region, rail services, alerts, settings, new-game, and pause screens use a dimmed modal layer. The backdrop captures world input and every management modal has an explicit close action.

The same `PlayerUiLayout` describes rendering and hit testing. Empty panel space captures the click, so clicking a UI background cannot accidentally place a road or facility. Layout scale is clamped and tested at 1280x720, 1920x1080, 2560x1440, and 3840x2160. The Win32 host declares Per-Monitor V2 DPI awareness and resizes on `WM_DPICHANGED`, keeping rendered and mouse coordinates aligned at 100–200% display scales.

Player text is rendered by the DirectWrite-backed `UiFontSystem`, not the old ASCII bitmap. It selects Segoe UI Variable/Segoe UI/Arial for Latin and Yu Gothic UI/Yu Gothic/Meiryo UI/Meiryo (with optional Noto Sans JP) for Japanese from the installed system collection. Font files are never copied or redistributed. UTF-8 is the UI boundary; glyphs are rasterized on demand into a shared R8 atlas and batched in the existing single UI draw. `PlayerUiBuildMetrics` exposes glyph count, cache misses, atlas pages, and missing-glyph diagnostics.

The cards use translucent acrylic and layered shadows. A true backdrop-blur pass is intentionally not enabled yet: the renderer currently has one UI draw and no intermediate scene-color SRV, so adding blur would require a second copy/PSO and would change the established draw-call budget. This omission is visual only; it does not affect input, simulation, or text quality.

## Player-facing controls

- Roads: Local Street, Collector, Arterial, and Highway. Straight roads use two world clicks and `BuildRoadCommand`; Road Grid uses corner → width → depth and commits the whole network through `BuildRoadGridCommand`. Its 16/24/32/40/48/64 m street-block pitch is separate from the ordinary coordinate-grid snap. Right-click backs up one placement stage. The construction-assist height is terrain-relative: `0 m` follows terrain, positive values build elevated profiles, and negative values request depressed/tunnel profiles. The first click locks the start height while the live value controls the endpoint, so changing `0 m → +6 m` during placement creates a ramp and keeping `+6 m` creates the following viaduct span.
- Zoning: Residential, Commercial, Industrial, Office, Mixed Use, and Clear Zone. A player-painted grid cell has exactly one zoning type and density; repainting replaces that value and repeated identical painting is idempotent.
- Utilities: Water, Sewage, and Power use the existing two-click line interaction.
- Civic: Fire, Police, Healthcare, and Education place through `PlaceCivicCommand`.
- Demolition: selecting the tool and clicking a road queues `RemoveRoadCommand`.
- Inspect: the `?` button in the city block selects roads, buildings, parcels, stations, depots, rail services, civic facilities, utilities, and municipalities through generation-checked inspection models.
- Data: Development, Land Value, Transportation, Rail Ridership, Freight, Utilities, Civic, and Economy switch existing snapshot-backed overlays.
- Number keys 0–9 (including numpad) select Stop / 1x / 2x / 10x / 20x / 30x / 40x / 50x / 75x / 100x through `SetSimulationSpeedCommand`. Space and Escape remain consistent shortcuts.
- Save writes the active city's authoritative normal save. The title and pause
  menus open a city-grouped picker containing the normal save and up to three
  autosave recovery generations; the selected catalog ID is restored through
  the same authoritative city-state path as Continue. Legacy fixed-slot saves
  are labelled as imports rather than exposing Quick/Manual as product
  concepts. Metropolitan Overview changes the existing camera zoom and
  restores the prior view when toggled again.
- Construction Assist exposes one global `Anarchy` toggle in road, building, rail, emergency, utility, and education construction contexts. While active it bypasses spatial and environmental placement policy (road access, occupied footprints, grade/water rejection, and rail connection/port rules), but never bypasses available municipal funds. Finite coordinates, positive dimensions, and non-zero network spans remain mandatory so the authoritative save cannot be corrupted. Anarchy is transient and returns to off on New Game or Load.

Developer hotkeys remain available, but ordinary construction and data-view selection no longer depends on them.

## Determinism and lifetime rules

Commands are drained in sequence order. UI timing, hover state, and frame rate are not included in simulation hashes. Selection references carry a generation and are invalidated on cancel or source rebuild, preventing stale inspection panels from dereferencing removed entities. Notifications deduplicate by message, severity, and optional location, then expire by simulation tick rather than wall-clock frame count.

UI state is intentionally not serialized. Save/load restores simulation state, after which the view model and visual projections are rebuilt. This includes resetting Anarchy to off. The command queue should be drained before a save request; queued commands are not silently serialized.

## Presentation authority and current limits

The service strip, demands, feed, calendar, finance, history, advisor, and rail panels are populated from live C++ snapshots. The statistics screen exposes live labor-market counts and unemployment rate, housing supply and vacancy, R/C/I/O demand, revenue and expenses, R/C/I/O zoning totals, planned parcels, completed properties, available jobs, and filled jobs as selectable graphs. Statistics periods can be switched between 12 months, 3 years, 5 years, 10 years, and all retained history; signed finance charts retain deficits below a visible zero line. Residential jobs are displayed as zero until home employment exists; C/I/O workplace series are authoritative. Office demand, Office zoning, Office jobs, and Office tax are authoritative and appear in the demand, zoning, finance, statistics, and advisor surfaces. The HTML reference's fixed day/time/weather/temperature, income-tier taxes, individual bond instruments and ratings, GDP/land-value/temperature histories, five age cohorts, bus/tram routes, fares, rolling-stock types, named districts, crime/pollution/noise, city rename, and Mods are deliberately omitted because their authoritative systems do not exist yet.

The calendar currently exposes year and month only. Rail is the only managed transit mode. Demolition currently commits road removal only. Pointer hover now updates button emphasis and shows a measured tooltip for the hovered action. `TextInputBuffer` provides UTF-8-safe caret, selection, insertion, deletion, and navigation semantics; the Win32 host collects committed `WM_CHAR` and `WM_IME_COMPOSITION` text for city/route fields. Scrollable lists and candidate-window presentation remain owned by the production input router, but committed Japanese such as `蘇我` is preserved end-to-end.

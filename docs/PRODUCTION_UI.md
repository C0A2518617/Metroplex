# Production UI

Metroplex's production player UI is `workplace/final.html`, hosted by WebView2 over the DX12 world. The retained native screen-mesh UI remains a startup fallback and automated renderer fixture. Neither presentation path owns simulation state: buttons produce validated player commands or call existing management APIs, while panels read snapshots from the simulation systems.

The in-game pause menu is also WebView-owned. Opening it pauses the native simulation while leaving the native screen in the city scene; the snapshot publishes `pauseMenuOpen` so toolbar clicks, Escape, backdrop resume, and confirmed exit actions converge on one state. Settings and exit confirmation are Web subviews and never open duplicate native modals. If WebView2 cannot initialize, the retained `UiScreen::PauseMenu` path remains available as the startup fallback.

## WebView snapshot truthfulness

The native bridge publishes one bounded JSON snapshot at 10 Hz. The WebView currently consumes authoritative population, cash, revenue, expenses, calendar/time, simulation speed, four zone-demand values and histories, twelve city-service quality values, development diagnostics, finance details, tax rates, statistics history, tutorial state, construction validity, rail state, and City Feed items.

The finance screen may change the four implemented land-use tax rates; the values are sent as `SetTaxRateCommand` and then read back from the next snapshot. Individual maintenance sliders, bond issuance/refinancing, temperature, GDP, land-value history, age cohorts, and custom/CSV statistics are not connected yet. The UI labels these as unavailable or hides their controls instead of presenting fabricated values. Advisor cards are rebuilt from the current `AdvisorSystem` snapshot, and City Feed strings are localized from stable diagnostic keys.

## Localization

`workplace/localization.js` owns the WebView presentation locale. Japanese (`ja-JP`) is the default and English (`en-US`) is selectable from Pause → Settings; the choice is stored in local WebView storage and is applied without restarting the game. Static labels, attributes, dynamically inserted construction/statistics text, tutorial copy, City Feed, and Asset Builder share the same locale. The native bridge exchanges stable control IDs and enum values, never translated labels. Both the React trays and the compatibility bridge dispatch those stable identifiers, so changing language cannot change the selected zone, facility, terrain operation, or rail tool.

## Layout and navigation

The layout is anchored and resolution-independent. It is validated at 1280×720, 1920×1080, 2560×1440, and 3840×2160, with a clamped scale range of 0.667–2.0 and per-monitor DPI-aware window resizing.

- Top layer: data/overview shortcuts, quick save/menu shortcuts, and a centered live-service strip.
- Bottom dock: city/date, R/C/I demand, treasury/population/balance, the primary tool buttons, and pause/1×/2×/4×.
- Context layer: a centered construction-options card or an upper-left data-view panel.
- Right side: the combined command/advisor/news city feed or the selected entity's inspector.
- Management layer: dimmed statistics, finance, municipality, rail-service, notification, settings, menu, and setup modals.

`engine/ui/production_ui.*` defines reusable fallback widgets and the native read models. `workplace/runtime.js` remains the compatibility bridge for legacy surfaces, `workplace/localization.js` owns the presentation locale, and `workplace/final.html` is the stable host document. New feature slices use the typed bridge and state boundaries under `workplace/ui`; transitional styles and behavior live under `workplace/styles` and `workplace/legacy`. See `docs/UI_ARCHITECTURE.md`.

## Input ownership

Pointer hit-testing is topmost-layer first. Press captures a widget until release; a captured gesture cannot leak into the world. The router reports hover, press, click, double-click, drag, wheel, focus, modifiers, and cancellation. Escape and an un-dragged right click cancel the current tool, clear its preview and pending nodes/stops, close management UI, and return to City. Right-drag pans the camera; middle-drag continuously rotates an active building/facility/station placement while the pointer keeps moving over the ground.

The explicit tool states are None, Road, Rail, Station, Depot, Zone, Utility, Civic, Demolish, Inspect, and DataView. Switching tools clears pending geometry, selected construction endpoints, previews, and stale world selection. UI clicks are removed from the world-click stream before construction or selection runs.

## Player flow

Road profile, rail track/station/depot/service, R/C/I/Mixed zoning, water/sewage/power, four civic services, and demolition remain connected to the existing construction and finance systems. Placement feedback shows a preview, validity, cost, and command rejection reason. Invalid commands create visible warnings and never silently mutate state.

Inspect selects an entity in the current DX12 world and exposes the authoritative inspection model through the product Web UI. Buildings receive a deterministic player-facing name from their saved variation seed and an address composed from their district, fronting-road name, and street number. Road names are derived deterministically from alignment and road class, so collinear segments normally share a name and loading the same city does not reshuffle labels. The standard panel leads with a derived Good/Needs attention/Critical assessment and three decision metrics, then groups the remaining values under overview, use, economy, connections, or operations. Buildings show lifecycle, floors, floor area, occupancy, employment, condition, assessed tax value, age, access, utilities, and land-value index; zero-capacity residential or employment rows are hidden when they do not apply, while parcel IDs remain in a collapsed identifier section. The Analysis toggle beside Close preserves the selection and adds demand, vacancy, committed supply, development pressure, viability, passenger/rail/freight access, individual utility reliability, civic quality, tax burden, construction cost, and internal identifiers. The selected mode is remembered locally. Roads, parcels, stations, depots, civic facilities, utility facilities, and municipalities expose their relevant operating values through the same hierarchy. Diagnostic reasons precede the raw details and include the problem, cause, and suggested action. A related Info View is a secondary explicit panel action, so selecting a utility facility no longer changes views automatically. Closing the panel clears the native selection, and generation-checked references prevent demolition or redevelopment from leaving stale details.

Zoning opens with Fill selected in both the Web tray and authoritative native placement tool. Brush and Marquee remain available as explicit alternatives.

## Visual style and performance

The UI uses the existing dark navy/cyan visual language, with amber warnings and red critical states. Read models are collected once per render and the screen mesh is uploaded through the existing DX12 UI pass. Expensive road alert aggregation is refreshed only when the simulation tick changes; history, notification history, and visible lists are bounded.

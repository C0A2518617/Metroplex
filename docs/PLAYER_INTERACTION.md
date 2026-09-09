# Player Interaction

The normal game loop is playable from the UI:

1. Choose a build category in the left rail and an option in its context panel.
2. Click the world to start and finish roads, tracks, service-stop sequences, zoning brushes, or utility links; civic facilities and stations/depots place on one click.
3. Read estimated construction cost and validity in the bottom bar. Escape or right-click cancels without construction.
4. Use pause and 1×/2×/4× to advance the simulation.
5. Choose Inspect and click a world entity to view details and Why diagnostics.
6. Choose Data Views to diagnose geography, then use Statistics, Finance, Region, Services, or Alerts for system-wide management.
7. Click the recommendation's destination in the notification model to open the relevant screen/data view or select its world target.

Construction is command-driven. Geometry, zoning, connection, capacity, input, and funds checks return explicit result keys. A successful road/civic/utility action records capital cost through the existing municipal finance system. Simulation speed, tax rates, civic funding, and rail service edits use validated commands/API calls rather than UI-owned shadow state.

Rail Services exposes Local/Rapid/Express/Freight type, stop/pass pattern, depot, assigned trainsets, operating state, headway, frequency, capacity, ridership, load, unmet demand, and operating cost. Invalid service IDs, patterns with fewer than two stops, missing depots, and depot capacity overflow are rejected.

Finance exposes cash, revenue, operating/capital expenses, interest, operating/total balance, debt, reserve, fiscal stress, revenue categories, operating categories, three development tax controls, and four real civic funding controls. Demand indicators explain housing vacancy, unemployment/spending, freight access, and utility constraints.

Camera: WASD and right-drag pan, the mouse wheel zooms, Q/E rotates horizontally, and R/F rotates vertically. Wheel notches feed a short decaying zoom motion in logarithmic scale, so each notch retains its requested zoom distance without jumping the camera. While placing a civic building, utility facility, rail station, or depot, R rotates the placement by 90 degrees and the construction status shows the resulting angle; middle-drag continuously rotates the placement while its ground position follows the pointer. WebView pointer-move packets preserve the button captured at pointer-down because the browser reports `button=-1` on move events. Hover coordinates are sampled from Windows while no mouse gesture is active, so a road, rail, or facility preview follows the pointer before the WebView receives its first click. Space is an edge-triggered pause/resume command; browser key-repeat does not toggle it again while the key remains held, and resuming restores the last selected speed, including 10× through 100× developer presets. Settings store pan/zoom multipliers, optional edge scroll, VSync, graphics preset, and an optional performance overlay. The overlay appears left of Save with FPS and CPU/GPU/simulation time; its tooltip also reports camera and placement angles plus draw calls. Graphics quality changes visual LOD/cull only; it does not change heightfield residency or other simulation state.

Keyboard-only debug visualizations remain developer diagnostics; no required production construction, time control, inspection, data, finance, rail, or notification flow depends on them.

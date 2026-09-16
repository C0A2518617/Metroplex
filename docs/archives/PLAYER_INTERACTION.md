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

Camera: WASD and middle-drag pan, the mouse wheel zooms, Q/E rotates horizontally, and R/F rotates vertically from exact top-down to exact horizontal (0–90 degrees), at every zoom level. Ground collision lifts the eye at near-horizontal angles without increasing the zoom. Ctrl+1 through Ctrl+4 apply the stable Ground Oblique, Rail Follow, Low Wide, and Distant product compositions around the current focus; Rail Follow aligns to the longest active rail edge. Wheel notches feed a short decaying zoom motion in logarithmic scale, so each notch retains its requested zoom distance without jumping the camera. While placing a civic building, utility facility, rail station, or depot, R rotates the placement by 90 degrees and the construction status shows the resulting angle; right-drag continuously rotates the placement while its ground position follows the pointer. WebView pointer-move packets preserve the button captured at pointer-down because the browser reports `button=-1` on move events. Hover coordinates are sampled from Windows while no mouse gesture is active, so a road, rail, or facility preview follows the pointer before the WebView receives its first click. Space is an edge-triggered pause/resume command; browser key-repeat does not toggle it again while the key remains held, and resuming restores the last selected speed, including 10× through 100× developer presets. Settings store pan/zoom multipliers, optional edge scroll, VSync, graphics preset, and an optional performance overlay. The overlay appears left of Save with FPS and CPU/GPU/simulation time; its tooltip also reports camera and placement angles plus draw calls. Graphics quality changes visual LOD/cull only; it does not change heightfield residency or other simulation state.

F2 toggles the complete city HUD, including Web UI panels, without pausing simulation. Press F2 again to restore it; key repeat does not retrigger the toggle. Hidden native HUD controls do not intercept world clicks. System screens and the pause menu restore visibility automatically. Shift+F2 retains the former commercial-land-value diagnostic shortcut. Ctrl+F10 remains a Web UI alias.

F2 stability follow-up (2026-09-11): the reported Windows event was AppHangB1;
the original freeze could not be reproduced in an isolated 100K city, including
fullscreen with VSync disabled. The toggle now posts `hudVisibility` asynchronously
and hides only document HUD elements. It no longer calls controller `IsVisible`
or transfers Win32 focus; the transparent `#frame` keeps forwarding world input.
`metroplex_web_ui_f2_hud_regression` exercises the shipped JavaScript F2 handlers
12 times with repeat events, verifies computed HUD visibility and the hidden
world hit target, and continues DX12 rendering. Manual Computer Use verification
also covered hiding, zooming, and restoring the HUD in the 100K city with the
reported fullscreen/VSync settings. This is a targeted mitigation, not proof of
the original hang's root cause.

100K construction freeze fix (2026-09-11): selecting Oil Power Plant reproduced
a main-thread stall while generating the full city's detailed building overlay.
Construction supply overlays now colour parcel surfaces only; the existing city
buildings remain rendered normally. Explicit data-analysis views retain building
recolouring. Shared mesh concatenation also grows its buffers geometrically,
instead of reallocating the accumulated city for every appended building.
`metroplex_100k_facility_preview_regression` uses the shipped Web UI in an isolated
100K play-city profile to select Oil Power Plant, Mega Solar, Water Plant and
Sewage Plant, move each preview through at least 20 rendered frames, and cancel.
It checks bounded preview geometry, continued rendering and zero full-building
overlay builds. Before the fix this test timed out at 50 seconds after selecting
Oil Power Plant; after the fix it passed in 12.17 seconds, with 138 previews and
a maximum measured preview build/upload CPU time of 2.125 ms on the local machine.

Manual Props (2026-09-11): the bottom toolbar now has Props immediately after
Transport. Choose a vending machine, street tree, wooden bench, three-stream
recycling bins, or a flower bed. Single mode places one prop per click. Row mode
uses a start click and an end click, with a live preview of every item. Spacing
is adjustable from 0.5 to 30 metres; optional alignment follows the row with
an additional user-controlled rotation. Rows are limited to 128 items and are
committed atomically only when every point is valid. Right-click cancels an
unfinished row without leaving the tool. Escape exits placement.
Right-drag freely rotates the placement; R or the Rotate button adds 90 degrees.
Middle-drag pans the camera even during placement. The Props tray's Remove tool
deletes only manually placed decorations. Already placed props retain their rotation.
Props are free, decorative, and limited to 2,000 per city. They are separate from
automatic parcel dressing and utility/service simulation. Save format 21 adds
a validated PlacedProps section (stable kind, ID, position, rotation); older
supported saves load with no manual props. A separate bounded render batch
updates only after edits, with shared authored materials and cast shadows,
without rebuilding the city mesh on every click.

Hi-Res: the button beside Return to City Center toggles a highlighted ON state.
In perspective views it extends the forward detail clipping distance by 4x
(the near-camera minimum changes from 1,024m to 4,096m), retaining the same
horizontal/vertical field of view. Existing detailed buildings beyond the old
clip plane are rendered; nothing is added to the simulation and image resolution
does not change. SSAO/depth reconstruction uses the same extended projection.
Toggle it off to restore the original draw distance and GPU cost. It is a
session camera option, not a city-save setting; overhead orthographic captures
keep their existing depth span.

`metroplex_props_hires_regression` runs the shipped Web UI in an isolated 100K
profile and covers all five selections, R rotation, world clicks, removal,
cancellation and the Hi-Res button in both directions. Mesh tests cover each
prop's grounding, index bounds, material-preserving preview, and count/ID
validation; world-save tests cover round-trip positions, types and rotation.
Visibility tests verify a forward building outside the normal clip is retained
in Hi-Res and that disabling it restores the exact original projection.

Weather review: Ctrl+5 toggles the shared clear/rain visual state. The same state drives damp terrain, roofs, roads, rails, reflections, sky, and distance haze; `--weather=clear|rain` provides deterministic product captures.

Photo (2026-09-11): normal click toggles DoF and grading. Shift+click opens or
closes the live photo panel and enables Photo when opening. Move the pointer
over the city to focus on the visible depth-buffer surface (including roofs,
vehicles and terrain), not the nearest station. Over UI controls the last
focus screen position is retained. The panel offers cursor/manual focus,
manual axial distance, sharp half-range in metres, blur strength, color grade,
hour/minute and solar-clock progression. Clock progression respects simulation
pause; changing the hour/minute updates lighting even while paused. These are
session settings, not permanent edits to the city or population. F2 hides the
panel with the HUD. Perspective views support DoF; overview maps stay sharp.

Shinkyo's distant outskirts blend into its actual time-dependent sky using
world position and view depth. Nearby boundary terrain remains visible and
high overview cameras retain geography. This does not add fictitious buildings
or residents. The post-process parameters use fence-protected per-frame upload
CBVs (512 bytes each), avoiding the 64-DWORD root-constant limit.
Unedited flat terrain also writes its overview surface depth: a color-only
overview previously left the safety plane 32 m below as the optical surface.
The depth-writing shortcut is disabled after terrain edits, preserving the
existing detailed/coarse overlap behavior for non-flat terrain.

The Props/Hi-Res native regression also exercises Shift+Photo, live lens/time
changes, cursor movement and focus hold over the panel. `metroplex_photo_cursor_focus`
compares GPU autofocus with the rendered depth under two different cursor
positions, while `metroplex_photo_dof_edges` guards the bokeh silhouettes.
For reproducible captures, `--photo-focus-u=0..1 --photo-focus-v=0..1` sets the
initial focus position. `--ui-screenshot-view=photo` opens the actual panel.
Validation: all 54 tests passed; terrain, autofocus, bokeh, Web UI photo controls
and Shinkyo startup are rechecked after the final flat-depth correction.

Keyboard-only debug visualizations remain developer diagnostics; no required production construction, time control, inspection, data, finance, rail, or notification flow depends on them.
# Simulation priority (F5)

F5 toggles the Web UI simulation-priority screen. It stops 3D rendering and
defers building projection and main geometry uploads, while the WebView HUD,
finance, graphs and pause/speed controls remain usable. The central button also
returns to the city. F5 is reserved for this feature; fire services remain in the
construction menu. Held/repeated F5 does not toggle repeatedly.

Entering while running requests x100; entering while paused stays paused.
Exiting restores the previous speed if still at x100, preserving a different
speed or pause chosen by the player. The latest city visuals rebuild on return.
F2 cannot hide the return screen. Hidden-map clicks and Delete do not edit the
city. A working Web UI is required; fallback mode does not enter a hidden city.
Catch-up batches yield between ticks after 8 ms normally / 20 ms in priority
mode. Individual atomic simulation systems can still exceed those budgets.

Demand bars and demand history now use regional latent development pressure,
independent of empty zoned parcels. Parcel feasibility remains separate in the
development diagnostics, with a missing-land explanation when demand is positive.

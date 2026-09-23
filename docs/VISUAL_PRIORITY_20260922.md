# Visual priority pass — 2026-09-22

The Hachiyo 80M city looked repetitive at roof and skyline scale. Named tower
models were stretched far beyond their authored storeys, landmark branding
repeated on adjacent lots, central gaps exposed large green cells, and a
shallow citywide camera could exhaust GPU memory while baking distant cars.
This pass targets the appearance and the camera path needed to inspect it.

## What changed

- Five metropolitan asset families gained distinct silhouettes: the Hoshi
  store has stepped terraces, Aster has unequal blades and glazing on its
  exposed flank, Nami has tapered shoulders and a framed crown, Mirai has
  unequal wings and a skybridge, and Sora has receding residential terraces.
  Façade piers, transoms, and podium planters give visible depth at block
  scale. All eight metropolitan editable source projects were refreshed from
  the built-ins while retaining their UUIDs and five appearance presets.
- High-density commercial and office presets now separate podium stone,
  trim, glass and warmer lobby light more clearly. Named metropolitan
  landmarks receive fewer deterministic selection tickets, reducing adjacent
  repeats while leaving every model selectable. The analytic-pane shader keeps
  more of each authored glass tint during the day without another texture
  sample or branch. Its small-home effect is included in the night visual
  review rather than assumed harmless.
- Hachiyo uses larger central frontages, stronger centre/subcentre massing,
  and fewer random vacant blocks in its inner centre (2% rather than 4%).
  Rail reservations and the station forecourt remain protected. The final
  fixture contains 19,120 buildings, including 376 high-rise entities.
- For metropolitan authored assets bound to 40+ simulated floors, the same
  authored-height-aware vertical scale now drives body, detail, data overlay
  and picking bounds. A 46 m KOYO model can no longer be drawn at roughly
  169 m with the same small number of window rows; it tops out near 55 m.
  A taller 95 m Nami model remains near 114 m. Saved bindings and footprints
  do not change.
- The synchronous low-angle road-actor fallback now uses camera-distance LOD,
  nearest-first ordering, distant culling and a 128 MiB geometry body budget.
  It keeps nearby cars at LOD0. The no-camera reference path remains unchanged.
  DX12 authored and actor upload slack was reduced and allocation failures now
  print memory and scene diagnostics. The previously failing 150 m / 1.24 rad
  Hachiyo capture completes.

## Visual evidence

The same Hachiyo Central camera at 350 m height, 1.15 rad pitch and 0.35 rad
yaw was captured before and after the proportion/selection/core-gap pass:

- Before: `out/visual-priority-hachiyo-capture-06-20260922/hachiyo-center0-rooftop-skyline-day.png`
- After: `out/visual-priority-hachiyo-capture-07-20260922/hachiyo-center0-rooftop-skyline-day.png`

The low-angle 150 m / 1.24 rad capture which formerly failed with a 7.15 GB
actor upload succeeded before and after the height pass:

- `out/visual-priority-hachiyo-capture-05-20260922/hachiyo-center0-skyline-low-day.png`
- `out/visual-priority-hachiyo-capture-08-20260922/hachiyo-center0-skyline-low-day.png`

The final glass blend was captured at the same 350 m camera in day and night:

- `out/visual-priority-hachiyo-capture-09-20260922/hachiyo-center0-rooftop-skyline-day-glass.png`
- `out/visual-priority-hachiyo-capture-10-20260922/hachiyo-center0-rooftop-skyline-night-glass.png`

The 50K residential street view was also checked after the shader change:
`out/visual-priority-50k-street-glass-20260922/street-day.png`.

These are output artifacts, not golden-image assertions. Capture 07 shows
less stretched foreground towers, more differentiated middle-height blocks,
and fewer repeated oversized branded façades. At the horizon and in the
suburbs, boxy repeated elevations and large simple green surfaces remain.

## Verification

- `./build.bat build` passed for `web-ui-release` after the final code,
  shader and source-project changes (`out/visual-priority-build-10-20260922.log`).
- Nine focused CTest cases passed, including metropolitan geometry, Hachiyo
  generation, building physical bounds and overlays, asset preview, async
  road activity and DX12 actor smoke
  (`out/visual-priority-targeted-07-20260922.log`).
- Four post-shader DX12/night/aerial tests passed
  (`out/visual-priority-shader-visual-tests-20260922.log`).
- A 20 s Hachiyo running-static measurement of the final build at 1920×1080,
  camera height 150 m, speed ×1 and 60 FPS cap passed its fixture and
  simulation checks: 56.26 FPS, 26.63 ms frame p99, 13.65 ms GPU mean, 0.9994 simulation
  completion ratio. The fixture reported zero building-road, building-rail,
  building overlap and station public-realm collisions
  (`out/visual-priority-hachiyo-perf-final3-20260922/`).

The full `./build.bat test` ran 111 cases; 110 passed and
`metroplex_async_road_activity_tests` failed when one of ~16.9 million actor
vertices lost the packed-normal bit (`out/visual-priority-full-test-20260922.log`).
This same failure reproduced with the standalone test and a pure Python
`bytearray` copy with no Metroplex code loaded: one copied byte changed
`0x95` to `0x15` at the same 4 KiB page offset as the C++ failure
(`out/visual-priority-actor-memory-probe-02.log`,
`out/visual-priority-actor-staging-02.log`). The original actor flag producer
always sets the bit; staged checks passed during generation before the stored
vertex changed. Hardware versus lower-level host/runtime corruption is not
yet proven. The invariant is still enforced; no production repair masks the
corruption. To aid a future host diagnosis, setting
`METROPLEX_DIAGNOSE_ACTOR_GEOMETRY=1` enables staged actor scans.

The height cap deliberately avoids inventing visual floors from a short
authored model. It does not reconcile an existing 72-floor simulation binding
with the smaller number of visible storeys; taller fully modelled families
and floor-aware selection are the next asset task. The runtime screenshot
remains a visual acceptance sample, not a minimum-spec or prolonged-play
certification.

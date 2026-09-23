# Gameplay and building appearance fixes — 2026-09-22

## Scope

Addresses the five reported issues: shallow-angle vehicle LOD, station track snapping, the bulldozer toolbar action, oil plant chimney smoke, and nonresidential/midrise visual identity. Existing unrelated working-tree changes and authored low-rise houses are preserved. Acceptance configuration: `web-ui-release`.

## Japanese property references and interpretation

- [UR, Heijo Ukyo estate facade renewal](https://www.ur-net.go.jp/west/case/takanohara/news/20200907wall2.html): white base tones, deliberate entrance and facade accent colors, balcony/overhang relief. The game needs whole architectural areas with coherent color, alongside light/dark separation between neighboring buildings.
- [Mitsui Fudosan, Nihonbashi Muromachi development](https://www.mitsuifudosan.co.jp/corporate/news/2012/0724/): distinguished street-level commercial frontage and upper glass/metal facade. The game needs a readable shop base, projecting tenant bays, and office sunshades instead of a shared apartment-like window grid.
- [Daiwa House, DPL Ichikawa facilities](https://www.daiwahouse.co.jp/business/multitenant/ichikawa/facility.html): truck berths, separate entrance and horizontal-window office functions. The game needs industrial process halls, dispatch/service wings, and loading areas with distinct shapes.

These are architectural references, not claims that every Japanese property shares these designs. No real business logos or building replicas were imported. At $9.99, the useful priority is distinct, consistent silhouettes/materials and reliable interaction, within the existing low-poly art direction.

## Implementation

- Vehicle LOD: retain detailed actors near the camera even when a shallow view shifts the visible-bounds center far forward. Paused camera changes must refresh the selection without advancing simulation or starving asynchronous publication.
- Railway: activate the native tool when opening/switching track and station categories; preserve single/double track and elevation selection when returning from Stations. Derive station-port tangents from actual station heading. Supplement terrain-plane snapping with bounded screen-distance picking at the actual station-port elevation; preserve authoritative topology node IDs and elevation compatibility.
- Bulldozer: the visible icon opens demolition and immediately activates native Demolition, rather than the Other build category.
- Oil plant: reuse the industrial smoke emitter and transparent rendering path at the actual chimney outlet, including rotated placement and foundation height; do not emit in the placement ghost.
- Buildings: nine mineral-wall colors with stable variation within districts; complete balcony guards/end piers use ceramic/metal accent harmonies. Existing narrow commercial and office families gain facade relief. Industrial halls gain grounded reception/dispatch/service wings while distinct foundry/cleanroom forms remain.
- Identity: derive automatic inspection names from active authored business signs. Preserve named anchors and multi-tenant identities; add six fictional office/industrial signs (texture IDs 96–101). Avoid adding a second random business sign through lot dressing. User custom property names remain authoritative; renaming a property does not regenerate its tenant signage.

## Validation

- `./build.bat build`: final `web-ui-release` build 07 passed, including staged Web UI validation (`out/gameplay-fixes-build-07-20260922.log`). Build 01 caught a signedness warning; build 02 caught a stale Other toolbar verifier. Both were corrected rather than bypassed.
- UI: all 118 tests pass in `out/gameplay-fixes-ui-check-final-20260922.log`. Final staged Playwright interactions pass Japanese and English, including direct Demolition, Station→Track commands, and Build → Other → Landfill, in `out/gameplay-fixes-ui-browser-final-20260922/`.
- Focused native tests: station/track, utility rendering, asset preview, building detail and all73 catalog validation pass after integration fixes. Sparse object-ID and camera-relative station-picking regressions were added.
- Full `./build.bat test`: 107/110 passed in 789.33 seconds (`out/gameplay-fixes-full-test-20260922.log`). The three failures exposed a commercial bay covering fascia, a slope-emitter test using a different terrain sampling policy from actual facility placement, and a facility UI test referring to the removed Other toolbar button. Source fixes protect storefront sign clearance, assert against the rendered foundation, and exercise the visible Build tray → Other → facility route. Final rebuild and targeted rerun results are recorded below.
- After final build 07, all seven targeted tests passed in 36.30 seconds: product geometry, utility facility rendering, all 73 Kansa catalog models, asset preview, building detail, station/track assets, and actual 100K facility preview interaction. This includes all three formerly failing cases. Log: `out/gameplay-fixes-final-targeted-20260922.log`. The full suite was not repeated after these bounded fixes.
- GPU model images: eight comparable building pairs in `out/gameplay-fixes-before-20260922/` and `out/gameplay-fixes-models-after-02-20260922/`. Final signage images are in `out/gameplay-fixes-signs-final-20260922/`; an omitted shader sign range96–101 was discovered visually and fixed before accepting these.
- Final commercial facade images from build 07: `out/gameplay-fixes-facades-final-20260922/`, models 11, 12, 58 and 60. Department-store and camera-store fascia remain visible below the adjusted projecting bays.
- Oil: `out/gameplay-fixes-models-after-02-20260922/facilities/runtime_utility/02_oil_power_plant.png` shows a pale plume starting at the chimney outlet. Committed-only smoke, rotated outlet and sloped foundation placement are checked in native tests.
- Actual compact-car geometry: `out/gameplay-car-lod-pair-final-20260922/production-car-shallow.bmp` and `production-car-steep.bmp`. The same stable car is generated with a guard center far ahead; each camera's real eye reference keeps LOD0. Pitches are1.40 and0.65 radians measured from vertical, at10m distance. This isolated render checks shape/LOD, not final street lighting. The earlier incorrectly labelled pair is not accepted shallow-angle evidence.
- Comparable 200K city images use the same seed/camera/time via `capture_city_200k.ps1`: `out/gameplay-fixes-city-before-20260922/` and final build 07 `out/gameplay-fixes-city-final-20260922/`. Roof-view inspection confirms visible wall contrast and architectural accent areas without changing low-rise houses. The intermediate `city-after` captures predate the final storefront clearance adjustment.

### Performance observation

Identical Hachiyo20-second running-static commands, height150, x1,60fps cap:

| Metric | Before | After |
|---|---:|---:|
| Mean FPS |55.94|57.44|
| Mean GPU ms |12.61|13.69|
| p99 frame ms |27.97|24.15|
|1% low FPS |27.2|28.2|
|Frames over100ms|0|1|

Results are in `out/gameplay-fixes-perf-before-20260922/` and `out/gameplay-fixes-perf-after-20260922/`. These are single short observations, not proof of a speedup. GPU cost increased by about1.08ms with the extra visible architecture. An after-run118.59ms frame remains visible in the diagnostics.

### Independent environment instability

Three runs of the noncompact async activity parity test failed at different positions with one missing bit. Examples: packed normal flags0x9101 became0x1101; index13546162 became13513394. Both XOR differences are0x8000. The new compact camera-LOD branch is disabled in that parity fixture. No invariant was weakened and no corrupt data was silently repaired.

The parent took over after the repeated failures. A separate Python3/NumPy test, without any game code, filled a4GiB uint32 buffer with index-XOR patterns, copied it, and checked source and copy. It reproduced a source mismatch at index375017634:1125058039 instead of1125090807, again XOR0x8000. Evidence: `out/gameplay-fixes-memory-copy-probe-20260922.txt`. A smaller1GiB three-sweep probe did not fail; that does not negate the larger failure. This demonstrates instability outside the game, but does not identify which hardware/OS component is responsible. A clean full-suite certification requires an environment that passes memory checks.

### Remaining limits

- Custom property renaming does not rasterize arbitrary new Japanese tenant text. Automatic names match the authored signs; explicit user names still override property titles.
- Buildings that had no identity sign retain the existing fallback name; medium/high offices now receive entry plaques.
- The renderer's very distant single-box proxy and broad public green areas were not redesigned in this task.
- Screenshots verify the specified geometry/rendering changes. They do not replace a player session using the user's exact saved city, which was not supplied.

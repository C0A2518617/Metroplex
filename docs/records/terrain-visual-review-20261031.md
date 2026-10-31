# Terrain visual review — 2026-10-31

Base: `96ff2af85c147f2375a9b44b7e1e8e279c46ffa9`.
Branch: `fix/terrain-visual-review-20261031`.
The user's two screenshots are the visual baseline. Experimental changes, not a
claim that the screenshots have been reproduced or the final look accepted.

## Changes

- Water classification: interpolate dry/ocean/lake/river one-hot membership,
  select an existing category, never round a blended category number. Covers
  vertex interpolation, material-field interpolation and native/virtual paths.
- Cinematic detail: remove hard grass/shore and rock/soil dominant switches.
  Both materials contribute across the boundary. Contributions reach zero
  smoothly before samples are skipped. Mixed pixels cost more texture taps.
- Forest: raise litter reflectance modestly and reduce ecological sky occlusion
  from up to 48% to 24%. Actual directional shadow maps are unchanged.
- Pine: vary scaffold heights, broaden spray thickness/angles and reduce baked
  darkening. The fixed 636-vertex/1962-index budget and planting bounds remain.
- Shore: use the same 1.2 m patch parameter in normal and cinematic presets;
  apply one bounded damp-darkening factor after both material branches; reduce
  ocean wet-sand contrast. A weak 0.018 m albedo-correlated bump is a provisional
  substitute, not an authored height/normal material.
- Water: remove a redundant second scene-bed blend (0/1 callers were unaffected;
  fractional weights now behave correctly). Add flat/depth/no-reflections/flat-
  normal diagnostics bypassing later SSR/cache contributions.
- Build: new shared includes participate in shader dependencies. Portable tests
  exercise shared material helpers and the actual production tree generator.

## Deliberately unchanged

`engine/terrain/japanese_coast.h` and V19 terrain generation are unchanged.
V19 is an immutable saved recipe. Changing it in place could alter old cities
and misalign roads/buildings. A richer coast needs a separately versioned
recipe with save/load, coastline, height and buildability regression tests.
No new texture assets, GI system, exposure changes or additional tree polygons.
No changes to master or user saves.

## Local acceptance

Use a copy of the city and an isolated profile. Reset diagnostics first:

```powershell
python3 scripts/terrain_review_diagnostics.py --reset
./build.bat build
./build.bat test
./build.bat run
```

Required product configuration remains `web-ui-release`. Compare normal and
cinematic presets at the SAME camera, seed, weather and game time, near/far and
while moving. Restart after rebuilding so shader/material caches are fresh.
Check forest-floor visibility, pine silhouettes, grass/sand transition, shore
contrast, water bands, LOD transitions and frame time. CPU/shader tests do not
establish visual quality or GPU performance.

```powershell
cmake -S . -B out/terrain-review-cpu -DMETROPLEX_CPU_CONTRACTS_ONLY=ON -DBUILD_TESTING=ON
cmake --build out/terrain-review-cpu --config Release
ctest --test-dir out/terrain-review-cpu -C Release --output-on-failure
python3 scripts/validate_terrain_review.py --dxc "C:/path/to/dxc.exe"
```

## Isolate the water bands

For each mode, rebuild and RESTART; use the same static camera. The script only
edits `shaders/terrain_review_options.hlsli`.

```powershell
python3 scripts/terrain_review_diagnostics.py --water flat
./build.bat build
```

- `flat`: constant water color, original geometry/depth. Remaining bands point
  toward geometry/depth/ownership or later non-reflection processing.
- `depth`: 0–8 m is green-to-red; deeper values clamp. Compare bands with depth.
- `no-reflections`: retain body/transmission/foam, bypass sky/solar/SSR/cache.
- `flat-normal`: upward normal and analytic sky, bypass SSR/cache. This changes
  more than one reflection path; compare other modes before blaming wave normals.
- `full`: production path. `--reset` restores full water AND forest shelter.

Diagnostics emit opaque alpha without the reflection-eligibility marker.
Atmosphere/tone mapping remain active. Shared near/overview water is covered,
not the separate national Japan ocean presentation.

```powershell
python3 scripts/terrain_review_diagnostics.py --water full --forest-shelter off
./build.bat build
# Finish experiments with:
python3 scripts/terrain_review_diagnostics.py --reset
./build.bat build
```

## Remaining work

1. Reproduce horizontal/black water strips on Windows. Use diagnostics and GPU
   capture to identify ownership, depth, reflection and cache state. Root cause
   is not proven and disappearance is not claimed.
2. Validate product build/full CTest, forest LOD/shadow consistency, near-coast
   material fields and virtual-material transitions on real hardware.
3. Profile extra mixed-material texture samples. Optimize without reintroducing
   hard dominant-material switches.
4. Add a versioned coast generator with localized dunes/hollows and broken
   vegetation margins while retaining buildable plains and stable old saves.
5. Author matched coastal albedo/normal/roughness and improve tree/understory
   assets. Albedo-derived bump is only a bounded interim measure.
6. Tune reflectance against fixed captures; no after-render on the user's GPU
   has yet been observed.

## Automated validation

The publishing run appends actual CPU/shader outcomes below. These checks do
not launch the Windows game or establish visual acceptance.

Run 41187181972 (Ubuntu 24.04):
- CPU contracts: success
- DXC variant compilation: success
- Windows product build and visual acceptance: not run.

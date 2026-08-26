# Metroplex

Metroplex is a small, dependency-light C++20 game-engine foundation for a large-region city simulation. The first vertical slice targets Windows 11, MSVC, Ninja, and DirectX 12. The code is intentionally modest: it provides a clean seam for future backends and simulation growth without prematurely building an editor, networking layer, scripting language, or custom ECS.

## Current stage

The repository currently contains:

- A playable C++20/Win32/DirectX 12 city-simulation development build.
- Chunked terrain, roads, zoning, buildings, utilities, civic services,
  aggregate population/economy/transport, persistence, and diagnostic views.
- A playable WebView2 UI backed by the deterministic native DX12 renderer;
  native UI rendering remains only as a startup fallback if WebView2 is unavailable.
- A manifest-driven Tabler icon system shared by native and WebView UI without
  shipping source SVG/XML.
- Debug/Release/WebView CMake presets, tests, benchmarks, asset compilers, and
  fixed-scene rendering diagnostics.

## Requirements

- Windows 11 64-bit
- Visual Studio 2022 Build Tools or Community with Desktop C++ workload
- Windows 10/11 SDK with DirectX 12 headers and libraries
- CMake 3.25+
- Ninja 1.13+
- Git and Git LFS
- Python 3.11+ (development helpers only)
- DXC (optional; the Windows SDK normally provides it)
- Tracy, Microsoft PIX, or NVIDIA Nsight are recommended for profiling
- VSCode and Blender are useful but not required for CLI builds

Use a Visual Studio Developer PowerShell, or run `VsDevCmd.bat` once in the shell, so MSVC's `PATH`, `INCLUDE`, and `LIB` variables are available to Ninja.

## Start here

The canonical Windows entry point configures and builds every target with the
mandatory WebView2 Release preset:

```bat
build.bat
build.bat test
build.bat run
build.bat run 50000
```

Run `verify_head.bat quick` at the start of a fresh development session. It
builds and tests the current HEAD, probes the playable 50K fixture, and writes a
machine-readable result to `out\verification\latest\summary.json`. See
`DEVELOPMENT_HANDOFF.md` for the operational handoff and open gates.

For the playable HTML/CSS HUD, use the same canonical entry:

```bat
build.bat run
```

The older `dev`, `release`, `web-ui`, and `scripts\dev_web_ui.bat` paths remain
available for focused debugging and compatibility only. Do not use them as a
handoff or acceptance build; Metroplex acceptance builds use `web-ui-release`.

## Configure and build

```powershell
cmake --preset dev
cmake --build --preset dev
```

Release:

```powershell
cmake --preset release
cmake --build --preset release
```

Executables are placed in `build/dev/bin` or `build/release/bin`.

## Run

```powershell
build\dev\bin\metroplex.exe
```

The app opens the normal DirectX 12 city view. Its default camera is a
perspective terrain-following orbit camera: use WASD or middle-drag to pan,
the mouse wheel to zoom, Q/E to rotate left/right, R/F to raise/lower the
view angle, and right-drag to change yaw/pitch. While building roads, `[`/`]`
raise/lower the target road elevation by one metre.
Road and rail construction guides use the endpoint-average grade, with the
same 20% validity limit for every network type (so a displayed 19.8% is valid).
Press Escape to close it.

Normal play is frame-limited to 60 FPS by default, independently of VSync.
The Settings screen can adjust the limit from 30 to 240 FPS in 30 FPS steps;
the choice is persisted in `%LOCALAPPDATA%\Metroplex\settings.ini`. Renderer
benchmarks, performance captures, and smoke tests bypass the gameplay limit so
their measurements remain uncapped.

## WebView2 UI

The production player UI is `workplace/final.html` hosted by WebView2 in the
same Win32/C++20 toolchain. The isolated probe is still available for checking
the page without starting the game:

```powershell
cmake --preset web-ui
cmake --build --preset web-ui
build\web-ui\bin\metroplex_web_ui_probe.exe
```

To build and play the WebView2 Release configuration:

```powershell
cmake --preset web-ui-release
cmake --build --preset web-ui-release
build\web-ui-release\bin\metroplex.exe
```

The legacy helper can still be useful for focused debug investigation:

```powershell
scripts\dev_web_ui.bat play
scripts\dev_web_ui.bat probe
scripts\dev_web_ui.bat build
scripts\dev_web_ui.bat test
```

For acceptance, verify the staged Release UI directly (this is also usable in
local automation or CI):

```powershell
python3 scripts\verify_web_ui.py --build-dir build\web-ui-release
```

The playable integration starts a fresh city, forwards input from transparent
page regions to the existing world tools, and keeps C++ authoritative for all
game state. WebView2 is started automatically; the legacy native HUD is not a
player-facing mode and is used only if WebView2 cannot start.

The player UI supports Japanese and English. Open the pause menu, choose
**Settings**, and change **Display Language**; the preference is stored locally
and applies immediately to the HUD, construction panels, statistics, tutorial,
City Feed, and Asset Builder. Japanese remains the default for a fresh profile.

The first configure downloads the pinned Microsoft WebView2 SDK. The probe uses
the installed Evergreen WebView2 Runtime and reports a clear error if the
runtime is unavailable. See [docs/WEB_UI.md](docs/WEB_UI.md) for the ownership,
input, performance, and acceptance rules that govern any production migration.

### Asset Builder Phase 1

Open **Asset** in the running game, then choose **New Building**. The current
working vertical slice supports Box, Plane, and Cylinder objects; multiple
objects; XYZ position/rotation/dimensions; editable XYZ arrays; and separate
Facade, Roof, and Foundation materials. A Box maps these materials onto its four
sides, top, and bottom, keeping the low-poly building at 24 vertices / 12
triangles per instance while sampling the shipped building texture array.

**Preview / Validate** rejects invalid dimensions, material references, array
limits, and missing building textures. **Save Project** writes editable schema-v5
`.massetproj` files below `%LOCALAPPDATA%\Metroplex\assets\drafts`; they are
listed again on the next launch. **Build Runtime** creates an immutable published
revision below `%LOCALAPPDATA%\Metroplex\assets\published`. The published file
keeps the existing `.mplxasset` extension for compatibility during Phase 1.
Version-2/3/4 Asset Builder documents and existing published revisions remain
readable.

Schema-v4 Building projects may declare growable metadata through the AI
command interface. The runtime includes 30 low-poly growable buildings covering
Residential, Commercial, Industrial, and Office at low/medium/high density.
Zoned parcels select a fitting immutable revision deterministically, show a
construction proxy, and rebuild on the same parcel at higher levels. Missing or
oversized authored content falls back to the existing procedural buildings.
The player zoning overlay caches buildable cells along the complete road
network (10 m default depth), while interaction queries remain local. Adjacent
road segments share one projected metre lattice, so their grid phase does not
restart at a segment boundary. Fill follows the connected road-frontage cells
rather than adding another translucent layer on repeated clicks. Parcel
formation samples real terrain slope and water exclusion. Specifically zoned
parcels evaluate demand for their own use. While both population and the
building count are zero, one serviced residential or mixed parcel may bypass
collapsed demand and land value so the first valid home can start construction;
road access and power/water/sewage remain mandatory. The zoning panel reports
live zone, frontage, parcel and construction counts plus the current rejection
reason. City save format v17
retains parcel/building identity, lifecycle progress, and the selected immutable
asset revision; compatible v14-v16 saves rebuild that derived bridge from roads
and zoning.

Schema v5 adds depth-writing Alpha Mask/Cutout materials with an adjustable
cutoff and double-sided intent. The bundled `iron_fence` texture uses this path,
while `iron_plate` remains opaque. Eleven editable low-poly utility projects are
packaged in Asset Builder (power, water, sewage and waste starters) and their
source command batches live under `examples/asset_builder/utilities`.

The visible City Feed is driven by command results, advisor diagnoses, and city
news instead of placeholder incidents. A live toast opens the same detailed
article as its feed entry, and an empty city no longer raises a capacity
incident or resident civic-coverage emergency before it has any demand. Oil
power plants, water plants, and sewage plants are separate placeable facilities
with a translucent low-poly 3D
preview, road/collision/cost validation, real utility capacity, and a Phase-1
automatic connection to the nearest aggregate service node. Opaque photographic
utility materials use their coarse mip colour to avoid camera-dependent grain;
window graphics and alpha-masked fences retain their detail.
The complete built-in roster is in
[docs/BUILTIN_GROWABLE_BUILDINGS.md](docs/BUILTIN_GROWABLE_BUILDINGS.md).

Run the focused tests with:

```powershell
ctest --test-dir build/web-ui-release -L asset-builder --output-on-failure
```

Asset Builder also has a headless JSON command interface for AI-assisted
authoring. It applies a whole command batch transactionally, can validate the
same textures and preview geometry as the in-game tool, and builds through the
same immutable published catalog:

```powershell
$cli = ".\build\web-ui-release\bin\metroplex_asset_cli.exe"
$project = ".\build\web-ui-release\ai-office.massetproj"
& $cli apply .\examples\asset_builder\ai_office.commands.json $project `
  --asset-root .\assets_source
& $cli validate $project --asset-root .\assets_source
& $cli build $project .\build\web-ui-release\ai-assets `
  --asset-root .\assets_source
```

See [docs/ASSET_COMMANDS.md](docs/ASSET_COMMANDS.md) for patching existing
projects, stdin usage, the versioned command schema, and safety limits.

### Web UI development contract

The following ownership rules prevent generated files and game state from
silently diverging:

| Concern | Authoritative source | Do not edit |
| --- | --- | --- |
| HTML/CSS layout and interactions | `workplace/final.html` | `build/web-ui/bin/web_ui/final.html` |
| Native bridge behavior | `workplace/runtime.js` and `engine/app/main.cpp` | staged copies under `build/` |
| Web icon rendering | `workplace/web_icons.js` | generated/staged icon JavaScript |
| Semantic icon selection | `assets_source/ui/icons/icon_manifest.inc` | generated PNG, JS, or `.masset` |
| Simulation and saved state | C++ systems under `engine/` | DOM state or JavaScript calculations |

C++ is authoritative for simulation, validation, money, population, tools,
saves, and world selection. JavaScript owns presentation, transient panel
state, CSS transitions, and accessibility metadata. Send semantic commands
through the bridge instead of reproducing simulation rules in JavaScript.

To add or replace an icon, edit the single manifest, update the pinned source
and checksum through the explicit network command
`python3 tools/update_ui_icons.py --fetch`, then rebuild. WebView
icons must use `data-ui-icon="SemanticName"`; never add emoji substitutes,
runtime SVG parsing, or direct Tabler filenames to UI markup. Full provenance,
licensing, fallback, and raster-size rules are in
[docs/UI_ICONS.md](docs/UI_ICONS.md).

WebView2 is the authoritative player-facing presentation. Keep the native
renderer fallback buildable for environments without WebView2, and do not move
road previews, zoning brushes, selection outlines, heatmaps, or authoritative
state into the DOM.

### Web UI diagnostics

If the HUD is stale or icons are blank, fully close old Metroplex processes,
run the verifier, rebuild, and relaunch:

```powershell
build.bat
python3 scripts\verify_web_ui.py --build-dir build\web-ui-release
```

Runtime logs and persistent development data are outside the build tree:

```text
%LOCALAPPDATA%\Metroplex\logs\metroplex.log
%LOCALAPPDATA%\Metroplex\settings.ini
%LOCALAPPDATA%\Metroplex\saves\
%LOCALAPPDATA%\Metroplex\assets\drafts\
%LOCALAPPDATA%\Metroplex\assets\published\
```

The isolated probe additionally writes
`build/web-ui/bin/web_ui_probe.log`. Generated content under `build/` may be
discarded and must never be treated as source.

## Tests

```powershell
ctest --preset dev
build\dev\bin\metroplex_tests.exe
```

The tests cover math, chunk hashing, simulation LOD helpers, job-system shutdown/work completion, and runtime asset serialization.

The Windows DX12 smoke test is also registered with CTest and can be run
directly with `build\release\bin\metroplex.exe --smoke-test --flat-terrain`.

## Benchmark

```powershell
build\dev\bin\metroplex_benchmark.exe population 10000000
build\dev\bin\metroplex_benchmark.exe population 10000000 --json --threads 12
build\dev\bin\metroplex_benchmark.exe chunks 1024 --population 10000000 --json --threads 12
build\dev\bin\metroplex_benchmark.exe chunk_lookup 65536 --json
build\dev\bin\metroplex_benchmark.exe population_fidelity 10000000 --chunks 1024 --ticks 1000 --seed 12345 --json
build\dev\bin\metroplex_benchmark.exe population_fidelity 10000000 --chunks 4096 --ticks 10000 --seed 12345 --warm-period 4 --cold-period 16 --json
build\dev\bin\metroplex_benchmark.exe economy 1000000 --chunks 1024 --ticks 1000 --seed 12345 --json
build\dev\bin\metroplex_benchmark.exe economy 10000000 --chunks 4096 --ticks 10000 --seed 12345 --warm-period 4 --cold-period 16 --json
build\dev\bin\metroplex_benchmark.exe economy 10000000 --chunks 4096 --ticks 10000 --supply-shock --shock-chunk 0 --json
build\dev\bin\metroplex_benchmark.exe mobility 10000000 --chunks 4096 --ticks 1000 --refresh-period 8 --top-k 8 --json
build\dev\bin\metroplex_benchmark.exe network_assignment 10000000 --chunks 4096 --grid 128 --ticks 16 --refresh-period 8 --json
build\dev\bin\metroplex_benchmark.exe save_load 100000 --population 100000 --chunks 64 --ticks 1000 --json
```

Supported workloads include `population`, `buildings`, `roads`, `chunks`, `economy`, `mobility`, `network_assignment`, `congestion_assignment`, `chunk_lookup`, `population_fidelity`, and `save_load`. The save/load workload reports sectioned file size, save/load timings, deterministic byte output, corruption rejection, derived CSR/building reconstruction hashes, and the 1000 -> save/load -> 1000 versus 2000 uninterrupted continuation result.

Fidelity supports `--warm-period`, `--cold-period`, and diagnostic `--disable-migration`, `--disable-employment`, and `--disable-income` options. Its JSON includes the long-run error curve and the reconciliation/conservation result.

For a short end-to-end city frame test, build the mandatory `web-ui-release`
configuration and run:

```bat
scripts\benchmark_city_50000.bat
```

The batch creates a deterministic 50,000-person fixture with a 32 x 32 road
grid and 1,024 authored growable properties. It records both a steady city and
a synchronized construction burst in `out\city_50000`. The text captures
include average FPS, 1% low, CPU/GPU/simulation time, uploads/rebuilds, geometry
counts, and fixture validation counts. Pass `--no-pause` for CI or scripted use.

To play the equivalent city through the production WebView UI, run:

```bat
scripts\play_city_50000.bat
```

This configures and builds the mandatory `web-ui-release` target, verifies its
staged UI, and starts `--play-city=50000`. The playable fixture keeps the same
32 x 32 road grid and 1,024 properties but uses a 70/10/10/10 residential,
commercial, industrial, and office mix, approximately 34,000 jobs, sufficient
starter utilities and civic capacity, and a $5,000,000 sandbox treasury. Unlike
the performance fixture it enables migration and the production WebView UI.

For fast building-material review without GUI interaction, run the mandatory
`web-ui-release` build and then:

```bat
scripts\capture_building_visuals.bat --no-pause
```

The command arranges all 30 built-in growable buildings in a deterministic QA
gallery, fixes the camera at 45-degree yaw and 45-degree pitch, and hides the UI.
It writes the complete-gallery `buildings_0000.bmp` and `buildings_1200.bmp`,
then five closer six-building pages at both times as
`buildings_page_01_0000.bmp` through `buildings_page_05_1200.bmp`. A text
manifest records every page's asset names and non-UI pixel hashes in
`out\building_visuals`. An alternative output directory can be passed as the
first argument. The executable form is
`metroplex.exe --building-visual-capture="<output-directory>"`.

The fixed 1920×1080 renderer regression runs Release/VSync-off captures for
Close, Block, District, City, and Metropolitan, checks frame budgets and ground
coverage, and saves the actual DX12 backbuffers plus per-frame camera/draw
metadata:

```powershell
.\scripts\run_render_benchmark.ps1 -Executable .\build\release\bin\metroplex_render_benchmark.exe -Runs 3
```

The checked-in before/after evidence is in [benchmarks/CAMERA_WORLD_SURFACE_BASELINE.md](benchmarks/CAMERA_WORLD_SURFACE_BASELINE.md).

The terrain/road visual pass adds two deterministic Release gates. The first
captures the seven acceptance scenes (three terrain identities, near/far road
readability, one junction, and one building on a natural slope). The second
runs the 3 terrain x 3 road-density x 4 camera matrix and writes CSV/JSON
timing evidence:

```powershell
.\scripts\run_visual_regression.ps1 -Executable .\build\release\bin\metroplex_render_benchmark.exe
.\scripts\run_world_visual_matrix.ps1 -Executable .\build\release\bin\metroplex_render_benchmark.exe
```

See [docs/TERRAIN_ROAD_VISUAL_COMPLETION.md](docs/TERRAIN_ROAD_VISUAL_COMPLETION.md)
for the root causes and acceptance result, and
[benchmarks/TERRAIN_ROAD_VISUAL_BASELINE.md](benchmarks/TERRAIN_ROAD_VISUAL_BASELINE.md)
for the fixed-scene measurements.

The economy workload is an **Experimental Aggregate Economy Prototype**. It reports All-Hot versus Hot/Warm/Cold timing and fidelity for employment, production, inventory, demand, prices, income, and trade. See [docs/ECONOMY.md](docs/ECONOMY.md) for ownership, tick ordering, invariants, and scope limits.

The mobility workload is an **Experimental Aggregate Mobility Demand Prototype**. It reports sparse passenger/freight OD demand, candidate scaling, conservation residuals, refresh amortization, and deterministic state hashes. The `network_assignment` workload continues from those OD flows through a synthetic CSR road grid and reports aggregate link-flow assignment, capacity diagnostics, cache behavior, and determinism. Neither workload simulates individual vehicle agents. The game renderer instead derives a bounded deterministic sample of visible cars, trucks, and pedestrians from aggregate link flow, so road activity remains consistent with the authoritative transport totals without creating one simulation entity per road user. See [docs/TRANSPORT.md](docs/TRANSPORT.md).

## Asset compiler

Source assets belong in `assets_source/`; compiled runtime assets belong in `assets/` and are ignored by Git.

```powershell
build\dev\bin\metroplex_asset_compiler.exe assets_source\test_asset.txt assets\test_asset.masset
build\dev\bin\metroplex_asset_compiler.exe --inspect assets\test_asset.masset
```

The versioned binary header contains `MPLX` magic, version, type, and payload
size. Format-specific paths compile selected source content into runtime-safe
assets; the UI icon path rasterizes pinned SVG input into a native `.masset`
and, for WebView builds, a PNG mask atlas plus semantic metadata.

## Profiling and dependencies

CPU zones use a no-op backend by default. Configure with `-DMETROPLEX_ENABLE_TRACY=ON` after making Tracy headers available to CMake. The same zone names (`frame`, `simulation`, `rendering`) remain valid in either mode. PIX and Nsight are external development tools and are not runtime dependencies.

The project has no required third-party runtime library. `vcpkg.json` is present for future, explicit dependencies; see [THIRD_PARTY.md](THIRD_PARTY.md) before adding one.

## Layout

Read documentation by task:

| Task | Read first |
| --- | --- |
| Toolchain or build failure | [docs/BUILDING.md](docs/BUILDING.md) |
| Engine/system ownership | [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) |
| HTML/CSS HUD or native bridge | [docs/WEB_UI.md](docs/WEB_UI.md) |
| UI icons or Tabler updates | [docs/UI_ICONS.md](docs/UI_ICONS.md) |
| Dependency or license changes | [THIRD_PARTY.md](THIRD_PARTY.md) |

Subsystem-specific design, determinism, performance, and visual acceptance
documents live under `docs/` and `benchmarks/`. Read the relevant document
before changing a subsystem contract rather than inferring it from call sites.

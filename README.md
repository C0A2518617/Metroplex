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

The current deterministic 50K visual baseline is the seven-view
`out/store_capture/suite_v241_50k_material_life_final` set. It includes
collision-clipped mixed-occupancy central properties and bounded parking or
rain-garden microcourts in the remaining irregular gaps, plus a generic
Tokyo-area 20 m-class commuter EMU with four-door sides, explicit glazing,
bogies, underfloor equipment, roof HVAC, a pantograph, gangways and directional
day/night lights. Rendering now adds two-scale night bloom, restrained
screen-space contact occlusion and day/night split-tone grading, while the High
preset adds an eight-sample reprojection TAA. Depth-based day/night aerial
perspective now separates the far third of wide city views without fogging the
station, train or foreground streets. Use-correlated district palettes,
textured and edge-weathered parcel surfaces, readable residential and business
entrances, occupancy-weighted parcel activity and room-scale deterministic
night lighting reduce the remaining flat/repeated read. The tighter Hero makes
the station and arriving train legible at store-thumbnail size. The central
monotone-surface visual gate and the mandatory 22-test quick gate pass.

The playable fixture also has a population-scaled 1M metropolis profile. Run
`build.bat run 1000000` to generate its 40x40-block, 16-chunk city rather than
inflating the 50K parcels in place. The profile currently produces about 2,900
physical buildings, about 2,000 road segments, 1,000,000 residential capacity
and 680,000 job capacity. Its deterministic metropolitan distribution now has
central, eastern and western rail-led height nodes, stronger off-axis street
variation and paired road-fronting tower lots instead of one isolated tower in
a broad grey site. Road-clearance queries use the authoritative road spatial
index before the unchanged exact footprint test; together with batched fixture
building creation this reduces a measured 1M Hero generation from about 59 s
to 6.98 s. The v244 probe has 2,916 buildings, 2,023 roads and 30 high-rises,
with zero road/building, rail/building, building/building, unauthorised
crossing or rail-buffer contract violations. Reference Hero and Overview
captures are under `out/store_capture/suite_v244_1m_spatial_road_queries`, and
the 24-frame product probe is `out/verification/city1m_v244_final.txt`.

The v256 no-UI Steam lead candidate adds a dedicated metropolitan composition:
the enlarged-capacity Central station and active railway occupy the near third,
the primary CBD fills the middle, and the eastern rail-led high-rise centre
continues into the background. Central keeps its authoritative two-track
topology, while only its civic building, platform canopies and signs grow
longitudinally for the 1M capacity profile. The capture service uses six trains
and a bounded, deterministic traffic/pedestrian presentation baseline; ordinary
gameplay and the 50K captures retain their existing limits. Metropolitan
private-ground palettes now separate office, mixed, commercial and residential
ownership, and single-tower central blocks use a warm developed-property base
instead of an editor-grey plate. A small capture-only exposure multiplier keeps
the thumbnail readable without changing normal gameplay grading. The final
1920x1080 image is
`out/store_capture/suite_v256_1m_steam_lead_final/metroplex_1m_steam_lead.bmp`
(non-UI hash `4410bbe53faf21f2`). The mandatory quick gate passes all 22
CTest targets and the deterministic 50K probe at population 50,352, 1,089
buildings, 217 open spaces, 34,000 jobs and 656 roads.

Between the 50K city and the 1M metropolis, `build.bat run 200000` selects the
dedicated 200K regional-city profile. It uses 32x32 physical blocks and nine
simulation chunks, with a central station/CBD, two lower secondary centres,
rail-led medium density and a low-rise outer belt. The accepted deterministic
fixture has 1,822 buildings, 1,386 roads, 13 high-rises, 366 reserved open-space
parcels, exactly 200,000 residential capacity and 136,000 job capacity. All
building/road, building/rail, building/building, unauthorised-crossing,
rail-buffer and station-public-realm contract counts are zero. Runtime
in-migration is capped by completed authored housing, so the fully occupied
fixture cannot drift above its physical 200K capacity. Run
`scripts\benchmark_city_200000.bat --no-pause` for the Release/VSync-off gate,
or `scripts\capture_playable_city_200k_store.bat` for the dedicated 1920x1080
regional city and QA-overview frames. The accepted v257 frames are under
`out/store_capture/suite_v257_200k_regional_city`; the Hero is byte-identical
across repeated captures.

### Time, railway view, and city history

The authoritative simulation runs at 20 Hz. At speed x1 one simulation second
is one wall-clock second, and rail vehicles integrate in 0.05-second fixed
steps using metre/second values. The City HUD and the `V` key can enter a
66-degree front view attached to an actual scheduled service train; the camera
uses the previous and current authoritative poses only for render interpolation
and returns to the saved city camera when the view is closed. The unobstructed
front window places the driver 0.42 m left of track centre and has a minimal
wiper and instrument desk. Live speed, ATS-P clear/stop indication, movement
authority, speed limit, next station/distance and stop error all come from the
same authoritative vehicle pose and route plan used to move the train.

Rail service movement uses deterministic 180 m fixed blocks, the authored full
formation length and a 25 m minimum train clearance. A following train brakes
to the last clear block; terminal reversals reserve the destination-direction
terminal block before changing direction. A route too short for its assigned
formation count is rejected instead of spawning overlapping trains. Scheduled
station stops are clamped to the selected physical platform stop with a 0.05 m
maximum placement tolerance. Service braking looks across intervening track
segments to the next scheduled platform, so a short station throat cannot cause
a last-moment speed collapse. These contracts are exercised over repeated
station stops, signal holds and terminal reversals by the rail runtime tests.
The 50K front-view alpha uses a one-way regional through service rather than a
short reversing shuttle. Its public route continues about 20 km beyond the
city on the same visible pair of rails, so ten minutes at x1 requires neither a
turnout nor a terminal reversal. Rail save section v9 persists service bindings,
edge position, velocity, direction, dwell, fixed tick and block state, plus the
station identity of station-internal edges, then rebuilds the route plan from
the authoritative saved rail graph on load. Older Rail sections remain readable.

The solar presentation clock is deliberately separate from simulation speed.
One day lasts 120 real minutes whether the city is running at x1, x2, or x4;
pausing freezes it. Continuous sun and exposure inputs plus shadow activation
hysteresis avoid rapid day/night flashing at high simulation speed. The city
calendar remains simulation-driven: one month is 2,400 ticks, or 120 real
seconds at x1.

Statistics are sampled by calendar month and retain their exact `YYYY/MM`
labels. Population and its three age bands, gross city product, use-specific
land-value indices, labor, housing, demand, finance, infrastructure, transport,
and construction series keep up to 2,400 monthly samples. Construction history
retains cumulative starts and completions plus the live work-in-progress stock;
the Web UI converts the counters into per-month flows so a permit wave remains
visible even when buildings complete inside one calendar month. The current simulation has
one municipality, so the graph explicitly reports the authoritative whole-city
scope instead of presenting an inert district selector. It supports
12/36/60/120-month and full-history ranges, compatible multi-series overlays,
signed automatically scaled axes, exact-date hover values, and latest-value
summary cards. Clicking a month fixes it as a comparison baseline; subsequent
hover and summary values show the absolute and relative change for every visible
series, and the baseline survives range and series changes until explicitly
cleared. Empty histories render an explicit no-data state rather than a false
zero line. World save format v20 persists the solar hour and dated history
alongside the authoritative city state. Chronology section v5 appends
construction starts, completions, and work in progress after the v4 policy
targets, effective values, and service/outcome series while preserving the
original v1/v2/v3/v4 metric indices; older
histories remain readable and begin unavailable appended series only when new
authoritative samples are recorded. Compatible v14-v17 saves also remain
readable and start a new presentation-history timeline because those formats
did not contain chronology data.

The city-management beta connects the four use-specific tax rates and the
fire, police, healthcare, and education budgets to authoritative simulation
commands. A policy edit changes a published target immediately, while its
effective value moves halfway toward that target each 2,400-tick city month.
Revenue, service expense, civic capacity, firm profitability, housing demand,
and use-specific development use the effective values rather than the UI
target, so policy effects are delayed and measurable instead of instantaneous.
Fire and police delivery now accumulate into a persistent public-safety
outcome beside health and human capital; those outcomes feed productivity,
migration, housing, and land value. The statistics window graphs target and
effective policies together, adds a five-series Policy Outcomes view, and marks
dated target changes for before/after comparison. Advisor diagnoses report the
current outcome, effective budget/tax value, and the tick of the next policy
phase step. Municipal Finance section v6 persists the municipal-bond portfolio,
citizen fee/support policies, and the current/previous monthly cash-flow ledgers.
Economy section v4, Land Value section v4, Outcomes section v2, and Chronology
section v5 persist the complete loop while retaining older-save compatibility. A deterministic 60-month test
compares do-nothing, high-tax, service-cut, and service-investment scenarios.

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

## Player support and compatibility

The title screen's **Credits & Support** window shows the product version and
build commit, opens `%LOCALAPPDATA%\Metroplex\logs`, copies a diagnostic summary,
and opens the packaged support guide. Metroplex never uploads diagnostics
automatically; review logs before sharing because local paths, Windows account
names, and city names can appear in them. See [support](docs/SUPPORT.md),
[known issues](docs/KNOWN_ISSUES.md), and the canonical
[save compatibility table](docs/SAVE_COMPATIBILITY.md).

## Start here

The canonical Windows entry point configures and builds every target with the
mandatory WebView2 Release preset:

```bat
build.bat
build.bat test
build.bat run
build.bat run 50000
build.bat run 1000000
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
perspective terrain-following orbit camera: use WASD or right-drag to pan,
the mouse wheel to zoom, Q/E to rotate left/right, R/F to raise/lower the
view angle. While placing a building or station, middle-drag moves the
pointer while continuously rotating the preview. While building roads, `[`/`]`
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

Asset Builder is not exposed in the normal player HUD. Start its dedicated
workspace with `build\web-ui-release\bin\metroplex.exe --asset-builder`, then
choose **New Building**. The current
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
reason. City save format v18
retains parcel/building identity, lifecycle progress, and the selected immutable
asset revision; compatible v14-v17 saves rebuild that derived bridge from roads
and zoning.

Schema v5 adds depth-writing Alpha Mask/Cutout materials with an adjustable
cutoff and double-sided intent. The bundled `iron_fence` texture uses this path,
while `iron_plate` remains opaque. Eleven editable low-poly utility projects are
packaged in Asset Builder (power, water, sewage and waste starters) and their
source command batches live under `examples/asset_builder/utilities`.

The visible City Feed is driven by command results, advisor diagnoses, and city
news instead of placeholder incidents. A live toast opens the same detailed
article as its feed entry, and an empty city no longer raises a capacity
incident or resident civic-coverage emergency before it has any demand. Its
badge counts only new unread warnings, clears when the feed is opened, and does
not turn every active diagnostic into a permanent red counter. Only newly
critical conditions interrupt play with a toast, which dismisses automatically.

Adverse conditions use factual staged copy rather than one repeated warning.
Road congestion, utility service, fiscal stress, vacancy, rail crowding, labor
shortage, commuting burden, healthcare, and education progress through clear
strained, severe, and critical states before receiving a separate recovery
item. Advisor text retains the measured cause and corrective action; News Feed
headlines state the observed change without jokes that obscure the problem.
Stages are driven only by live simulation values and do not invent incidents
the simulation has not observed.

Oil power plants, water plants, and sewage plants are separate placeable facilities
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

For cross-platform model production, `tools-external/model-workbench` provides
a standard-library Python validator, Japanese model templates and style rules,
a dependency-free OBJ viewer, machine-readable reports, and a Windows bridge to
the authoritative CLI. See
[tools-external/model-workbench/README.md](tools-external/model-workbench/README.md).

### Web UI development contract

The following ownership rules prevent generated files and game state from
silently diverging:

| Concern | Authoritative source | Do not edit |
| --- | --- | --- |
| Web host and legacy DOM | `workplace/final.html`, `workplace/styles`, `workplace/legacy` | staged copies under `build/` |
| Modular UI features | `workplace/ui/src` | generated bundles under `build/` or `workplace/ui/dist` |
| Native bridge behavior | `workplace/ui/src/bridge`, `workplace/runtime.js`, and `engine/app/main.cpp` | staged copies under `build/` |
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

Cities are stored independently below `saves\cities\<city-id>\`. The UI shows
the city/map name, while the stable internal ID prevents collisions when two
cities share a name or a city is renamed. Each city has one normal save and
three rotating autosave recovery points. Older root-level `manual`, `quick`,
and `autosave` files remain loadable and migrate into the city library on the
next save.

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

The batch creates a deterministic 50,000-person performance fixture with a
32 x 32 road grid and 1,024 authored growable properties. It records both a steady city and
a synchronized construction burst in `out\city_50000`. The text captures
include average FPS, 1% low, CPU/GPU/simulation time, uploads/rebuilds, geometry
counts, and fixture validation counts. Pass `--no-pause` for CI or scripted use.

To play the equivalent city through the production WebView UI, run:

```bat
scripts\play_city_50000.bat
```

This configures and builds the mandatory `web-ui-release` target, verifies its
staged UI, and starts `--play-city=50000`. This is a prebuilt visual and
construction sandbox, not the empty-city Demo 1 opening: all implemented build
tools are available immediately, the tutorial is disabled, and the city starts
with a $5,000,000 treasury plus sufficient utility and civic capacity. The
current playable layout uses a 24 x 24 block plan with roughly 1,085 growable
buildings, 219 open-space parcels, approximately 34,000 jobs, migration, the
normal simulation systems, save/load, and the production WebView UI. Use
`build.bat run` to judge New Game progression, the tutorial, starting balance,
and development from an empty map; use this script to judge a populated city,
construction tools, railway operation, presentation, and save/load under load.

The population-scaled regional fixture has matching play, validation, and
capture entry points:

```bat
scripts\play_city_200000.bat
scripts\benchmark_city_200000.bat --no-pause
scripts\capture_playable_city_200k_store.bat
scripts\capture_playable_city_200k_ui.bat
```

The benchmark writes `out\city_200000\steady.txt` and checks its population,
capacity, physical contracts, skyline, mesh budgets, and 1920x1050 frame times.

For borderless fullscreen play, pass `--borderless` through the play script:

```bat
scripts\play_city_200000.bat --borderless
```

During normal play, press `F11` to switch between the saved windowed size and
borderless fullscreen. The same display-mode switch and current resolution are
available in Settings. `Shift+F11` opens the housing price/rent debug view.

Press `PrintScreen` during play to save a 1920x1080 PNG below
`out\screenshots`. The game captures its DX12 city frame and transparent
WebView2 product UI separately, then composites them internally. The result
therefore includes the game UI but excludes the Windows title bar, mouse
cursor, desktop notifications, and other applications. For a repeatable 200K
capture that exits when the PNG is ready, run
`scripts\capture_playable_city_200k_ui.bat`; an alternative output PNG can be
passed as its first argument. The executable equivalents are `--borderless`
and `--ui-screenshot="<output.png>"`.

For fast building-material review without GUI interaction, run the mandatory
`web-ui-release` build and then:

```bat
scripts\capture_building_visuals.bat --no-pause
```

The command arranges all 43 built-in growable buildings in a deterministic QA
gallery, fixes the camera at 45-degree yaw and 45-degree pitch, and hides the UI.
It writes the complete-gallery `buildings_0000.bmp` and `buildings_1200.bmp`,
then eight closer pages at both times as
`buildings_page_01_0000.bmp` through `buildings_page_08_1200.bmp`. A text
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

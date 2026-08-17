# Metroplex

Metroplex is a small, dependency-light C++20 game-engine foundation for a large-region city simulation. The first vertical slice targets Windows 11, MSVC, Ninja, and DirectX 12. The code is intentionally modest: it provides a clean seam for future backends and simulation growth without prematurely building an editor, networking layer, scripting language, or custom ECS.

## Current stage

The repository currently contains:

- CMake + Ninja Debug and Release presets.
- C++20 core library with logging, profiling zones, job-system skeleton, chunk coordinates, and runtime asset I/O.
- Win32 window and DirectX 12 triangle pipeline with debug-layer support in Debug builds.
- Thin RHI interfaces which keep gameplay code independent of DirectX 12.
- HLSL shader sources with optional DXC compilation.
- `metroplex_tests`, `metroplex_benchmark`, and `metroplex_asset_compiler` executables.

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
mouse wheel or Q/E to zoom continuously, and right-drag to change yaw/pitch.
Press Escape to close it.

## Experimental Web UI probe

The production renderer continues to use the deterministic native DX12 UI.
An opt-in WebView2 probe hosts `workplace/final.html` in the same Win32/C++20
toolchain so that the proposed HTML/CSS presentation can be evaluated without
changing the game or renderer benchmarks:

```powershell
cmake --preset web-ui
cmake --build --preset web-ui
build\web-ui\bin\metroplex_web_ui_probe.exe
```

To play the current game with the HTML/CSS HUD over the DX12 world:

```powershell
build\web-ui\bin\metroplex.exe --web-ui
```

The playable integration starts a fresh city, forwards input from transparent
page regions to the existing world tools, and keeps C++ authoritative for all
game state. Use Ctrl+F10 to switch between the WebView2 HUD and the native UI.

The first configure downloads the pinned Microsoft WebView2 SDK. The probe uses
the installed Evergreen WebView2 Runtime and reports a clear error if the
runtime is unavailable. See [docs/WEB_UI.md](docs/WEB_UI.md) for the ownership,
input, performance, and acceptance rules that govern any production migration.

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

The mobility workload is an **Experimental Aggregate Mobility Demand Prototype**. It reports sparse passenger/freight OD demand, candidate scaling, conservation residuals, refresh amortization, and deterministic state hashes. The `network_assignment` workload continues from those OD flows through a synthetic CSR road grid and reports aggregate link-flow assignment, capacity diagnostics, cache behavior, and determinism. Neither workload simulates vehicles. See [docs/TRANSPORT.md](docs/TRANSPORT.md).

## Asset compiler

Source assets belong in `assets_source/`; compiled runtime assets belong in `assets/` and are ignored by Git.

```powershell
build\dev\bin\metroplex_asset_compiler.exe assets_source\test_asset.txt assets\test_asset.masset
build\dev\bin\metroplex_asset_compiler.exe --inspect assets\test_asset.masset
```

The versioned binary header contains `MPLX` magic, version, type, and payload size. The current compiler copies the source payload; format-specific conversion is intentionally deferred.

## Profiling and dependencies

CPU zones use a no-op backend by default. Configure with `-DMETROPLEX_ENABLE_TRACY=ON` after making Tracy headers available to CMake. The same zone names (`frame`, `simulation`, `rendering`) remain valid in either mode. PIX and Nsight are external development tools and are not runtime dependencies.

The project has no required third-party runtime library. `vcpkg.json` is present for future, explicit dependencies; see [THIRD_PARTY.md](THIRD_PARTY.md) before adding one.

## Layout

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the dependency direction, [docs/BUILDING.md](docs/BUILDING.md) for toolchain setup, and the other files under `docs/` for simulation, rendering, asset, world, and performance rules.

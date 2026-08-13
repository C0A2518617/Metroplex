# Interaction / Presentation Recovery

This document tracks Interaction / Presentation work. After GPU instancing, the active brief is **Extreme Zoom-Out / Metropolitan View** (`Instruction.md`, `docs/METROPOLITAN_VIEW.md`).

## Current foundation (2026-08-13)

### Performance

- HUD perf overlay reports FPS, CPU/GPU/sim ms, draw calls, triangles, upload bytes, and visible terrain/road/building pages. Measure in **Release**, not Debug + DX12 debug layer.
- Static terrain, road geometry, building instance buffers, and **water pages** live on the **DEFAULT** heap. CPU-visible upload heaps are only used as staging copies and for dynamic traffic/preview/UI/rail streams.
- Camera pan inside already-resident pages does not rebuild terrain or road CPU meshes (`pages_created == 0`, `dirty_segments == 0`). Streaming creates at most a few heightfield pages per frame. Hydrology/water is rebuilt one page at a time; stopping the camera no longer dumps a full-city water rebuild.
- Close zoom-out still uses heightfield residency (max radius 8) with coarser visual step and 2×2 / 4×4 tiles. District+ switches to a 256 km overview mesh (terrain, coast, rivers, urban footprint, major roads/rails). City / Metropolitan do not stream or draw millions of detailed pages. Camera streaming does not dirty existing road meshes.
- VSync off uses DXGI tearing (`ALLOW_TEARING`) so Present is not DWM-capped near 60 Hz. VSync on still locks to the monitor refresh (120 Hz → 120 FPS). Do not add a post-Present sleep.
- Graphics Low/Medium/High changes visual terrain step and draw-distance scale only. Heightfield residency (simulation/hydrology) is independent of the graphics preset.

### Camera / controls

- Settings persist `pan_speed`, `zoom_speed`, `edge_scroll`, and `vsync`.
- WASD pan and Q/E + wheel zoom honor those multipliers.
- Middle-mouse drag pans. Optional edge scroll is off by default.
- Right-drag still orbits (yaw/pitch).

### Validation

- `metroplex_tests` covers camera-pan no-rebuild, settings round-trip, and Settings UI controls.
- Release overlay + `--smoke` logs are the measurement path. GUI playtest screenshots remain outstanding for phase close-out.

## How to measure

```powershell
cmake --build build/release --config Release --target metroplex metroplex_tests
.\build\release\bin\metroplex_tests.exe
.\build\release\bin\metroplex.exe --smoke
```

Use 1920×1080, Graphics Medium, VSync off (Settings), the same save, camera, and simulation speed when comparing runs. Record overlay numbers; do not use Debug GPU occupancy as a performance claim.

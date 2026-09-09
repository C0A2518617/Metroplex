# Interaction / Presentation Recovery

This document tracks Interaction / Presentation work. After GPU instancing, the active brief is **Extreme Zoom-Out / Metropolitan View** (`Instruction.md`, `docs/METROPOLITAN_VIEW.md`).

## Current foundation (2026-08-15)

### Performance

- HUD perf overlay reports FPS, CPU/GPU/sim ms, draw calls, triangles, upload bytes, and visible terrain/road/building pages. Measure in **Release**, not Debug + DX12 debug layer.
- Static terrain, road geometry, building instance buffers, and **water pages** live on the **DEFAULT** heap. Fence-retired DEFAULT buffers and copy staging buffers are reused from bounded pools; camera streaming no longer creates committed resources in proportion to elapsed play time.
- Camera pan inside already-resident pages does not rebuild terrain or road CPU meshes (`pages_created == 0`, `dirty_segments == 0`). Streaming creates at most a few heightfield pages per frame. Hydrology/water is rebuilt one page at a time; stopping the camera no longer dumps a full-city water rebuild.
- Close zoom-out still uses heightfield residency (max radius 8) with coarser visual step and 2×2 / 4×4 tiles. All bands retain the 256 km overview backdrop, clipped under resident detailed pages where applicable. City / Metropolitan do not stream or draw millions of detailed pages. Camera streaming does not dirty existing road meshes.
- VSync off uses DXGI tearing (`ALLOW_TEARING`) so Present is not DWM-capped near 60 Hz. VSync on still locks to the monitor refresh (120 Hz → 120 FPS). Do not add a post-Present sleep.
- Graphics Low/Medium/High changes visual terrain step and draw-distance scale only. Heightfield residency (simulation/hydrology) is independent of the graphics preset.

### Camera / controls

- Settings persist `pan_speed`, `zoom_speed`, `edge_scroll`, and `vsync`.
- WASD pan and wheel zoom honor those multipliers. Q/E rotates the camera horizontally.
- Outside placement mode, middle-mouse drag retains the legacy pan fallback. Optional edge scroll is off by default.
- Right-drag pans the camera in its yaw-aligned ground plane.
- During building/facility/station placement, middle-drag moves the pointer and continuously rotates the preview.
- Normal play uses a 42-degree perspective projection. The target follows terrain smoothly and the eye maintains terrain clearance; orthographic projection remains an explicit legacy map/debug path.

### Validation

- `metroplex_tests` covers camera-pan no-rebuild, settings round-trip, and Settings UI controls.
- Release overlay + `--smoke-test --flat-terrain` logs and fixed-renderer DX12 captures are the measurement path.

## How to measure

```powershell
cmake --build build/release --config Release --target metroplex metroplex_tests
.\build\release\bin\metroplex_tests.exe
.\build\release\bin\metroplex.exe --smoke-test --flat-terrain
```

Use 1920×1080, Graphics Medium, VSync off (Settings), the same save, camera, and simulation speed when comparing runs. Record overlay numbers; do not use Debug GPU occupancy as a performance claim.

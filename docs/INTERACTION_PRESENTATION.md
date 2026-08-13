# Interaction / Presentation Recovery

This document tracks the Interaction / Presentation Recovery phase from `Instruction.md`. New large simulation features are out of scope. Priority is Performance Foundation → Camera/Controls → Functional UI → Visual Pass 1 → Audio Pass 1 → Polish.

## Current foundation (2026-08-13)

### Performance

- HUD perf overlay reports FPS, CPU/GPU/sim ms, draw calls, triangles, upload bytes, and visible terrain/road/building pages. Measure in **Release**, not Debug + DX12 debug layer.
- Static terrain, road geometry, and building instance buffers live on the **DEFAULT** heap. CPU-visible upload heaps are only used as staging copies and for dynamic traffic/preview/UI/water/rail streams.
- Camera pan inside already-resident pages does not rebuild terrain or road CPU meshes (`pages_created == 0`, `dirty_segments == 0`). Streaming still creates pages at residency boundaries; hydrology is not rebuilt on every page cross.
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

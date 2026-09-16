# GPU Instancing / Release Performance Gate

This phase keeps terrain/roads as resident chunk geometry and draws buildings (and future static props) as **prototype + instance** batches.

## Architecture

```text
Simulation buildings
        ↓
Render snapshot (BuildingVisualPage)
        ↓
Static instance batches (prototype / material / LOD)
        ↓
DEFAULT-heap instance buffers
        ↓
DrawIndexedInstanced
```

- One draw roughly equals one visible prototype/LOD/material batch, not one building.
- Instance buffers upload only when batch content hashes change (create/destroy/replace/variant). Camera pan does not rebuild resident instance data.
- Frustum/distance culling can filter instances for visibility lists. Resident GPU buffers stay independent of Graphics preset; presets only change draw-distance / visual LOD.

## Overlay

HUD reports `I visible/resident`, `ID` instance draws, and `C` culled instances in addition to FPS/CPU/GPU/SIM/DRAW/TRI/UPLOAD/pages.

## Release baseline

```powershell
cmake --build build/release --target metroplex metroplex_tests
.\build\release\bin\metroplex_tests.exe
.\build\release\bin\metroplex.exe --perf-capture=out/perf-instanced-static.txt --perf-scenario=static --perf-frames=32
.\build\release\bin\metroplex.exe --perf-capture=out/perf-instanced-pan.txt --perf-scenario=pan --perf-frames=32
.\build\release\bin\metroplex.exe --perf-capture=out/perf-instanced-zoomout.txt --perf-scenario=zoomout --perf-frames=32
.\build\release\bin\metroplex.exe --perf-capture=out/perf-metro.txt --perf-scenario=metro --perf-frames=32
```

Use 1920×1080, Graphics Medium. VSync is forced off for `--perf-capture`. Compare against `out/perf-baseline-*.txt` if captured before this change.

Water/hydrology streaming is independent of instancing: pan/zoom must not freeze to generate rivers. VSync off + tearing is required to measure uncapped FPS; a ~60–65 FPS Present cap is DWM, not GPU cost.

Local Release sample after water-page streaming + `ALLOW_TEARING` (2026-08-13, saved 1280×720, Graphics Medium, VSync off, 24 frames after warmup):

| Scenario | FPS | CPU ms | GPU ms | Draws | Instance draws | Upload/frame | Rebuilds |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Static | 2226 | 0.83 | 0.04 | 34 | 3 | 12 KB | 0.3 |
| Pan | 1834 | 0.80 | 0.04 | 34 | 3 | 12 KB | 0.3 |
| Zoom out | 274 | 2.45 | 0.06 | 155 | 4 | 90 KB | 2.8 |

Zoom-out still streams a few terrain/water pages per frame (upload/rebuild > 0 by design) and stays well above 120 FPS. The previous ~65 FPS reading was Present waiting on DWM without tearing.

Starter fixture has only a handful of buildings, so instance draws ≈ visible instances. Dense synthetic tests keep 10,000 instances in ≤ 9 prototype/LOD batches. Zoom-out draw growth is terrain pages, not per-building draws.

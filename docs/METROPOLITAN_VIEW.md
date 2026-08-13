# Extreme Zoom-Out / Metropolitan View

Metroplex keeps one continuous orthographic camera from intersection scale to a
**128 km** metropolitan region. Far zoom does not stream every heightfield page.
It switches to a coarse overview mesh, aggregated urban footprint, and
screen-space major road/rail ribbons.

## Zoom bands

| Band | Visible width | Draw |
| --- | ---: | --- |
| Close | < 0.5 km | Detailed terrain, water, roads, rails, buildings + overview fallback |
| Block | 0.5–3 km | Same, building LOD still on + overview fallback |
| District | 3–15 km | Detailed near-field + 256 km overview backdrop (overview clipped under resident pages) |
| City | 15–50 km | Overview only; buildings culled |
| Metropolitan | ≥ 50 km, max ≥ 128 km | Overview + major network / urban density |

`world_height` is still visible height in meters (`1 unit = 1 m`). At 16:9,
128 km width is `world_height ≈ 72000`. `sanitize_camera` max remains 250000
so 256 km-class views stay representable.

Wheel / Q-E zoom uses `adaptive_zoom_input_scale(world_height)` so Close→128 km
is about a dozen ticks, not hundreds. Settings `zoom_speed` / `pan_speed` still
apply. Pan speed already scales with `world_height`.

## Overview mesh

`build_metro_overview` samples `terrain::procedural_height` (via `overview_height`)
across a 257² grid covering 256 km. That is the same function resident pages
use, so the detailed near-field and the 256 km backdrop share one surface.
Resident edited heights still win when a page is loaded. Overview vertices sit
on the true height / water level. At Close, Block, and District, overview terrain
fills the area outside resident detailed pages and is clipped under those pages
so the two meshes do not z-fight or double-draw the same ground. City /
Metropolitan draw overview only.
Overview-scale D8 accumulation plus `classify_water_sample` paint rivers and
coast using the same standing-water / stream / ocean rules as detailed
`WaterGeographySnapshot`. On-water overview cells use water albedo rather than
shore sand. When a resident snapshot is passed, its cell type wins at that
world sample.

Urban footprint is a density surface from the real road network plus a core /
suburb falloff around the origin. It is not fake simulation entities. Arterials,
highways, and rails are ribbons whose **visual** width grows with zoom band;
simulation geometry is unchanged.

Overview GPU buffers live on the DEFAULT heap and upload only when terrain
edits, road/rail topology, or width class change. Pan and zoom inside a band
do not rebuild them.

## Camera precision

Vertex shaders subtract `camera.xz` before the clip matrix. `clip_rows` is
camera-relative in XZ. Simulation coordinates, picking, and streaming stay in
world meters. This avoids float jitter when panning tens of kilometres from
the origin.

## Residency

Graphics presets still only change visual LOD. At City / Metropolitan the
heightfield create budget is 0 and detailed terrain/water/road/building draws
are skipped. Resident pages near the last close camera remain for zoom-in.

## Measure

Release + VSync off:

```powershell
.\build\release\bin\metroplex.exe --perf-capture=out/perf-metro.txt --perf-scenario=metro --perf-frames=32
```

The capture records average FPS, 1% low FPS, CPU/GPU, draws, triangles, and
upload bytes. HUD also shows zoom band and visible width in kilometres.

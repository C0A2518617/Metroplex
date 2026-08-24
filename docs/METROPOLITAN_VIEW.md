# Extreme Zoom-Out / Metropolitan View

## National Japan night showcase

`--japan-night-showcase` adds a store-capture presentation above the normal
Metropolitan band. It uses the same executable, DirectX renderer, day/night
pipeline, terrain shader, and overview upload path as gameplay, but substitutes
an offline national terrain and an aggregate urban-light mesh:

- GSI elevation tiles are converted by `scripts/import_gsi_japan_dem.py` into
  `assets/geodata/japan_national.mjp`; the game performs no network request.
  Its East-Asia guard band keeps a 16:9 capture inside source coverage, so no
  rectangular DEM boundary is visible around China, Russia, or the Pacific.
- Actual height, surface normal, and coastal distance drive deterministic
  map-scale agricultural/forest/upland color, mountain hillshade, and shallow
  coastal variation. This is an in-engine DEM-driven aerial style, not an
  orthophoto texture or a claim of surveyed land cover.
- At this scale individual buildings are intentionally replaced by deterministic
  kilometre-scale light points around Japanese metropolitan areas and major
  urban corridors. This is a visual LOD, not a claim that every light is a
  surveyed building.
- The orthographic camera frames the whole archipelago. The interactive mode
  remains navigable; `--japan-night-capture=<directory>` fixes midnight and
  captures a UI-free 1920 x 1080 store frame.

Run `scripts/capture_japan_night.bat` after building the mandatory
`web-ui-release` preset. It keeps the renderer-native BMP for diagnostics and
converts the same frame to `japan_night_store.png` for store submission. The
output manifest records terrain resolution, light count, image hash, source
attribution, and the store-ready filename. The conversion step requires the
same Python 3 + Pillow environment as the GSI importer.

Metroplex keeps one continuous perspective orbit camera from intersection scale
to a **128 km** metropolitan region. The legacy orthographic projection remains
available as an explicit map/debug mode; normal play uses a 42-degree vertical
field of view. Far zoom does not stream every heightfield page. It switches to a
coarse overview mesh, grounded silhouettes from the authored city, and
world-space major road/rail ribbons.

## Zoom bands

| Band | Visible width | Draw |
| --- | ---: | --- |
| Close | < 0.5 km | Detailed terrain/water, roads, rails, buildings + overview fallback |
| Block | 0.5–3 km | Detailed terrain/material, roads, rails, building LOD + overview water/fallback |
| District | 3–15 km | Detailed terrain/material and roads + authored building silhouettes |
| City | 15–50 km | Overview + authored roofs / major network |
| Metropolitan | ≥ 50 km, max ≥ 128 km | Overview + authored city / major network |

`world_height` remains the zoom-control span in meters (`1 unit = 1 m`) and is
converted to perspective orbit distance by the current field of view. At 16:9,
128 km width is `world_height ≈ 72000`. The runtime maximum is aspect-aware: it
keeps the largest legal-pitch, any-yaw footprint, the movement margin, and one
overview snap cell inside the 256 km Metropolitan mesh. Thus the 16:9 design
view retains 128 km while square and portrait windows stop earlier instead of
exposing a finite edge.

Wheel / Q-E zoom uses `adaptive_zoom_input_scale(world_height)` so Close→128 km
is about a dozen ticks, not hundreds. Settings `zoom_speed` / `pan_speed` still
apply. Pan speed already scales with `world_height`.

## Overview mesh

`build_metro_overview` samples the render surface across a 97² core grid. The
read-only sampler resolves resident pages, then evicted edited pages, then the
same bilinear procedural surface used by a generated page; drawing never changes
residency. Each frame the four perspective corner rays are
intersected with the target-height plane. The overview center is selected on a
snapped grid so the complete ground footprint plus a movement margin remains
inside the mesh. Its camera-following extent is 8 km at Close,
16 km at Block, 32 km at District, 128 km at City, and 256 km at Metropolitan.
That is the same logical surface resident pages use, so the detailed near-field
and the overview backdrop share edited height even after an edited page leaves
render residency. Overview vertices always retain underlying terrain beneath a
wet material classification, then sit 0.75 m below detailed terrain. At Close,
Block, and District the overview is never clipped out: it
remains a continuous safety backdrop while individual detailed pages stream.
Its aggregate network overlay is suppressed in the closer bands because the
detailed roads and rails are still active. The authored building silhouettes
start at District, exactly where detailed building meshes stop, so a real city
does not disappear between the Block and City bands. City / Metropolitan draw
the overview terrain plus the authored-city and transport overlay only.
Overview-scale D8 accumulation plus `classify_water_sample` paint coherent rivers and
coast using the same standing-water / stream / ocean rules as detailed
`WaterGeographySnapshot`. On-water overview cells use water albedo rather than
shore sand. When a resident snapshot is passed, its cell type wins at that
world sample, subject to the same drawable-water filter. Overview rivers and
snapshot overrides are enabled in every band. The raised, resident detailed-
water mesh is restricted to Close, where its full footprint is covered. At
Block/District, the detailed terrain's water/shore color has already cross-faded
to the continuous Overview LOD; detail still writes valid terrain depth. The
blend starts at camera height 96 m and completes by 320 m, avoiding both a band
pop and the resident-page outline where fine and coarse shoreline tessellation
meet. RiverValley's
map-scale river uses its continuous authored lowland gate (`water level + 2.5 m`)
instead of a resolution-dependent D8 threshold, so a resident snapshot cannot
change the Overview shoreline. Rolling/Ridge
headwater cells remain simulation-only; coherent
Coastal / River Valley water remains visible.

The overview no longer invents a radial city or square density markers around
world origin. A camera-independent snapshot is made from the actual parcel
footprints, rotations, land uses, construction states, floor counts, stable
visual seeds, and placed power/water/sewage facility footprints. Each eligible
structure becomes one grounded low-poly roof/block silhouette; utility height is
chosen by facility type. Small footprints receive only the minimum size needed
to survive a one-pixel far view. Arterials, highways, rails, and stations use neutral
satellite-view asphalt, steel, and concrete colors; congestion and zone colors
remain data overlays and are not baked into the ordinary far view. Their
**visual** widths grow modestly with zoom band while simulation geometry is
unchanged.

Overview transport work is bounded by the current overview rectangle, not by
total world topology. Roads first use the source spatial index, then each
centerline span is clipped to the overview bounds before terrain sampling and
ribbon subdivision. Rail edges use the same line clip and stations are rejected
outside the bounds. The GPU upload revision hashes the resulting clipped overlay
vertices, indices, and structural values. An in-bounds terrain edit therefore
updates surface road/rail height even when the coarse terrain samples do not
change, while out-of-bounds topology does not force a new overview upload.

Overview GPU buffers live on the DEFAULT heap and upload only when terrain
edits, road/rail topology, authored building geometry, zoom band, or a snapped
overview center changes. Occupancy, population, and other ordinary simulation
ticks do not rebuild the far-city mesh.
Ordinary panning inside the current snapped safety cell does not rebuild it;
Perspective footprint centers use thirty-second-extent cells so every legal yaw at
maximum zoom still has a snapped center that preserves the required margin.
The 97² core is surrounded by a double-sided downward horizon curtain. Its
depth scales with overview extent and is clamped to 256–8192 m, hiding the
finite slab edge if a debug camera reaches the safety margin. Terrain, water,
roads, rails, buildings, and the aggregate overlay share a continuous
distance-fog ramp in District/City/Metropolitan; Close and Block remain crisp.

The ground-coverage priority is Detailed Terrain → Overview Terrain → horizon
fallback. The overview stays GPU-drawable while detailed pages stream or swap
LOD, so a missing or rebuilding detailed page reveals the same coarse surface,
not the swap-chain clear colour.

Where Detailed and Overview overlap, both use the same world-space material
inputs and fog. The overview pass keeps depth testing but disables depth writes,
so a coarse overview triangle cannot occlude the later detailed surface. In
City/Metropolitan, where the overview is the terrain representation, normal
depth writes remain enabled. The terrain pipeline uses source-alpha blending so
the Block/District water cross-fade can preserve the Overview color while the
detailed ground continues to own depth; roads and rails therefore cannot leak
through the fallback.

## Camera precision

Vertex shaders subtract `camera.xz` before the perspective clip matrix.
`clip_rows` uses Direct3D's 0..1 depth convention and remains camera-relative in
XZ. Screen rays start at the shared camera eye and diverge per pixel; picking
intersects those rays with authoritative terrain. Simulation coordinates,
picking, and streaming stay in world meters. This avoids float jitter when
panning tens of kilometres from the origin.

## Residency

Graphics presets still only change visual LOD. At City / Metropolitan no
detail generation jobs are submitted and detailed terrain/water/road/building
draws are skipped. At closer bands missing pages are generated by two workers
and installed at frame boundaries. Resident terrain pages near the last close
camera remain for zoom-in. The raised detailed-water page cache and its pending
stream set are released immediately outside Close, where the continuous
Overview water is authoritative for presentation; returning to Close rebuilds
and uploads the required water pages from the retained terrain/hydrology state.

The orbit target height and the eye-ground collision both use the same read-only
render sampler with an exponential target response. It resolves a resident
sample first, then a stored edited page outside render residency, then the
procedural bilinear surface. A bounded re-sample loop increases orbit distance
or lifts the target until the final eye preserves minimum ground clearance.
These values are presentation state and do not enter save data or the simulation
hash.

## Road furniture continuity

The detailed corridor cache uses `Near`, `Medium`, and `Far` meshes with 12%
hysteresis so zooming near a threshold cannot alternate two meshes every frame.
Near detail remains through `world_height=220 m` (about 391 m visible width at
16:9). Medium remains through `1400 m` (about 2.49 km visible width) and keeps a
simplified streetlight silhouette at twice the normal spacing while omitting
small signs and hydrants. Far drops the individual furniture just before the
3 km District transition, where the authored overview takes over. The LOD
cache is prewarmed, so the switch does not require rebuilding the active page
set on the transition frame.

## Measure

Release + VSync off:

```powershell
.\build\release\bin\metroplex.exe --perf-capture=out/perf-metro.txt --perf-scenario=metro --perf-frames=32
```

The capture records average FPS, 1% low FPS, CPU/GPU, draws, triangles, and
upload bytes. HUD also shows zoom band and visible width in kilometres.

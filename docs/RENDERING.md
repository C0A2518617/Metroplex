# Rendering

Metroplex currently uses DirectX 12. `engine/graphics/rhi` defines the backend-neutral resource vocabulary, while `engine/graphics/dx12` owns the device, swap chain, command submission, synchronization, shaders, and road-page GPU resources. Debug builds enable the D3D12 debug layer when available; GPU-based validation remains optional through `METROPLEX_ENABLE_GPU_VALIDATION`.

## Lighting and post-processing

The world renders into an `R16G16B16A16_FLOAT` HDR scene target. A
half-resolution depth-reconstructed SSAO pass adds short-range grounding before
a full-screen filmic tone-map pass writes the SDR swap-chain backbuffer. Native
UI is submitted after tone mapping, so UI colors and text are not altered by
scene exposure or ambient occlusion. The scene target costs 8 bytes per full
resolution pixel and the `R8_UNORM` AO target costs one byte per half-resolution
pixel (about 17.1 MB combined at 1920 x 1080).

Graphics presets control the cost instead of changing simulation state. Low
clears AO to white and uses a four-tap shadow filter. Medium uses 12-sample
half-resolution SSAO and 3 x 3 PCF. High increases AO radius/strength, uses
5 x 5 PCF, and retains the stable directional shadow over a wider zoom range.
All presets keep the HDR/tone-map path so presentation does not change color
space when settings are switched.

The scene clock covers a full 24-hour cycle. One in-game hour is 600 simulation
ticks, starting at 08:00 for a new city. Solar azimuth and elevation move
continuously, so morning/evening shadows are longer than noon shadows; sunlight,
ambient skylight, fog/clear color, exposure, and emissive windows/road lamps
blend through morning, day, evening, and night. Sun shadows switch off only
after the sun falls below the horizon. `--time-of-day=<0..24>` freezes a launch
at a selected hour for deterministic art review.

Authored growable facades use each `windowNN_dark`/`windowNN_light` pair as one
material: the dark member supplies daylight base color and the light member
supplies a luminance-derived night emission mask. Bright fixtures emit strongly,
interior bounce emits softly, and dark frames/furniture remain non-emissive.
Residential, commercial, industrial, and office buildings use deterministic
per-room schedules. One repeated facade UV tile is treated as one room and is
hashed with its building and face, producing stable floor-by-floor variation
without geometry, draw-call, or simulation-state growth. Residential windows
remain scattered after midnight; commercial and office windows become sparse,
and industrial windows retain a small shift-light population. Each room also
receives a restrained warm/cool variation, so the source photograph does not
read as one uniformly luminous sheet.
Night ambient and a cool directional moon term preserve silhouettes and apply
the authored reflectivity/roughness response without making roofs self-lit.
The same bounded moon diffuse/specular term reaches road and rail surfaces, so
their alignment remains readable at night without adding point lights or light
volumes.

Raised medians use the pedestrian-crossing clearance from junction geometry,
leaving the complete zebra path open. Their two sides and both crossing-facing
ends are capped with curb-face geometry. Traffic signals share the road shadow
pass, with a thin-caster depth bias sized for poles and mast arms instead of the
terrain bias.

The main depth buffer is `R32_TYPELESS`, viewed as `D32_FLOAT` while rendering
and `R32_FLOAT` while SSAO samples it. Explicit resource barriers return depth
to `DEPTH_WRITE` before the next frame. GPU frame timestamps and draw/triangle
metrics include SSAO and tone mapping; UI GPU time remains separately bounded.

## Road ownership

`RoadNetworkSource` is authoritative for editable geometry and stable `RoadSegmentId` values. It contains no renderer handles. The routing CSR, congestion statistics, selection state, CPU render pages, and DX12 buffers all refer back to source segment IDs, so render allocation changes do not change simulation identity.

Each straight, polyline, or deterministically tessellated cubic centerline becomes an indexed ribbon. Visual width follows `RoadProfile`, independently of routing capacity. At-grade and grade-separated roads keep the editing kernel's connectivity semantics; grade-separated ribbons receive a small debug elevation.

## Road / terrain height contract

Terrain is the authoritative surface. An at-grade road ribbon samples
`TerrainHeightfield::sample_render_height` independently at its left and right
edge vertices and stores `terrain + 0.035 m`; a junction fan stores
`terrain + 0.045 m`. The sampler resolves resident data, stored edited data,
then deterministic procedural data without changing residency. Fixed-grade,
bridge, and tunnel ribbons keep their construction grade and add the same
render offset. Simulation elevations never inherit a renderer offset.

The renderer uses conventional `D32_FLOAT`, `LESS_EQUAL`, and the perspective
camera's bounded near/far planes. Terrain, water, buildings, and rail keep an
unbiased rasterizer. Roads alone use a small negative depth bias
(`DepthBias=-1`, clamp `-0.00002`, slope bias `-0.75`) as a secondary precision
guard; the CPU height contract, rather than depth bias, is the primary
separation. This is not reversed-Z.

Road vertices also carry normalized lateral position, cumulative longitudinal
metres, profile, and a junction flag. `basic.hlsl` derives curb/edge and lane
markings from those values inside the existing page draw: Local, Collector,
Arterial, and High Capacity roads remain visually distinct without adding a
draw per marking. Nodes of degree three or greater have one angle-sorted fan,
owned by the lowest connected segment ID; degree-one endpoints do not receive
intersection blobs.

Road structural codes are disjoint from other geometry semantics. Bridge and
tunnel codes are 40/41, while water remains 20-23 and rail begins at 21 in its
own mesh. The former Bridge=20 / Tunnel=21 collision sent road ribbons, piers,
and portals through water/rail shader branches and caused the dark/blue/purple
branching artifact.

## Building GPU instancing

Buildings are projected into `BuildingVisualPage` snapshots, then grouped by prototype / material / LOD through `build_static_instance_update`. DX12 keeps one DEFAULT-heap instance buffer per dirty batch and issues `DrawIndexedInstanced` per visible batch. Camera pan does not rebuild instance buffers; only building mutation or residency changes dirty a batch. See `docs/GPU_INSTANCING.md`.

## Persistent road pages

The old `RoadRenderCache` remains only as a benchmark reference. It rebuilt dirty segment meshes and then concatenated every segment into one global mesh. A small edit therefore copied and uploaded the whole network; camera movement also transformed and re-uploaded every vertex.

Runtime rendering now uses `RoadRenderPageCache`:

- A segment is assigned to a stable spatial page from its midpoint, while page bounds include the complete generated ribbon.
- Each page owns its combined CPU mesh, segment vertex ranges, bounds, compact traffic values, capacity accounting, and independent geometry and traffic revisions.
- DX12 keeps persistent **DEFAULT-heap** vertex, index, and `R8_UINT` traffic buffers per page. Changed geometry or traffic bytes are copied through staging only when their revision changes. Capacity has 25% slack and is rounded to 4 KiB; reallocation occurs only when capacity is exceeded.
- Only pages whose revision changed are uploaded. Empty pages remove their GPU allocation.
- Camera center and scale are root constants. Vertices remain in world meters on the CPU; the vertex shader subtracts `camera.xz` (camera-relative XZ) so far pans keep float precision. Pan and zoom do not rebuild or upload road geometry.
- Close/Block zoom-out residency follows the camera frustum (max radius 8). Visual LOD coarsens with height; far pages are merged into 2×2 or 4×4 tiles. Every zoom band draws a camera-following overview backdrop 0.75 m below detailed terrain. Its extent grows from 8 km at Close to 256 km at Metropolitan, retaining useful triangle density instead of applying one 1 km grid to every zoom. The backdrop remains continuous while detail pages stream; City / Metropolitan skip detailed terrain, local roads, and detailed building meshes, then draw grounded silhouettes from actual parcel buildings. See `docs/METROPOLITAN_VIEW.md`.
- Overview roads are selected through the source spatial index and clipped to the current overview bounds before subdivision; rail edges are clipped and stations bounds-filtered the same way. Far transport uses neutral aerial-view materials rather than live congestion colors. The upload revision hashes the clipped vertex/index/structural payload and authored-building geometry, so in-bounds edits refresh the overview while occupancy-only ticks and out-of-bounds topology do not scale CPU work or uploads.
- Corridor LOD uses 12% hysteresis. Near detail remains to camera height 220 m; Medium remains to 1400 m and retains simplified, half-density streetlights. Signs and hydrants remain Near-only, and Far removes furniture just before the 3 km District representation takes over.
- Water uses the same paged DEFAULT-heap path in Close: one mesh per terrain page, frustum-culled, uploaded only when that page's height version or local water cells change. Quads and shoreline visuals come from `WaterGeographySnapshot` / `classify_water_sample`, not a separate height or D8 test. Streaming hydrology processes a bounded number of complete-halo pages per frame instead of regenerating the entire blue surface when zooming or stopping. Block and farther bands use continuous Overview water and release the invisible detailed-water GPU pages and pending stream set; returning to Close reconstructs the required pages from retained authoritative terrain/hydrology state.
- With VSync off the swap chain is created with `DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING` and presents with `DXGI_PRESENT_ALLOW_TEARING` so FPS is not DWM-capped.
- CPU ground-footprint tests skip pages outside the perspective camera's target-plane footprint. Visible pages produce one indexed draw each; the overview remains behind them as coverage.
- Placement preview uses a separate double-buffered upload path and never enters `RoadNetworkSource`, rebuilds CSR, or waits for all road-page resources.

Created, modified, and removed IDs dirty only their segment entries and the old/new containing pages. A geometry edit can therefore rebuild one or a few pages instead of concatenating all 100K segments. Selection recolors only the selected segment's range and increments that page's traffic revision.

Traffic statistics follow `RoadSegmentId -> page vertex range`. Precise simulation V/C is quantized only for display into five `uint8` congestion classes; this exactly preserves the five colors previously selected on the CPU. The vertex shader maps the one-byte value to a color. Updates compare the previous class, modify only changed ranges, increment only affected traffic revisions, and upload only affected traffic buffers. Geometry positions, tessellation, and indices are untouched. Selection uses reserved value `255` in the same stream.

After a topology rebuild and before delayed reassignment, unchanged stable IDs retain their last display class. Changed and newly created IDs are explicitly invalidated to class zero through `invalidate_traffic`; routing-edge IDs are never used as visualization keys.

## Timing and resource metrics

The DX12 renderer uses a timestamp query heap and queue timestamp frequency. Reported GPU frame time covers the recorded render command list (clear, barriers, and road draws) and excludes `Present`. CPU submission time currently includes command recording, queue submission, and `Present`. Draw count, triangles, instances, rebuild count, visible pages, last-upload bytes, and used/allocated page-buffer bytes are reported separately. Resource telemetry reports counts and bytes for live DEFAULT, fence-retired DEFAULT, pooled DEFAULT, pooled upload, pending upload, and every frame slot's in-flight upload staging buffers. The in-game HUD overlay mirrors FPS, CPU/GPU/sim time, draws, triangles, uploads, and visible terrain/road/building pages.

DEFAULT and upload staging allocations are returned to capacity-bounded pools only after their frame fence completes. A same-frame replacement cancels and recycles its unsubmitted staging copy before retiring the destination; COPY_DEST resources that have never reached the resident state are not mixed into the GENERIC_READ reuse pool. Under the normal product residency radius/keep policy, the fixed renderer benchmark traverses the same 180 m Close corridor from focus + 180 m to focus at -60 m/s, back at +60 m/s during a six-second warm-up, and then to focus at -36 m/s during the five-second measured pass. Repeating the exact Terrain/Water capacity distribution directly exercises regeneration/upload of the same pages after normal keep eviction plus existing-buffer reuse, without pre-allocating a larger resident set; the measured late quarter checks the steady pool. Shared constants define the six-second warm-up and 46-second schedule. JSON/CSV record current-frame timing, pending/in-flight staging metrics, per-segment maximum total buffer count/bytes, and the final-quarter moving/stopped creation plateau; synchronous GPU capture frames are excluded. See `benchmarks/TERRAIN_ROAD_VISUAL_BASELINE.md` for the current three-run evidence and `benchmarks/CAMERA_WORLD_SURFACE_BASELINE.md` for the preceding camera/world-surface baseline.

Measured Release results on the development machine (2026-08-11) are prototype observations, not budgets:

| Scenario | GPU frame | CPU submission | Pages/draws | Used buffers | Allocated buffers |
| --- | ---: | ---: | ---: | ---: | ---: |
| 10K straight | 0.191 ms | 0.775 ms | 20 | 1.36 MB | 1.76 MB |
| 100K straight | 1.397 ms | 0.345 ms | 196 | 13.60 MB | 17.60 MB |
| 100K curve-heavy | 5.437 ms | 0.718 ms | 196 | 37.60 MB | 47.20 MB |

All pages were visible in these wide-camera smoke scenarios. Native timestamps are the GPU timing source. An attempted Nsight Graphics 2026.3 command-line capture exposed a host Qt plug-in launch problem; after repairing the plug-in environment the capture process did not complete or produce a report. No Nsight result is inferred from that attempt.

The Release `road_mesh` benchmark measures CPU generation and upload volume. For 100K straight roads, a 100-segment edit measured about 32 ms with the old global concatenation and 0.32–0.37 ms with page rebuilds, uploading 69,632 bytes. A full traffic-color refresh measured about 25–30 ms and 11.2 MB of vertex uploads. A representative straight placement preview mesh averaged 0.00026 ms of CPU work and does not touch source topology, CSR, assignment, or persistent pages. Results vary by machine and should be regenerated for performance decisions.

```text
metroplex_benchmark road_mesh 100000 --pattern straight --operations 1 --json
metroplex_benchmark road_mesh 100000 --pattern straight --operations 10 --json
metroplex_benchmark road_mesh 100000 --pattern straight --operations 100 --json
metroplex_benchmark road_mesh 100000 --pattern curve-heavy --operations 100 --json
metroplex_benchmark road_mesh 100000 --pattern churn --operations 10000 --json
```

With the separated traffic stream, the same Release machine measured 15.29 ms and 400,000 upload bytes for a full 100K refresh, versus the previous 25-30 ms and 11.2 MB baseline. Distributed 1%, 5%, and 10% changes measured 0.38, 1.28, and 2.52 ms. Those samples intentionally span the city, so all 196 pages become dirty; spatially local changes upload fewer pages. A 100-segment geometry edit measured 0.33 ms and 69,632 bytes, and straight preview generation measured 0.00026 ms. These 2026-08-11 measurements are observations, not budgets.

## Known prototype limitations

Page construction uses CPU hash maps and full per-page concatenation, so initial page construction is slower than the old single global build. Traffic values are one byte per generated vertex rather than one per segment; this keeps shader binding simple but duplicates a class over each segment's vertex range. Junction fans are planar, angle-sorted prototype geometry rather than final lane-to-lane intersection topology. Page sizing is fixed rather than adaptive, and selection diagnostics are logged rather than rendered as detailed UI.

## Terrain page rendering

`TerrainRenderPageCache` derives one regular indexed grid from each resident authoritative terrain page. The current 33 x 33 topology produces 1,089 vertices and 6,144 indices per page. DX12 owns one vertex/index/visual-value buffer set per resident page and retires it behind the last submitted fence when the CPU render page leaves residency. Terrain is submitted before roads, one draw per visible page, using the same perspective camera constants and ground-footprint bounds culling as road pages. Rendering never owns or modifies height samples.

Residential building projection is page-local CPU instance data in `ResidentialVisualProjection`. DX12 uploads resident pages to persistent instance buffers and draws them with the shared building mesh and a separate instanced pipeline. Buildings use the same camera constants and depth buffer as terrain/roads; page bounds are culled before `DrawIndexedInstanced`. Building upload memory is included in the renderer buffer metrics.

Building placement samples the rotated footprint at its center, corners, and
edge midpoints. Accepted buildings remain upright, place their floor at the
maximum sampled terrain height plus 0.02 m, and extend an instanced foundation
prism below the minimum sample. Excessively steep footprints are rejected.
Foundation depth is part of the static-instance content hash, so grounding
changes refresh only the affected instance batch.

Terrain pages keep position + vertex normal plus a compact `uint8` visual stream (water type, proximity, and curvature). `terrain.hlsl` blends vertex normals with close-up screen-space derivatives, then mixes grass / soil / rock / shore from slope (`atan2`), altitude, water proximity, fixture preset, far highland rock, and two scales of deterministic noise. Distance LOD fades medium-scale variation while keeping far rock readable; `--terrain-debug=slope|rock|water|lod|material|height|normal|macro|curvature` replaces albedo without changing geometry. No unique splat maps are allocated, so terrain material VRAM stays fixed as the map grows. Camera pan inside resident pages does not rebuild material data. Hydrology edits only rebuild tiles whose local water halo changed, and those tiles refresh visual bytes without remeshing when heights are unchanged. Terrain picking still iteratively inverts the projected heightfield rather than committing interaction to a flat plane.

Measured Release CPU results on 2026-08-11 for rolling terrain were approximately 0.026 ms procedural generation and 0.028-0.034 ms CPU mesh generation per page. A page uses 4,356 bytes of authoritative float heights and 38,733 bytes of used GPU position/index/value data; terrain vertices deliberately do not carry the road vertex color payload. A radius of two pages holds 25 pages: 108,900 height bytes and about 0.97 MB of terrain GPU data before allocator padding. In the default terrain/road fixture, six terrain and six road pages were visible (12 draws); the post-edit integration smoke measured 0.031 ms GPU frame time, 0.538 ms CPU submission, and 971,003 bytes used by terrain plus road buffers. These are local smoke measurements, not budgets.

Procedural page generation runs on two worker threads. Completed immutable pages are installed only at a frame boundary; stale results are discarded by generation epoch after load or New World. New World synchronously creates only the 3 x 3 hydrology halo and streams the outer visible ring. There is one authoritative sample resolution and no quadtree or occlusion culling yet; distant rendering is supplied by tiled detail LOD plus the overview backdrop.

## Local terrain-edit rendering

`TerrainRenderPageCache::synchronize` compares authoritative page versions. After a brush it rebuilds only changed resident pages; DX12 likewise replaces only GPU page buffers whose source version changed. The metrics distinguish total resident GPU bytes from `gpu_upload_bytes` for this dirty refresh. At the current topology one changed page uploads 38,733 bytes, four pages upload 154,932 bytes, twelve pages upload 464,796 bytes, and sixty pages upload 2,323,980 bytes.

Terrain-dependent road IDs are marked through the terrain-page reverse index. `RoadRenderPageCache` then regenerates only those segment ribbons and the containing persistent road pages. Placement preview uses diagnostic colors: cyan surface, amber earthwork, blue bridge candidate, purple tunnel candidate, and red intervention. This is temporary debug visualization, not final construction UX or structural bridge/tunnel rendering.

## Orbit camera and structural geometry

The normal camera is a perspective orbit camera with target
`(center_x, target_height, center_y)`, `yaw`, `pitch`, and `distance`. A bounded
42-degree vertical field of view avoids close-range wide-angle distortion.
WASD and right-drag pan in the current yaw basis. Q/E rotates horizontally,
R/F changes pitch, and the wheel changes orbit distance continuously. During
building/facility/station placement, middle-drag rotates the preview while its
ground position continues to follow the pointer.
Pitch is clamped to `0.12..0.85` radians and yaw wraps continuously. The target
height follows the read-only render surface smoothly: resident height, then a
stored edited height outside residency, then procedural bilinear height. Eye
collision uses the same fallback chain. Screen picking uses the same divergent ray
basis as the DX12 clip rows, so road placement and terrain editing do not assume
a flat `y=0` plane. `CameraProjection::Orthographic` preserves the former
parallel-ray path for a future map/debug view.

Road pages contain bridge deck ribbons, a concrete underside slab, and two
support families in the same page mesh. Narrow ordinary roads use alternating
single-column cantilever/L supports; expressways and corridors at least 11 m
wide use two-column portal frames. Footings, columns, transverse caps, and deck
slabs reuse structural marker value 40 and do not add one draw call per part.
`append_bridge_pier` is deliberately road/rail-ready so later elevated track can
reuse the support contract. Tunnel terrain remains opaque in normal rendering;
the road and portals are inspectable in the development view. These are
generated structural forms, not final engineering models.

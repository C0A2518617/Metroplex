# Terrain and road visual correctness completion

Date: 2026-08-16

## ROOT CAUSES

- **Z-fighting:** road centerlines were projected to one logical height, while
  the terrain varied across the ribbon width. Parts of a wide/slope road could
  therefore intersect the ground. There was no renderer-wide statement of
  which surface owned height or how much visual separation was permitted.
- **Black branching artifact:** road Bridge/Tunnel structural values 20/21
  collided with water 20-23 and rail 21 in the shared basic shader. Road
  ribbons, piers, and portals could enter water/rail color branches.
- **Junction issue:** independent ribbons overlapped at nodes and endpoint
  treatment did not distinguish a dead end from a real intersection.
- **Initial terrain issue:** the legacy Ridge generator was dominated by a
  repeated analytic ridge and did not guarantee a calm construction area near
  the initial focus.
- **Building grounding issue:** buildings sampled too little of a rotated
  footprint, so a slope could clip one corner while another corner floated.
- **Late resource growth:** a water page allocated from a partial hydrology
  result. A later complete halo could outgrow the buffer during the measured
  Close pass even though page topology had a known upper bound.

## IMPLEMENTATION

- **Terrain:** Ridge generator v2 uses a warped range, foothills, rock faces,
  and detail with a broad origin relief suppression. Coastal and River Valley
  retain their authored shelf/river identities. Resident, stored edited, and
  procedural heights share `sample_render_height`; material remains a
  slope/altitude/water/curvature/noise blend with stable distance LOD.
- **Roads:** every at-grade left/right edge samples the authoritative render
  height and adds 0.035 m. A road-only depth-biased PSO is a secondary guard.
  Lateral/longitudinal/profile vertex data generates curbs, edges, center lines,
  double lines, and lane dashes in the existing batched pixel shader. Local,
  Collector, Arterial, and Highway remain distinguishable with no marking draw
  explosion. Bridge/Tunnel semantic codes moved to 40/41.
- **Junctions:** degree-three-or-greater nodes receive one angle-sorted fan,
  deterministically owned by the lowest connected segment. The fan samples
  terrain at each boundary point and uses 0.045 m separation. Dead ends do not
  produce blobs.
- **Buildings:** rotated center/corner/edge-midpoint sampling selects the
  maximum ground height, rejects excessive slopes, and supplies an instanced
  foundation down through the minimum sample. Buildings stay upright and their
  foundation depth participates in the instance content hash.
- **Lighting:** existing shared directional/ambient terrain and building
  lighting was retained; the Ridge macroform and material response now expose
  elevation without requiring new textures.
- **Atmosphere:** the existing radial distance fog remains disabled at near
  bands and blends distant terrain/buildings/transport toward the same blue-gray
  horizon. Overview curtains remain fogged beyond the usable footprint.
- **Resources:** detailed-water buffers reserve the source grid's bounded
  all-wet vertex/index capacity. The measured repeat pass regenerates/uploads
  pages but performs zero new committed-resource creation in its late quarter.

## PERFORMANCE

Hardware and mode: Ryzen 9 3900X, RTX 3080 driver 32.0.16.2002, Release,
1920 x 1080, Medium, VSync off, seed 5567949226808200280.

### Before

The immediate pre-pass checked-in baseline retained FPS/frame distributions,
draw/triangle counts, and streaming totals, but did not retain per-segment
CPU/GPU means. Those two values are therefore marked unavailable rather than
reconstructed.

- FPS: Close stopped median 1,461.97.
- CPU: not retained in the pre-pass checked-in summary.
- GPU: not retained in the pre-pass checked-in summary.
- Draw: Close capture 104.
- Triangles: Close capture 62,540.
- Upload: 5,486,382 terrain bytes over the full 3-run/42-segment baseline;
  maximum single segment 989,306 bytes.
- Worst p99: 13.4468 ms; worst frame: 23.1659 ms.
- Resource high-water: 668 buffers, 8,883,200 bytes.

### After

- FPS: Close stopped median 1,900.41; 36-row visual matrix minimum 568.894.
- CPU: Close stopped median 0.226052 ms.
- GPU: Close stopped median 0.258290 ms.
- Draw: Close capture 104; matrix maximum 104.
- Triangles: Close capture 62,612; matrix maximum 62,612.
- Upload: each measured Close moving pass uploaded 989,306 terrain bytes;
  Close stopped and all 36 stopped matrix samples uploaded 0 bytes.
- Worst p99: 7.9187 ms; worst frame: 15.8327 ms.
- Resource high-water: 667 buffers, 11,751,936 bytes. The byte increase is the
  intentional bounded all-wet water capacity and remains far below 512 MiB.
- All three official runs: `correctness_failed=false`,
  `performance_failed=false`, `resource_plateau_failed=false`.

The current executable SHA-256 is
`702640ba2689d91dbe2d868fca169fa66fdb11d578a8af5a5643531288379a8d`.
Detailed tables are in
`benchmarks/TERRAIN_ROAD_VISUAL_BASELINE.md` and raw generated evidence is under
`out/run1..3`, `out/visual_regression_final`, and
`out/world_visual_matrix_final`.

## VALIDATION

- Debug full build: PASS (`/W4 /WX`).
- Release full build: PASS (`/W4 /WX`).
- Debug CTest: 7/7 PASS, including DX12 smoke.
- Release CTest: 7/7 PASS, including DX12 smoke.
- Unit contracts: flat four-profile road, rolling-slope edge conformity,
  exactly one junction fan, disjoint structural codes, rotated footprint
  grounding/foundation, Ridge relief/start region, and bounded water capacity.
- Seven deterministic visual scenes: PASS, unique hashes and valid coverage.
- 3 terrain x 3 road density x 4 camera matrix: 36/36 rows, all nine source
  runs with performance/resource flags false; max stopped p99 2.3783 ms and
  max stopped frame 3.3595 ms.
- Manual review: road/terrain separation, slope roads, junction geometry,
  building foundation, terrain identity, distant fog, and absence of black
  branches, holes, finite Overview edges, severe Z-fighting, and NaNs.

# Performance budget

These are targets/goals, not achieved measurements.

## Minimum target PC

- CPU: 6 cores / 12 threads
- RAM: 16 GB
- VRAM: 4 GB

## Long-term game goals

- Typical large-region population: 10,000,000
- Target game RAM: `< 6 GB where practical`
- Target game VRAM: `< 2 GB where practical`

## Simulation LOD

- **Hot Chunk** — detailed simulation.
- **Warm Chunk** — simplified aggregate simulation.
- **Cold Chunk** — statistical-model-focused simulation.

These constraints are design goals and must be rechecked with representative benchmark data. They are not a claim that the current foundation reaches the targets.

## Interaction / presentation measurement

Do not use Debug + DX12 debug layer as a performance baseline. Record the in-game overlay or `--perf-capture` / `--smoke-test` log from a Release build at 1920×1080, Graphics Medium, VSync off. Camera pan inside resident pages must not rebuild static terrain/road/building GPU geometry or full instance buffers. Water/hydrology must stream per page during pan/zoom; a full water rebuild when the camera stops is a hitch, not a feature. Target headroom is comfortably above 120 FPS on the minimum PC with VSync off (or VSync on a 120 Hz display) for close/block play. Metropolitan 128 km view uses aggregation (`--perf-scenario=metro`): 60 FPS target / 30 FPS hard floor with VSync off. See `docs/INTERACTION_PRESENTATION.md`, `docs/GPU_INSTANCING.md`, and `docs/METROPOLITAN_VIEW.md`.

## Prototype measurement

Run the chunk LOD comparison with:

```powershell
metroplex_benchmark chunks 1024 --population 10000000 --threads 12 --json
metroplex_benchmark chunks 4096 --population 10000000 --threads 12 --json
```

The command reports measured All-Hot versus Hot/Warm/Cold time, reduction percentage, records touched per tick, and separate detail, aggregate, metadata, manager, and working-set memory. These are local prototype measurements, not performance targets.

Latest local sample (Release build, 12 worker threads, 16 ticks):

| Scenario | All-Hot | Hot/Warm/Cold | Reduction | Detailed records/tick | Aggregate records/tick |
| --- | ---: | ---: | ---: | ---: | ---: |
| 10M / 1,024 chunks | 22.021113 ms | 0.063894 ms | 99.710% | 9,766 | 65 |
| 10M / 4,096 chunks | 22.232019 ms | 0.136406 ms | 99.386% | 21,978 | 262 |

These measurements demonstrate work reduction for this synthetic prototype; they are not representative game performance targets.

## Lookup and fidelity measurements

Measured on the local Release build (single-threaded lookup benchmark, one million lookups per pattern):

| Chunks | Sequential ns/lookup | Random ns/lookup | Failed ns/lookup | Index bytes |
| ---: | ---: | ---: | ---: | ---: |
| 1,024 | 5.308 | 8.034 | 3.112 | 28,672 |
| 4,096 | 6.563 | 13.940 | 4.347 | 114,688 |
| 16,384 | 8.796 | 16.997 | 4.446 | 458,752 |
| 65,536 | 15.673 | 48.688 | 4.056 | 1,835,008 |

The coordinate index is an `unordered_map<ChunkCoord, uint32_t>` over contiguous `Chunk` storage. The benchmark validates successful, failed, sequential, and randomized lookups with a checksum.

The population fidelity command uses the same seed for All-Hot reference and Hot/Warm/Cold approximate worlds. A local Release sample:

| Scenario | LOD ms/tick | All-Hot reference ms/tick | Population distribution error | Employment error | Detailed records touched | Aggregate records touched |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 10M / 1,024 / 1,000 ticks | 0.013327 | 0.271542 | 0.000000% | 0.159482% | 19,544,918 | 581,791 |
| 10M / 4,096 / 1,000 ticks | 0.052779 | 0.345836 | 0.000000% | 0.664643% | 31,782,006 | 2,327,095 |
| 10M / 4,096 / 10,000 ticks | 0.051573 | 0.355501 | 0.000000% | 2.015201% | 317,820,012 | 23,250,715 |

Frequency sweep at 10M / 4,096 / 10,000 ticks (primary population error was 0.000000% for every row):

| Warm / Cold period | LOD ms/tick | 1K employment error | 10K employment error | 10K income error |
| --- | ---: | ---: | ---: | ---: |
| 4 / 32 | 0.048411 | 0.664643% | 2.015201% | 5.515000% |
| 8 / 64 | 0.048042 | 0.598457% | 2.029121% | 5.515755% |
| 16 / 128 | 0.048345 | 0.619934% | 2.021271% | 5.516168% |
| 32 / 256 | 0.049749 | 0.502896% | 2.019440% | 5.515910% |

These are measured prototype results, not targets. The previous implementation reached 13.135660% population distribution error in the 10K scenario because it dropped cross-LOD migration. The corrected implementation preserves migration and uses conservation reconciliation; the measured primary population distribution error is now below the `<1%` prototype target. Employment and income remain approximate and are reported separately in the error curve. The fidelity JSON also includes state hashes and `reconstruction_population_preserved`.

Long-run conservation checks on the same 10M / 4,096 configuration remained at `0.000000%` population distribution error: 25,000 ticks averaged 0.052011 ms/tick LOD and 0.346875 ms/tick reference; 50,000 ticks averaged 0.062487 ms/tick LOD and 0.375286 ms/tick reference. Employment and income error continue to grow, so the current `<1%` target is specifically the primary population distribution metric, not every category metric.


## Measurement contract (P1-08, 2026-09-07)

Use the `web-ui-release` build. `--perf-capture=<file>` now writes a key/value
report and `<file>.frames.csv` containing every measured frame duration.

- `fps = frames / wall_seconds`. Wall time is the sum of unclamped steady-clock
  frame intervals. An arithmetic mean of instantaneous FPS is not average FPS.
- `frame_time_p95_ms` / `frame_time_p99_ms`: sort frame durations ascending and
  select rank `ceil(p*N)` (one-based, nearest rank). Fixed renderer captures use
  the same percentile rank convention.
- `fps_1p_low`: `1000 / mean(slowest ceil(0.01*N) frame durations in ms)`.
  This is not the first percentile of instantaneous FPS. Short captures can have
  only one slow-tail sample and are verification, not release performance evidence.
- `simulation_to_wall_ratio`: measured ticks / 20 / measured wall seconds.
  `requested_simulation_seconds` integrates the requested multiplier over the
  measured intervals; `simulation_completion_ratio` compares achieved simulation
  seconds against that request (0 when no progression was requested). Neither
  metric assumes that selecting a multiplier guarantees the requested speed.
- Intervals describe the preceding frame, so measured simulation ticks and speed
  use that same frame. The unmeasurable initial frame is excluded even with zero
  requested warmup. Frame-duration clamping and the simulation catch-up cap are
  deliberately included in the effective-speed loss; the metric does not hide it.
- Actual client width/height, graphics setting, forced-off capture vsync, Web UI
  availability, native UI draw calls, GPU adapter, and build-time commit/dirty
  identity are emitted. `build_dirty=true` includes untracked files. An unavailable
  Git checkout reports `unknown`. The verifier also records executable SHA256.
- Allowed performance scenarios: static, pan, zoomout, dense, metro, terrain-edit,
  city50k, city50k-burst, city200k. Unknown names fail before creating a result.

Run `python3 scripts/verify_performance_capture.py` after building. It launches
an isolated 50K-population fixture, recomputes all timing statistics from the CSV,
checks metadata/simulation ratios and verifies that an unknown scenario fails.
Outputs are in `out/p108_capture/`. The short capture does not certify minimum-PC
performance or normal Web UI performance; those remain P1-09 acceptance work.

## Normal Web UI soak (P1-09)

Run `scripts/run_ui_soak.ps1 -Seconds 3600 -Population 50000 -OutputRoot out/<new-run>`
and repeat sequentially with `-Population 200000`. Output directories must be empty.
Use `-SourceSave <path>` to copy an existing city instead; the source hash is checked
after the run. LOCALAPPDATA, WebView data and autosaves belong to the isolated profile.
The script launches `build/web-ui-release/bin/metroplex.exe` and records its SHA256.

The fixed workload pans/zooms, cycles management/construction controls every ten
seconds, rotates x1/x2/x10/x100 every eighty seconds, and saves after thirty seconds
then every two minutes. Opening a construction tray is not a placement test. A
populated fixture without operating services is not an active railway stress test.
ExecuteScript dispatch and WebView readiness do not prove every button was enabled
or every panel opened; inspect UI evidence as well as native screen telemetry.

`process_tree.csv` samples native and WebView child memory every fifteen seconds.
Working-set sums double-count shared pages; private bytes are better for allocation
trends. Dedicated GPU counters include the child processes; the native DXGI counter
is parent-only. Missing GPU counters remain blank. Native telemetry also records
ticks, population, selected speed, save failures and save duration every five seconds.
Run `python3 scripts/summarize_ui_soak.py out/<new-run>` after completion. It requires
a successful completion manifest, sufficient measured duration and telemetry.

Use `-ConstructionCycle` to add the interactive construction acceptance cycle. It
clicks fixed selectors in the shipped Web UI, then sends ordinary mouse input to the
3D world. The cycle builds a local road, a medium-residential Fill region, a fire
station, a local rail station and a single-track segment. Universal demolition then
removes every constructed object; one zoning cell is removed through the GUI and the
remaining acceptance-owned Fill cells are batch-cleaned so the soak does not spend
minutes issuing one synthetic click per one-metre cell. The harness autosaves the
restored city, reloads that autosave through `SaveManager`, restores it into the live
runtime, and requires the authoritative pre-save and post-load hashes plus all
structural counts to match. `summarize_ui_soak.py` treats any missing construction,
demolition, UI/world input, reload, or hash evidence as a failure.

The x1 clock now consumes unclamped wall time independently of camera smoothing;
the existing 64-step-per-frame catch-up limit still bounds overload. In a 60-second
200K Web UI run on Ryzen 9 3900X / 32 GiB / RTX 3080, x1 completion improved from
0.857 to 0.999977. This fixes lost simulation time, not rendering stalls: synchronous
city mesh updates still produced roughly 0.8-second outliers. Average FPS and p99
alone must not be interpreted as smoothness when those outliers occur in <1% of frames.
The unified checklist in `super_document_astra.md` tracks remaining acceptance work.

### CPU mesh reuse follow-up

The authored mesh update now logs body/facility/landscape/parcel-dressing phase
costs during performance captures. Static landscape uses generator + edited-terrain
content identity, ignoring camera-driven page residency. Ordinary-city vegetation
also depends on roads. Facility meshes are cached per placement. Body geometry
excludes occupancy-driven activity, while parcel dressing caches individual lots
and evicts unvisited entries after each update. Building shape changes still
rebuild the body batch; the final combined GPU upload has not yet been split.

`TerrainHeightfield::state_hash` retains its previous persistence/diagnostic meaning;
`render_content_hash` is the residency-independent identity. Use
`python3 scripts/verify_landscape_cache.py out/<fresh-check>` to exercise twelve
terrain edits, allow the edit dependency batch to finish, and require cache
invalidation. The terrain-edit workload remains continuous unless
`--perf-terrain-edit-limit` is specified.

Short comparisons and intermediate six-minute speed cycling are recorded in
`super_document_astra.md`; neither replaces final long-run/minimum-PC acceptance.
The summary now includes maximum frame time and counts above 100/500 ms per speed.

### Authored buffer delta uploads

The combined authored geometry now uploads only a changed contiguous byte range
per vertex/index/auxiliary buffer. Exact CPU mirrors avoid collision-based change
classification. Pending deltas are preserved in submission order; replacement
buffers receive full contents. Empty geometry and shutdown release the mirrors.
This reduces update traffic, not steady-state triangle/shader work.

`--perf-full-authored-uploads` (soak script: `-FullAuthoredUploads`) retains the full
upload comparison path. The cumulative authored_upload_* byte counters include
initialization and warmup and describe enqueued data, not measured PCIe bandwidth.
`--perf-verify-authored-uploads` performs exact GPU readback after measured frames;
normal gameplay does not do this. UI soak summaries require a successful readback.
A 200K, 60-second same-binary comparison reduced queued building data from
1,006,907,072 to 194,696,673 bytes. See the unified checklist for timing results,
CPU-mirror memory costs and remaining long-run/visibility acceptance work.


Authored visibility (2026-09-07): index triangles are grouped into 128m XZ tiles;
AABBs include all three vertices and height. Camera clip planes reject whole
ranges only; shadow casters use the light XY frustum, not the view-camera footprint.
Visible neighboring index ranges are coalesced. Vertex data is unchanged; index
ordering changes and can increase delta-upload bytes. Tests preserve the triangle
multiset and winding. Four native captures match exactly with culling on/off;
original index order differs by 45 pixels at station and 222 pixels at night.

`run_ui_soak.ps1 -CameraHeight 220` adds an explicit close-camera workload;
`-NoAuthoredCulling` retains all triangles (both modes still partition indices).
For 200K, 1080p Medium Web UI x1, each 60s: full/cull GPU 1.880/1.832ms,
color-pass triangle counter 1,450,850/855,407, FPS 354.78/374.53.
Evidence: `out/p109_spatial_close_off`, `out/p109_spatial_close_on`.
This is a small GPU-time improvement, not a measured 41% GPU-load reduction.
Partitioning on mesh updates adds CPU work; overview results do not improve,
and 100ms+ update frames remain. Cache partition results before claiming an
across-the-board performance improvement. Shadow-only timestamps, fixed-60-FPS
GPU utilization and final long/minimum-PC acceptance remain outstanding.


Spatial partition reuse (2026-09-07): `SpatialMeshCache` caches 8192-triangle
source blocks. Exact index and referenced-vertex byte comparisons reuse unchanged
partitions. The previous vertices borrow the existing upload mirror; cached source
and partitioned indices consume additional memory. Changed blocks are rebuilt and
merged in original order per tile, matching the full partition output exactly.
Clear/shrink releases unused cache blocks. `-FullSpatialRebuilds` forces rebuilding
for same-binary comparisons; cumulative `authored_spatial_ms` includes initialization.

200K overview, 1080p Medium Web x1, 60s each (`out/p109_partition_full`,
`out/p109_partition_cached`): partition CPU 651.97 -> 295.34ms cumulative,
1513 blocks reused and 512 rebuilt versus 2025 rebuilt. Maximum frame
119.96 -> 96.21ms; >100ms frames 2 -> 0; mean FPS 155.38 -> 154.13 (essentially
unchanged). GPU readback matches in both, and transferred bytes remain identical.
This addresses update stalls, not overall GPU time or the index-transfer increase.


GPU phases and shadow kernel (2026-09-07): 14 timestamps/frame now expose
nonoverlapping shadow generation, terrain/roads, buildings, water, post effects,
and native UI phases. Native UI does not include WebView2/DWM GPU work. The soak
summarizer checks finite nonnegative phases and their sum against the frame total.
Fixed unrolled shadow sampling preserves 4/9/25 taps, coordinates and summation
order. Medium 1080p residential/station/edge/night native backbuffers match the
previous shader byte-for-byte (`out/p109_shadow_after/comparison.json`).
Web-ui-release full tests: 40/40 (`out_p109_shadow_unrolled_tests.log`).

200K close, Medium Web x1, uncapped 30s: GPU 1.814 -> 1.678ms, FPS 349.87 -> 374.39.
Shadow generation stayed 0.421/0.420ms; receiver shading terrain/roads decreased
0.670 -> 0.602ms and buildings 0.478 -> 0.421ms. Short, single-pair results.
`-Cap60` uses a high-resolution waitable timer only in the perf harness (ordinary
sleep produced ~34 FPS and was rejected as a 60-FPS comparison). With this cap,
60s each produced 57.89/57.81 FPS and GPU 3.683/3.673ms, effectively unchanged.
Do not compare capped vs uncapped GPU timings without accounting for clock changes,
or interpret the uncapped delta as an equivalent board power/utilization saving.
The process-tree GPU 3D counter sum is sampled sparsely and is not board power.
Completed captures now record CSO hashes as well as the executable hash.


Shadow reuse and ground shader work removal (2026-09-07): shadow maps are reused
only with an exactly equal dependency vector (light matrix bits, double-precision
selection extent/center, draw flags, buffer revisions/bounds/counts and instance
prototype draw ranges). Buffer creation and CPU/DEFAULT writes get unique revision
IDs, including pooled buffers. No angular quantization, age tolerance or hashes.
Shadow-resource creation, disable and shutdown invalidate the cache. Static-scene
30s pair: GPU 1.701 -> 1.464ms, FPS 485.21 -> 551.37, shadow rendered 7/reused 16655
with cache. Evidence `out/p109_shadow_reuse_off`, `out/p109_shadow_reuse_on`.
In a fixed-camera but running-time 30s workload, reuse was zero: sunlight changes
its matrix every frame. This optimization primarily helps paused/static scenes;
no moving-light reuse benefit has been demonstrated.

Ground texture branches skip strictly zero material/projection weights; gradients
of the original UVs are computed before branches and passed via SampleGrad. Road
asphalt noise is skipped only at zero detail fade. No texture resolution, LOD,
view distance or material contribution threshold changed. Medium residential,
station, edge and night images are byte-identical to the previous implementation
(`out/p109_ground_after/comparison.json`), and cached/forced shadow rendering
matches in the same capture workflow. 200K moving-camera x1 30s: terrain/road GPU
0.602 -> 0.518ms, whole GPU 1.678 -> 1.593ms. This is a single short comparison,
not a guaranteed utilization/power saving. `out_p109_both_final_tests.log`: 40/40;
`out_p109_both_edit.log`: 12 edits, 3 landscape rebuilds and GPU readback pass.


## 2026-09-07 Stable authored index strips

Authored spatial tiles retain logical draw order while groups (one X tile column, 16 Z tiles) retain physical offsets with spare capacity. Noncontiguous ranges must never be merged into one draw; this applies with culling disabled too. Fragmented CPU layout is periodically compacted; the DEFAULT buffer retains its high-water capacity for reuse. UploadDeltaTracker compares 4KiB blocks and merges changed spans separated by at most 16KiB. Adjacent copies to the same destination share resource transitions without changing copy order. Shadow reuse includes range offsets/counts/bounds.

Final paired 60s 200k runs: `out/p109_stable_batch_off` vs `out/p109_stable_batch_on`, 327,827,525 -> 227,642,373 queued bytes (-30.6%), FPS 152.91 -> 151.58, GPU 1.822 -> 1.856ms, p99 24.58 -> 22.89ms. This is a transfer reduction, not a demonstrated throughput gain; additional draws/storage are a tradeoff. Counts include startup/warmup. GPU readback passed. Four native 1080p Medium captures match before/after exactly; 40 tests pass; terrain edit regression passed. Extended run outcomes are maintained in the root `super_document_astra.md` checklist.


Final 600s runs: `out/p109_final_abiko_600` and `out/p109_final_200k_600` both completed, five autosaves each, zero save failures, exact GPU readback, newest autosave loaded by a separate shipping probe. Source Abiko remained unchanged. Abiko max 347.55ms; 200k max 564.60ms (one >500ms). Repeated stalls align with the zoning control at 60+80n seconds and, separately, synchronous autosave at 270/390/510 seconds. These paths need separate CPU timing; prior-frame renderer/simulation counters do not cover all work at the loop's start. P1-09 tail-latency acceptance remains open. The ten-minute tests are not substitutes for the final hour/minimum-PC/actual GUI placement-and-demolition/operating-rail acceptance. Detailed per-speed and memory figures are in `super_document_astra.md`.


## 2026-09-07 Zoning transition CPU work

Measured sources: Abiko overlay build 302.71ms (112 available cells plus 26,181 existing designations); 200k grid 293.50ms, exclusion 31.81ms, total overlay 360.59ms. Added bounded 32m road broad-phase buckets, the existing curb tolerance in corridor AABBs, prepared SAT corners/own-axis projections, facility AABB rejection, batch-local procedural terrain memoization (bypassed for Flat), and four-way mesh generation with ordered merge. No cell resolution/selection rule/height approximation was introduced.

`out_p109_zone_tests_v6.log`: 40 tests pass. `out/p109_zone_verify_abiko` and `out/p109_zone_verify_200k`: all-road reference cells and serial/parallel mesh bytes match, GPU readbacks pass. Verification overhead is excluded from performance figures. Abiko transition windows fell from 303–348ms to 38–79ms in the 330s run immediately before the final AABB-tolerance adjustment (same terrain/mesh code); final AABB changes were then verified against reference cells. Final 200k 330s run `out/p109_zone_release_200k` has 136–146ms x1/x2/x10 transition windows and 274ms x100 (previously 389–565ms), three successful autosaves, exact GPU readback. Final first overlay build 125.39ms. No >500ms frames, but >100ms tails remain in 200k and during synchronous saves; P1-09 tail-latency acceptance is not complete. Detailed evidence and follow-up priorities live in `super_document_astra.md`.


## 2026-09-07 Async zoning, off-frame autosave, fixed-x100 and memory trend

Roadside zoning regions now build from an immutable road snapshot on a background
future. Only complete regions become authoritative. Placement and erasure are
blocked while the requested region is pending, so an older visible region cannot
produce a command at the new camera location. Quantized overscan regions avoid
small-pan rebuilds and retain at most eight recent regions. Road topology/profile
changes invalidate the set. This is region reuse, not per-road dirty-region repair.

`out/p109_async_exact_200k` confirms all 98,304 cells against the previous all-road
reference and confirms parallel overlay bytes against the serial builder. The
330-second release run `out/p109_async_release_200k` reduced the first four 200k
transition windows from 136.52/141.11/145.89/274.17ms to
34.82/44.52/46.25/102.75ms. There were two frames above 100ms and none above
500ms. Verification's synchronous reference calculation is excluded from these
performance figures.

Autosave captures state on the foreground and performs rotation, serialization,
write and read-back validation on a separate future. Manual save/load and shutdown
wait for an in-flight autosave, and the foreground catalogue cache is invalidated
after completion. The 330-second run completed 3/3 saves; capture max was 0.683ms
and background write/validation max was 121.19ms. A separate shipping probe loaded
the latest save.

`-FixedSpeed 100` supplies `--perf-fixed-speed=100`. In the 600-second 200k run
`out/p109_x100_memory_200k`, x100 averaged 14.44 FPS, p99 85.96ms and max
140.79ms; 37 frames exceeded 100ms and none exceeded 500ms. It advanced 561,492
ticks over 599.46 measured seconds, an effective 46.83x. The current 64-step frame
limit plus roughly 52ms simulation work per frame prevents nominal x100. Raising
the cap alone would increase frame time; cadence/coarse-update or parallel work is
required before x100 can be accepted as a literal speed claim.

The same run completed 5/5 autosaves, exact GPU readback and separate save reload.
Parent-process tail slopes were -1.60 MiB/min private, -1.58 MiB/min working set and
0 MiB/min local VRAM. The process tree, including WebView children, retained a
+4.75 MiB/min private and +1.58 MiB/min dedicated-GPU tail. This is a bounded
ten-minute observation: it shows a parent/VRAM plateau candidate, not proof that
the application is leak-free. Keep P1-09 open for at least one fixed one-hour run,
minimum-target-PC testing, actual GUI construction/demolition and operating-rail
coverage. Detailed completion criteria remain in `super_document_astra.md`.

## 2026-09-08 Normal 60 FPS pacing correction

The normal Windows frame limiter used `std::this_thread::sleep_until`, while the
60 FPS acceptance path used a high-resolution waitable timer. Near a 16.67 ms
deadline, a short requested sleep could occupy another scheduler quantum after
Present and produce a stable player-visible 32 FPS even though the renderer had
ample headroom. Normal play now uses the same high-resolution deadline wait and
falls back to `sleep_until` only when that Windows timer is unavailable. An Abiko
1920x1080 Medium UI capture with VSync disabled and the ordinary 60 FPS setting
reported 56 FPS while startup smoothing was still converging, versus the reported
32 FPS before this correction. The existing capped 30-second Abiko acceptance
remains the sustained 59 FPS reference.

## 2026-09-08 Camera, road preview, and x100 follow-up

The player's Abiko save exposed three independent costs. First, the 2048-square
shadow map used the exact camera centre, zoom and continuously changing sun
direction as its cache key, so ordinary pan and wheel motion redrew it every
frame. The shadow projection now uses a conservative 12.5% span ladder, a
span-relative centre grid, a 0.5 m target-height grid and six-minute solar
buckets. Direct-light colour and intensity remain continuous. In the 30-second
1920x1080 Medium x1 capture, the shadow pass was reused for 1,872 frames and
rendered for 16; the uncapped run averaged 804.58 FPS with p95 1.915 ms and p99
5.917 ms. A far-camera pan/zoom capture with the normal 60 FPS cap averaged
58.62 FPS with p95 17.191 ms and p99 17.267 ms.

Second, every road cursor update copied the complete `RoadNetworkSource` before
transactional preview. Mutable previews now run against the authoritative source
and roll the existing edit transaction back. Regression coverage requires an
identical state hash and topology version after preview and zero copied source
bytes. The const overload remains available for callers that intentionally pass
an immutable or temporary source.

Third, x100 projected and rebuilt parcel visuals on every fixed simulation step
inside one rendered frame and repeatedly recalculated utility service maps from
intermediate states. Parcel projection now occurs once after the frame's catch-up
steps, while water, sewage and electricity aggregates coalesce to one simulated
second; construction still requests an immediate service refresh. On the exact
Abiko save, the 30-second fixed-x100 capture averaged 53.28 FPS, p95 23.246 ms,
p99 27.626 ms and advanced 2,994.25 simulated seconds: 99.77% of the requested
speed. Its 1% low was 28.70 FPS, so rare slow frames remain and this result is not
a locked-60 claim. The previous same-save run before parcel deferral and service
coalescing averaged 18.18 FPS and advanced at 58.19x.

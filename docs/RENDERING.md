# Rendering

Metroplex currently uses DirectX 12. `engine/graphics/rhi` defines the backend-neutral resource vocabulary, while `engine/graphics/dx12` owns the device, swap chain, command submission, synchronization, shaders, and road-page GPU resources. Debug builds enable the D3D12 debug layer when available; GPU-based validation remains optional through `METROPLEX_ENABLE_GPU_VALIDATION`.

## Road ownership

`RoadNetworkSource` is authoritative for editable geometry and stable `RoadSegmentId` values. It contains no renderer handles. The routing CSR, congestion statistics, selection state, CPU render pages, and DX12 buffers all refer back to source segment IDs, so render allocation changes do not change simulation identity.

Each straight, polyline, or deterministically tessellated cubic centerline becomes an indexed ribbon. Visual width follows `RoadProfile`, independently of routing capacity. At-grade and grade-separated roads keep the editing kernel's connectivity semantics; grade-separated ribbons receive a small debug elevation.

## Persistent road pages

The old `RoadRenderCache` remains only as a benchmark reference. It rebuilt dirty segment meshes and then concatenated every segment into one global mesh. A small edit therefore copied and uploaded the whole network; camera movement also transformed and re-uploaded every vertex.

Runtime rendering now uses `RoadRenderPageCache`:

- A segment is assigned to a stable spatial page from its midpoint, while page bounds include the complete generated ribbon.
- Each page owns its combined CPU mesh, segment vertex ranges, bounds, capacity accounting, and independent geometry and traffic revisions.
- DX12 keeps one persistent vertex/index-buffer pair per page. Buffer capacity has 25% slack and is rounded to 4 KiB; reallocation occurs only when capacity is exceeded.
- Only pages whose revision changed are uploaded. Empty pages remove their GPU allocation.
- Camera center and scale are root constants. Vertices remain in world space, so pan and zoom do not rebuild or upload road geometry.
- CPU frustum tests skip pages outside the orthographic camera. Visible pages produce one indexed draw each.
- Placement preview uses a separate double-buffered upload path and never enters `RoadNetworkSource`, rebuilds CSR, or waits for all road-page resources.

Created, modified, and removed IDs dirty only their segment entries and the old/new containing pages. A geometry edit can therefore rebuild one or a few pages instead of concatenating all 100K segments. Selection recolors only the selected segment's range and increments that page's traffic revision.

Traffic statistics follow `RoadSegmentId -> page vertex range`. They update colors without tessellating geometry or rebuilding indices. Color is currently interleaved in `RoadRenderVertex`, so a changed traffic value uploads the complete vertex portion of each affected page. A future split scalar/color stream would reduce this bandwidth.

## Timing and resource metrics

The DX12 renderer uses a timestamp query heap and queue timestamp frequency. Reported GPU frame time covers the recorded render command list (clear, barriers, and road draws) and excludes `Present`. CPU submission time currently includes command recording, queue submission, and `Present`. Draw count, visible pages, last-upload bytes, and used/allocated page-buffer bytes are reported separately.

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
```

## Known prototype limitations

Page construction uses CPU hash maps and full per-page concatenation, so initial page construction is slower than the old single global build. Traffic colors share the geometry vertex stream. Junction overlap and bounded bevel-like joins remain accepted prototype behavior. Page sizing is fixed rather than adaptive, and selection diagnostics are logged rather than rendered as detailed UI.

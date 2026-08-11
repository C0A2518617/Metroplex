# Rendering

The first renderer is DirectX 12 only. `engine/graphics/rhi` defines the backend-neutral resource vocabulary: `RenderDevice`, `Buffer`, `Texture`, `CommandList`, `Pipeline`, and `Swapchain`. `engine/graphics/dx12` owns device creation, command queue/list, allocators, render targets, fence synchronization, resize, clear, Present, and the indexed road pipeline. Vertex and 32-bit index buffers are created through the RHI `BufferDesc` API and backed by DX12 upload resources.

Debug builds enable the DirectX 12 debug layer when the SDK provides it. GPU-based validation is optional and can be enabled with `-DMETROPLEX_ENABLE_GPU_VALIDATION=ON`. The current pipeline is intentionally small: a root signature with no parameters, a position/color vertex layout, and HLSL vertex/pixel shaders. HLSL compilation is reproducible through the CMake shader target, and compiled shader bytecode is copied beside the executable.

## Road rendering prototype

`RoadRenderCache` consumes `RoadNetworkSource`; it never derives geometry from the routing CSR. Source records contain no GPU handles. Stable `RoadSegmentId` values join source geometry, aggregate traffic statistics, selection, and render-cache entries.

Each source centerline (straight, polyline, or deterministically tessellated cubic Bezier) becomes a finite two-sided ribbon. Visual width is selected by `RoadProfile` and is deliberately independent from routing capacity. At-grade and grade-separated roads retain the editing kernel's connectivity semantics; grade-separated ribbons receive a small debug elevation. Junction overlap and bounded bevel-like joins are accepted prototype behavior.

Created, modified, and removed segment IDs dirty only their CPU cache entries. Cache rebuilds concatenate those entries into one indexed batch, so the normal road pass is one draw rather than one draw per segment. Reported metrics are segment, vertex, and index counts, CPU mesh-build time, dirty count, upload bytes, and draw calls. Buffer bytes are available as the current VRAM/upload-resource proxy; GPU time is not reported because it is not measured yet.

The current orthographic camera performs CPU world-to-clip conversion and exact inverse flat-ground screen picking. This keeps the RHI extension small at the cost of re-uploading the combined mesh after camera movement. Preview geometry uses the same ribbon builder but stays outside `RoadNetworkSource` until commit.

Benchmark examples:

```text
metroplex_benchmark road_mesh 1000 --pattern straight --operations 1 --json
metroplex_benchmark road_mesh 10000 --pattern curve-heavy --operations 10 --json
metroplex_benchmark road_mesh 100000 --pattern straight --operations 100 --json
```

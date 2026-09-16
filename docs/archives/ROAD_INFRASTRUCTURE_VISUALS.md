# Road / Infrastructure Visuals

## Scope and ownership

The transport, civic, water, sewage, power, and freight systems remain the authoritative simulation state. Rendering consumes read-only snapshots and never stores render buffers in the persistent simulation state. A save therefore contains the road source and utility/facility state; road pages, local vertex coordinates, LOD selection, and GPU uploads are rebuilt after load.

The current bridge between the two layers is `graphics::RoadVisualSnapshot` in `engine/graphics/road_visuals.h` and `engine/graphics/road_visuals.cpp`. `RoadVisualSnapshot::source_hash` identifies the source state, while `visual_generation` combines topology, capacity/cost, and the visual registry hash. This makes edits, definition changes, and save/load rebuilds observable without coupling the renderer to the simulation containers.

## Road visual graph

`RoadVisualRegistry` is the data-driven definition table. The default table contains these visual classes:

| Simulation profile | Visual name | Width | Surface | Median |
| --- | --- | ---: | --- | --- |
| `Local` | LocalStreet | 0.80 | Asphalt | No |
| `Collector` | Collector | 1.05 | Asphalt | No |
| `Arterial` | Arterial | 1.35 | Concrete | Yes |
| `HighCapacity` / `Highway` | Highway | 2.00 | Asphalt | Yes |

Each segment in the snapshot carries its source id, profile, surface, page, width, local centerline points, geometry kind, LOD, and generation. Nodes carry degree and junction kind (`T`, `Cross`, or `MultiEdge`). Centerlines are copied from the road geometry layer, so straight roads, curves, intersections, and dead ends have explicit visual classifications. Invalid or unknown source records are skipped by the snapshot builder and do not produce unsafe geometry.

## Chunk-local generation and incremental updates

The snapshot uses a fixed-size page coordinate derived from the segment midpoint and stores points relative to that page origin. This keeps large-world coordinates out of the vertex payload and gives the renderer stable page-local bounds. The existing `RoadRenderPageCache` remains responsible for page batching, dirty-page rebuilds, traffic buffer uploads, and page visibility/culling. Road edits mark the affected render geometry dirty; the application rebuilds the visual snapshot alongside the existing road mesh cache.

The render page cache already supports structural surface/bridge/tunnel geometry, traffic class overlays, and a bounded dirty upload. Road visual metadata is intentionally separate from the simulation's routing graph and from the GPU ABI. This avoids writing simulation state during a render pass and permits a future worker-thread snapshot build from a stable source copy.

## LOD, culling, and readability

The visual graph assigns `Near`, `Medium`, `Far`, or `VeryFar` using deterministic distance thresholds of 64, 256, and 1024 world units. The LOD mask, page coordinate, and local bounds are available for the draw planner. The current page mesh uses one shared strip geometry path; LOD-specific simplification/material specialization is a follow-up consumer of the snapshot metadata. Existing page culling prevents off-camera pages from entering the draw list. Highways remain visually readable through their larger width, median flag, surface class, and traffic overlay rather than disappearing into local-street geometry.

Marking, curb, and lane widths are part of the registry even when a material pass elects to omit them at a far LOD. Page-local coordinates and the existing structural render path provide the basis for z-fighting-safe offsets, bridge decks, tunnel portals, and explicit bounds. The snapshot does not infer terrain heights; construction/elevation systems remain authoritative for that data.

## Overlays and civic infrastructure

Traffic and freight remain simulation outputs. The existing renderer maps traffic state to compact congestion classes, while `GoodsGateway` records can be converted to an `ExternalGateway` visual asset. Civic facilities map by service type to fire, police, healthcare, and education archetypes; major facilities receive a larger scale and disabled facilities remain addressable with `enabled=false` for state-aware materials.

`InfrastructureVisualSnapshot` also maps water utility nodes, power generators, and facilities into stable logical assets. The enum reserves explicit water pipe, sewage pipe, and power line types so network line overlays can be added without changing the simulation ABI. At present, node/generator/facility markers are emitted; continuous pipe/line polylines remain owned by the utility overlay path and are not fabricated from point-only records.

## Determinism, persistence, and failure handling

Snapshot nodes, segments, and infrastructure assets are sorted by stable ids. Hashes include source identity, visual generation, profile/geometry/LOD/page data, and local point bits. The tests verify that snapshot generation leaves the source hash unchanged and that a persistent road source restored into a new instance produces the same visual snapshot hash. The render layer is therefore reconstructible after load and does not need a serialized GPU resource.

Registry validation rejects empty names, non-finite or non-positive widths, negative marking/curb widths, and empty LOD masks. A missing source endpoint or definition is ignored by the builder as a safe fallback. Stress inputs are bounded by vector capacity and existing source validation; malformed source data cannot be dereferenced by the snapshot builder.

The road visual data is CPU-side metadata only and does not alter the DX12 vertex/input layout. Existing Debug/Release shader and DX12 ABI smoke tests continue to validate the GPU contract.

## Building integration and benchmarks

Road positions use the same world coordinate scale as building and chunk systems. Civic chunks are preserved in infrastructure assets, while road pages use explicit page coordinates; conversion to a renderer world transform belongs at the draw boundary.

The benchmark workload is `metroplex_benchmark road_mesh`. The baseline captures global and paged build time, dirty rebuild/upload cost, page count, allocated/wasted bytes, traffic overlay scaling, and curve tessellation cost. Results and exact commands are recorded in `benchmarks/ROAD_VISUAL_BASELINE.md`.

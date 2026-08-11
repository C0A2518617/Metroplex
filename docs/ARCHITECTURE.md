# Architecture

Metroplex is split into platform-neutral engine code, a thin RHI, and backend/platform implementations.

```text
Game / simulation / tools
            |
            v
     Platform-neutral engine
            |
            v
           RHI
            |
            v
     DirectX 12 backend
```

`engine/platform/windows` owns Win32 types. `engine/graphics/dx12` owns DirectX 12 types. World, economy, transport, and simulation code must not include Windows or DX12 headers. A future backend can implement the RHI without changing those systems.

The aggregate simulation pipeline is intentionally one-way: population chunk
aggregates provide residents, the economy provides jobs and current trade, and
the transport demand layer emits sparse passenger/freight OD flows, and the
network-assignment layer converts those flows into aggregate link flows.
Transport is not a second population or trade ledger; vehicles and congestion
are future consumers of that flow state. See
[docs/TRANSPORT.md](TRANSPORT.md).

The initial architecture favors contiguous data, batches, chunk boundaries, simulation LOD, and measurement. New abstractions should earn their place through a concrete use case.

Terrain follows the same ownership rule. `TerrainHeightfield` owns sparse height pages and deterministic queries, `TerrainRenderPageCache` derives disposable CPU meshes, and DX12 owns only resident GPU buffers. Terrain page coordinates are not simulation chunk coordinates. Road source topology remains horizontal and stable-ID based; road elevation profiles are derived consumers of terrain rather than terrain or rendering becoming transport authority.

Local terrain edits use a sample-level undo journal. Edited pages remain authoritative in a nonresident backing map when streaming moves away; procedural generation is only initialization. Page versions drive disposable terrain-mesh refresh, and `RoadTerrainDependencyIndex` maps changed terrain pages back to stable road segment IDs. Terrain deformation can update those segments' 3D length and free-flow cost in the existing CSR without changing adjacency or its topology revision.

Persistence follows the same ownership rule. `engine/persistence/world_save.*`
serializes explicit persistent-state snapshots from world, economy, zoning,
land use, migration, terrain, roads, and utilities. Fresh module instances
restore those snapshots, then rebuild indexes, zoning permissions, road CSR,
and visual projections. Diagnostic timings and renderer caches remain outside
the authoritative boundary.

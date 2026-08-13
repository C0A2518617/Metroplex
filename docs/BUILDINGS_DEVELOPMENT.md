# Buildings and Parcel Development

`ParcelBuildingSystem` is the authoritative parcel and per-building layer. It complements the older chunk-use `BuildingDevelopmentSystem`: the older system remains a coarse market bridge, while parcel records own road frontage, geometry, stable identity and a generation; building records own asset identity, use shares, density, floors, capacity, occupancy, condition, lifecycle and deterministic variation.

## Data and update flow

Parcel formation is dirty-chunk based. `ParcelFormationInput` provides municipality, road access and road ID, terrain suitability, water exclusion, preferred use and usable frontage. Formation rejects inaccessible, steep, submerged and undersized sites. Parcel IDs are stable until that vacant parcel is re-formed; generation-qualified references prevent stale building references from becoming valid again.

Development pressure is bounded to `[0,1]` and combines demand, vacancy, available floor space, land value, road/rail accessibility, utilities and capacity, civic quality, freight access, construction materials, tax burden and municipality condition. Evaluation cadence, parcel/building budgets and starts-per-update cap bound work. The deterministic cursor and tie order are persisted.

The lifecycle is `Vacant → Planned → UnderConstruction → Active → Declining → Abandoned → RedevelopmentCandidate → Demolished`. Construction duration varies by low/medium/high density and completion is held if material availability is critically low. Occupancy approaches demand through smoothing. Sustained low occupancy or viability decays condition; renewed demand and services can recover stock. Mixed-use buildings retain independent residential and commercial shares/capacity/occupancy.

Chunk aggregates expose floor area, capacity, occupancy, vacancy and tax base. Municipality aggregates expose floor area, vacancy, building count and construction activity for finance, utilities, transport and regional systems.

## Simulation-to-render bridge

`project_parcel_buildings` maps every non-demolished authoritative `BuildingEntity` to a `BuildingInstance` with the same stable ID, asset ID, lifecycle flags, condition, age, deterministic material/roof/window/attachment variants and use capacities. The app passes these pages into the DX12 renderer. The visual cache is never saved and can be reconstructed from authoritative state.

Debug/development visibility is available through existing `Insert` and `Scroll Lock` development overlays. Runtime frame diagnostics report visible/culled buildings, LOD counts, attachment count, instance bytes, resident textures and texture bytes. `ParcelBuildingMetrics` reports starts, completions, rejections, use/density/lifecycle counts, occupancy, memory and the deterministic hash.

## Persistence and validation

`.mplxbuild` is a companion save section with magic, version, endian marker, bounded record counts, payload size and checksum. It stores parcels, buildings, generations, dirty state, aggregates, cursors and cadence. Runtime lookup indices and visual/GPU caches rebuild after load. Tests cover malformed state, corrupted bytes and `1000 ticks → save/load → 1000 ticks == 2000 continuous ticks`.

The benchmark executable is:

```text
metroplex_building_benchmark <buildings> <ticks>
```

It reports building/parcel counts, simulation and batch time, state memory, bytes/building, visible instances, draw batches, LOD distribution, texture memory and state hash. The Release long smoke runs 1,000 buildings for 10,000 ticks.

# Buildings and Parcel Development

`ParcelBuildingSystem` is the authoritative parcel and per-building layer. It complements the older chunk-use `BuildingDevelopmentSystem`: the older system remains a coarse market bridge, while parcel records own road frontage, geometry, stable identity and a generation; building records own asset identity, use shares, density, floors, capacity, occupancy, condition, lifecycle and deterministic variation.

## Data and update flow

Parcel formation is dirty-chunk based. `ParcelFormationInput` provides municipality, road access and road ID, terrain suitability, water exclusion, preferred use and usable frontage. Formation rejects inaccessible, steep, submerged and undersized sites. Parcel IDs are stable until that vacant parcel is re-formed; generation-qualified references prevent stale building references from becoming valid again.

Development pressure is bounded to `[0,1]` and combines demand, vacancy, available floor space, land value, road/rail accessibility, utilities and capacity, civic quality, freight access, construction materials, tax burden and municipality condition. Evaluation cadence, parcel/building budgets and starts-per-update cap bound work. The deterministic cursor and tie order are persisted.

The playable empty-city path has an explicit one-building bootstrap. When both population and the building count are zero and a residential or mixed parcel exists, exactly one project may bypass ordinary demand pressure and minimum land value. Road access, parcel size, zoning and core power/water/sewage service are still enforced. As soon as that project starts, subsequent parcels return to the normal market rules. The Web UI receives cumulative rejection counters and derives a recent leading reason for the zoning panel, alongside zone-cell, frontage-cell, parcel, construction and completion counts.

The lifecycle is `Vacant → Planned → UnderConstruction → Active → Declining → Abandoned → RedevelopmentCandidate → Demolished`. Construction duration varies by low/medium/high density and completion is held if material availability is critically low. Occupancy approaches demand through smoothing. Sustained low occupancy or viability decays condition; renewed demand and services can recover stock. Mixed-use buildings retain independent residential and commercial shares/capacity/occupancy.

## Authored growable buildings

The first Asset Builder integration keeps the existing parcel fixed while a building develops or levels up. `GrowableBuildingCatalog` filters immutable `(UUID, revision)` assets by land use, density, building level, complete lot footprint, road frontage, theme and a bounded scale range, then makes a deterministic choice from the building variation seed. User-published growable revisions are appended to 30 built-in low-poly revisions. A level-up preserves building identity and replaces the bound revision on the same parcel; it does not stretch windowed geometry arbitrarily or merge source meshes. Simulation remains authoritative for capacity, occupancy, viability and tax values. If no authored revision fits, the procedural catalog remains the fallback so development cannot stall because content is incomplete.

Authored geometry is compiled through the same Asset Preview mesh path used by Asset Builder and placed at the parcel transform. `UnderConstruction` renders a concrete/rising-structure proxy whose height follows construction progress. The procedural projection skips entities with authored bindings so they are not double-rendered. `.mplxbuild` v2 persists a sorted binding table containing building ID, exact Asset revision and selected uniform scale; v1 files load with an empty table and continue through procedural fallback.

SC4-style parcel assembly is a later development milestone. It will represent adjacent parcels as a `DevelopmentSite`, demolish their existing buildings and select one larger authored asset for the combined footprint. The selection boundary therefore consumes site geometry rather than owning parcel aggregation. Acquisition, displacement, parcel generation changes, save migration and irregular-lot handling are intentionally outside the first authored-growable vertical slice.

Chunk aggregates expose floor area, capacity, occupancy, vacancy and tax base. Municipality aggregates expose floor area, vacancy, building count and construction activity for finance, utilities, transport and regional systems.

Completed commercial, industrial and office capacity is also exported per chunk as physical job slots. `UnderConstruction`, `Abandoned` and `Demolished` buildings contribute no slots. The app feeds this derived snapshot into `AggregateEconomy` before its tick; the economy fills those slots from the citywide labor pool, so homes and workplaces may occupy different chunks. Sector employment, firm vacancies and the bounded employment history therefore reflect completed growable buildings rather than a population-only estimate.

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

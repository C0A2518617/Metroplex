# Land use and housing capacity prototype

The aggregate housing state now feeds a separate residential visual projection. See [BUILDINGS.md](BUILDINGS.md). The projection is renderer-owned and does not become a simulation authority.

This phase adds a chunk-level residential aggregate. It is deliberately not a building renderer: the state is the input contract for a later `capacity -> developed fraction -> density -> residential asset` projection.

## Authority and state

`ChunkWorld` remains authoritative for population and household counts. `ResidentialHousingSystem` only reads those aggregates and owns housing state per chunk:

- `residential_capacity`: residential units that exist;
- `occupied_units`: the current `PopulationAggregate::households` value;
- `vacant_units`: `max(capacity - occupied, 0)`;
- `residential_demand`: occupied units plus desired inbound population converted by `residents_per_unit`;
- `development_pressure`: a bounded, smoothed shortage signal;
- `developed_fraction`: capacity divided by finite theoretical developable capacity;
- `density_class`: low, medium, or high.

No apartment or parcel objects are created. Capacity survives population decline; only occupancy falls and vacancy rises. Population is conserved by the existing migration application.

## Migration order

At a migration update the order is:

1. economy and infrastructure feedback update attractiveness;
2. migration generates desired flows;
3. housing supplies `vacant_units * residents_per_unit` as the destination receiving limit;
4. `ChunkWorld` applies realized flows;
5. housing synchronizes occupancy and carries destination-level blocked-inflow signals into the next development update.

`MigrationTickMetrics::housing_blocked_population` reports the desired population rejected by housing. When no housing span is supplied, the previous abstract receiving-capacity behavior remains available for compatibility.

## Development model

The prototype uses a deterministic chunk-area proxy, density multiplier, and suitability score. Suitability can consume terrain, road-access, and utility-service inputs; no parcel geometry, per-lot routing, or new major terrain system is introduced here. Maximum capacity is finite and includes a household-based cap so an empty chunk does not create an unbounded reserve.

Pressure is bounded to `[0, 1]` and combines occupancy, demand gap, blocked inflow, and attractiveness. On the configured cadence, capacity grows by a rate and per-update cap. There is no instantaneous demolition. This produces the intended shortage loop:

`attractiveness -> desired inflow -> blocked inflow -> pressure -> gradual capacity -> more realized inflow`.

The people-per-unit conversion is an explicit aggregate approximation (`3.0` by default); it is not a second household authority.

## Diagnostics and benchmarks

`ResidentialHousingSystem::debug_color()` provides a renderer-neutral chunk color using pressure/occupancy, vacancy, and developed fraction. Cross-LOD clients can retain the same aggregate because the state is one compact record per chunk.

Run the closed aggregate housing benchmark with:

```text
metroplex_benchmark housing 10000000 --chunks 4096 --ticks 10000 --json
```

The output includes population conservation, capacity/occupancy/vacancy/growth, migration desired/realized/blocked totals, timings, stability, and a deterministic state hash. The benchmark is a prototype loop over economy, housing, and migration; utility feedback remains available through the existing infrastructure-feedback benchmark and is the next integration target for a full utility-to-housing scenario matrix.

## Next phase

The next natural layer is not per-apartment simulation. It is a visible residential asset projection that samples this aggregate state, chooses a density/asset tier, and places renderer-owned building instances with stable chunk-local identities. That projection must not write back to population or housing capacity.

## Generalized land-use prototype

`GeneralizedLandUseSystem` adds four non-exclusive fractional shares per chunk:
Residential, Commercial, Industrial, and Civic. Their sum is bounded by
`max_developable_fraction`; the remainder is undeveloped/open land. Mixed-use
means meaningful Residential and Commercial shares at the same time, not a
fifth authoritative zone enum.

Residential capacity remains housing units owned by `ResidentialHousingSystem`.
Commercial capacity is prototype service job-space, Industrial capacity is
prototype manufacturing employment/production-space, and Civic is reserved
area/capacity only. Services demand drives Commercial pressure and Manufacturing
demand/production/inventory drives Industrial pressure. Pressure is bounded and
smoothed; development and conversion are gradual. Shares are normalized so
uses compete for finite developable land. Food remains an economy sector and is
not automatically rendered as urban Industrial land.

The benchmark is:

```powershell
metroplex_benchmark land_use 10000000 --chunks 4096 --ticks 10000 --json
metroplex_benchmark land_use 10000000 --chunks 4096 --ticks 10000 --demand-shock --json
```

## Player zoning intent

`ZoningSystem` is a player/debug planning layer. It stores stable rectangle
designations for Residential, Commercial, Industrial, Mixed, Civic, and
NoDevelopment. It does not replace built land-use composition and does not
manufacture demand.

The default state is unrestricted. Rectangle coverage is evaluated by exact
area breakpoints, so a designation may cover only part of a chunk. Overlaps
use higher priority first; equal priorities use the larger stable designation
ID. The resulting policy exposes allowed area fractions and preferred shares
separately. A permitted use with no economic signal therefore remains unused,
while pressure for a disallowed use is reported as blocked development
pressure.

The policy constrains new development and conversion remains gradual. Existing
built shares are not deleted immediately. `unused_zoned_fraction` and
`zoning_saturation` make over-zoning visible to tools and benchmarks. A
NoDevelopment area stops new housing capacity without deleting occupied or
existing units.

The normal building projection continues to show actual built land use; the
interactive app's Tab overlay shows zoning intent separately.

Land value is a separate market layer described in
[LAND_VALUE.md](LAND_VALUE.md). Its R/C/I/Mixed values modify development
pressure and bounded density capacity gradually, after economic and housing
signals are computed and before land-use conversion. It does not replace
zoning or manufacture demand.

```powershell
metroplex_benchmark zoning 10000000 --chunks 4096 --ticks 10000 --designations 6 --json
metroplex_benchmark zoning 10000000 --chunks 4096 --ticks 10000 --designations 1024 --demand-shock --json
```

## Major land-use categories

The authoritative economic zoning categories are Residential, Commercial,
Industrial, and Office. Mixed is a special multi-use designation and Civic is a
reservation overlay; neither is an economic firm sector. Office zoning maps to
an independent land-use component, property market, building-growth candidate,
capacity, occupancy, and Office demand signal. Clear/NoDevelopment removes
permission without deleting existing occupied floor space.
# Persistence boundary

Zoning rectangles, next designation ID, housing state, suitability inputs,
land-use composition, pressure, and smoothing state are authoritative. Per-
chunk permissions, dirty flags, and zoning links are rebuilt on load.

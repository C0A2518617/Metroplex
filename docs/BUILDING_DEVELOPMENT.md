# Building Development and Redevelopment

`BuildingDevelopmentSystem` is the authoritative simulation layer for
building stock. It sits after demand, land value, utilities, civic services,
transport, and freight inputs have been updated. Housing and generalized land
use remain the authoritative consumers of residential capacity and commercial
/ industrial floor space; this system owns the decision to start, complete,
decline, abandon, demolish, or redevelop that stock.

## State model

Each world chunk has one stable development-unit ID and one persistent record
per use (`Residential`, `Commercial`, `Industrial`, and `Mixed`). Building IDs
are deterministic from the world seed, chunk index, use, and generation.
Records contain:

- `Vacant`, `Developing`, `Occupied`, `Underutilized`, `Declining`,
  `Abandoned`, and `Redeveloping` state;
- low / medium / high density, capacity, occupancy, condition, age, and
  construction progress;
- smoothed development pressure, viability, redevelopment pressure, mixed-use
  shares, and the reason a candidate is blocked;
- planned and under-construction capacity plus completion tick.

Existing stock is never synchronously deleted by a zoning edit. A rezoned
record becomes nonconforming in the simulation path and is allowed to decline
through the configured persistence thresholds. New starts are blocked by the
new zoning policy.

## Pressure and viability

Pressure is computed separately for residential, commercial, and industrial
use. It combines the relevant demand shortfall, vacancy, land value,
accessibility, utility reliability, civic coverage, and economy / external
demand signals. Industrial pressure additionally uses freight logistics and
gateway accessibility. Viability is smoothed independently and is reduced by
zoning, utility, freight, accessibility, and land-cost constraints.

The update is bounded by `update_period`,
`max_evaluations_per_update`, `max_starts_per_update`,
`max_redevelopments_per_update`, and
`rate_limit_capacity_per_update`. Candidate ordering is deterministic by
score, chunk index, and use. Construction is tick-staged: starting a project
does not immediately increase capacity; the completion tick applies the
capacity bridge to Housing or Generalized Land Use.

## Decline and redevelopment

Persistent high vacancy or low viability moves occupied stock to
`Underutilized`, then `Declining`. Recovery requires a separate persistence
window. Repeated decline reduces capacity into `Abandoned`; a longer
abandonment window permits demolition and generation increment. Redevelopment
requires a pressure threshold plus hysteresis, so a single noisy tick does not
replace an existing building.

The aggregate model is now complemented by `ParcelBuildingSystem`, documented
in `BUILDINGS_DEVELOPMENT.md`. It owns road-frontage parcel geometry,
generation-qualified parcel/building identities, per-building mixed-use
capacity/occupancy/condition, material-constrained construction, and the
render projection bridge. Individual owners, leases and construction labor
remain outside the current statistical scope.

## Diagnostics and overlays

`BuildingDevelopmentMetrics` reports state counts, capacity / occupancy /
vacancy, density counts, starts, completions, redevelopments, abandonments,
demolitions, average land value / pressure / condition, blocked-reason counts,
candidate counts, update timings, and a deterministic state hash.

The interactive renderer exposes the development overlay with `Insert` and
cycles views with `Scroll Lock`: pressure, viability, redevelopment pressure,
vacancy, selected density, construction, and condition. The overlay is a
projection only; it never writes simulation state.

## Persistence and continuation

The authoritative records, unit arrays, construction queues, generations,
blocked reasons, scheduler cursors, configuration, and diagnostics are stored
in the mandatory `BuildingDevelopment` section of save format version `12`.
Visual building pages, lot selection, archetype meshes, GPU buffers, and other
renderer caches are reconstructed after load. Save/load validation checks
cardinality, stable IDs, chunk references, enum ranges, finite bounded values,
capacity limits, and construction progress.

The continuation contract is the same as the other simulation systems:

```text
run N ticks -> save -> load -> run N ticks
run 2N ticks uninterrupted
```

The two authoritative hashes must match for the same seed, configuration, and
input sequence.

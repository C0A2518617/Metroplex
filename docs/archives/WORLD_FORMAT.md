# World format

Metroplex uses a versioned binary world-save container for simulation
continuation. The format is intentionally independent of renderer visibility
and platform ABI. It is not a memory dump and never serializes pointers,
unordered-container layout, GPU objects, CSR adjacency, hydrology caches, or
wall-clock timings.

## Container

The current format version is `20`; the minimum compatible version is `14`. All integer and floating-point fields are
written explicitly in little-endian form. The fixed header is 40 bytes:

| offset | size | field |
|---:|---:|---|
| 0 | 8 | magic `MPLXSAVE` |
| 8 | 4 | format version |
| 12 | 4 | endian marker `0x01020304` |
| 16 | 4 | header size |
| 20 | 4 | section count |
| 24 | 8 | total file size |
| 32 | 8 | whole-file checksum |

The directory follows the header. Each 32-byte entry contains section ID,
section version, byte offset, byte size, and a section checksum. Section data
is length-delimited, so unknown optional sections can be skipped by a newer
reader. The loader validates bounds, duplicate IDs, mandatory sections,
section checksums, the whole-file checksum, finite numeric values, IDs,
references, counts, and cross-module sizes before changing the destination
world. Decode is transactional: malformed input cannot partially replace a
live world.

## Sections and authority

Version 20 contains the following mandatory sections:

| section | authoritative contents | reconstructed after load |
|---|---|---|
| World | chunk coordinates/state, aggregate/detail population, counters, seed/config | chunk index maps |
| Economy | sector ledgers, local tick phase, infrastructure/outcome feedback age/generation, stage totals, income-tier household support and healthcare-fee inputs | none required |
| Terrain | terrain config and edited sparse pages | procedural untouched pages |
| Roads | source nodes/segments, stable IDs, geometry, topology/cost versions | spatial lookup maps |
| Zoning | designation rectangles, type, priority, next ID | per-chunk policies/permissions |
| Housing/LandUse | housing stock, vacancy, smoothed price/rent, affordability, development pressure, construction batches, generalized land-use state, C/I floor-space stock, vacancy, rent, employment realization, and delayed property construction queue | dirty flags and links |
| LandValue | smoothed R/C/I/Mixed values, contributions, external inputs, update phase/config | heatmaps and renderer overlays |
| Migration | smoothed/raw attractiveness, desired/realized/blocked migration, residential inputs, last flows, destination arrays, metrics | none required |
| TransportDemand | commuting configuration, last sparse passenger OD, smoothed employment accessibility/commute burden, jobs-housing and congestion diagnostics, cadence state | compiled CSR, route trees, and congestion edge cache |
| GoodsFlow | aggregate goods categories, production/demand ledger, inventory, sparse freight OD, gateways, logistics feedback, and conservation diagnostics | route trees and freight assignment caches |
| Water | network topology, sources, demands, generation, network generation | network lookup maps |
| Sewage | topology, treatment, generation, network generation | network lookup maps |
| Power | network topology/generators/lines and population service snapshots | network lookup maps |
| Civic | stable facility records, demand/results, coverage, accessible capacity, delivery, diagnostics, generations, cadence state | road accessibility labels and heatmap geometry |
| Outcomes | Education/Healthcare service ratios, Human Capital/Health targets and stocks, smoothing rates/configuration, modifiers, generations, scheduler age | economy input vector is republished after restore |
| MunicipalFinance | government policy, tax bases, recurring revenue/expenditure, current/prior-month cash ledgers, income-tier healthcare fees and household support, cash/reserve/debt, interest, fiscal stress, tax-burden smoothing, accounting phase | annualized/diagnostic views only |
| BuildingDevelopment | stable development-unit IDs, building generations, use/density/state, capacity and occupancy, construction/redevelopment queues, condition/viability, blocked reasons, scheduler cursors, and bounded-evaluation diagnostics | visual lots, archetypes, meshes, GPU pages |
| Rail | rail graph, stations, depots, services, stopping patterns, assignments, operating state, and aggregate operations | visual train transforms and renderer mesh |

CSR routing graphs, building/lot projections, hydrology solutions, render
meshes, GPU buffers, and terrain page residency are derived. Roads are the
source of truth; `RoadNetwork::compile_trusted` rebuilds CSR. Zoning
designations are the source of truth; policies and permissions are rebuilt.
Building Development is the simulation source of truth for new, declining,
abandoned, demolished, and redeveloping stock; the generalized building
projection remains a renderer-only view of that stock.
Procedural terrain is the source for untouched samples, while edited samples
are authoritative sparse overrides.

Utility service arrays and scheduler generations are retained because they
affect the next simulation tick. Diagnostic durations such as solve time are
not authoritative and are normalized out of persistent state. This prevents
machine load from changing a continuation hash.

Outcome stocks, targets, service fingerprints, last update tick, state age,
configuration, and published economy modifiers are authoritative. They are
stored so that a save boundary cannot reset smoothing, scheduler phase, or the
one-tick economy feedback delay.

Residential housing also stores its market inputs, construction completion
queue, price/rent smoothing state, demand realization, and last update phase.
Those fields are required for the continuation contract; capacity is increased
only when a queued construction batch completes.

Generalized land use stores separate Commercial and Industrial property-market
states. Floor space, occupied/vacant space, desired and realized employment,
rent, zoning-blocked pressure, and construction batches are authoritative.
Construction completion is tick-staged, so saving a queued batch preserves the
same future capacity and economy feedback after load.

## Determinism contract

For a fixed initial world, configuration, seed, and input sequence:

```text
run 1000 ticks -> save -> load into a fresh world -> run 1000 ticks
run 2000 ticks uninterrupted
```

must produce the same authoritative state hash. The benchmark also compares
reconstructed CSR and generalized building projections. Saving the same
authoritative state twice produces byte-identical files. This contract makes
the save boundary a useful audit of hidden smoothing state, scheduler phase,
RNG counters, and other continuation-critical state.

## File safety and compatibility

Unknown format versions are rejected. Unknown optional sections may be
ignored, but all sections required by the current runtime must be present.
Corruption is rejected before module restoration. Save writes a temporary
file, flushes the complete container, then replaces the target path; callers
should still use normal filesystem backup policy for long-lived saves.

The older `.mmap` name remains reserved for a future streaming map format. The
current continuation file is the `.mplxsave` container described here.

## Office-compatible sections

Save format 15 adds Office fields to Economy, Housing/Land Use, Land Value,
Municipal Finance, Water, and Power sections. Office zoning, property-market
state, building capacity/occupancy, jobs, demand, Office tax rate/base/revenue,
and utility coefficients are authoritative. These sections are versioned
independently; legacy payloads default missing Office fields to safe zero/default
values, so older saves remain readable. The
deterministic continuation hash includes the restored Office state.

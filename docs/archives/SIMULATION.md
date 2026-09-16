# Simulation

Metroplex does not update ten million fully detailed agents every tick. Large populations are represented with aggregates, statistics, batches, and simulation LOD. Chunks are the primary spatial partition and streaming boundary. Systems may own data spanning multiple chunks where appropriate.

The first LOD contract is:

* **Hot**: detailed, frequent simulation near the player or active systems.
* **Warm**: simplified and less frequent aggregate simulation.
* **Cold**: statistical models and infrequent updates.

The current prototype contains a small `ChunkWorld` and `PopulationScheduler`. A chunk owns aggregate population statistics and may hold a contiguous detailed `PopulationRecord` batch while Hot and resident. State is data used by scheduling; it is not a polymorphic simulation hierarchy. `ChunkWorld::find` uses a `ChunkCoord -> uint32_t` unordered-map index into contiguous chunk storage, so coordinate lookup is average O(1) rather than a scan.

The civic services aggregate runs after economy, housing, and generalized land use. Fire, Police, Healthcare, and Education derive chunk demand and solve road accessibility on their configured cadence. Civic coverage is a reachability potential; delivered service is capacity-constrained. These are separate state variables and must remain separate in downstream feedback. The delayed civic outcome pass then reads Education and Healthcare service ratios, updates Human Capital and Health stocks, and publishes bounded productivity modifiers for the next Economy tick.

The scheduler uses the existing cadence helper: Hot updates every tick, Warm every fourth tick, and Cold every sixteenth tick. These are prototype defaults for measurement, not final game rules. Cold updates touch one aggregate record per scheduled chunk rather than scanning the population detail batch.

## Cross-chunk transfers and conservation

Simulation cadence does not determine whether cross-chunk transfers are processed.

Migration is a separate aggregate transition and must not be dropped merely because a source or destination chunk is not due for its demographic update. Transfers between all simulation-LOD combinations are supported:

* Hot → Hot
* Hot → Warm
* Hot → Cold
* Warm → Hot
* Warm → Warm
* Warm → Cold
* Cold → Hot
* Cold → Warm
* Cold → Cold

World-level transfers must preserve their relevant conserved quantities. For population migration, population removed from source chunks must equal population added to destination chunks.

This rule is important beyond population. Future systems that move conserved or accounted quantities between chunks should not silently discard transfers at LOD or scheduling boundaries.

Simulation scheduling and cross-chunk exchange are therefore separate concerns:

```text
Simulation cadence
    Hot / Warm / Cold updates

Cross-chunk exchange
    transfers that must remain globally consistent
```

A chunk being Cold, non-resident, or not scheduled for its local update does not by itself make incoming or outgoing world-level transfers disappear.

Periodic reconciliation validates and normalizes aggregate category totals using the world's own invariants. It does not have access to the All-Hot reference result and must never force the LOD simulation to match benchmark reference data.

## State transitions and residency

State transitions preserve aggregate totals. Cold/Warm to Hot materializes detail records deterministically from the world seed and chunk coordinate; leaving Hot rebuilds the aggregate and releases the optional detail batch.

The aggregate state is sufficient for scheduled Warm/Cold simulation. Detailed records are materialized when required by Hot simulation rather than being required for every population in the world simultaneously.

Residency is tracked independently from simulation LOD, so a non-resident chunk can continue aggregate updates.

The following concepts remain independent:

```text
Simulation LOD
Rendering LOD
Streaming residency
```

A Hot simulation chunk is not automatically visible. A Cold simulation chunk is not automatically culled. A non-resident detailed representation does not imply that aggregate simulation stops.

## Population fidelity prototype

The compact detailed record contains:

* age band
* employment state
* income band
* chunk ownership

The aggregate stores the corresponding population buckets, working-age/employment counts, households, and income buckets.

The reference path is **All-Hot**. It updates deterministic detailed records and applies deterministic neighboring-chunk migration.

The LOD path updates Hot detail and Warm/Cold aggregates at their configured cadence.

All-Hot is a benchmark reference implementation, not a claim that Metroplex should simulate the entire world at Hot detail during normal gameplay.

Both paths use the same seed and include a state hash in benchmark output.

The fidelity command rotates the Hot/Warm region every 64 ticks. State transitions materialize and dematerialize detail while preserving aggregate population. Invariant checks run every tick.

Migration supports every Hot/Warm/Cold endpoint combination. Periodic reconciliation normalizes aggregate category totals without forcing them to match All-Hot.

The economy-to-population feedback prototype uses a separate migration cadence
and does not replace the deterministic population migration used by the
population-fidelity reference/LOD comparison. Its score, candidate generation,
rate cap, delayed smoothing, and world-owned conservation contract are
described in [MIGRATION.md](MIGRATION.md). External migration is optional and
disabled by default; an internal flow batch must leave
`ChunkWorld::total_population()` unchanged.

The housing market follows the aggregate economy and reads previous-tick
land-value/accessibility/civic snapshots. It updates vacancy, price/rent,
affordability, demand realization, and delayed construction. The land-value
market then consumes housing demand and pressure, and feeds generalized
land-use development and density with bounded per-use modifiers. Smoothed
housing and land-value state, including construction scheduler phase, are
authoritative continuation state; heatmaps and building projections remain
derived.

The staged feedback order is therefore:

```text
Population -> Economy -> Housing market -> Land value -> Land use
           -> Civic service -> Human Capital / Health stock -> next Economy tick
```

Outcome stocks are deliberately not updated recursively inside the same
economy solve. Service can improve immediately while the stock moves by its
separate accumulation, recovery, or degradation rate.

The reported population error is therefore a measured per-chunk distribution error, not merely a total-population conservation check.

## Fidelity diagnostics

The benchmark can emit an error curve at:

```text
tick 0
tick 100
tick 500
tick 1,000
tick 2,000
tick 5,000
tick 10,000
```

It reports:

* total population error
* per-chunk population distribution error
* age distribution error
* employment distribution error
* income distribution error

JSON output also contains Reference/LOD cumulative event counts and absolute/relative attribution for:

* aging
* employment
* income
* migration

Diagnostic controls include:

```text
--warm-period
--cold-period
--disable-migration
--disable-employment
--disable-income
```

These exist to measure performance/fidelity behavior and are not final gameplay configuration interfaces.

## Measured prototype results

The original long-run fidelity prototype exposed a significant simulation-LOD correctness problem.

With:

```text
Population: 10,000,000
Chunks:     4,096
Ticks:      10,000
```

the LOD simulation reached a measured population-distribution error of:

```text
13.135660%
```

The primary cause was not the statistical approximation itself. Migration involving chunks that were not scheduled for a local LOD update could be discarded.

After separating cross-chunk migration from local demographic scheduling, supporting every Hot/Warm/Cold endpoint combination, and adding invariant-based reconciliation, the same prototype reached:

```text
10,000 ticks:  0.000000% population-distribution error
25,000 ticks:  0.000000% population-distribution error
50,000 ticks:  0.000000% population-distribution error
```

For the measured 10,000-tick run:

```text
LOD:        0.050864 ms/tick
All-Hot:    0.340576 ms/tick
```

Reference and LOD migration event counts also matched.

These are measurements of the current population prototype on the development system. They are not product guarantees and do not imply that future demographic, economic, transport, or other approximate LOD models will remain exactly equivalent to their reference paths.

The important result is that simulation LOD can avoid unnecessary detailed processing without sacrificing conservation merely because chunks have different update cadences.

Future approximate systems must independently measure both performance and fidelity.

## Current benchmark commands

```powershell
metroplex_benchmark chunk_lookup 1024
metroplex_benchmark chunk_lookup 4096
metroplex_benchmark chunk_lookup 65536

metroplex_benchmark population_fidelity 10000000 --chunks 1024 --ticks 1000 --seed 12345
metroplex_benchmark population_fidelity 10000000 --chunks 4096 --ticks 1000 --seed 12345
metroplex_benchmark population_fidelity 10000000 --chunks 4096 --ticks 10000 --seed 12345
```

The lookup benchmark reports sequential, random, and failed lookup ns/op plus the index checksum.

The fidelity JSON reports average All-Hot/LOD tick time, population/employment/household/income error, detailed and aggregate records touched, state hashes, transition count, reconstruction preservation, memory, event attribution, and error-curve data.

## Design rule for future simulation systems

New simulation systems should distinguish at least three questions:

1. **What state is authoritative?**
2. **How often is local state updated at each simulation LOD?**
3. **Which cross-boundary exchanges must remain globally consistent regardless of local update cadence?**

Do not assume that skipping a local simulation update permits externally generated transfers, flows, or obligations to be discarded.

Population migration demonstrated why this distinction matters.

Future economy, freight, commuting, utilities, and other cross-chunk systems should explicitly define their conservation or accounting invariants before being integrated with Hot/Warm/Cold scheduling.

The current economy experiment follows this rule: local chunk-sector production and demand use Hot/Warm/Cold cadence, while aggregate trade is processed independently and records exports/imports for every sector. See [ECONOMY.md](ECONOMY.md) for the prototype ownership and conservation rules.

## Aggregate commuting feedback

Transport demand is evaluated after the current population/economy snapshot is
available. Sparse worker-to-job OD is generated, routed through the compiled
road graph, and assigned congested cost with bounded MSA/BPR. The resulting
employment accessibility, commute burden, inbound/outbound commuter flow,
traffic volume, and V/C values are inputs to the next migration/housing
decision boundary. This one-way tick staging prevents same-tick migration,
network assignment, and market updates from iterating implicitly.

## Utility-to-economy staged feedback

The first infrastructure feedback prototype uses an explicit staged boundary:

```text
population/economy state
    -> utility demand and latest completed utility solve
    -> chunk Power/Water/Sewage service ratios
    -> economy condition and smoothed sector modifiers
    -> production per employed worker
```

The economy reads the previous completed service snapshot at the beginning of
its tick. Utility capacity changes and solves happen after that economy step;
the newly aggregated service snapshot is published for the next tick. A
utility period of 1, 8, 32, or 128 therefore changes result age and measured
response timing, but cannot create repeated same-tick economy/utility updates.

The service result carries a generation and age. Consuming a stale result is
valid and deterministic. This phase intentionally stops the feedback path at
production per employed worker: it does not directly change employment,
population, births, deaths, migration, health, or utility demand. Those slower
feedbacks require a separate measured model and must be added after outage and
recovery stability is established.
# Persistence boundary

Simulation continuation saves the tick and the state required to reproduce
the next tick, including population transition counters, migration smoothing,
destination flows, and scheduler phase. Reconstructed indexes and diagnostic
timings are not simulation authority. See [WORLD_FORMAT.md](WORLD_FORMAT.md).

# Aggregate Mobility Demand

## Scope

The mobility-demand layer is the first transport phase. It turns the existing
chunk and economy aggregates into sparse passenger and freight origin-
destination (OD) flows. It deliberately stops before route choice, vehicle
simulation, congestion, travel-time feedback, or network construction.

The ownership boundary is:

| Quantity | Authority |
| --- | --- |
| Population and employed residents | `ChunkWorld` population aggregates |
| Jobs and sector employment | `AggregateEconomy` sector aggregates |
| Current freight trade | `AggregateEconomy` `exports` and `imports` |
| Passenger and freight OD demand | `AggregateMobilityDemand` |
| Routes, vehicles, and congestion | Future transport phases |

Freight therefore consumes the economy's current-interval exports/imports. It
does not reinterpret or duplicate the economy's cumulative trade volume.

## Flow lifecycle

One generated state represents one `flow_interval_ticks` interval (currently
one simulation tick). `generate()` refreshes the state on the configured
`refresh_period`; between refreshes, the last sparse flow state and its hash
remain valid while the reported tick advances. A refresh reads the current
world and economy aggregates, applies an optional bounded shock, replaces both
OD vectors, recomputes conservation diagnostics, and publishes the new state.

Cold/warm rendering LOD is not a transport ownership boundary. The mobility
prototype reads the aggregate state for every chunk, so demand does not vanish
when a chunk changes rendering LOD.

## Passenger OD

Passenger workers are the population aggregate's `employed` count. Job
capacity is the sum of the economy sector employment values for each chunk.
The prototype first assigns `local_assignment_ratio` (default `0.70`) of
available local worker/job capacity, then assigns remaining workers to a
bounded destination candidate set. A destination is scored by remaining job
capacity divided by `(1 + ManhattanDistance)^distance_decay`; only the top K
destinations receive flow. The local ratio is an explicit prototype parameter,
not a claim about final commuting behavior.

Candidate destinations are the deduplicated union of:

* chunks within `candidate_radius` Manhattan distance (default `4`), and
* the largest `major_center_count` job centers (default `16`).

The default top K is `8`. The implementation stores only non-zero cross-chunk
flows in `PassengerOD::commuting`; there is no dense chunk-by-chunk matrix.
Local assignments are represented by `local_worker_volume` and are not emitted
as self-OD pairs. The reported `commuter_volume` is local plus cross-chunk
volume, while `mean_commute_distance` includes local trips at distance zero.

The following quantities are explicit diagnostics rather than silently
discarded demand:

* `unmatched_workers`: workers for whom no usable destination capacity was
  available;
* `unfilled_jobs`: remaining job capacity after assignment;
* `dropped_passenger_quantity`: numerical quantities below the minimum-flow
  threshold;
* `passenger_conservation_residual` and `destination_capacity_residual`.

## Freight OD

For each sector, exporter nodes come from current economy `exports` and
importer nodes from current economy `imports`. Sorted exporter/importer lists
are matched with a deterministic two-pointer allocation. This produces sparse
`FreightOD::trade` records tagged with their economy sector and preserves the
normal-interval reconciliation:

`freight_volume == sum(export allocations) == sum(import allocations)`

`freight_conservation_residual` records any numerical discrepancy. The freight
quantity is an abstract economy interval quantity; it is not a vehicle count or
a route throughput.

## Determinism and complexity

The prototype uses stable chunk order, stable tie-breaking, fixed-point-style
ordered allocation, and deterministic hashing. The current implementation is
single-threaded; the benchmark accepts `--threads` so the workload contract
can be compared with other benchmarks, but thread count does not alter the
result. A future parallel implementation must preserve the same state hash.

Passenger candidate work is bounded by the configured local radius, number of
major centers, and top K. Freight matching is linear in the sorted exporter
and importer lists per sector. Memory is proportional to emitted sparse OD
pairs plus the candidate index, rather than to the square of chunk count.

## Benchmark protocol

Use the benchmark executable from the Release build:

```text
metroplex_benchmark mobility 1000000 --chunks 1024 --ticks 1000 --seed 12345 --json
metroplex_benchmark mobility 10000000 --chunks 4096 --ticks 1000 --seed 12345 --json
metroplex_benchmark mobility 10000000 --chunks 16384 --ticks 1000 --seed 12345 --json
```

Configuration sweeps use `--refresh-period 1|8|32|128` and
`--top-k 4|8|16|32`. Locality can be compared with
`--disable-major-centers`. The benchmark reports refresh cost, amortized cost
per simulation tick, candidate pairs, OD pair counts, distance percentiles,
memory, conservation residuals, and a deterministic `state_hash`.

Shock runs use one of `--employment-shock`, `--population-shock`, or
`--trade-shock`, together with `--shock-chunk`, `--shock-start`,
`--shock-end`, and optionally `--shock-multiplier`. Employment and population
shocks affect passenger supply/capacity; the trade shock is applied through the
economy's supply-shock path and therefore changes freight through the existing
economy authority. The JSON includes both the final state and a snapshot from
the active shock interval, so a temporary shock remains observable even when
the simulation has returned to its pre-shock state by the final tick.

Measured benchmark results belong in the task handoff, not in this contract
document, because timings depend on the machine and build configuration.

## Known limitations and next phase

Manhattan distance is a spatial proxy, the local assignment ratio and gravity
score are heuristics, and freight matching is an ordered accounting prototype.
There is no road graph, route choice, congestion, mode split, or vehicle
capacity. The next transport phase should consume these sparse OD vectors to
assign routes on a world network while retaining the economy and population
ownership boundaries.

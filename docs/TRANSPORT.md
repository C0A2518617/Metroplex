# Aggregate Transport: Demand and Network Assignment

## Scope

The transport prototype is an aggregate pipeline. It turns the existing chunk
and economy aggregates into sparse passenger and freight origin-destination
(OD) flows, then assigns those OD pairs to a compact directed road graph. It
deliberately stops before vehicles, congestion feedback, and detailed traffic.

The ownership boundary is:

| Quantity | Authority |
| --- | --- |
| Population and employed residents | `ChunkWorld` population aggregates |
| Jobs and sector employment | `AggregateEconomy` sector aggregates |
| Current freight trade | `AggregateEconomy` `exports` and `imports` |
| Passenger and freight OD demand | `AggregateMobilityDemand` |
| Sparse road graph and aggregate link flows | `RoadNetwork` and `AggregateNetworkAssignment` |
| Vehicles and congestion feedback | Future transport phases |

Freight therefore consumes the economy's current-interval exports/imports. It
does not reinterpret or duplicate the economy's cumulative trade volume.

## Pipeline

```text
ChunkWorld population aggregates
        + AggregateEconomy interval ledger
                    |
                    v
          AggregateMobilityDemand
          sparse passenger/freight OD
                    |
                    v
             RoadNetwork (CSR)
                    |
                    v
       AggregateNetworkAssignment
       passenger/freight link flows
                    |
                    v
       Future detailed traffic / vehicles
```

`RoadNetwork` uses stable `uint32` node and edge IDs. The grid prototype keeps
nodes and edges in contiguous storage and stores outgoing edge IDs in CSR
adjacency. Each directed edge has length, free-flow cost, capacity, enabled
state, and separate passenger/freight aggregate flows. Assignment is
free-flow all-or-nothing: capacity is reported diagnostically but does not
change route cost yet.

The current chunk-to-node mapping is a deterministic benchmark mapping. It is
an access-point seam, not a final rule that one chunk must equal one road node.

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

## Network assignment

`AggregateNetworkAssignment` consumes the two sparse OD vectors and routes OD
pairs rather than individuals. It supports deterministic Dijkstra with two
strategies:

* `origin-grouped` runs one shortest-path search per unique origin and extracts
  all requested destinations;
* `per-od` runs one search for each uncached OD pair and is retained as a
  comparison baseline.

Passenger and freight use the same free-flow paths when their endpoints match,
but their link-flow accumulators remain separate. An unreachable pair is not
silently dropped: its pair count and volume are reported as unrouted, and the
passenger/freight conservation residuals are checked independently. Repeated
endpoint pairs may use a cache keyed by network revision, and removing an edge
increments that revision and invalidates cached paths.

The assignment metrics include mean/p90/max path length, shortest-path,
reconstruction, and flow-accumulation timings, cache hits/misses, and capacity
diagnostics. Capacity does not impose a hard cutoff in this phase; the output
reports edge counts above 50%, 80%, and 100% utilization, maximum V/C, and
flow-weighted mean V/C.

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
The graph is currently a deterministic synthetic grid and the access mapping
is temporary. Route costs are free-flow only, there is no congestion feedback,
mode split, or vehicle capacity, and the accepted thread count is diagnostic
because assignment remains single-threaded. The next transport phase should
replace the synthetic access mapping with world-network access points and then
add detailed traffic only after aggregate link-flow measurements justify it.

## Network benchmark protocol

```text
metroplex_benchmark network_assignment 10000000 --chunks 4096 --grid 128 --ticks 16 --refresh-period 8 --seed 12345 --json
metroplex_benchmark network_assignment 10000000 --chunks 4096 --grid 128 --routing-strategy per-od --disable-path-cache --json
metroplex_benchmark network_assignment 10000000 --chunks 4096 --grid 128 --refresh-period 8 --network-change-tick 8 --json
```

Use `--grid 64`, `--grid 128`, and `--grid 256` for graph scaling, and
`--refresh-period 8|32|128` for amortization. The JSON includes graph size,
OD/search counts, routed and unrouted volumes, timing decomposition, path
length percentiles, capacity thresholds, cache behavior, memory breakdown,
network-change information, and deterministic state hash.

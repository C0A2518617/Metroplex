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
| Sparse road graph, aggregate link flows, and congestion cost | `RoadNetwork`, `AggregateNetworkAssignment`, and `AggregateCongestionAssignment` |
| Vehicles and detailed traffic feedback | Future transport phases |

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
       AggregateCongestionAssignment
       congested costs and V/C diagnostics
                    |
                    v
       Future detailed traffic / vehicles
```

`RoadNetwork` uses stable `uint32` node and edge IDs. The grid prototype keeps
nodes and edges in contiguous storage and stores outgoing edge IDs in CSR
adjacency. Each directed edge has length, free-flow cost, capacity, enabled
state, separate passenger/freight aggregate flows, and the latest congested
cost. Free-flow assignment remains available as the reference mode; capacity
aware assignment is an aggregate prototype described below.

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
flow-weighted mean V/C. A path cache is invalidated by both topology revision
and the hash of the supplied edge-cost state, so a congested path is never
reused as if it were a free-flow path.

## Aggregate congestion assignment

`AggregateCongestionAssignment` keeps passenger and freight OD demand
separate and does not change the economy's trade quantities. It performs an
all-or-nothing assignment using the current edge costs, updates aggregate
link flows with MSA blending, and repeats for a bounded number of iterations.
### Units and assignment interval

The assignment interval is explicit in CongestionConfig::transport_interval_ticks
and the benchmark option --transport-interval-ticks (default 1). It is the
number of simulation ticks represented by one generated OD state and one
capacity comparison. refresh_period controls when mobility regenerates OD;
it does not silently change the units of an existing OD record.

* Passenger OD quantity is aggregate person-trips for the represented interval;
  it is not a vehicle count.
* Freight OD quantity is economy trade/goods units for the represented interval;
  it is not a truck count.
* Raw passenger and freight OD quantities are preserved in their own vectors.
  Congestion derives a separate road-equivalent load:

  passenger_road_equivalent = passenger_quantity * road_mode_share / vehicle_occupancy
  freight_road_equivalent = freight_quantity * freight_road_factor
  total_road_load = passenger_road_equivalent + freight_road_equivalent

  Defaults are road_mode_share=0.65, vehicle_occupancy=1.25, and
  freight_road_factor=0.25. Converted values are stored on each edge for
  diagnostics; they do not feed back into the economy or create vehicles.
* Edge capacity is effective road-equivalent capacity for the same assignment
  interval. It is a congestion-onset measure, not a hard flow limit, so V/C
  above 1.0 remains valid and observable.

The default experimental cost is BPR-style:

```text
cost = free_flow_cost * (1 + 0.15 * (total_road_load / capacity)^4)
total_road_load = passenger_road_equivalent + freight_road_equivalent
```

The defaults are benchmark parameters, not final gameplay rules. Costs are
finite, positive, and never below free-flow cost; invalid/non-positive
capacity is reported and receives the configured safety ceiling. Capacity is
an effective congestion-onset measure, not a hard flow limit, so V/C may
exceed 1.0 and persistent bottlenecks remain observable. JSON reports
flow/cost changes, normalized convergence error, free-flow and congested total
cost, travel-cost index, V/C thresholds through 2.0, rerouted OD volume, and
cost-clamping/invalid-capacity counts. It also reports relative flow movement,
V/C p50/p75/p90/p95/p99, flow-share buckets, and the top congested edges.

### Synthetic capacity profiles

The grid generator supports reproducible capacity regimes. --capacity-scale
multiplies the selected profile without changing raw OD demand.

| Profile | Purpose | Relative capacity/cost |
| --- | --- | --- |
| extreme | preserve the original stress case and extreme overload | smallest uniform capacity |
| low | intentionally congested low-capacity case | low uniform capacity |
| balanced | default calibration target with meaningful mixed V/C | intermediate uniform capacity |
| high | lightly loaded reference | high uniform capacity |
| hierarchical | local/arterial/major corridors with different costs and capacities | spatially structured |

The hierarchical profile is synthetic: major corridors receive lower free-flow
cost and higher capacity, arterials are intermediate, and local links are
slower and smaller. It exposes redundancy and critical-edge behavior before a
real road graph exists.

Free-flow origin trees can terminate after requested destinations settle.
Dynamic-cost iterations use complete origin trees while the cost-state path
cache is rebuilt, avoiding stale or prematurely terminated paths when extreme
prototype costs are present. Origin jobs use the existing Job System; flow
accumulation is an ordered deterministic reduction, and worker-local flow
buffer bytes are reported. Between refreshes, the last assigned link flows
remain the latest known aggregate estimate; they are not reset to zero.

Use the congestion benchmark as follows:

```text
metroplex_benchmark congestion_assignment 10000000 --chunks 4096 --grid 128 --ticks 16 --refresh-period 8 --iterations 8 --threads 1 --json
metroplex_benchmark congestion_assignment 10000000 --chunks 4096 --grid 128 --iterations 4 --threads 1|4|12 --json
metroplex_benchmark congestion_assignment 10000000 --chunks 4096 --grid 128 --capacity-profile balanced --road-mode-share 0.65 --vehicle-occupancy 1.25 --freight-road-factor 0.25 --json
metroplex_benchmark congestion_assignment 10000000 --chunks 4096 --grid 128 --capacity-profile hierarchical --capacity-scale 1.0 --json
metroplex_benchmark congestion_assignment 10000000 --chunks 4096 --grid 128 --ticks 16 --refresh-period 8 --capacity-change-tick 8 --capacity-multiplier 0.5 --json
metroplex_benchmark congestion_assignment 10000000 --chunks 4096 --grid 128 --ticks 16 --refresh-period 8 --network-change-tick 8 --json
```

Use --iterations 1|2|4|8|16|32 to compare MSA effort. Runs above four
iterations include a 4-iteration fidelity reference: relative flow error, V/C
category agreement, and top-20 congested-edge overlap. The extreme profile
intentionally preserves overload and clamping stress; balanced is the
recommended regime for convergence and calibration discussions.

## Determinism and complexity

The prototype uses stable chunk order, stable tie-breaking, fixed-point-style
ordered allocation, and deterministic hashing. Origin-grouped assignment can
run its searches through the existing Job System; the final link-flow
accumulation and reduction remain ordered, so 1-, 4-, and 12-thread runs use
the same state hash. Per-OD remains a reference strategy rather than the
production path.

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
is temporary. The congestion function and MSA iteration count are experimental;
the large stress case can oscillate or clamp at the safety ceiling. There is no
mode split, vehicle capacity, or vehicle entity simulation. The next transport
phase should calibrate a hierarchical synthetic network and use measured
aggregate link-flow stability before considering any detailed traffic layer.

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

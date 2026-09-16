# Aggregate Transport: Demand and Network Assignment

## Scope

The transport prototype is an aggregate pipeline. It turns the existing chunk
and economy aggregates into sparse passenger and freight origin-destination
(OD) flows, assigns those OD pairs to a compact directed road graph, and feeds
congested travel cost back into chunk accessibility and commute burden. It does
not simulate individual vehicles or commuters. The renderer projects a bounded,
deterministic sample of cars, trucks, and pedestrians from aggregate segment
flow. Those figures are moving visual representatives, not authoritative agents,
and therefore do not own authoritative routes, households, jobs, collision
physics, or save records.

The ownership boundary is:

| Quantity | Authority |
| --- | --- |
| Population and employed residents | `ChunkWorld` population aggregates |
| Jobs and sector employment | `AggregateEconomy` sector aggregates |
| Current freight trade | `AggregateEconomy` `exports` and `imports` |
| Passenger and freight OD demand | `AggregateMobilityDemand` |
| Sparse road graph, aggregate link flows, and congestion cost | `RoadNetwork`, `AggregateNetworkAssignment`, and `AggregateCongestionAssignment` |
| Commuting accessibility, burden, traffic volume, and V/C feedback | `AggregateTransportDemand` |
| Representative road users for presentation | `build_representative_road_activity()` from aggregate link flow |
| Individual vehicles and detailed traffic | Future transport phases |

Freight therefore consumes the economy's current-interval exports/imports. It
does not reinterpret or duplicate the economy's cumulative trade volume.

### Representative traffic lifecycle

Cars, trucks, and pedestrians are not spawned by the camera and are not deleted
when they leave it. Each visual representative has a deterministic analytical
identity derived from `{origin segment, slot, kind}`. That identity selects a
bounded route through connected road segments; its position at any time is a
pure function of identity, aggregate link state, and simulation time. The mesh
for an offscreen representative is omitted, but its analytical position remains
recoverable. Returning the camera to the same place and time therefore produces
the same representative instead of a newly spawned one.

The renderer queries the real perspective ground footprint plus a snapped guard
band. Representatives are generated from origin roads beyond that guard so a
trip may enter the frame naturally. Alpha is reduced only near the outer guard
edge, which remains outside the visible footprint. Candidate origins and final
actors use stable hash priority before their hard budgets are applied, avoiding
the former preference for low segment IDs while keeping district-scale CPU and
GPU work bounded.

Direction-specific representatives use right-hand lanes. Before a frame mesh is
accepted, padded oriented vehicle footprints are tested against the already
accepted deterministic sample. Conflicting candidates at the same elevation are
omitted, including in junction space; grade-separated crossings do not conflict.
This is a presentation headway/occupancy rule only. It prevents two visible cars
from occupying one place without pretending that individual-car collision is
the transport authority.

At close range the presentation uses individual prisms with cheap emissive
head/tail-lamp geometry. From block to district range they cross-fade into thin
aggregate-flow/headlight ribbons, capped separately from individual actors.
Close representatives also carry their parent segment's procedural street-lamp
coordinates, so the same bounded lamp field that illuminates the road warms car
and pedestrian surfaces at night without creating hundreds of point lights.
Neither representation affects OD demand,
assignment, V/C, population, employment, pathfinding, collisions, or save data.
The aggregate pipeline in the table above remains authoritative citywide at
every camera position and zoom level.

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
       AggregateTransportDemand
       accessibility / commute burden / chunk diagnostics
                    |
                    v
       next-tick migration and housing inputs
```

Public services consume the compiled `RoadNetwork` as another aggregate
consumer. Civic accessibility uses bounded multi-source searches over CSR and
free-flow edge costs, with deterministic top-K facility labels. It does not
use Euclidean distance and it does not treat network reachability as delivered
service: coverage is calculated first, then facility capacity is allocated
separately.

The road model has two layers. `RoadNetworkSource` owns stable authoring/runtime
entities: `RoadSourceNode` uses a stable `uint64` ID and arbitrary world
position, while `RoadSourceSegment` stores a stable `RoadSegmentId`, endpoints,
straight, polyline, or cubic-Bezier geometry, 2D grade connectivity,
directionality, profile, capacity, and free-flow cost. The source layer maintains connected-segment references and a bucketed
spatial index; a segment is inserted into every bucket crossed by its bounds, so
long segments are not forced to fit one chunk.

`RoadNetwork::compile()` deterministically sorts source IDs and emits the
separate routing representation. Routing nodes and directed `RoadEdgeId`s are
compact `uint32` IDs, with CSR adjacency and a reverse `RoadSegmentId` on every
edge. Two-way source segments emit two directed edges; one-way segments emit
one. `RoadProfile::Local`, `Arterial`, and `HighCapacity` provide the initial
profile presets. The compiler validates duplicate IDs, missing endpoints,
self-segments, invalid geometry, and non-positive capacity/cost before building
the CSR graph.

Source topology and cost/capacity mutations have separate monotonic versions.
Callers can mutate a source through the programmatic add/remove/update APIs and
recompile the complete graph. The existing Dijkstra/MSA assignment code keeps
consuming only the compiled `RoadNetwork`, so source identity does not leak into
the routing algorithm. `RoadNetwork::segment_statistics()` aggregates directed
edge flow and V/C back to a stable segment ID, preserving directional values
and a combined diagnostic for two-way segments.

The current chunk-to-node mapping is a deterministic benchmark mapping. It is
an access-point seam, not a final rule that one chunk must equal one road node.
For non-grid graphs it uses a deterministic compact-node fallback until a
world-to-road access-point association is supplied by a future streaming layer.

Source/compile smoke benchmarks are available at 1K, 10K, and 100K segments:

```text
metroplex_benchmark road_network 1000 --fixture benchmark --json
metroplex_benchmark road_network 10000 --fixture benchmark --json
metroplex_benchmark road_network 100000 --fixture benchmark --json
metroplex_benchmark road_network 0 --fixture irregular --json
metroplex_benchmark road_network 0 --fixture bridge --json
```

The JSON reports source and compiled node/edge counts, compile time split into validation/input traversal, allocation, deterministic sorting, node mapping, directed-edge generation, and adjacency construction, source,
spatial-index, routing-relevant, and CSR memory estimates, version counters,
deterministic state hashes, and a simple spatial bucket hit count.

## Road geometry and editing kernel

The editing kernel operates in double-precision world XY. Topology remains 2D:
an at-grade geometric crossing creates a shared node, while
`RoadGrade::GradeSeparated` explicitly keeps crossing roads disconnected. No
height, terrain, rendering, or lane model is implied by this flag.

Placement supports straight roads, polylines, and cubic Bezier curves. Curves
are tessellated deterministically with adaptive de Casteljau subdivision; the
default chord-error tolerance is `0.05` world units and the maximum recursion
depth is `10`. Routing edge length is measured along the resulting centerline,
not as endpoint distance. Curves split at intersections become deterministic
polyline pieces so edited topology and compiled length remain stable.

Default edit tolerances are:

| Parameter | Default |
| --- | ---: |
| Minimum segment length | `0.25` |
| Node snap tolerance | `0.35` |
| Segment snap tolerance | `0.35` |
| Intersection tolerance | `1e-7` |
| Curve tessellation tolerance | `0.05` |

Endpoint placement first tries a node snap, then a segment snap. An interior
segment snap replaces the old segment with a new node and two new stable
segment IDs. The old ID disappears and is reported as removed and replaced;
IDs are allocated deterministically above the current maximum. At-grade
intersections are sorted by distance along the new road and deduplicated within
tolerance. T-junctions, four-way junctions, multiple crossings, endpoint hits,
and tessellated curve crossings use the same path. Ambiguous collinear overlap
is rejected instead of guessed.

Complex placements are transactional. Work is applied to the authoritative source
under a local undo journal, validated, and committed only on success, so invalid
geometry, short slivers, ID exhaustion, or ambiguous overlap leaves the original
source hash unchanged without cloning the complete source.
Removing a segment also removes newly orphaned degree-zero endpoint nodes.
Degree-two nodes remain unless `merge_segments()` is requested; merge accepts
only matching profile, directionality, grade, capacity, and free-flow cost.
Profile, capacity, and directionality can still be changed after a split.

Intersection candidates come from the bucketed spatial index instead of a
whole-network scan. Segment insertion and removal update only crossed buckets;
small edits do not rebuild the complete spatial index. Metrics report buckets
touched, entries inserted/removed, and index time. Long and curved roads remain
proportional to bucket coverage and candidate volume. The prototype rebuilds the
complete compact CSR graph once after a completed source transaction, not after
each split. This keeps stable source identity separate from routing IDs
and preserves aggregate assignment and congestion compatibility.

The `road_edit` benchmark accepts up to 1M input segments and reports
candidate/intersection counts, successful/failed mutations, transaction setup,
copy bytes, local and optional full validation, journal creation and rollback
metadata, stable-ID bookkeeping, mutation, local spatial-index work, render and
traffic updates, visual-ready latency, one coalesced trusted CSR rebuild,
routing-ready latency, and final source and CSR hashes:

```text
metroplex_benchmark road_edit 1000 --pattern sequential --operations 16 --json
metroplex_benchmark road_edit 10000 --pattern many --operations 16 --json
metroplex_benchmark road_edit 100000 --pattern intersection-heavy --operations 1 --json
metroplex_benchmark road_edit 100000 --pattern intersection-heavy --crossings 100 --operations 1 --json
metroplex_benchmark road_edit 100000 --pattern long --operations 1 --json
metroplex_benchmark road_edit 100000 --pattern curve --operations 1 --json
metroplex_benchmark road_edit 1000000 --pattern sequential --operations 1 --json
```

Measured Release results on the development machine (2026-08-11) after local
transactions were 0.128 ms visual-ready and 29.21 ms routing-ready for one
ordinary edit in the 100K edit fixture. Its transaction setup, local
validation, mutation, and commit were 0.002, 0.004, 0.007, and less than
0.001 ms; copied source bytes were zero. The same local edit was 0.064 ms
visual-ready at 10K and 0.405 ms at 1M. The 1M routing rebuild remained
383.51 ms, which is intentionally not hidden by incremental graph mutation.

For the representative 100K-node/100K-segment routing fixture, trusted full
CSR compilation measured 19.64 ms versus 85.71 ms for the checked path with
the strengthened full validator. Trusted stages were 0.54 ms allocation,
4.40 ms sorting, 0.67 ms mapping, 12.47 ms edge generation, and 1.56 ms
adjacency. Full deterministic CSR is retained: the 100K interactive target is
met without incremental graph patching, and the controlled frame debounce
allows routing to trail immediate visual commit safely.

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

## Transport demand feedback

`AggregateTransportDemand` is the stateful commuting boundary. At each
`update_period` it regenerates sparse passenger OD from resident workers and
sector employment, runs the existing bounded MSA/BPR congestion assignment,
and computes free-flow and congested cost trees for the unique origin access
nodes. Local worker/job matches are accounted for without emitting self-OD
pairs. Unreachable OD volume is retained in diagnostics rather than silently
converted into accessibility.

The feedback is deliberately staged: economy and population aggregates at the
start of a tick produce OD and network costs; the resulting chunk state is read
by migration and housing on the following simulation boundary. Saved state
includes the smoothed accessibility/burden values, last OD, cadence, and
metrics needed to preserve this phase. The compiled CSR and congestion edge
cache remain derived and are rebuilt from the authoritative road source.

Per-chunk diagnostics are resident workers, local jobs, inbound/outbound/net
commuters, average congested/free-flow cost, delay, employment accessibility,
commute burden, unreachable demand, traffic volume, and V/C. The app exposes
these as four heatmaps with PageUp and PageDown: accessibility, burden, traffic
volume, and V/C.

The dedicated workload exercises the full loop rather than only OD generation:

```text
metroplex_benchmark transport_demand 1000000 --chunks 1024 --ticks 1000 --grid 64 --json
metroplex_benchmark transport_demand 10000000 --chunks 4096 --ticks 1000 --grid 128 --threads 1 --json
```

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
Source fixtures and deterministic source-to-CSR compilation now exist, while
the default benchmark still uses a synthetic grid and the access mapping is
temporary. The congestion function and MSA iteration count are experimental;
the large stress case can oscillate or clamp at the safety ceiling. There is no
mode split, vehicle capacity, or vehicle entity simulation. The next transport
phase should calibrate the accessibility response and connect commercial and
industrial freight demand to the same property market before considering any
detailed traffic layer.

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

## Interactive road placement and rendering bridge

The interactive path preserves the authority chain:

```text
Win32 input -> RoadPlacementTool -> road editing kernel -> RoadNetworkSource
            -> RoadNetwork::compile -> aggregate congestion assignment
RoadNetworkSource + segment traffic statistics -> RoadRenderCache -> DX12
```

The first click records a start point and mouse movement changes only preview geometry. Straight mode submits one `RoadPlacementRequest` on the second click; basic curve mode uses start/control/end. Road Grid uses start/width/depth, constructs two perpendicular line families at the selected block pitch, previews them against one progressively staged source, and submits one bounded `BuildRoadGridCommand`. The final outer roads are retained when either extent is not a spacing multiple. Straight, curve, and grid roads share the editing kernel's snapping and intersection rules. Profile, one-way, and grade are request attributes. The preview does not compile CSR, route demand, or run congestion. A successful commit updates render pages, rebuilds CSR once, and marks transport dirty. Aggregate assignment is scheduled independently a few frames later and is reported separately from interactive latency. During that stale interval, render statistics remain keyed by stable `RoadSegmentId`: unchanged roads retain their last display value, while changed/new roads are invalidated to the neutral class. No stale compact `RoadEdgeId` is mapped into the rebuilt graph. Selection and removal use source spatial buckets and stable segment IDs.

The executable controls are: click-click to place, `1`/`2`/`3` for local/arterial/high-capacity profile, `O` for one-way, `G` for grade separation, `C` for curve mode, `F` to select under the cursor, `Delete` to remove the selected segment, `WASD` to pan, and `Q`/`E` to zoom. Selected diagnostics are written to the log with ID, profile, direction, centerline length, capacity, passenger/freight flow, and V/C.

The regression vertical slice starts with a constrained corridor, assigns aggregate demand, adds a high-capacity alternate route through the editing API, recompiles CSR, and reassigns. It requires a larger routing topology, nonzero flow on newly created segment IDs, and a lower maximum V/C. This validates source edit -> routing compile -> traffic statistics without introducing vehicle entities.

## Local source transactions

Interactive edits mutate the authoritative `RoadNetworkSource` through one
`RoadSourceEditTransaction`. The transaction records only created, removed, or
updated nodes and segments, their affected endpoint adjacency, stable-ID
counters, source generations, and spatial buckets. A successful edit checks
the affected maps, records, adjacency, values, and bucket membership before a
constant-time commit. An early return or failed local check replays the undo
journal in reverse and restores generations and next-ID counters; it does not
clone or swap the complete source.

`RoadNetworkSource::validate()` remains the heavyweight structural validator,
and `validate_spatial_index()` reconstructs and compares the complete index.
Tests, imports, and diagnostics use those full checks periodically. The Release
interactive path always performs local validation but does not repeat an O(N)
full validation for every placement. One placement, including all of its
intersection splits, is one transaction and emits its created, replaced, and
removed stable IDs directly to rendering and traffic invalidation.

## Routing rebuild contract and generations

`RoadNetwork::compile()` is the checked boundary for imported, loaded, or
otherwise untrusted sources. `RoadNetwork::compile_trusted()` is for sources
whose mutations succeeded through the validated source APIs; it omits the
duplicate full-source scan while retaining compact-ID range checks. Both paths
sort by stable IDs and must produce the same CSR hash. A reusable compile
workspace retains sorting, source-to-routing mapping, and adjacency scratch
capacity across rebuilds. Straight and polyline lengths are accumulated
without constructing a temporary centerline; curves retain deterministic
tessellation.

The source topology generation is `RoadNetworkSource::topology_version()`, the
routing generation is `RoadNetwork::revision()`, and the latest traffic
assignment records the routing revision it consumed. Runtime road geometry is
committed immediately. Routing rebuild is debounced for two complete frames
after the latest edit, so rapid edits coalesce into one trusted full rebuild;
assignment follows only when routing and source generations match. During the
stale interval selection and rendering continue to use stable
`RoadSegmentId`s and the previous known-valid CSR. New or changed traffic
metadata is neutral until reassignment, and compact routing IDs are never
mixed across generations.

## Terrain elevation prototype

Road topology remains two-dimensional. `RoadElevationMode::FollowTerrain` derives a transient elevation profile by sampling each deterministic centerline point; `Fixed` uses the segment's explicit elevation endpoints and may interpolate a linear profile. Both modes record terrain pages so structural state can be locally re-evaluated. Grade-separated segments retain their topology semantics and receive the existing prototype visual offset above either base profile. Routing cost continues to use horizontal centerline length in this phase, so adding terrain does not silently change assignment calibration.

The profile reports mean and maximum absolute grade (`elevation change / horizontal distance`) and classifies prototype thresholds as acceptable (up to 8%), steep (up to 15%), or extreme. Zero-length horizontal pieces are skipped safely. These are diagnostics, not final placement rejection rules. The profile also records the terrain page coordinates it sampled, providing a local future invalidation query for terrain editing without a generic dependency graph.

At-grade roads meeting at one source node sample the same world coordinate and therefore share the same junction elevation. Road ribbons retain the existing horizontal centerline frame and apply sampled centerline elevation to both sides, avoiding orientation flips. Flat terrain produces the previous zero-height ribbons. Follow-terrain profiles densify each source-centerline interval to at most two world units (or the terrain sample spacing when larger), while fixed-elevation profiles preserve the source points and support endpoint interpolation. Terrain sampling is local to those profile points and does not scan terrain or rebuild CSR. These are full uncached profile builds; page-version dependencies are recorded for local invalidation.

## Terrain edits and road construction diagnostics

`RoadTerrainDependencyIndex` stores each terrain-following road's sampled page set and a deterministic reverse `TerrainPageCoord -> RoadSegmentId` index. A changed brush performs lookup from only its changed pages, refreshes only those elevation profiles, and marks only their persistent road-render pages. Created/replaced/removed source segments update this index directly; it is deliberately not a generic dependency graph.

Refreshed profiles report horizontal and 3D lengths. A terrain-only change updates matching CSR edges through the stable segment-to-edge index, scaling prototype free-flow cost by `3D length / horizontal length`. `cost_capacity_revision` increments once for the batch while topology `revision` and adjacency remain unchanged. Assignment can therefore be invalidated without a CSR topology rebuild.

`RoadConstructionDiagnostic` separates sampled terrain height from desired road height. Follow-terrain desired height initially equals terrain. Fixed mode is the prototype constant vertical profile used to exercise earthwork and structure classification. Cut/fill integrates the trapezoidal height difference along the centerline times prototype road width; the quantities are abstract volume-like units. It also reports maximum cut/fill depth and a diagnostic difficulty proxy based on length, earthwork, and grade.

Prototype advisory thresholds classify maximum desired grade up to 8% as normal and up to 15% as steep; higher values require intervention. The diagnostic reports the minimum horizontal transition length that each sampled elevation step would need to meet the normal-grade threshold, but it does not generate switchbacks or rewrite alignment. A continuous desired-minus-terrain span at least 1.0 high and 2.0 long is a bridge candidate, while the corresponding negative difference is a tunnel candidate. These values are test parameters, not final balance, and classification does not alter crossing topology or force placement rejection.

The Release `terrain_edit` workload at 100K roads measured a one-page edit at 0.036 ms mutation, 0.063 ms terrain mesh, 0.108 ms reverse lookup, 1.49 ms elevation refresh for 1,190 roads, 0.10 ms cost-only update, and 3.34 ms road render refresh: 5.54 ms visual-ready total versus the 126.75 ms full elevation reference. A 60-page edit touched 68,817 roads and took 276 ms, demonstrating scaling with the affected local population rather than a fixed world scan.

```text
metroplex_benchmark terrain_edit 1000 --json
metroplex_benchmark terrain_edit 10000 --json
metroplex_benchmark terrain_edit 100000 --json
```

## Vertical profiles and structural spans

Road horizontal alignment remains independent from its vertical profile. A
`RoadSourceSegment` may follow terrain or use a fixed linear profile between
`fixed_elevation` and `fixed_elevation_end`. Structural classification derives
deterministic distance-based spans from the constructed profile and terrain.
Bridge and tunnel spans retain the same stable segment ID, directed CSR edges,
intersection rules, and 3D cost semantics. They are rendering/construction
state, not routing authority. Thresholds and geometry are prototype values;
structural span caches are not yet serialized.
# Persistence boundary

Road source nodes, stable segment IDs, geometry, profiles, and topology/cost
versions are authoritative. Spatial indexes and CSR routing data are rebuilt
from the source after load; their hashes are checked by the save/load
benchmark.

# Transport

The transport prototype is an aggregate pipeline: mobility demand generates
sparse passenger/freight OD flows, network assignment routes those flows
through a compact CSR road graph, congestion assignment computes bounded BPR
costs, and `AggregateTransportDemand` publishes jobs-housing, accessibility,
commute burden, traffic volume, and V/C feedback. It does not simulate
individual vehicles or commuters; see
[`docs/TRANSPORT.md`](../../docs/TRANSPORT.md).

Future detailed traffic must consume these aggregate flows without becoming a
second authority for population, jobs, or trade.

Built-in road profiles now resolve through the Phase 1 corridor compiler in
`engine/corridor`. `RoadProfile` remains the legacy save/API key, while compiled
runtime corridor data is the single source for default width, directional
capacity, free-flow cost, visual style, and zoning access. The compact CSR graph
remains direction-aggregated and is deliberately not expanded to one edge per
lane.

Phase 2 can compile the CSR with explicit, non-persistent per-segment corridor
bindings. Only `VehicleLane` bands contribute to each direction's aggregate;
sidewalk, median, and shoulder bands remain available in the runtime cross
section but do not become routing edges. A bound edge receives aggregate
capacity, maximum speed, mode mask, lane count, and corridor content hash.
Legacy unbound edges retain their stored capacity and cost overrides.

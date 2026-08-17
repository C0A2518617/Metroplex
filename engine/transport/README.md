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

Phase 2 can compile the CSR with explicit per-segment corridor runtime
bindings. Only `VehicleLane` bands contribute to each direction's aggregate;
sidewalk, median, and shoulder bands remain available in the runtime cross
section but do not become routing edges. A bound edge receives aggregate
capacity, maximum speed, mode mask, lane count, and corridor content hash.
Legacy unbound edges retain their stored capacity and cost overrides.

Phase 3A uses the same derived binding to select the segment sweep cross
section. Phase 3.5 persists its stable source as corridor asset UUID plus pinned
revision in a separate save section and embeds all used definitions. It never
persists runtime IDs or pointers, and leaves `RoadSourceSegment` unchanged.
Format 14/15 saves migrate legacy profiles to built-in corridor revision 1.

Phase 3B keeps junction rendering out of each segment mesh. An independent
node cache derives bounded cutbacks and a deterministic footprint from all
connected runtime corridors, then clips only the affected segment sweeps and
publishes the node mesh into the paged renderer. Lane endpoints and possible
movements are retained as render/runtime metadata; the routing CSR remains the
same direction-aggregated graph.

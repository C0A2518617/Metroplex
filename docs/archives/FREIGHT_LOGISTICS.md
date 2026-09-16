# Freight / Logistics

Metroplex models freight as aggregate goods flow between chunks. It does not
create one agent per item, truck, shipment, or warehouse. The simulation truth
is category-level demand, supply, unmet demand, surplus, inventory, gateway
flow, and sparse freight OD flow.

## Goods and production

The aggregate categories are Consumer, Industrial Input, Industrial Output,
and Bulk. Household and commercial activity create demand; industrial activity
creates production potential. Realized production is limited by employment,
productivity, infrastructure, delayed logistics access, and external supply
conditions.

Each chunk exposes supply, demand, unmet demand, surplus, imports, exports, and
category constraint diagnostics. Local supply is consumed first. Remaining
quantity is allocated to nearby and top-supply candidates, followed by finite
external gateways.

## Freight OD and routing

Every non-local shipment is represented by a `FreightODFlow` containing origin,
destination, sector, quantity, and generalized network cost. Candidate
generation is bounded by a spatial radius and a deterministic top-supply set;
it never constructs a dense O(N²) origin/destination matrix. The
`freight_candidate_pairs_evaluated` metric makes the work visible in benchmark
reports.

Freight route cost uses the current road network topology and edge free-flow
costs, with a persisted aggregate congestion multiplier. This keeps costs
consistent across save/load continuation while still coupling freight to
shared passenger/freight road capacity. Freight is converted to
road-equivalent flow and assigned through the same congestion model as
passenger demand.

Disconnected origins, destinations, and gateways are excluded from allocation
and produce explicit `DisconnectedGateway` or shortage constraints. Freight
accessibility and generalized logistics cost feed back into industrial and
commercial realization through smoothed delayed inputs.

## Gateways and external economy

Gateways have enabled state, import/export capacities, external demand,
handling costs, and network connection points. External economy indices scale
consumer demand, goods supply, and gateway throughput. Inbound flow, outbound
flow, capacity utilization, and gateway capacity residuals are recorded for
diagnostics; capacity is never silently infinite.

## Inventory and conservation

Unshipped goods can carry over in a per-chunk inventory buffer. The accounting
identity is checked every goods update:

`production + beginning inventory = local use + internal shipment + export + ending inventory + loss`

Inventory capacity, carryover, and bounded loss are configurable. The
`inventory_conservation_residual` metric and runtime invariants catch negative,
non-finite, or double-counted quantities.

## Cadence, persistence, and diagnostics

`update_period` controls goods and freight recomputation. Non-update ticks keep
the previous state; update ticks refresh OD allocation, gateway flow,
inventory, constraints, and delayed feedback. Save format 12 persists all
generation state required for deterministic continuation, including category
state, inventory, sparse OD, gateway state, and diagnostics.

Home/End goods overlays show production, demand, unmet demand, freight
intensity, logistics access, and import/export intensity. Transport overlays
show passenger accessibility, commute burden, freight road-equivalent volume,
combined traffic, and V/C. These are aggregate visual diagnostics, not truck
agents.

## Extension points and validation

The gateway interface is the extension point for ports, airports, rail yards,
freight centers, warehouses, and future multimodal legs. Current routing uses
the road freight representation and preserves deterministic ordering.

The save/load benchmark reports goods supply/demand/unmet, imports/exports,
freight flow, average logistics cost, accessibility, gateway V/C, OD count,
and candidate evaluations. A representative command is:

```text
build\release\bin\metroplex_benchmark.exe save_load 100000 --population 100000 --chunks 64 --ticks 16 --json
```

Long-run stability is checked with the same benchmark after extending the tick
count (the target scenario is 10,000 ticks). The report must show finite
quantities, conservation residual near zero, bounded candidate work, and
matching uninterrupted/save-load continuation hashes.

## Known limitations

Goods categories are aggregate diagnostics rather than a full production-chain
model. Warehouse placement, rail, port, and airport legs remain extension
points. Current freight assignment is road-based; gateway handling is modeled
as capacity and cost rather than detailed terminal operations.
# Freight, logistics, and external connections

## Regional aggregate logistics layer

`freight::LogisticsSystem` extends the existing goods-flow model with four
persisted commodity accounts: consumer/food goods, industrial inputs,
manufactured output, and bulk/construction material. Each chunk records
production, demand, inventory, imports, exports, shortage, logistics cost, and
availability. Stable supply/deficit queues create aggregate OD flows; individual
trucks, wagons, cargo items, or consumers are never authoritative state.

External connections have stable IDs, map chunk, import/export capacities,
generalized cost, external demand, and a mode. Road and rail are operational in
this phase. Port and airport values are valid extension records but intentionally
use the representative road feeder until detailed maritime/air operations are
implemented. External capacity is finite and shared across commodities.

Internal freight selects road or rail from generalized cost and residual modal
capacity. Road cost consumes a bounded congestion input. The resulting road
freight volume is economic truth; `representative_vehicle_units` is capped and
exists only to drive future visuals. Supply accounting enforces:

```text
carried inventory + production + imports
    = consumption + exports + closing inventory
```

Shortage and logistics cost are published as bounded external-economy signals.
Imports and exports change availability and throughput but do not mint a city
money stock. Industrial and commercial consumers can use the per-chunk
availability/cost outputs for profitability, construction, land-value, and
employment feedback.

State capture includes configuration, connections, commodity chunks, aggregate
flows, connection throughput, cadence, and state hash. Restore rejects invalid
connection/chunk references, duplicate IDs, non-finite or negative quantities,
invalid enums, impossible utilization, and hash mismatches. Flow construction
is deterministic because chunk/category/connection traversal is ordered.

The phase benchmark is `metroplex_core_benchmark freight <chunks> <population>
<ticks>`. Memory and routing work scale with chunks and aggregate flows, not
population.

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

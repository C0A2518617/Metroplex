# Aggregate goods flow

Goods are simulated as an aggregate commodity, not as individual items or
trucks. Industrial property creates production potential; realized production
is constrained by delayed logistics access and infrastructure. Households and
commercial property create demand. Allocation is deterministic and sparse:
local supply is matched first, followed by bounded nearby/top suppliers, then
finite external gateways.

The goods quantity ledger is separate from freight traffic. Every non-local
shipment becomes a `FreightODFlow`; the shared passenger/freight assignment
converts that quantity to road-equivalent flow and applies the same BPR/MSA
congestion model as commuting traffic.

Each chunk exposes production, demand, supplied, unmet demand, surplus, local
and regional supply shares, imports/exports, freight cost, and delayed
industrial/commercial logistics access. `LandUseLogisticsInput` feeds those
delayed values back into commercial and industrial property realization, so a
permitted site can remain vacant when goods demand or logistics access is weak.

Gateways have independent import/export capacities, external demand, costs,
and enabled state. Disconnected gateways contribute no supply. Goods are also
reported in four aggregate categories: Consumer, Industrial Input, Industrial
Output, and Bulk. Each chunk keeps an inventory buffer and conservation
residual so production, shipments, local use, exports, carryover, and loss are
not double-counted.

The save format stores goods state, category diagnostics, inventory, gateway
definitions, sparse freight OD, and delayed logistics inputs; format version
11 is required for deterministic continuation. Freight route cost uses the
road network and a bounded candidate set, rather than a dense origin/destination
matrix. `freight_candidate_pairs_evaluated` is exposed for scaling checks.

The visual debug overlays are available with Home/End: production, demand,
unmet demand, freight intensity, logistics access, and import/export
intensity. Transport PageUp/PageDown overlays include commuter accessibility,
commute burden, freight road-equivalent volume, combined traffic, and V/C.

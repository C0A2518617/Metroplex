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
and enabled state. Disconnected gateways contribute no supply. The save
format stores goods state, gateway definitions, sparse freight OD, and the
delayed logistics inputs; format version 7 is required for deterministic
continuation.

The visual debug overlays are available with Home/End: production, demand,
unmet demand, freight intensity, logistics access, and import/export
intensity. Transport PageUp/PageDown overlays include commuter accessibility,
commute burden, freight road-equivalent volume, combined traffic, and V/C.

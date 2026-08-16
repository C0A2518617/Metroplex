# Population-Coupled Utilities

The population-coupled utility loop is an aggregate service system. Population
remains authoritative in `ChunkWorld`; utilities do not create a second person
ledger and never allocate per-person plumbing state.

## End-to-end flow

```text
Chunk PopulationAggregate
        -> water demand
        -> capacity/connection constrained water delivery
        -> chunk water service ratio
        -> delivered water * return fraction
        -> sewage collection
        -> treatment capacity
        -> chunk sewage statistics
```

The prototype utility interval is one aggregate demand unit per person per
utility update. The default sewage return fraction is `0.8`. These are
simulation units, not liters or real-world engineering values.

`chunk_utility_node_id(ChunkCoord)` is a deterministic stable mapping used by
the prototype endpoint layer. It is an implementation mapping, not a permanent
rule that every future chunk must own exactly one pipe node. Population demand
is rebuilt from current `PopulationAggregate` values; a zero-population chunk
has zero demand and zero sewage generation.

## Water service

`PopulationUtilityLoop` clears and rebuilds aggregate demand records, solves
`WaterNetwork`, and stores per-chunk:

```text
water_demand
water_delivered
water_service_ratio
Served / PartiallyServed / Unserved
```

Delivery is clamped by demand and can never exceed available source output or
residual pipe capacity. Disconnected endpoints receive no delivery. Service
shortage is smoothed into reliability and shortage duration. Housing, property
viability, land value, and delayed health outcomes consume these signals;
population remains authoritative.

## Sewage service

Sewage generation is derived only from actual delivered water:

```text
sewage_generated = water_delivered * sewage_return_fraction
```

The sewage graph then reports collected, treated, and unhandled quantities.
The current no-storage conservation rule is:

```text
generated = treated + unhandled
```

Collection connectivity/capacity and treatment capacity can independently
produce unhandled sewage. Water service is unchanged by a treatment outage.

## Cadence and generations

The loop supports a configurable solve period in world ticks. It solves early
when population demand, water-network generation, or sewage-network generation
changes, otherwise the previous service state remains visible until the next
period. Metrics expose solve count, last solve tick, service-state age, and
maximum observed age. Derived service state is disposable and not serialized.

The integrated benchmark is:

```text
metroplex_benchmark integrated_utility 10000000 --chunks 4096 --ticks 128 --utility-period 8 --json
```

It includes population demand derivation, water solve, sewage generation,
sewage solve, source-outage and treatment-outage checks, memory, conservation,
and cadence statistics. The existing `water` and `sewage` workloads remain
network-only scale tests.

The interactive debug application also creates a small four-chunk `ChunkWorld`
and automatically registers those chunk utility endpoints. `V` places a water
source, `K` places a sewage treatment facility, and `U`/`Y` connect water or
sewage pipes. Selecting a chunk endpoint makes that infrastructure serve the
real aggregate population. `P` increases the selected chunk population by 100,
which exercises demand invalidation; the service result is logged with chunk
count, demand, delivery, and sewage statistics. Manual non-chunk nodes remain
available as fixtures.

Allocation uses deterministic breadth-first route trees and capacity-aware
greedy flow. The common one-source/many-demand and many-generation/one-treatment
shapes share route work; the latter also uses a single-sink candidate order so
large aggregate sewage solves do not allocate a temporary path for every
candidate scan.

Reported utility memory includes vector capacities, chunk service state, result
vectors, and an estimate for hash-index storage; it is an implementation
diagnostic rather than a serialized-format size.

Power debug bindings are `I` for a generic generator and `M` for power-line
placement. Power service is logged with population, demand, generation,
delivery, unserved power, island count, and served population. The prototype
does not yet draw final power lines or generators as world assets.

## Aggregate power

`PowerNetwork` is a separate aggregate network. Population is always the base
authority for residential demand. When an `AggregateEconomy` is supplied, the
published services and manufacturing employment values add simple economic
demand:

```text
residential = population * 1.0
services = services employment * 0.25
manufacturing = manufacturing employment * 0.30
```

These are abstract power units per utility interval, not MW/MWh. Generators
dispatch in stable ID order through enabled bidirectional lines. Line capacity
and connectivity constrain delivery; no AC load flow, voltage, frequency, or
loss model is present. Islands are identified by the minimum stable node ID,
and surplus capacity in one island cannot serve another.

Power exposes per-chunk demand, delivered power, unserved power, service ratio,
category, and island ID. The same dirty/cadence model is used as water/sewage:
population or economy demand changes, generator/line changes, and the maximum
refresh interval trigger a solve. `power` and `combined_utility` benchmark
workloads report dispatch, islands, outages, timing, memory, and deterministic
state hashes.

The utility modules publish bounded service signals. Housing and property
markets apply utility constraints to development and realized employment,
while CivicOutcome applies a delayed health-target penalty. These consumers do
not create a second population ledger.

## Economy service publication (experimental)

The utility loops publish compact chunk service ratios for the aggregate
economy. They do not own or mutate economic state:

```text
Power  : delivered / demand
Water  : delivered / demand
Sewage : treated / generated
```

Each ratio is clamped to `[0, 1]`. A chunk with zero demand receives `1.0` for
that service, and a chunk with zero sewage generation receives `1.0` sewage
service. This avoids creating an artificial penalty for an unused utility.
Treatment shortage is therefore independent from water delivery: water can be
fully delivered while sewage service is below `1.0`.

`PopulationPowerLoop` and `PopulationUtilityLoop` expose their latest service
state and service age. The economy consumes the latest completed result, so a
solve cadence such as eight ticks intentionally produces stale-but-valid input
between solves. Service generation/age is diagnostic metadata and does not
create a second demand authority. This phase does not feed reduced economic
production back into utility demand directly.

No pressure hydraulics, pumps, final utility UI, or dynamic flooding is
implemented. Capacity, coverage, reliability, health feedback, and savegame
state are documented in `docs/WATER_SEWAGE.md`.

## Integrated five-service infrastructure layer

`utilities::UtilitySystem` is the chunk-scale coordination layer for electricity,
water supply, sewage, solid waste, and telecommunications. It keeps coverage and
capacity independent, accounts for construction/operating/maintenance costs, and
publishes demand, supply, utilization, shortage, coverage, reserve margin, and
operating cost for every service. Electricity demand is split into residential,
commercial, industrial, civic, and rail/transit classes. Water treatment is
bounded by source availability; sewage and waste each require both collection
and processing capacity. Waste that is not processed becomes a bounded,
persistent aggregate backlog rather than per-person garbage objects.

Facilities and chunks are evaluated in stable ID/index order. Work is
`O(chunks * active facilities)` for coverage plus `O(chunks)` allocation and is
independent of population magnitude. Service ratios are smoothed and the
economic modifier has a configurable floor, preventing shortage feedback from
collapsing the city in one update. The existing aggregate economy consumes the
power/water/sewage ratios, and municipal finance can consume the combined
operating and maintenance cost.

`UtilityPersistentState` contains configuration, facilities, chunk service,
waste backlog, cadence, and the authoritative hash. Restore rejects duplicate
IDs, invalid references, non-finite values, out-of-range ratios, and hash
mismatches. Solver scratch data and wall-clock timings are not persistent.

The phase benchmark is `metroplex_core_benchmark utilities <chunks> <population>
<ticks>`; required scale points are 1K, 4K, and 16K chunks. The 10M and 100M
population cases allocate no population-sized state.

Office activity contributes through dedicated water and power coefficients in
the population utility loops. The network retains its historical aggregate
non-residential service bucket for compatibility, while Office demand remains
authoritative in the economy and utility demand inputs and is included in
water/sewage/power totals.
# Persistence boundary

Water, sewage, and power save source topology, stable IDs, capacities,
network generations, and population service snapshots. Network lookup maps
and solver workspaces are rebuilt. Scheduler generations and service age are
retained because they affect the next solve tick; wall-clock solve timings
are not saved.

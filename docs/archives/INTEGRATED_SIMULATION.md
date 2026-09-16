# Integrated Simulation / City Lifecycle Validation

Metroplex's integrated validation path is the `lifecycle` workload in
`metroplex_benchmark`. It runs the existing authoritative systems in one
deterministic loop and applies scheduled interventions without replacing the
simulation with scenario-specific constants.

## Running scenarios

```text
metroplex_benchmark lifecycle 10000000 --population 10000000 --chunks 1024 --ticks 10000 --scenario "Baseline Growth" --json
metroplex_benchmark lifecycle 10000000 --population 10000000 --chunks 1024 --ticks 10000 --scenario all --json
```

The runner accepts initial population, chunk count, duration, seed, and a
scenario name. `--scenario all` executes the standard set:

`Baseline Growth`, `Mature Stable City`, `Housing Boom`, `Economic Recession`,
`Industrial Decline`, `Infrastructure Constraint`, `Traffic Crisis`,
`Freight Crisis`, `Fiscal Crisis`, `Boom-Bust-Recovery`, and
`Regional Divergence`, and `Long-Term Equilibrium`.

Each result reports population growth, unemployment, housing vacancy, road
V/C, freight cost, water/sewage shortage, power unserved demand, fiscal
stress, cash, regional land-value gap, construction/redevelopment outcomes,
memory estimate, authoritative state hash, replay hash, and PASS/FAIL reason.

## Ownership and update order

The integrated tick is deliberately explicit:

1. Previous transport accessibility and freight feedback are published to the
   economy.
2. Scheduled external conditions and the economy update run.
3. Housing markets update.
4. Transport demand and passenger accessibility update.
5. Goods flow, freight OD, gateway constraints, and logistics feedback update.
6. Migration and housing reconciliation run.
7. Water, sewage, and power solve at their configured cadence.
8. Infrastructure service ratios are published to the economy.
9. Land value and generalized land use update.
10. Civic services update.
11. Building Development evaluates pressure, viability, construction,
    decline, abandonment, and redevelopment.
12. Outcomes and municipal finance update.

This ordering creates explicit one-tick feedback delays where a subsystem
consumes the previous interval's result. No renderer projection owns
simulation capacity.

## Scenario interventions

Interventions are scheduled over the middle 40% of a run and released during
the final 40% where applicable.

| Scenario | Intervention | Expected observable response |
|---|---|---|
| Baseline Growth | normal external economy and infrastructure | stable growth / construction |
| Mature Stable City | normal demand with lower capital availability | bounded vacancy and stock churn |
| Housing Boom | higher consumer demand, labor, and capital | higher pressure, V/C, and construction |
| Economic Recession | lower consumer/industrial demand and capital | weaker activity and higher unemployment |
| Industrial Decline | lower industrial demand and export capacity | lower industrial viability and freight-linked pressure |
| Infrastructure Constraint | water, sewage, and power capacity at 20% | utility shortage and development constraint |
| Traffic Crisis | road segment capacity at 16% | high V/C and accessibility stress |
| Freight Crisis | gateway capacity at 8% | higher logistics cost and industrial constraint |
| Fiscal Crisis | low taxes plus scheduled capital spending | cash drawdown and fiscal stress |
| Boom-Bust-Recovery | boom shock followed by normalization | construction pressure followed by stabilization |
| Regional Divergence | second region receives lower access and land inputs | persistent regional land-value gap |
| Long-Term Equilibrium | no scheduled shock; normal external conditions | finite, bounded, repeatable long-run state |

The intervention code uses public system mutation APIs (network capacity,
gateway capacity, utility capacity, tax rates, external inputs). It does not
write private state or bypass validation.

## Stability and determinism

Every tick checks the world, economy, housing, land use, land value,
transport, goods, building, utility, civic, and finance invariants. Numeric
outputs are required to remain finite and within each subsystem's declared
bounds. The runner also performs:

- deterministic replay with the same scenario, seed, build, and duration;
- a midpoint binary save/load and continuation;
- final authoritative hash comparison between replay and saved continuation.

The smoke scenario is registered with CTest as
`metroplex_lifecycle_smoke`. A failure reports whether the cause was an
invariant violation, an unobservable intervention, a replay mismatch, or a
save/load failure.

## Units and cadence

Population, households, jobs, and goods remain aggregate quantities. Currency
values are simulation units per configured accounting period. Road V/C is
road-equivalent flow divided by edge capacity. Freight cost is the goods flow
logistics cost for the current interval. Utility shortage metrics are current
solve quantities, not population counts.

The current integrated fixture uses the existing subsystem cadences: transport
and freight every tick, housing/land use/building at their configured periods,
and utility solves at an eight-tick period. This is intentionally different
from the visual application's frame loop.

## Limitations

The integrated runner is an aggregate lifecycle validator, not a final city
game. It does not add public transit, weather, seasons, politics, individual
citizens, individual vehicles, procedural facade generation, detailed banking,
or parcel-level construction procurement. The current 16K/64K measurements
are therefore subsystem scaling checks; the full closed loop should be run at
those sizes only after a machine-specific time budget is chosen.

The memory value is a deterministic simulation-state estimate from owned
vector capacities and selected subsystem states. It is not a process RSS
measurement and intentionally excludes allocator fragmentation, executable
image, GPU resources, and OS caches.

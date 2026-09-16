# Civic Services

Metroplex currently models four aggregate public services: Fire, Police, Healthcare, and Education. The system is intentionally chunk-based. It does not create an agent or a path query for every resident.

## Authoritative state

`CivicFacility` is the authoritative facility record. Each record has a stable ID, service type, chunk location, enabled flag, archetype, and raw capacity. Facility records are sorted by stable ID before a solve so that insertion order cannot change results. The civic persistent section stores the facility records, configuration, per-chunk results, diagnostics, summaries, generations, scheduler state, and network fingerprints.

The per-chunk arrays are:

- `demand`: service requirement derived from population, children, employment, developed land, industrial share, and built capacity.
- `coverage_ratio`: reachable-demand potential. It is computed from road travel impedance only and does not consume capacity.
- `accessible_capacity`: effective capacity reachable from the chunk before this solve's allocation pass.
- `delivered`, `unmet`, and `service_ratio`: capacity-constrained service delivery.

These fields must not be collapsed into one attractiveness or service score. A fully reachable district can have low service ratio when facilities are undersized. A district can have spare city-wide capacity and still have zero coverage when the road graph is disconnected or the travel-cost limit is exceeded.

## Demand and accessibility

Demand is derived once per civic solve from existing aggregate systems. Population and child population come from `ChunkWorld`; employment comes from `AggregateEconomy`; developed land, use shares, and built capacity come from generalized land use. If child population is not available, Education uses its configured fallback fraction of population.

Accessibility uses `transport::RoadNetwork` CSR adjacency and `map_chunks_to_network`. For each service, enabled facilities are multi-source seeds. A bounded Dijkstra-style search propagates free-flow edge costs and keeps the deterministic top-K facility labels per routing node. A label is discarded after the service-specific maximum travel cost. The current prototype deliberately uses free-flow travel cost; congestion feedback can be added without changing the coverage/capacity contract.

For a reachable facility with travel cost `c`, service-specific scale `s`, and exponent `p`, effectiveness is:

`exp(-(c / s)^p)`

Coverage combines independent reachable potentials as `1 - product(1 - effectiveness)`. This is a potential metric; it is not a promise that the demand is actually served.

## Capacity allocation

Allocation is deterministic: chunks are processed in stable world order and candidate facilities in travel-cost then stable-ID order. A facility can deliver at most its remaining raw capacity multiplied by the travel effectiveness. The consumed raw capacity is `delivered / effectiveness`. Multiple facilities may contribute to one chunk, and one facility may serve many chunks until its raw capacity is exhausted.

Every service summary reports total demand, raw capacity, accessible capacity, delivered, unmet, allocated capacity, unused capacity, and conservation/accounting residuals. Facilities with zero capacity or disabled facilities still participate in authoritative state but cannot deliver. No facilities, zero demand, severed roads, and isolated chunks are valid states.

## Update and invalidation

The default civic update period is eight ticks. A solve is requested by a period boundary, facility edit, demand fingerprint change, road topology revision, or road cost/capacity revision. Demand, accessibility, allocation, and statistics timings are reported separately. `service_state_age` is exposed so callers can distinguish a cached result from a freshly solved result.

## UI and diagnostics

The application provides service heatmaps and placement controls:

- F5: Fire
- F6: Police
- F7: Healthcare
- F8: Education
- Left click in a civic view: place a standard facility with prototype capacity
- Delete near a facility: remove it

The heatmap displays `service_ratio`, while the simulation state also exposes `coverage_ratio` and `accessible_capacity` for diagnostics. This makes it possible to see the important difference between “the road network can reach this district” and “the facilities have enough capacity to serve it.”

## Outcome handoff

Education and Healthcare service ratios are consumed by the delayed outcome
system described in [HUMAN_CAPITAL_HEALTH.md](HUMAN_CAPITAL_HEALTH.md).
Coverage, capacity, service delivery, and outcome stocks remain separate: a
reachable school or hospital can still be capacity-limited, and a service
improvement changes the target before it changes Human Capital or Health.

## Validation and persistence

`validate_invariants()` checks finite bounded ratios, delivered-not-above-demand, stable facility IDs, capacity conservation, demand accounting, and chunk/facility cardinality. Save/load includes a dedicated Civic section. Continuation validation compares `1000 ticks -> save/load -> 1000 ticks` against `2000 ticks` uninterrupted, including civic state hashes and compiled road/projection results.

Education and Healthcare outcome modifiers are published to the economy as a
bounded, delayed snapshot. Land value and migration are still separate
consumers. No downstream system should replace these fields with a single
civic-attractiveness variable.

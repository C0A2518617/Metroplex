# Water and Sewage Utilities

Metroplex models water and sewage as deterministic aggregate utility networks. The system is intentionally a capacity-and-connectivity model, not a fluid or CFD simulation.

## State and solve

Each network has stable node IDs, directed or bidirectional pipes, source/treatment facilities, and chunk-level demand or generation records. A solve builds a deterministic BFS route tree, orders sinks by stable ID, and allocates flow subject to:

- connectivity (coverage); and
- source, treatment, collection, and pipe capacity.

These are separate quantities. A connected district can still be capacity-short, while a facility with spare capacity cannot serve a disconnected district. `service_reliability` is delivered or treated demand divided by generated demand, while `disconnected_*` and `connected_components` expose topology problems.

Water demand is tracked as residential, commercial, and industrial categories. Water source capacity is limited by active treatment capacity when treatment facilities exist. Sewage tracks generated, collected, treated, uncollected, untreated, and unhandled amounts; collection and treatment capacity are separate.

## Feedback chain

`water/sewage -> chunk reliability -> housing/property viability -> land value and development -> economy`

Reliability is smoothed in `PopulationUtilityLoop`, and shortage duration increases health stress. Civic outcomes consume that stress as a delayed health-target penalty, so adding a school or hospital remains a stock-flow process and a water outage does not instantly rewrite health.

Residential development exposes `blocked_by_water` and `blocked_by_sewage`. Commercial and industrial property markets expose the same diagnostics and reduce realized employment when utility reliability is low. Industrial and commercial water demand is derived from employment/activity and production, not only population.

Utility operating cost is passed to Municipal Finance. Source, treatment, and pipe placement records capital expenditure in the interactive application. Utility state, topology generations, smoothing, demand inputs, and external health/market inputs are included in save/load state.

## Update order

The intended order is economy activity -> utility demand derivation and solve -> reliability/health stress -> housing and property markets -> goods flow and land value -> civic outcomes -> municipal finance. Topology changes increment a network generation and cause a dirty topology rebuild on the next solve. Repeated solves without topology changes reuse the same logical topology generation and remain deterministic.

## Diagnostics and benchmarks

The basic tests cover source outage, bottleneck, disconnected demand, sewage collection/treatment shortage, delayed health feedback, property constraints, persistence, and long-run finite-state checks. The utility-only synthetic benchmark avoids per-person objects:

```text
metroplex_benchmark utility_only 100000000 --chunks 65536 --json
```

This measures the 65K-node utility graph with a synthetic 100M population. It is the scalability check for the utility subsystem; full-city systems still use their own chunk-count budgets.

The current allocator is a deterministic aggregate approximation. It does not model pressure, pipe diameter hydraulics, water quality chemistry, storage timing, or continuous-time sewage transport. Those can be added later without changing the coverage/capacity contract.

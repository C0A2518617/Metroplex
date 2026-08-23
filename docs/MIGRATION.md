# Aggregate migration and residential location choice

Migration is an aggregate stock transition. A chunk stores population totals;
the simulation does not create one object per resident. On each migration update,
the system scores residential attractiveness from economy, housing affordability
and vacancy, employment accessibility, commute burden, civic outcomes, land
value, and local economic condition.

Internal relocation is generated only from bounded local candidates plus a small
global shortlist. This keeps destination selection sub-quadratic. Outbound
population is rate-limited by `maximum_outbound_fraction * relocation_rate`.
Inbound population is limited by housing receiving capacity. The difference
between desired and realized inbound population is reported as blocked
in-migration; a permitted zone with no demand therefore remains vacant.

External in-migration and out-migration are optional rates. External inflow is
also bounded by receiving capacity, so external demand cannot bypass the housing
market. Internal migration conserves population exactly; external changes report
their accounting separately.

Age, income, and employment cohorts for external arrivals are rounded against
the cumulative chunk population. This is important for starter cities, where
arrivals are commonly applied one person at a time: independent per-batch
rounding would otherwise classify every singleton outside the working-age
cohort. Aggregate-only saves containing the unmistakable legacy all-senior
profile are normalized once during load; detailed resident records are never
rewritten by this compatibility repair.

`MigrationChunkState` exposes desired, realized, blocked, and net migration,
housing constraint, employment accessibility, and jobs-to-housing ratio.
`MigrationTickMetrics` reports candidate work, same/cross-region flow, distance
proxy, external flow, and timings. The application exposes these as F21--F24:
attractiveness, net migration, blocked in-migration, and employment
accessibility/commute.

The migration input vector and all smoothing state are serialized. The
continuation contract is:

```
1000 ticks -> save/load -> 1000 ticks == 2000 ticks uninterrupted
```

Benchmark examples:

```
build\release\bin\metroplex_benchmark.exe migration 1000000 --chunks 1024 --ticks 1000 --json
build\release\bin\metroplex_benchmark.exe migration 10000000 --chunks 4096 --ticks 1000 --json
build\release\bin\metroplex_benchmark.exe migration 10000000 --chunks 16384 --ticks 1000 --json
build\release\bin\metroplex_benchmark.exe migration 10000000 --chunks 65536 --ticks 1000 --json
```

The output includes desired/realized/blocked population, external flow,
candidate pairs, same/cross-region flow, distance proxy, stability, exact
conservation, timing, and a deterministic state hash.

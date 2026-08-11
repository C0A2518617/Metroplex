# Migration attractiveness prototype

Metroplex's first population feedback stage is a delayed, internal-migration
prototype. It is disabled by default and is intentionally separate from the
economy: the economy publishes signals, `MigrationAttractivenessSystem` emits
sparse desired flows, and `ChunkWorld::apply_internal_migration` remains the
authoritative population mutation.

## Signals and score

For chunk `i`, the current score is bounded to `[0, 1]`:

```text
employment_i = clamp(local employment / local labor supply, 0, 1)
income_i     = clamp(0.5 + 0.5 * (local income / regional mean income - 1), 0, 1)
infra_i      = clamp(economy infrastructure condition, 0, 1)

raw_i = clamp(0.45 * employment_i + 0.30 * income_i + 0.25 * infra_i, 0, 1)
```

Income is the economy's household-income flow, not the population income-band
bucket. Infrastructure condition is consumed once as an explicit signal;
production and income already reflect its downstream effect, so the prototype
does not add a second production multiplier to the score.

The raw score is updated at the migration cadence. The effective score moves
toward it with separate recovery/degradation rates and a hysteresis deadband.
This makes an outage visible to migration after a delay instead of producing a
same-tick population jump.

## Candidate generation and flow limits

Each origin considers only a bounded Manhattan-radius neighborhood plus a small
global list of high-score chunks. Candidate work is therefore bounded per
origin rather than an all-pairs `O(N²)` scan. Candidate utility is:

```text
utility(i -> j) =
    max(0, effective_j - effective_i - migration_threshold)
    * exp(-distance_decay * distance(i, j))
```

Desired people are integer counts. Each migration update has an outbound cap,
each destination has an abstract receiving-capacity cap, and only the top few
destinations per origin are retained. These caps are a gameplay-neutral
prototype capacity proxy; housing and land use are deliberately not modeled
yet. External migration, births, deaths, and population creation are off.

The update interval is explicit: with `update_period = 32`, score smoothing and
flow generation happen on ticks `0, 32, 64, ...`; other ticks do no migration
work. A flow batch is generated from the pre-application snapshot and applied
atomically through the world API.

## Conservation and LOD

`ChunkWorld::apply_internal_migration` validates indices, rejects overspending a
source, reserves detailed destinations before mutation, and applies the same
transfer contract for all nine Hot/Warm/Cold endpoint combinations. Aggregate
transfers preserve age, employment, and income bucket totals proportionally;
detailed endpoints move records when detail is present. The world population
total must be identical before and after every internal batch.

The migration system reports requested and realized people, candidate pairs,
flow count, generation/application time, bidirectional churn, and the
conservation result. A failed validation does not silently create or destroy
population.

## Tests and benchmark

The test suite covers score bounds/determinism, equal-score no-flow, attractive
receivers, distance/capacity/rate limits, delayed cadence, conservation,
Hot/Warm/Cold cross-LOD transfers, a long fuzz loop, and the full population
invariant path.

The `infrastructure_feedback` benchmark now stages:

```text
Population -> Economy -> Utilities -> Infrastructure feedback
           -> Migration generation/application -> Population
```

It reports migration timing, desired/realized population, churn,
conservation, and initial/final population alongside the earlier outage and
recovery diagnostics. Symmetric global shocks may correctly produce zero
migration; a regional signal difference is required to create a directional
flow.

Release measurements on the development machine:

| Workload | Migration ms/tick | Combined ms/tick | Stable | Population conserved |
| --- | ---: | ---: | --- | --- |
| 10M / 1,024 / 128 | 0.037803 | 0.764596 | yes | yes |
| 10M / 4,096 / 128 | 0.182115 | 3.256540 | yes | yes |
| 10M / 16,384 / 128 | 1.073970 | 14.512018 | yes | yes |
| 10M / 4,096 / 512 | 0.182096 | 3.048744 | yes | yes |
| 1M / 256 / 50,000 | 0.009478 | 0.158828 | yes | yes |
| 100K / 64 / 100,000 | 0.002321 | 0.039943 | yes | yes |

The 10M / 4,096 / 512 combined shock reached a minimum infrastructure
modifier of `0.592704`. The benchmark's global outage cases are symmetric, so
their desired and realized migration are correctly zero; the directed regional
flow is covered by the unit/invariant suite. The long runs ended with exactly
their initial populations.

## Scope boundary

This is not a housing market, land-value model, demographic model, or external
migration model. The next layer may add housing/land-use receiving capacity and
then expose public-service feedback such as fire, police, and health.

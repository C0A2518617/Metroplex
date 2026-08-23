# Experimental Aggregate Economy Prototype

This document describes the current regional economy experiment. It is an architecture and numerical-behavior prototype, not a final Metroplex gameplay specification.

## Design principles

- Economy reads `world::PopulationAggregate` from `ChunkWorld`; detailed Hot population records are not an economy input.
- State is contiguous per chunk with exactly three sectors: Food/basic goods, Manufacturing/general goods, and Services.
- Local economy cadence and cross-chunk exchange are separate. A Warm/Cold chunk may skip production and demand recalculation, but an already-created trade flow is still cleared and accounted for.
- All-Hot mode is the current high-frequency reference. LOD mode uses Hot every tick, Warm every `warm_period`, and Cold every `cold_period`.
- Trade is a deterministic region-level reduction. Firm activity, household cohorts,
  and external demand are aggregate signals; this phase does not create individual
  firms, freight vehicles, pathfinding, currencies, debt, or detailed supply chains.

## Prototype tick order

For each locally scheduled chunk:

1. Read working-age population, employed population, households, and population count.
2. Allocate aggregate labor across the three sectors.
3. Produce goods from sector employment and productivity.
4. Generate aggregate household income from sector employment and price-adjusted wages.
5. Generate demand from households, income, and price.
6. Consume local supply, create inventory surplus or unmet demand, and adjust price gradually.
7. Exchange surplus and deficit across all chunks for each sector.
8. Validate finite values, non-negative stocks, labor bounds, and trade conservation.

Warm/Cold updates batch the elapsed local interval for production and demand flows. The public `production` and `demand` fields are per-tick rates; inventory and trade flows are stocks/flows for the batch interval.

## Employment, households, and firms

After the existing three-sector market update, `AggregateEconomy` derives a bounded
regional employment and household layer. It keeps three household cohorts (low,
middle, and high income) with labor-force participation, employment, unemployment,
wage income, disposable income, consumption capacity, housing-cost burden, and tax
burden. Population authority remains `ChunkWorld`; these cohorts are derived
diagnostics and do not duplicate or mutate population.

Firm activity is represented by seven aggregate industries: Office, Logistics,
Finance, Technology, Tourism, Resource Extraction, and Heavy Industry. Each chunk
reports commercial and industrial activity, jobs available/filled/vacancies, wages,
revenue, operating cost, profitability, viability, closure pressure, expansion
pressure, imports, and exports. `FirmInput` provides one-way signals from land value,
rent, accessibility, utility reliability, tax burden, and industry capacity. The
`ExternalEconomyState` supplies bounded regional demand, labor/goods supply, capital,
trade capacity, wage reference, interest, and currency signals.

The playable growable-building path additionally supplies derived
`JobCapacityInput` values from completed commercial, industrial, and office
buildings. These are physical job-slot limits, not persisted economy authority.
Industrial slots are split between Food and Manufacturing; commercial and office
slots feed Services. Labor is allocated from the citywide pool so a resident may
work in a different chunk. Employment remains bounded by both completed capacity
and available working-age population. Constructing a building creates no workers
by itself: it raises employment only while unemployed labor exists, and abandoned
or demolished buildings provide no jobs.

The layer is intentionally one-way and bounded: existing sector production, sales,
employment, housing, land value, civic, utility, and finance state feed the derived
household/firm diagnostics; those diagnostics do not directly mutate those systems.
`EconomyDiagnostics` exposes finite-state status, aggregate income/consumption,
firm revenue/cost, tax base, external trade, and dominant unemployment/growth
constraints. All new state is included in the economy hash and world-save format.

## Infrastructure service feedback (experimental)

The aggregate economy can consume the latest per-chunk Power/Water/Sewage
service snapshot. Utilities publish service state; they do not mutate sector
state. The feedback prototype is disabled by default in `EconomyConfig` so
existing economy runs retain their baseline behavior.

For each chunk, the service inputs are clamped to `[0, 1]` and interpreted as:

```text
power  = delivered power / power demand
water  = delivered water / water demand
sewage = treated sewage / generated sewage
```

Zero demand or zero sewage generation is a full-service result (`1.0`). The
combined condition is deterministic and monotonic:

```text
weighted = 0.50 * power + 0.30 * water + 0.20 * sewage
critical = min(power, water, sewage)
condition = min(weighted, 0.35 + 0.65 * critical)
```

The coefficients are experimental diagnostics, not calibrated urban economics.
Sector sensitivities are Food `0.55`, Manufacturing `0.85`, and Services
`0.50`. The sector target is:

```text
target = clamp(1 - sensitivity * (1 - condition), minimum_productivity, 1)
```

The effective modifier approaches that target with separate degradation and
recovery rates. Defaults are a `0.40` floor, `0.12` degradation rate, and
`0.05` recovery rate. Production uses exactly one multiplier:

```text
effective_productivity = base_productivity * effective_modifier
production_per_worker   = effective_productivity * sector_output_factor
```

Employment and population are not directly reduced in this phase. Sector and
regional diagnostics expose the instantaneous condition, service-weighted
target, smoothed modifier, and effective productivity. Regional values are
weighted by sector employment; empty chunks therefore do not dilute an active
sector's service result.

The economy consumes the previous completed utility snapshot at the start of
its tick. A utility solve may be stale; input generation and service age are
carried with the snapshot. The benchmark stages the loop as economy tick,
utility capacity changes/solve, service aggregation, then input publication
for the next economy tick. This prevents a same-tick economy/utility loop.

## Education, Health, and productivity

The delayed civic outcome system publishes one bounded Human Capital modifier
per sector and one Health modifier per chunk. Economy reads the last published
snapshot at the start of its tick:

```text
effective_productivity = base_productivity
                        * infrastructure_modifier
                        * human_capital_modifier[sector]
                        * health_modifier
```

The default sensitivities are intentionally modest and strongest for Services
(`0.10`), moderate for Manufacturing (`0.07`), and low for Food (`0.04`).
Health uses a common `0.08` sensitivity. Modifiers are bounded and centered at
the initial neutral stocks, so this phase does not double-count the existing
infrastructure feedback or directly remove workers/population. The one-way
stage boundary is: Economy -> Civic service -> delayed outcome stock -> next
Economy tick.

## Delayed migration feedback

The next experimental layer is documented in [MIGRATION.md](MIGRATION.md).
Economy remains read-only with respect to population: employment, household
income, and infrastructure condition are published as attractiveness signals.
The migration system smooths and hysteretically filters those signals, then
emits bounded sparse internal flows. Only `ChunkWorld` applies the flows, so
the economy cannot directly remove residents. The default is disabled until a
scenario explicitly opts into the feedback.

## Land-use integration

`GeneralizedLandUseSystem` reads aggregate Services and Manufacturing state.
Services demand/unmet demand becomes bounded Commercial development pressure;
Manufacturing demand/unmet demand plus production versus inventory becomes
bounded Industrial pressure. This does not create individual firms or
per-building jobs. Housing remains the Residential authority, so Commercial
and Industrial capacity cannot increase migration receiving capacity. A Mixed
visual building only represents the Residential and Commercial portions already
allocated by its chunk and does not duplicate either capacity.

## Ownership and accounting

| Quantity | Owner | Kind | Rule across LOD |
| --- | --- | --- | --- |
| Population/labor/employed | `ChunkWorld` | external stock/input | Economy reads it; it does not duplicate population authority |
| Sector employment/productivity/price | economy chunk-sector state | state | Updated only by the local economy cadence |
| Production/demand/sales | economy sector | flow | Generated only by a scheduled local update; stored as per-tick rates |
| Inventory | economy sector | stock | Local sales reduce it; unsold production increases it; never negative |
| Exports/imports | economy sector | transfer flow | Trade reduction removes exactly the exported amount and adds exactly the imported amount |
| Unmet demand | economy sector | diagnostic flow | Residual after local supply and cross-chunk imports; no backorders are created |
| Household income | economy chunk | derived flow | Derived from economy employment; distinct from population `income_band` |
| Household cohorts/disposable income | economy chunk | derived stock/flow | Three aggregate income cohorts; does not own population |
| Firm activity/jobs/revenue | economy chunk | derived stock/flow | Seven aggregate industries, bounded by `FirmInput` and external signals |
| External demand/import/export signals | economy aggregate | external input/flow | Clamped regional conditions; no per-agent or per-firm authority |

No economy quantity is silently discarded when a destination is Warm or Cold. Trade is processed independently of local cadence and uses a deterministic ordered reduction.

## Experimental safety rules

Prices are clamped to `[0.25, 4.0]`, productivity to `[0.25, 2.5]`, and aggregate flows to a finite prototype safety range. Every tick checks for NaN/Inf, negative stocks, invalid prices, and employment greater than labor supply. A trade conservation residual is reported by the benchmark.

## Benchmarks

```powershell
build\release\bin\metroplex_benchmark.exe economy 1000000 --chunks 1024 --ticks 1000 --seed 12345 --json
build\release\bin\metroplex_benchmark.exe economy 10000000 --chunks 4096 --ticks 1000 --seed 12345 --json
build\release\bin\metroplex_benchmark.exe economy 10000000 --chunks 4096 --ticks 10000 --seed 12345 --warm-period 4 --cold-period 16 --json
build\release\bin\metroplex_benchmark.exe economy 10000000 --chunks 4096 --ticks 10000 --supply-shock --shock-chunk 0 --json
build\release\bin\metroplex_benchmark.exe economy 10000000 --chunks 4096 --ticks 10000 --demand-shock --shock-chunk 0 --json
```

The JSON reports All-Hot and LOD timing, employment/production/inventory/demand/price/income/trade errors, phase timings, state hashes, memory, stability, and shock configuration. The `--threads` value is accepted and reported; this first economy implementation intentionally remains single-threaded until measurement identifies a useful independent phase to parallelize.

## Measured results

Local Release measurements on the development machine (single-threaded economy path):

| Scenario | All-Hot ms/tick | LOD ms/tick | Employment error | Production error | Inventory error | Demand error | Price error | Income error | Trade error |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1M / 1,024 / 1,000 | 0.333096 | 0.115397 | 0.000% | 0.000% | 99.9998% | 67.3019% | 79.4262% | 9.0639% | 98.7834% |
| 10M / 4,096 / 10,000 | 1.259907 | 0.463640 | 0.000% | 0.000% | 96.7291% | 67.0710% | 79.2720% | 9.0164% | 97.9755% |

Both runs reported stable state and finite/non-negative quantities. The 10M/4,096/10K run reported a maximum trade-conservation residual of `1.95e-9` units. The LOD path is substantially cheaper, but inventory and price fidelity are currently poor because the batched feedback converges to a low-inventory, price-floor regime. This is an observed prototype limitation, not a gameplay target.

Frequency sweep (1M / 1,024 / 1,000):

| Warm / Cold | LOD ms/tick | Production error | Price error | Trade error |
| --- | ---: | ---: | ---: | ---: |
| 4 / 16 | 0.125333 | 0.000% | 79.426% | 98.783% |
| 8 / 32 | 0.109503 | 0.000% | 79.426% | 99.371% |
| 16 / 64 | 0.103393 | 0.000% | 79.426% | 99.719% |
| 32 / 128 | 0.115896 | 2.709% | 79.426% | 99.880% |

Chunk scaling (10M / 1,000 / 4 / 16):

| Chunks | All-Hot ms/tick | LOD ms/tick | Economy state |
| ---: | ---: | ---: | ---: |
| 1,024 | 0.336438 | 0.117715 | 376,832 bytes |
| 4,096 | 1.362193 | 0.470694 | 1,507,328 bytes |
| 16,384 | 6.171802 | 2.370455 | 6,029,312 bytes |

Experimental constants and observed equilibrium behavior must not be promoted to gameplay rules.

## Known scope limits

The current model uses a region-level exchange reduction rather than neighbors or transport. It also keeps population aggregates static during the economy benchmark; population simulation remains a separate authoritative system and retains its own regression suite. The next useful measurement is a coupled population/economy run after the standalone economy invariants and LOD error curve are established.

## Fidelity and stability correction

The original benchmark exposed a batching-order error. Warm/Cold chunks were batching demand, sales, inventory, price, and trade together, so the same interval was cleared as one impulse. Price was then fed back from the batched result. The feedback drove most sectors to the price floor, inflated price-elastic demand, and produced a misleading near-zero inventory relative error because the All-Hot reference inventory was itself almost zero.

The corrected semantics are explicit:

- `production` and `demand` are per-tick rates.
- `inventory` is a carried stock. Each tick adds the current production rate, constrains sales by available stock, and retains unsold stock.
- `sales` is the realized per-tick flow; `unmet_demand` is the residual after local sales and imports.
- Warm/Cold cadence now batches labor, productivity, and production-target response only. Demand, income, sales/market clearing, inventory, price, and trade are evaluated every tick using the carried stock.
- Trade remains a deterministic proportional surplus/deficit reduction and reports a conservation residual. Conservation is not treated as fidelity: cumulative trade volume is also measured against All-Hot.
- `warm_substeps` and `cold_substeps` are explicit configuration parameters. They are retained for production-target experiments; the default `1/1` is the best measured Pareto point because the market loop is already tick-based.

The benchmark now emits checkpoints at `1, 100, 250, 500, 1,000, 2,000, 5,000, 10,000, 25,000, 50,000` when applicable, with sector fields for employment, production, demand, sales, inventory, price, income, imports, exports, unmet demand, and cumulative trade. It also emits Food/Manufacturing/Services attribution, stage attribution, price-floor/ceiling counters, and shock response extrema. Inventory error is normalized by the larger of reference stock, one percent of reference production, and one unit; this avoids treating a few units of numerical stock against a near-zero reference as a 100% economy failure.

Corrected Release measurement, 10M / 4,096 / 10,000 / seed 12345 / Warm 4 / Cold 16 / substeps 1 / 1:

| All-Hot ms/tick | LOD ms/tick | Employment | Production | Inventory | Demand | Price | Income | Trade | Max trade residual |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1.363254 | 0.996289 | 0.000% | 0.000% | 0.000% | 0.000% | 0.000% | 0.000% | 8.413% | 2.25e-9 |

The LOD path remains faster than All-Hot. The remaining cumulative-trade difference is caused by stale Warm/Cold production rates changing the timing of surplus/deficit transfers; the transfer itself remains conserved.

## Office employment

The aggregate economy has three firm sectors (Commercial, Industrial, and
Office) while the existing household Food/Services/Manufacturing sectors remain
unchanged. Office demand is a smoothed 0–1 index driven by high-skill labor,
population/income, access, business activity, land/rent cost, congestion,
utilities, and `FirmInput::office_tax_burden`. Office jobs and vacancies are
tracked separately and are included in total jobs and commuting destinations.
Office activity produces wages, output, viability, and a dedicated tax base; it
does not create goods exports or household-consumption supply.

Frequency and substep checks, 1M / 1,024 / 1,000:

| Warm / Cold | Substeps | LOD ms/tick | Inventory | Demand | Price | Trade |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 2 / 8 | 1 / 1 | 0.266505 | 0.013% | 0.001% | 0.002% | 5.699% |
| 4 / 16 | 1 / 1 | 0.259106 | 0.035% | 0.002% | 0.007% | 7.611% |
| 8 / 32 | 1 / 1 | 0.271121 | 0.229% | 0.014% | 0.043% | 116.268% |
| 16 / 64 | 1 / 1 | 0.260636 | 0.776% | 0.043% | 0.134% | 168.870% |
| 4 / 16 | 2 / 4 | 0.298247 | 0.026% | 0.002% | 0.006% | 5.658% |
| 4 / 16 | 4 / 8 | 0.340969 | 0.035% | 0.002% | 0.008% | 18.324% |

The first material divergence in the corrected run is the production-target/income path during the transient warm-up; at the 10K steady checkpoint the labor, production, demand, price, and income errors are below the target. Price clamp counts are reported because a bounded price is a safety mechanism, not evidence of fidelity.

Shock runs use the existing supply/demand shock flags and now report peak price, minimum inventory, production response, and peak tick for both LOD and All-Hot. Long-run 25K/50K checkpoints are available by increasing `--ticks`; the economy state remains finite and deterministic for the tested ranges.
# Persistence boundary

Economy saves sector ledgers, local update phase, infrastructure feedback
state, service age/generation, and stage totals. Performance timings are
diagnostic only and are excluded from the authoritative continuation hash.

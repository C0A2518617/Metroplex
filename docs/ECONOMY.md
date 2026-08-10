# Experimental Aggregate Economy Prototype

This document describes the current regional economy experiment. It is an architecture and numerical-behavior prototype, not a final Metroplex gameplay specification.

## Design principles

- Economy reads `world::PopulationAggregate` from `ChunkWorld`; detailed Hot population records are not an economy input.
- State is contiguous per chunk with exactly three sectors: Food/basic goods, Manufacturing/general goods, and Services.
- Local economy cadence and cross-chunk exchange are separate. A Warm/Cold chunk may skip production and demand recalculation, but an already-created trade flow is still cleared and accounted for.
- All-Hot mode is the current high-frequency reference. LOD mode uses Hot every tick, Warm every `warm_period`, and Cold every `cold_period`.
- Trade is a deterministic region-level reduction. There are no firms, freight vehicles, pathfinding, currencies, debt, or detailed supply chains in this phase.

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

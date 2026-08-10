# Performance budget

These are targets/goals, not achieved measurements.

## Minimum target PC

- CPU: 6 cores / 12 threads
- RAM: 16 GB
- VRAM: 4 GB

## Long-term game goals

- Typical large-region population: 10,000,000
- Target game RAM: `< 6 GB where practical`
- Target game VRAM: `< 2 GB where practical`

## Simulation LOD

- **Hot Chunk** — detailed simulation.
- **Warm Chunk** — simplified aggregate simulation.
- **Cold Chunk** — statistical-model-focused simulation.

These constraints are design goals and must be rechecked with representative benchmark data. They are not a claim that the current foundation reaches the targets.

## Prototype measurement

Run the chunk LOD comparison with:

```powershell
metroplex_benchmark chunks 1024 --population 10000000 --threads 12 --json
metroplex_benchmark chunks 4096 --population 10000000 --threads 12 --json
```

The command reports measured All-Hot versus Hot/Warm/Cold time, reduction percentage, records touched per tick, and separate detail, aggregate, metadata, manager, and working-set memory. These are local prototype measurements, not performance targets.

Latest local sample (Release build, 12 worker threads, 16 ticks):

| Scenario | All-Hot | Hot/Warm/Cold | Reduction | Detailed records/tick | Aggregate records/tick |
| --- | ---: | ---: | ---: | ---: | ---: |
| 10M / 1,024 chunks | 22.021113 ms | 0.063894 ms | 99.710% | 9,766 | 65 |
| 10M / 4,096 chunks | 22.232019 ms | 0.136406 ms | 99.386% | 21,978 | 262 |

These measurements demonstrate work reduction for this synthetic prototype; they are not representative game performance targets.

## Lookup and fidelity measurements

Measured on the local Release build (single-threaded lookup benchmark, one million lookups per pattern):

| Chunks | Sequential ns/lookup | Random ns/lookup | Failed ns/lookup | Index bytes |
| ---: | ---: | ---: | ---: | ---: |
| 1,024 | 5.308 | 8.034 | 3.112 | 28,672 |
| 4,096 | 6.563 | 13.940 | 4.347 | 114,688 |
| 16,384 | 8.796 | 16.997 | 4.446 | 458,752 |
| 65,536 | 15.673 | 48.688 | 4.056 | 1,835,008 |

The coordinate index is an `unordered_map<ChunkCoord, uint32_t>` over contiguous `Chunk` storage. The benchmark validates successful, failed, sequential, and randomized lookups with a checksum.

The population fidelity command uses the same seed for All-Hot reference and Hot/Warm/Cold approximate worlds. A local Release sample:

| Scenario | LOD ms/tick | All-Hot reference ms/tick | Population distribution error | Employment error | Detailed records touched | Aggregate records touched |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 10M / 1,024 / 1,000 ticks | 0.009621 | 0.245608 | 0.328560% | 0.316623% | 19,539,152 | 65,945 |
| 10M / 4,096 / 1,000 ticks | 0.033625 | 0.309196 | 1.324920% | 1.320354% | 31,845,104 | 264,961 |
| 10M / 4,096 / 10,000 ticks | 0.034422 | 0.319090 | 13.135660% | 6.286169% | 318,874,208 | 2,629,375 |

These are measured prototype results, not targets. They show the central trade-off: aggregate LOD is substantially cheaper, while long-running approximation error must be bounded by simulation rules or reconciliation policy before shipping. The fidelity JSON also includes state hashes and `reconstruction_population_preserved`.

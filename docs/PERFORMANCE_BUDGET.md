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

## Interaction / presentation measurement

Do not use Debug + DX12 debug layer as a performance baseline. Record the in-game overlay or `--perf-capture` / `--smoke-test` log from a Release build at 1920×1080, Graphics Medium, VSync off. Camera pan inside resident pages must not rebuild static terrain/road/building GPU geometry or full instance buffers. Water/hydrology must stream per page during pan/zoom; a full water rebuild when the camera stops is a hitch, not a feature. Target headroom is comfortably above 120 FPS on the minimum PC with VSync off (or VSync on a 120 Hz display) for close/block play. Metropolitan 128 km view uses aggregation (`--perf-scenario=metro`): 60 FPS target / 30 FPS hard floor with VSync off. See `docs/INTERACTION_PRESENTATION.md`, `docs/GPU_INSTANCING.md`, and `docs/METROPOLITAN_VIEW.md`.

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
| 10M / 1,024 / 1,000 ticks | 0.013327 | 0.271542 | 0.000000% | 0.159482% | 19,544,918 | 581,791 |
| 10M / 4,096 / 1,000 ticks | 0.052779 | 0.345836 | 0.000000% | 0.664643% | 31,782,006 | 2,327,095 |
| 10M / 4,096 / 10,000 ticks | 0.051573 | 0.355501 | 0.000000% | 2.015201% | 317,820,012 | 23,250,715 |

Frequency sweep at 10M / 4,096 / 10,000 ticks (primary population error was 0.000000% for every row):

| Warm / Cold period | LOD ms/tick | 1K employment error | 10K employment error | 10K income error |
| --- | ---: | ---: | ---: | ---: |
| 4 / 32 | 0.048411 | 0.664643% | 2.015201% | 5.515000% |
| 8 / 64 | 0.048042 | 0.598457% | 2.029121% | 5.515755% |
| 16 / 128 | 0.048345 | 0.619934% | 2.021271% | 5.516168% |
| 32 / 256 | 0.049749 | 0.502896% | 2.019440% | 5.515910% |

These are measured prototype results, not targets. The previous implementation reached 13.135660% population distribution error in the 10K scenario because it dropped cross-LOD migration. The corrected implementation preserves migration and uses conservation reconciliation; the measured primary population distribution error is now below the `<1%` prototype target. Employment and income remain approximate and are reported separately in the error curve. The fidelity JSON also includes state hashes and `reconstruction_population_preserved`.

Long-run conservation checks on the same 10M / 4,096 configuration remained at `0.000000%` population distribution error: 25,000 ticks averaged 0.052011 ms/tick LOD and 0.346875 ms/tick reference; 50,000 ticks averaged 0.062487 ms/tick LOD and 0.375286 ms/tick reference. Employment and income error continue to grow, so the current `<1%` target is specifically the primary population distribution metric, not every category metric.

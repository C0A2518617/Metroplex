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

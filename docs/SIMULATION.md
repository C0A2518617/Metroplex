# Simulation

Metroplex does not update ten million fully detailed agents every tick. Large populations are represented with aggregates, statistics, batches, and simulation LOD. Chunks are the primary spatial partition and streaming boundary. Systems may own data spanning multiple chunks where appropriate.

The first LOD contract is:

- **Hot**: detailed, frequent simulation near the player or active systems.
- **Warm**: simplified and less frequent aggregate simulation.
- **Cold**: statistical models and infrequent updates.

The current prototype contains a small `ChunkWorld` and `PopulationScheduler`. A chunk owns aggregate population statistics and may hold a contiguous detailed `PopulationRecord` batch while Hot and resident. State is data used by scheduling; it is not a polymorphic simulation hierarchy. `ChunkWorld::find` uses a `ChunkCoord -> uint32_t` unordered-map index into contiguous chunk storage, so coordinate lookup is average O(1) rather than a scan.

The scheduler uses the existing cadence helper: Hot updates every tick, Warm every fourth tick, and Cold every sixteenth tick. These are prototype defaults for measurement, not final game rules. Cold updates touch one aggregate record per scheduled chunk rather than scanning the population detail batch. Migration is a separate aggregate transition and is not dropped when an endpoint is not due for a demographic update.

State transitions preserve the aggregate totals. Cold/Warm to Hot materializes detail records deterministically from the world seed and chunk coordinate; leaving Hot rebuilds the aggregate and releases the optional detail batch. Residency is tracked independently from simulation LOD, so a non-resident chunk can continue aggregate updates.

Simulation LOD and rendering LOD are separate concepts. A Hot simulation chunk is not automatically visible, and a Cold simulation chunk is not automatically culled.

## Population fidelity prototype

The compact detailed record contains age band, employment state, income band, and chunk ownership. The aggregate stores the corresponding population buckets, working-age/employment counts, households, and income buckets. The reference path is All-Hot: it updates deterministic detailed records and applies deterministic neighboring-chunk migration. The LOD path updates Hot detail and Warm/Cold aggregates at their configured cadence. Both paths use the same seed and include a state hash in benchmark output.

The fidelity command also rotates the Hot/Warm region every 64 ticks. State transitions materialize/dematerialize detail while preserving aggregate population; invariant checks run every tick. Migration supports all Hot/Warm/Cold endpoint combinations, and periodic reconciliation normalizes aggregate category totals without forcing them to match All-Hot. This makes the reported population error a measured per-chunk distribution error, not only a total-population conservation check.

The benchmark emits an error curve at ticks 0, 100, 500, 1,000, 2,000, 5,000, and 10,000. It reports total population, per-chunk population distribution, age, employment, and income distribution errors. JSON also contains Reference/LOD cumulative event counts and absolute/relative attribution for aging, employment, income, and migration. `--warm-period` and `--cold-period` support frequency sweeps; `--disable-migration`, `--disable-employment`, and `--disable-income` provide diagnostic attribution runs.

```powershell
metroplex_benchmark chunk_lookup 1024
metroplex_benchmark chunk_lookup 4096
metroplex_benchmark chunk_lookup 65536
metroplex_benchmark population_fidelity 10000000 --chunks 1024 --ticks 1000 --seed 12345
metroplex_benchmark population_fidelity 10000000 --chunks 4096 --ticks 1000 --seed 12345
metroplex_benchmark population_fidelity 10000000 --chunks 4096 --ticks 10000 --seed 12345
```

The lookup benchmark reports sequential, random, and failed lookup ns/op plus the index checksum. The fidelity JSON reports average All-Hot/LOD tick time, population/employment/household/income error, detailed and aggregate records touched, state hashes, transition count, reconstruction preservation, and memory.

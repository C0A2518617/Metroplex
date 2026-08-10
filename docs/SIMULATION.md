# Simulation

Metroplex does not update ten million fully detailed agents every tick. Large populations are represented with aggregates, statistics, batches, and simulation LOD. Chunks are the primary spatial partition and streaming boundary. Systems may own data spanning multiple chunks where appropriate.

The first LOD contract is:

- **Hot**: detailed, frequent simulation near the player or active systems.
- **Warm**: simplified and less frequent aggregate simulation.
- **Cold**: statistical models and infrequent updates.

The current prototype contains a small `ChunkWorld` and `PopulationScheduler`. A chunk owns aggregate population statistics and may hold a contiguous detailed `PopulationRecord` batch while Hot and resident. State is data used by scheduling; it is not a polymorphic simulation hierarchy.

The scheduler uses the existing cadence helper: Hot updates every tick, Warm every fourth tick, and Cold every sixteenth tick. These are prototype defaults for measurement, not final game rules. Cold updates touch one aggregate record per scheduled chunk rather than scanning the population detail batch.

State transitions preserve the aggregate totals. Cold/Warm to Hot materializes detail records deterministically from the world seed and chunk coordinate; leaving Hot rebuilds the aggregate and releases the optional detail batch. Residency is tracked independently from simulation LOD, so a non-resident chunk can continue aggregate updates.

Simulation LOD and rendering LOD are separate concepts. A Hot simulation chunk is not automatically visible, and a Cold simulation chunk is not automatically culled. The first benchmark compares All-Hot detail processing with the Hot/Warm/Cold scheduler at 10 million population across 1,024 or 4,096 chunks.

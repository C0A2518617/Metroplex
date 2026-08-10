# Simulation

Metroplex does not update ten million fully detailed agents every tick. Large populations are represented with aggregates, statistics, batches, and simulation LOD. Chunks are the primary spatial partition and streaming boundary. Systems may own data spanning multiple chunks where appropriate.

The first LOD contract is:

- **Hot**: detailed, frequent simulation near the player or active systems.
- **Warm**: simplified and less frequent aggregate simulation.
- **Cold**: statistical models and infrequent updates.

The current code contains only the LOD cadence helper and job-system seam. Population, economy, transport, and land-value systems should be added as measurable batches rather than as a large ECS framework.

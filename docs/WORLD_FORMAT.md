# World format

The world is chunk based. A chunk coordinate is a signed 32-bit `(x, y)` pair with a stable hash so it can be used in unordered containers. The on-disk `.mmap` format is reserved; no speculative map schema is committed until streaming and world-edit requirements are known.
# World format

The current chunk prototype deliberately does not freeze a `.mmap` binary schema. `ChunkWorld` keeps stable chunk coordinates, aggregate population data, optional detailed records, state, and residency separate so these pieces can later be serialized independently.

The runtime asset `MPLX` container remains the only versioned binary format in the repository. Future chunk serialization should add aggregate, detail, and metadata records without coupling world streaming to rendering visibility.

## Terrain pages

Terrain uses a sparse signed `TerrainPageCoord (x, z)` namespace independent from `ChunkCoord`. A resident `TerrainPage` contains its coordinate, resolution, sample spacing, contiguous row-major float32 heights, version, and dirty state. The prototype configuration is 33 x 33 samples; with spacing 1.0 this covers 32 x 32 world units. These are measured prototype values, not final world dimensions.

Page borders duplicate one sample row/column for local bilinear queries. The procedural generator evaluates a global integer sample coordinate, so duplicates are deterministic and equal. Pages contain no pointers or renderer handles and can later be serialized as coordinate/config/version/sample records. No `.mmap` terrain schema is frozen yet.

The address space is sparse: 1K, 10K, or 100K-page extents do not allocate absent pages. Runtime residency currently keeps a camera-local square radius and generates/releases pages in memory; simulation LOD remains a separate concern.

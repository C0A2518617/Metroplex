# World format

The world is chunk based. A chunk coordinate is a signed 32-bit `(x, y)` pair with a stable hash so it can be used in unordered containers. The on-disk `.mmap` format is reserved; no speculative map schema is committed until streaming and world-edit requirements are known.
# World format

The current chunk prototype deliberately does not freeze a `.mmap` binary schema. `ChunkWorld` keeps stable chunk coordinates, aggregate population data, optional detailed records, state, and residency separate so these pieces can later be serialized independently.

The runtime asset `MPLX` container remains the only versioned binary format in the repository. Future chunk serialization should add aggregate, detail, and metadata records without coupling world streaming to rendering visibility.

## Terrain pages

Terrain uses a sparse signed `TerrainPageCoord (x, z)` namespace independent from `ChunkCoord`. A resident `TerrainPage` contains its coordinate, resolution, sample spacing, contiguous row-major float32 heights, version, and dirty state. The prototype configuration is 33 x 33 samples; with spacing 1.0 this covers 32 x 32 world units. These are measured prototype values, not final world dimensions.

Page borders duplicate one sample row/column for local bilinear queries. The procedural generator evaluates a global integer sample coordinate, so duplicates are deterministic and equal. Pages contain no pointers or renderer handles and can later be serialized as coordinate/config/version/sample records. No `.mmap` terrain schema is frozen yet.

The address space is sparse: 1K, 10K, or 100K-page extents do not allocate absent pages. Runtime residency currently keeps a camera-local square radius and generates/releases pages in memory; simulation LOD remains a separate concern.

## Terrain edits

Procedural generation initializes a page, but a successful raise/lower, flatten, or smooth brush makes its changed float samples authoritative. A local transaction records each changed `(page, sample index)` and previous float value plus the previous page version/flags. Validation failure restores those values and metadata exactly. No full-world terrain copy is made.

Samples on page edges and corners are logically shared. The edit transaction derives ownership from global integer sample coordinates and writes the identical float result to every resident representation, up to four pages at a corner. Each changed page increments its version once. Edited pages leaving render residency move to sparse nonresident backing storage instead of being regenerated from the seed; this is an in-memory prototype and does not yet define the `.mmap` representation.

Prototype numerical safety rejects non-finite values and elevations outside `[-1,000,000, +1,000,000]`. This is an engineering bound, not a gameplay elevation limit.

Road vertical profiles and structural spans are derived runtime state. The
source preserves fixed-profile endpoints and the deterministic terrain
dependency model, but bridge decks, piers, tunnel portals, and span caches are
disposable render/construction data. Persistence of edited terrain and
structural road state remains a future world-format phase.

## Hydrology and utilities

Hydrology, river candidates, water-service metrics, and sewage-service metrics
are derived runtime state. Terrain heights remain the only authority for
drainage. Utility nodes, pipes, sources, demands, and treatment capacities use
stable runtime IDs but are not yet serialized into a frozen `.mmap` schema.
The current prototype rebuilds the active resident hydrology region after
terrain edits and keeps aggregate utility flows disposable.

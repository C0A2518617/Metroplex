# World format

The world is chunk based. A chunk coordinate is a signed 32-bit `(x, y)` pair with a stable hash so it can be used in unordered containers. The on-disk `.mmap` format is reserved; no speculative map schema is committed until streaming and world-edit requirements are known.
# World format

The current chunk prototype deliberately does not freeze a `.mmap` binary schema. `ChunkWorld` keeps stable chunk coordinates, aggregate population data, optional detailed records, state, and residency separate so these pieces can later be serialized independently.

The runtime asset `MPLX` container remains the only versioned binary format in the repository. Future chunk serialization should add aggregate, detail, and metadata records without coupling world streaming to rendering visibility.

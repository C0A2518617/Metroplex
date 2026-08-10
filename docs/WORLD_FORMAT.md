# World format

The world is chunk based. A chunk coordinate is a signed 32-bit `(x, y)` pair with a stable hash so it can be used in unordered containers. The on-disk `.mmap` format is reserved; no speculative map schema is committed until streaming and world-edit requirements are known.

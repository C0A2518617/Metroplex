# Utilities benchmark baseline

Run the release executable at 1,024, 4,096, and 16,384 chunks:

```text
metroplex_core_benchmark utilities 1024 10000000 32
metroplex_core_benchmark utilities 4096 10000000 32
metroplex_core_benchmark utilities 16384 10000000 32
metroplex_core_benchmark utilities 4096 100000000 32
```

The JSON result records elapsed time, memory, deterministic state hash, and
stability. Runtime and memory scale with chunks/facilities, not population.

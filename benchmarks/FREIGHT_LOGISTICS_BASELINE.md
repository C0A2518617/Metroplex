# Freight/logistics benchmark baseline

```text
metroplex_core_benchmark freight 1024 10000000 32
metroplex_core_benchmark freight 4096 10000000 32
metroplex_core_benchmark freight 16384 10000000 32
metroplex_core_benchmark freight 4096 100000000 32
```

Results report aggregate flow count, elapsed time, memory, state hash, and
stability. The 100M case is an aggregate scale check and does not allocate a
vehicle or commodity object per person.

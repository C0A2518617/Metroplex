# Road Visual Baseline

Environment: Windows x64, MSVC 14.44, Release build, benchmark executable from this repository. Values are a single local run and are intended for regression comparison, not hardware-independent performance claims.

Run commands:

```powershell
build\release\bin\metroplex_benchmark.exe road_mesh 1000 --pattern straight --json
build\release\bin\metroplex_benchmark.exe road_mesh 10000 --pattern straight --json
build\release\bin\metroplex_benchmark.exe road_mesh 10000 --pattern curve-heavy --json
build\release\bin\metroplex_benchmark.exe road_mesh 10000 --pattern churn --operations 100 --json
build\release\bin\metroplex_benchmark.exe road_mesh 50000 --pattern straight --json
build\release\bin\metroplex_benchmark.exe road_mesh 50000 --pattern curve-heavy --json
```

## Measured summary

| Scenario | Segments | Vertices | Indices | Paged pages | Paged build ms | Buffer bytes | Allocated bytes | Fragmentation |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Sparse suburb / straight | 1,000 | 4,000 | 6,000 | 2 | 1.1705 | 136,000 | 176,128 | 22.78% |
| Dense grid / straight | 10,000 | 40,000 | 60,000 | 20 | 14.6674 | 1,360,000 | 1,761,280 | 22.78% |
| Complex junction / curve-heavy | 10,000 | 100,000 | 240,000 | 20 | 24.7198 | 3,760,000 | 4,722,688 | 20.38% |
| Regional / straight | 50,000 | 200,000 | 300,000 | 98 | 91.4375 | 6,800,000 | 8,798,208 | 22.71% |
| Regional / curve-heavy | 50,000 | 500,000 | 1,200,000 | 98 | 128.5322 | 18,800,000 | 23,601,152 | 20.34% |

The 10,000-segment churn case produced 20 pages, a 14.9516 ms full paged build, and a 0.2572 ms dirty rebuild for 100 changed segments. The dirty upload was 69,632 bytes and rebuilt one page. The 10,000-segment curve-heavy case produced a 0.3205 ms dirty rebuild and a 192,512-byte dirty upload for the same dirty-segment probe.

## Interpretation and regression gates

- Keep the paged path bounded: page count and draw count should scale with spatial coverage, not with every segment in a single global draw.
- Preserve the dirty path: a localized edit should rebuild only affected pages and keep traffic updates in the compact overlay buffer.
- Track curve-heavy growth separately because tessellation increases vertices, indices, CPU build time, and upload bytes.
- Treat allocated minus used bytes and fragmentation as allocator health signals; do not hide them by reporting only the used mesh bytes.
- Re-run Debug and Release CTest plus the DX12 smoke test after changing page packing, shader inputs, road visual definitions, or snapshot serialization boundaries.

The benchmark currently measures the existing road page cache and traffic overlay directly. Road visual graph memory can be inspected through `RoadVisualSnapshot::memory_bytes()` in tests and diagnostics; it is intentionally not included in the GPU buffer byte totals above.

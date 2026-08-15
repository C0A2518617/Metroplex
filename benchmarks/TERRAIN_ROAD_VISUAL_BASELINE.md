# Terrain / road visual baseline

Captured 2026-08-16 from Release
`metroplex_render_benchmark.exe` SHA-256
`702640ba2689d91dbe2d868fca169fa66fdb11d578a8af5a5643531288379a8d`.
The environment was 1920 x 1080, Medium, VSync off, fixed seed
`5567949226808200280`, Ryzen 9 3900X, and NVIDIA RTX 3080 driver
`32.0.16.2002`.

## Official three-run gate

| Run | Worst segment p99 ms | Worst segment max ms | Max buffers | Max bytes | Correctness / performance / plateau |
| --- | ---: | ---: | ---: | ---: | --- |
| 1 | 7.4028 | 15.8327 | 667 | 11,751,936 | false / false / false |
| 2 | 7.9187 | 15.2244 | 667 | 11,518,464 | false / false / false |
| 3 | 7.1271 | 15.5213 | 667 | 11,751,936 | false / false / false |

The budget is p99 <= 16.67 ms for every phase, transition max <= 33.3 ms,
<= 2048 buffers, <= 512 MiB, and zero late non-UI committed-resource creation.
All three runs pass. Each measured Close moving pass regenerates/rebuilds 74
pages and uploads 989,306 terrain bytes after normal keep eviction; late
committed-resource creation remains zero.

Close stopped medians are 1,900.41 FPS, 0.226052 ms CPU submission, and
0.258290 ms GPU. The final capture is 104 draws / 62,612 triangles. Before this
pass the checked-in baseline was 1,461.97 FPS and 104 draws / 62,540 triangles;
its worst p99/max were 13.4468/23.1659 ms. The earlier report did not retain
per-segment CPU/GPU means.

## 3 x 3 x 4 matrix

Each row below summarizes the four stopped cameras (Close, Block, District,
Metropolitan) for one terrain/road-density pair.

| Terrain / roads | Min FPS | Max CPU ms | Max GPU ms | Max p99 ms | Max frame ms | Max draws | Max triangles |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Coastal / empty | 594.09 | 0.27 | 0.35 | 2.12 | 2.47 | 38 | 35,864 |
| Coastal / small | 591.80 | 0.27 | 0.36 | 2.14 | 2.67 | 70 | 36,202 |
| Coastal / dense | 577.72 | 0.26 | 0.37 | 2.26 | 2.56 | 93 | 36,466 |
| River Valley / empty | 593.99 | 0.27 | 0.35 | 2.12 | 2.70 | 49 | 62,010 |
| River Valley / small | 594.33 | 0.26 | 0.36 | 2.05 | 2.47 | 81 | 62,348 |
| River Valley / dense | 568.89 | 0.26 | 0.37 | 2.38 | 3.36 | 104 | 62,612 |
| Mountainous / empty | 591.87 | 0.27 | 0.36 | 2.14 | 2.70 | 34 | 35,808 |
| Mountainous / small | 590.95 | 0.26 | 0.37 | 2.07 | 2.42 | 66 | 36,146 |
| Mountainous / dense | 587.80 | 0.26 | 0.37 | 2.10 | 2.37 | 89 | 36,410 |

All 36 stopped samples have `terrain_upload_bytes=0`. All nine source runs have
`performance_failed=false` and `resource_plateau_failed=false`. Raw rows are in
`out/world_visual_matrix_final/world_visual_matrix.csv` and JSON.

## Visual captures

`scripts/run_visual_regression.ps1` produced seven PNGs and a manifest with the
same executable SHA:

| File | Fixture / band | Non-UI hash |
| --- | --- | --- |
| `visual_coastal.png` | Coastal / Block | `12a1138e06febed9` |
| `visual_river_valley.png` | River Valley / Block | `e5f30d925b4dd2f4` |
| `visual_mountainous.png` | Ridge / City | `d5c872723d922b22` |
| `visual_road_close.png` | River Valley / Close | `d944bfa6ef5b1d3e` |
| `visual_road_far.png` | River Valley / District | `b919eb17b85ec2f4` |
| `visual_junction.png` | River Valley / Close | `deb7f84c9a389e7f` |
| `visual_building_slope.png` | Ridge / Close | `072708f4cfc8120c` |

All source captures have valid perspective footprints, full Overview coverage,
matching HUD metadata, zero terrain holes, zero invalid pages, and zero NaNs.
The seven PNGs were manually inspected for terrain identity, road profile
readability, junction continuity, building foundation contact, lighting/fog,
black branches, page seams, and severe Z-fighting.

## Reproduction

```powershell
.\scripts\run_render_benchmark.ps1 -Executable .\build\release\bin\metroplex_render_benchmark.exe -Runs 3
.\scripts\run_visual_regression.ps1 -Executable .\build\release\bin\metroplex_render_benchmark.exe -Output .\out\visual_regression_final
.\scripts\run_world_visual_matrix.ps1 -Executable .\build\release\bin\metroplex_render_benchmark.exe -Output .\out\world_visual_matrix_final
```

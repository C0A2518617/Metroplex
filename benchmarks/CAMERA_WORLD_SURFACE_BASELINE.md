# Camera & World Surface Renderer Baseline

記録日: 2026-08-15 (JST)

この文書は `Instruction.md` の Perspective Camera / World Surface 固定 Renderer Benchmark の正式実測 baseline である。正本は最終ソースから生成した `out/run1..run3/render_benchmark.json`、`out/render_benchmark_reproducibility.json`、および各 run の 5 BMP、合計 15 枚である。性能値はこの計測機での回帰比較用であり、ハードウェア非依存の保証値ではない。

## 実行方法と固定条件

再現コマンド:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run_render_benchmark.ps1 `
  -Executable .\build\release\bin\metroplex_render_benchmark.exe -Runs 3
```

スクリプトは最低 3 run を hidden window で順次実行し、`out/run1`、`out/run2`、`out/run3` に JSON / CSV / trace / 5 BMP を保存してから aggregate JSON を生成する。benchmark executable は固定実行中に Above Normal process priority を要求する。各 run は同じ条件を使用した。

| 条件 | 正式実測値 |
| --- | --- |
| Scenario | `fixed_renderer` (`fixed_renderer_reproducibility`, 3 runs) |
| Build | Release |
| Resolution | 1920 x 1080 |
| VSync | off |
| Graphics preset | Medium |
| Terrain fixture | River Valley |
| Fixed seed | `5567949226808200280` |
| CPU | AMD Ryzen 9 3900X 12-Core Processor |
| GPU | NVIDIA GeForce RTX 3080 |
| Driver | `32.0.16.2002` |
| Adapter IDs | vendor `4318`, device `8710` |
| Dedicated video memory | `10541334528` bytes |
| Git revision | `60cb03e42fd66ed421d534db1afe279ade0bd6ed` |
| Worktree state at capture | `git_dirty=true` |
| Executable SHA-256 | `b6d664ee886956f5ab768c079e7229cdc534d27c13ca32c7751656bdabe8fc99` |

New Game 後の最初の 6 秒は通常製品と同じ residency radius / keep policy で Close の同一 180 m corridor を往復 warm-up する。camera は focus + 180 m から製品設定上限と同じ -60 m/s で 3 秒かけて focus へ進み、+60 m/s で 3 秒かけて focus + 180 m へ戻る。その直後、同じ corridor の 3 回目を -36 m/s、5 秒で focus まで走査して Close moving を実測する。通常より広い resident set は先行確保しない。同一 Terrain/Water 容量分布を反復 streaming するため、実測は通常 keep 外へ eviction 済みの同一 page の再生成/uploadと既存bufferのreuseを直接通過し、late quarter で定常 pool reuse を測る。以後の moving は約 4.5 秒、各 stopped は約 3.0 秒、各 zoom transition は約 0.5 秒で、順序固定の 14 segment である。共通定数から schedule は 6 秒 warm-up + 5 band x 8 秒 = 46 秒となる。各 stopped 終端の GPU readback / BMP 書き出し frame だけを性能 sample から除外し、その直前の通常 frame は残す。segment JSON は `timing_inclusive="frame"`、`timing_exclusive="frame_minus_capture"` を記録する。

計測は 6 秒 warm-up 終了時に始まり、`steady_ready_seconds` はその後 30 valid frames が連続した時点を示す。したがって最初の Close moving は Run 1/2/3 で 19.34 / 22.83 / 19.27 ms だけ steady-ready milestone より前に始まる。raw JSON の `startup_seconds` は現在 0 固定のため、有効な startup 証拠としては使用しない。

| Startup milestone (s) | Run 1 | Run 2 | Run 3 |
| --- | ---: | ---: | ---: |
| New game / world authority ready | 3.00001 | 3.00028 | 3.00024 |
| First valid ground frame | 3.02256 | 3.02238 | 3.02248 |
| Close measurement start | 9.00182 | 9.00052 | 9.00321 |
| Steady ready | 9.02116 | 9.02335 | 9.02248 |

## Acceptance summary

| Gate | Acceptance | Formal 3-run result | Status |
| --- | --- | --- | --- |
| Correctness | `correctness_failed=false` | false in Run 1/2/3 and aggregate | PASS |
| Terrain validity | holes / invalid pages / NaN = 0; a LOD fallback must retain valid ground | all three error totals are 0 in all 42 run-segments; Block transition has 4 / 3 / 4 Overview-only safety frames with coverage retained | PASS |
| Moving / stopped / transition p99 | <= 16.67 ms | worst raw: District transition Run 2, 13.4468 ms; worst median: District transition, 13.0196 ms | PASS |
| Transition maximum | <= 33.3 ms | worst raw: City transition Run 2, 23.1659 ms; worst median: District transition, 18.1595 ms | PASS |
| Resource bound | <= 2048 buffers and <= 512 MiB | maximum 668 buffers; 8,883,200 / 8,670,208 / 8,883,200 bytes | PASS |
| Resource late plateau | moving/stopped final quarter has no non-UI creation | 30/30 phase-runs; 40,795 samples; 0 creation frames / 0 non-UI creations | PASS |
| Five real zoom images | 5 distinct, non-zero non-UI hashes per run | 5/5 distinct and the same per-band hashes across all 3 runs | PASS |
| Capture / HUD / coverage | current band, HUD metrics, footprint, overview agree | all 15 captures and BMP trailers agree; all validity/coverage fields are true | PASS |
| Low-draw far view | City / Metropolitan remain low draw | City 2 draws / 29,534 triangles; Metropolitan 2 / 29,496 in every phase and run | PASS |
| Script validation | exact 14 non-empty segments and 5 ordered captures | `validation_failures=[]` | PASS |

The largest maximum among every segment was City transition Run 2 at 23.1659 ms. `correctness_failed=false`, `performance_failed=false`, and `resource_plateau_failed=false` in every raw run and in the aggregate.

## Fourteen-segment timing evidence

Each cell is the canonical raw value in Run 1 / Run 2 / Run 3 order. Times are milliseconds; FPS and sample counts come directly from each run JSON.

| Zoom / phase | Samples R1 / R2 / R3 | Duration s R1 / R2 / R3 | FPS R1 / R2 / R3 | p50 ms R1 / R2 / R3 | p95 ms R1 / R2 / R3 | p99 ms R1 / R2 / R3 | max ms R1 / R2 / R3 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Close / moving | 6336 / 6617 / 6783 | 4.99801 / 4.99959 / 4.99663 | 1270.07 / 1325.95 / 1360.14 | 0.6568 / 0.6392 / 0.6427 | 1.0481 / 0.9155 / 0.8479 | 4.9376 / 4.8204 / 4.5224 | 10.1768 / 11.7469 / 9.035 |
| Close / stopped | 4291 / 4350 / 4321 | 2.99955 / 2.99913 / 2.99904 | 1451.52 / 1471.84 / 1461.97 | 0.6389 / 0.6468 / 0.6469 | 0.8806 / 0.8343 / 0.8566 | 1.5483 / 1 / 1.0234 | 3.4478 / 1.5303 / 2.2187 |
| Block / zoom transition | 234 / 234 / 224 | 0.497962 / 0.498226 / 0.498179 | 469.154 / 469.456 / 449.25 | 1.8901 / 1.8806 / 1.9876 | 2.3639 / 2.8712 / 2.7952 | 8.8676 / 7.805 / 8.341 | 10.7491 / 10.0893 / 10.6725 |
| Block / moving | 2005 / 2153 / 2208 | 4.49855 / 4.49899 / 4.49898 | 446.042 / 478.766 / 491.027 | 2.1261 / 2.0062 / 1.9691 | 2.8861 / 2.5752 / 2.4352 | 3.1963 / 2.8762 / 2.7644 | 11.4149 / 11.3594 / 10.6202 |
| Block / stopped | 1365 / 1342 / 1312 | 2.99866 / 2.9962 / 2.99803 | 462.485 / 453.871 / 445.557 | 2.0498 / 2.1419 / 2.1511 | 2.8074 / 2.6736 / 2.9549 | 3.077 / 2.9045 / 3.3026 | 3.4543 / 3.3223 / 4.7927 |
| District / zoom transition | 178 / 187 / 218 | 0.497059 / 0.498084 / 0.497543 | 359.15 / 376.503 / 437.621 | 2.4035 / 2.4332 / 2.0535 | 3.859 / 2.894 / 2.611 | 13.0196 / 13.4468 / 9.6418 | 19.5072 / 18.1595 / 13.9272 |
| District / moving | 2080 / 2063 / 2133 | 4.49796 / 4.49902 / 4.49797 | 462.758 / 458.776 / 474.462 | 2.0379 / 2.0775 / 2.0317 | 2.8252 / 2.7096 / 2.6273 | 3.1672 / 3.0108 / 3.0017 | 12.4954 / 13.7146 / 11.31 |
| District / stopped | 1464 / 1389 / 1446 | 2.99667 / 2.99711 / 2.99819 | 495.344 / 470.391 / 489.272 | 1.9398 / 2.0517 / 1.971 | 2.5209 / 2.7166 / 2.4801 | 2.8752 / 3.0662 / 2.8111 | 3.2086 / 3.5918 / 3.4394 |
| City / zoom transition | 788 / 728 / 760 | 0.499538 / 0.498474 / 0.498733 | 1581.04 / 1466.94 / 1526.98 | 0.5385 / 0.5331 / 0.584 | 0.8202 / 1.3041 / 0.9842 | 1.8219 / 2.6865 / 1.8581 | 16.5275 / 23.1659 / 15.769 |
| City / moving | 10209 / 8646 / 9659 | 4.49954 / 4.49944 / 4.49929 | 2275.65 / 1927.71 / 2153.67 | 0.4146 / 0.4736 / 0.4447 | 0.6267 / 0.8267 / 0.6575 | 1.0583 / 1.9313 / 1.6278 | 4.2409 / 4.579 / 5.4589 |
| City / stopped | 7839 / 6791 / 7916 | 2.99964 / 2.99959 / 2.99962 | 2655.14 / 2301.77 / 2683.68 | 0.3259 / 0.3779 / 0.3239 | 0.5441 / 0.7509 / 0.5794 | 1.491 / 1.5337 / 1.2169 | 4.4296 / 4.3744 / 5.0646 |
| Metropolitan / zoom transition | 1330 / 1052 / 1332 | 0.499484 / 0.499575 / 0.499935 | 2669.2 / 2118.61 / 2670.2 | 0.3261 / 0.3906 / 0.3278 | 0.5296 / 0.7683 / 0.5561 | 1.135 / 2.3927 / 1.0265 | 14.0643 / 18.6868 / 14.1492 |
| Metropolitan / moving | 11899 / 10967 / 12217 | 4.49966 / 4.49961 / 4.49955 | 2653.89 / 2446.36 / 2726.42 | 0.3248 / 0.3431 / 0.3242 | 0.6086 / 0.6787 / 0.5734 | 1.4003 / 1.5694 / 1.0446 | 5.7229 / 5.3364 / 4.697 |
| Metropolitan / stopped | 7927 / 7637 / 7767 | 2.99982 / 2.99973 / 2.99802 | 2689.32 / 2591.71 / 2632.66 | 0.3274 / 0.3321 / 0.3272 | 0.5636 / 0.5655 / 0.6161 | 1.2696 / 1.5524 / 1.4578 | 4.1891 / 3.8006 / 5.3277 |

The aggregate `min_*`, `median_*`, and `max_*` fields were rechecked against these raw triples with zero mismatches. For example, Close moving p99 is min 4.5224 / median 4.8204 / max 4.9376.

## Correctness, diagnostics, and resource evidence

Every one of the 42 run-segments has `terrain_holes=0`, `invalid_pages=0`, and `nan_detections=0`. The Block transition reports 4 / 3 / 4 fallback frames in Run 1/2/3: while the detailed LOD layout swaps, those frames deliberately retain the Overview-only safety surface, and the capture coverage gate remains true. Every other segment has `fallbacks=0`. Frame time is attributed to the loop that performed the current update, command submission, and `Present`; the synchronous capture frame is omitted rather than charged to a neighboring segment.

Each segment reports CPU/GPU/simulation timing plus `wait_for_frame`, terrain install/cache, water/hydrology, overview build/upload, resource creation, UI build, and screenshot timing. Every diagnostic has active-frame count, total, mean-on-active-frames, and maximum fields. Resource creation is split into terrain, water, staging, UI, screenshot, and other categories. Pool telemetry covers live DEFAULT, fence-retired DEFAULT, pooled DEFAULT, pooled upload, pending upload, and all in-flight upload staging resources, each in count and bytes. CSV columns follow the same order as their segment values.

The following maximum is taken across every frame in each segment, not from the displayed average resource fields. Count bounds are identical; Run 2 reused a smaller byte-capacity distribution.

| Band range / phase reached | Maximum total buffers R1 / R2 / R3 | Maximum total bytes R1 / R2 / R3 |
| --- | --- | --- |
| Close moving/stopped | 665 / 665 / 665 | 7,695,872 / 7,482,880 / 7,695,872 |
| Block and District | 665 / 665 / 665 | 7,695,872 / 7,482,880 / 7,695,872 |
| City and Metropolitan | 668 / 668 / 668 | 8,883,200 / 8,670,208 / 8,883,200 |

The pool fields are segment averages; the table gives the largest recorded average for each field across the 42 run-segments. Count and byte extrema need not occur in the same segment.

| Resource class | Maximum average count | Maximum average bytes |
| --- | ---: | ---: |
| Live DEFAULT | 395 | 5,496,830 |
| Fence-retired DEFAULT | 0.00189394 | 15.5152 |
| Pooled DEFAULT | 232 | 4,870,140 |
| Pooled upload | 263 | 2,108,420 |
| Pending upload | 0 | 0 |
| In-flight upload staging | 0.455357 | 9,472 |

Across all 42 segments the three runs record 73 committed-resource creations: terrain 0, water 0, staging 6, UI 46, screenshot 0, and other 21. Terrain streaming itself generated 2,472 pages and rebuilt/uploaded 378 pages (5,486,382 bytes); the maximum single-segment values were 278 generated, 74 rebuilt/uploaded, and 989,306 bytes. Pool reuse is why page generation/upload does not imply a new committed resource.

The late plateau gate checks the final quarter of every moving and stopped segment, including the measured Close pan after corridor warm-up.

| Run | Moving/stopped phase-runs | Late samples checked | Creation frames | Non-UI creations |
| --- | ---: | ---: | ---: | ---: |
| Run 1 | 10 | 13,857 | 0 | 0 |
| Run 2 | 10 | 12,994 | 0 | 0 |
| Run 3 | 10 | 13,944 | 0 | 0 |

The resource tuple below is `total / staging / UI / non-UI`, in Run 1 | Run 2 | Run 3 order.

| Zoom / phase | Resource creations R1 \| R2 \| R3 |
| --- | --- |
| Close / moving | 0 / 0 / 0 / 0 \| 0 / 0 / 0 / 0 \| 0 / 0 / 0 / 0 |
| Close / stopped | 0 / 0 / 0 / 0 \| 0 / 0 / 0 / 0 \| 0 / 0 / 0 / 0 |
| Block / zoom transition | 4 / 0 / 2 / 2 \| 4 / 0 / 2 / 2 \| 2 / 0 / 0 / 2 |
| Block / moving | 0 / 0 / 0 / 0 \| 0 / 0 / 0 / 0 \| 0 / 0 / 0 / 0 |
| Block / stopped | 0 / 0 / 0 / 0 \| 0 / 0 / 0 / 0 \| 2 / 0 / 2 / 0 |
| District / zoom transition | 10 / 0 / 6 / 4 \| 10 / 0 / 6 / 4 \| 10 / 0 / 6 / 4 |
| District / moving | 0 / 0 / 0 / 0 \| 0 / 0 / 0 / 0 \| 0 / 0 / 0 / 0 |
| District / stopped | 0 / 0 / 0 / 0 \| 0 / 0 / 0 / 0 \| 0 / 0 / 0 / 0 |
| City / zoom transition | 3 / 2 / 0 / 3 \| 3 / 2 / 0 / 3 \| 3 / 2 / 0 / 3 |
| City / moving | 0 / 0 / 0 / 0 \| 0 / 0 / 0 / 0 \| 0 / 0 / 0 / 0 |
| City / stopped | 0 / 0 / 0 / 0 \| 0 / 0 / 0 / 0 \| 0 / 0 / 0 / 0 |
| Metropolitan / zoom transition | 8 / 0 / 8 / 0 \| 6 / 0 / 6 / 0 \| 6 / 0 / 6 / 0 |
| Metropolitan / moving | 0 / 0 / 0 / 0 \| 2 / 0 / 2 / 0 \| 0 / 0 / 0 / 0 |
| Metropolitan / stopped | 0 / 0 / 0 / 0 \| 0 / 0 / 0 / 0 \| 0 / 0 / 0 / 0 |

## Before / after regression comparison

The old values below are preserved verbatim from the pre-change baseline. The new values are the final official raw runs in Run 1 / Run 2 / Run 3 order.

| Metric | Old baseline | New official baseline |
| --- | --- | --- |
| Block transition p99 (ms) | 21.5293 / 22.2711 / 28.7697 | 8.8676 / 7.805 / 8.341 |
| Block transition max (ms) | 21.554 / 29.064 / 47.0987 | 10.7491 / 10.0893 / 10.6725 |
| Five BMP body/non-UI hashes | all five incorrectly identical: `29716014e9f4750c` | five distinct stable hashes: `f7f9ad9dc3ec47f5`, `fef31acd238d6924`, `ca3fe16bca9183fc`, `c4c25caaa1871ef5`, `ccff010565af26ec` |

Old resource values are `total / staging`; the new column retains that same pair.

| Segment | Old total / staging | New Run 1 \| Run 2 \| Run 3 total / staging |
| --- | --- | --- |
| Close moving | 666 / 334 | 0 / 0 \| 0 / 0 \| 0 / 0 |
| Block transition | 138 / 69 | 4 / 0 \| 4 / 0 \| 2 / 0 |
| Block moving | 300 / 150 | 0 / 0 \| 0 / 0 \| 0 / 0 |

## GPU screenshot identity, camera, and coverage

Each capture copies the DX12 backbuffer immediately before UI for `non_ui_pixel_hash`, then copies the final backbuffer after UI for the BMP and `pixel_hash`. The complete hashes and BMP SHA-256 values differ because the live HUD contains timing/frame-serial values; the non-UI hash is deterministic across the three runs. The appended BMP metadata trailer was parsed and matched against the corresponding JSON for all 15 files.

Camera and coverage fields below are bit-for-bit invariant across Run 1/2/3, so each row applies to all three captures for that band (15 captures total).

| Band | Target (x,z) | Eye (x,y,z) | Target height | Distance | World height | Visible width | Draws / triangles |
| --- | --- | --- | ---: | ---: | ---: | ---: | --- |
| Close | (80, 4) | (76.20230785811232, 19.262056544941544, -9.206868413780551) | 3.5938894748687744 | 20.840712517550415 | 16 | 28.444444444444443 | 104 / 62540 |
| Block | (80, 4) | (-14.942303547191955, 395.298066226688, -326.17171034451377) | 3.5938894748687744 | 521.0178129387604 | 400 | 711.1111111111111 | 75 / 29254 |
| District | (80, 4) | (-394.71151773595983, 1962.1147732339648, -1646.858551722569) | 3.5938894748687744 | 2605.089064693802 | 2000 | 3555.555555555555 | 73 / 29858 |
| City | (80, 4) | (-2293.5575886797988, 9796.198308270348, -8250.292758612844) | 3.5938894748687744 | 13025.445323469008 | 10000 | 17777.777777777777 | 2 / 29534 |
| Metropolitan | (80, 4) | (-7040.672766039396, 29381.407145861307, -24758.87827583853) | 3.5938894748687744 | 39076.335970407024 | 30000 | 53333.33333333333 | 2 / 29496 |

| Band | Ground footprint min (x,z) | Ground footprint max (x,z) | Margin | Actual overview min / max | Valid / covered |
| --- | --- | --- | ---: | --- | --- |
| Close | (63.82749370079467, -6.591227697801669) | (105.03908791253876, 25.342514803686452) | 163.84 | (-4096,-4096) / (4096,4096) | true / true |
| Block | (-324.3126574801332, -260.7806924450417) | (705.9771978134689, 537.5628700921611) | 327.68 | (-8192,-8192) / (8192,8192) | true / true |
| District | (-1941.5632874006665, -1319.9034622252088) | (3209.885989067345, 2671.814350460806) | 655.36 | (-15360,-15360) / (17408,17408) | true / true |
| City | (-10027.81643700333, -6615.517311126043) | (15729.42994533672, 13343.071752304028) | 2621.44 | (-61440,-61440) / (69632,69632) | true / true |
| Metropolitan | (-30243.44931100999, -19854.551933378127) | (47028.28983601017, 40021.215256912095) | 5242.88 | (-122880,-122880) / (139264,139264) | true / true |

| Run / band | Frame serial | Full pixel hash | Non-UI pixel hash | BMP SHA-256 |
| --- | ---: | --- | --- | --- |
| R1 Close | 27108 | `29998c985fb06a37` | `f7f9ad9dc3ec47f5` | `8878c479aff004c205ea10905ac148c4357242e240f9fa49e6426e455ca2befb` |
| R1 Block | 31192 | `1f36feeb6c29bd8c` | `fef31acd238d6924` | `fd550cbb6f1281621d88f407e3a5a6942d63588dfa3c74d2dfdf3aa1f173fd06` |
| R1 District | 34858 | `0c4eab8bc3dfa0fe` | `ca3fe16bca9183fc` | `d3b2d6d4fb0c2c8afaedf88d61f312ac439a886264e5b1b6f4651d457d946c76` |
| R1 City | 52663 | `1ea20fe01e699c3c` | `c4c25caaa1871ef5` | `cdec72bf311cade30ae96d497c90a2896beac5f5d19f6f41454aaf1492319e63` |
| R1 Metropolitan | 73865 | `91488a6d1ed755d5` | `ccff010565af26ec` | `f1a39bef74085270ec95b4f55ac8f21923ffc55cb763031ff5decf12445575fa` |
| R2 Close | 26691 | `51cfd817f3ecdd9b` | `f7f9ad9dc3ec47f5` | `cd7f651bb9bdd817d8eb0f477610fee08cb73aee02da25f0415caf6e94435ba9` |
| R2 Block | 30881 | `dd1c417a44b1a0e4` | `fef31acd238d6924` | `aeb5d4a9aff2b3bbe306a04ebc7072e8fd33f29abef7de844d016dacd1a55470` |
| R2 District | 34511 | `78eacde28d46de32` | `ca3fe16bca9183fc` | `0fa13b2b37cf807b2df116195c9150b1918380e5e1ef17a9983d781e21e58c5f` |
| R2 City | 49868 | `4492b4f0ffbb1244` | `c4c25caaa1871ef5` | `fec788eac447e9ef60b72fe124f83709f3ab8154a97da73829c224ce9380b3d0` |
| R2 Metropolitan | 69263 | `67692e7146716da0` | `ccff010565af26ec` | `549e6a7957063dc5005fa446da5d152402deca54ab4eaf98197ddd1c67bbd39d` |
| R3 Close | 28049 | `063f8bbbaa9cade8` | `f7f9ad9dc3ec47f5` | `ff123c0cb2617f249b4c0360581e3f596bd350f9b138ad9ba7c65c6813ec353a` |
| R3 Block | 32306 | `2bbdaf7d473ba92f` | `fef31acd238d6924` | `d5332e640645e6d96986ba4859ea1d5604592f660e636ce258a389a63c0fe1ef` |
| R3 District | 36057 | `186690b6f1ed4d45` | `ca3fe16bca9183fc` | `58d5bba9f4818c91c62a8b5b48dc4180ddbeba12456094000663a7617d9138d3` |
| R3 City | 53314 | `36cc8b7b5fb1fc04` | `c4c25caaa1871ef5` | `4b2234489a1661adc03a64e5fefdadd29e779fa6043849014cf9fb96eaf29aea` |
| R3 Metropolitan | 74698 | `cb5447efbe3fe51c` | `ccff010565af26ec` | `aa35947c5279165b84eb67144dfc81e7ad8c33e84040fb875e0dc30b21357a60` |

For every row, JSON and BMP trailer agree on band, phase, target, eye, target height, distance, world height, visible width, draw calls, triangles, frame serial, full/non-UI hashes, footprint, margin, and overview bounds. `hud_matches_metrics=true`, `ground_footprint_valid=true`, `overview_covers_footprint=true`, and the matching stopped segment has `screenshot_matches_final_frame=true` for all 15 captures.

## Run 3 visual acceptance record

Run 3 の最終 5 BMP を実ファイルの 1920 x 1080 表示で Close → Block → District → City → Metropolitan の順に目視した。

- River Valley の河川と両岸は全 Band で連続し、Close の raised water detail から Block 以遠の Overview water への不自然な resident-page 境界はない。
- Close は建物・道路・岸の立体形状、Block / District は詳細道路・鉄道と縮小した市街地、City / Metropolitan は集約道路（橙）、鉄道（紫）、市街地密度（赤）、交通結節点（青）として明確に異なる。青い矩形は意図された hub/station marker であり、不明な水片ではない。
- 世界の裏側、Overview の有限な長方形端、黒い左右余白、地面の穴、page 境界の亀裂、激しい Z-fighting、不明な青い破片、Close 画像の誤ラベル、古い HUD は認めなかった。
- HUD の Band、H（world height）、visible width、distance、target/eye、draw/triangle 表示は各 JSON と一致する。

目視記録は自動 counter、non-UI hash、HUD agreement、ground-footprint coverage gate と併用する。将来 baseline を更新するときも実際の 5 BMP を同じ順序で再確認する。

## Artifact inventory and baseline use

- Aggregate metadata, min/median/max, flags: `out/render_benchmark_reproducibility.json`
- Canonical raw timings and capture metadata: `out/run1/render_benchmark.json`, `out/run2/render_benchmark.json`, `out/run3/render_benchmark.json`
- Current/adjacent long-frame diagnostics: each run's `render_benchmark_trace.jsonl`
- Ordered 41-column tabular export: each run's `render_benchmark.csv`
- GPU captures and appended metadata: each run's five `render_benchmark_<BAND>_stopped.bmp`

Future comparisons must preserve Release / 1920 x 1080 / VSync off / Medium / River Valley / fixed-seed conditions, the repeated 180 m normal-residency Close corridor warm-up, all 14 non-empty segments, current-frame timing attribution, capture exclusion, p99 / transition-max gates, total resource count/byte bounds, moving/stopped late plateau, and all five full/non-UI captures. Because this formal capture has `git_dirty=true`, the executable SHA-256 is the authoritative binary identity; a later clean-tree baseline must record its Git and executable hashes rather than silently replacing these values.

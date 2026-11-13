# Hachiyo 80M (1080p Mid) 描画処理の無駄・AAAエンジン比較分析報告書

- **対象計測結果**: [loop-result.json](file:///c:/Users/toru3700X/Desktop/Metroplex/out/far-glass-default-ab-2026-11-13/default/loop-result.json)（比較対照: [explicit-off/loop-result.json](file:///c:/Users/toru3700X/Desktop/Metroplex/out/far-glass-default-ab-2026-11-13/explicit-off/loop-result.json)）
- **詳細テレメトリ**: [perf.txt](file:///c:/Users/toru3700X/Desktop/Metroplex/out/far-glass-default-ab-2026-11-13/default/perf.txt), [summary.json](file:///c:/Users/toru3700X/Desktop/Metroplex/out/far-glass-default-ab-2026-11-13/default/summary.json), `perf.txt.frames.csv` (N = 1,754 frames), [stdout.log](file:///c:/Users/toru3700X/Desktop/Metroplex/out/far-glass-default-ab-2026-11-13/default/stdout.log)
- **計測条件**: `hachiyo` (人口約8,000万 / 建物 12,854棟), `1920x1080`, `mid` 品質, `pan` シナリオ (`camera_height=450`), RTX 3080, 30.004 秒 (1,754 フレーム)

---

## 1. エグゼクティブサマリー

RTX 3080 / 1080p Mid 環境における本計測は **典型的なCPUネック（および特定のGPU透明シェーダ集中＋メモリ肥大）** の状態にある。

1. **CPUボトルネックによる60 FPS未達**: GPUフレーム時間は平均 **5.654 ms**（16.67 ms 枠の約34%）と大きく余っているにもかかわらず、フレーム時間平均は **17.106 ms（58.46 FPS）** に留まっている。メインスレッドの描画発行 (`render_call_ms` 平均 **8.220 ms**) とフレーム周辺処理 (`other_ms` 平均 **6.750 ms**、内 `post_sim_ms` **4.570 ms**) が支配的。
2. **極端なヒッチ（1% Low 9.54 FPS / Max 651.06 ms）**: カメラ移動に伴う 128m 境界で道路ジオメトリの再構築と GPU アップロードがメインスレッド上で同期実行され、`prepare_draw_ms` が最大 **610.17 ms** まで跳ね上がっている。
3. **AAA標準から見て機能不全・二重投資になっている描画機構**:
   - **高度450mの車両群が全て半透明フルメッシュ＋巨大ウーバーシェーダにフォールバック**: 距離フェード (`tint.a < 1.0`) により **7,332台の車両が不透明パスから全除外** され、深度書き込みなしの透明パスで2,340行級ウーバーシェーダ (`transparentOverlayPS` → `shadeSurface`) を走らせ、**GPU全体時間の 30.2% (1.705 ms)** を単一パスで消費している。
   - **ヒット率 0.92% の Virtual Material Atlas**: 276 MB の VRAM と毎フレームの重い CPU プランニングを払いながら、キャッシュ描画三角形は **0.92%**（約1,696万 vs フォールバック約18.26億）に過ぎない。さらに **Terrain Material Cache は建物存在下で100%無効化**（ヒット 0 回）されている。
   - **建物 12,854棟のインスタンス数 0・単一巨大メッシュ化**: `authored_building_instances=0` で 3,031万頂点・約2.1 GB を単一メッシュ群として抱え、Prepass＋Color で毎フレーム平均 **2,241万三角形**（1080p Mid のAAA基準の約5〜10倍）をラスタライズしている。

---

## 2. 実測テレメトリ内訳（`default` vs `explicit-off`）

### 2.1 全体パフォーマンス比較（`far-glass-default-ab-2026-11-13`）

| 指標 | `default` (Far Glass ON) | `explicit-off` (Far Glass OFF) | 備考 |
|---|---:|---:|---|
| FPS (平均) | **58.46 FPS** | 31.20 FPS | Far Glass により 117,559 → 84.3 draws へ改善済 |
| 1% Low / 0.1% Low | **9.54 / 1.84 FPS** | 5.79 / - FPS | 道路同期再構築スパイクが支配 |
| `frame_ms` 平均 / p95 / max | **17.11 / 27.20 / 651.06 ms** | ~32.05 / 43.21 / 652.96 ms | `default` でも目標 16.67ms を超過 |
| `cpu_draw_ms` (`render_call_ms`) | **8.08 (8.22) ms** | 18.64 ms | `default` でも CPU描画発行だけで 8.22ms |
| `other_ms` (`post_sim` + `prepare_draw` 等) | **6.75 ms** (p95 14.13 / max 636.63) | - | シミュレーション外のCPU負荷が重い |
| `simulation_ms` | **1.15 ms** (max 77.20 ms) | 2.01 ms | 今回の主犯はSimではなく描画周辺 |
| `gpu_ms` 平均 / p95 / max | **5.65 / 7.15 / 16.39 ms** | 9.92 ms | RTX 3080 に対してGPUは十分に余力あり |
| API Draw Calls / フレーム | **1,678.73** | 119,223.98 | 依然 AAA 標準 (500〜1,000以下目標) より多い |
| 三角形数 / フレーム | **22,410,120** (22.41M) | 22,411,166 | 1080p Mid として過剰（2x変換＋LOD不足） |
| Working Set / Private Bytes (Max) | **10.53 GB / 14.82 GB** | - | 30.3M頂点CPU/GPU保持等が圧迫 |
| Local VRAM (Mean / Max) | **2.93 GB / 3.51 GB** | - | 未使用キャッシュ等を含む |

### 2.2 CPU (`render_call_ms` / `other_ms`) と GPU (`gpu_ms`) の詳細ブレークダウン (`default`)

| CPUフェーズ (`perf.txt.frames.csv`) | 平均 (ms) | p95 (ms) | 最大 (ms) | 主な処理内容 |
|---|---:|---:|---:|---|
| `renderer_ground_ms` | **3.372** | 4.194 | 8.116 | 早期建物＋Virtual Material計画＋地形＋ **道路957 Draw**＋交通 |
| `renderer_shadow_ms` | **1.684** | 2.346 | 4.454 | 全リソース走査による影キャッシュキー生成 (再利用率98.2%) |
| `renderer_setup_ms` | **1.457** | 2.023 | 56.255 | ヒープDescriptor全再書込・コンパクトアクターカリング等 |
| `renderer_buildings_ms` | **0.936** | 1.108 | 1.913 | 建物ディテール・フォールバック建物・Far Glass 列挙/ソート |
| `renderer_finish_ms` | **0.631** | 0.772 | 1.637 | ポストプロセス・コマンド実行・Present |
| `post_sim_ms` (`other_ms`内) | **4.570** | 11.717 | 28.465 | `road_activity_ms`(1.623ms), `advisor_cpu_ms`(0.839ms), UIモデル等 |
| `prepare_draw_ms` (`other_ms`内) | **0.930** | 1.571 | **610.165** | **道路ジオメトリ同期再構築スパイク** (128mカメラグリッド境界) |
| `web_snapshot_ms` | **0.986** | 6.623 | 9.648 | WebUI 向けスナップショット生成 (max約10ms) |

| GPUパス (`perf.txt`) | 平均 (ms) | GPU比 | API Draw Calls | 問題点 |
|---|---:|---:|---:|---|
| `gpu_glass_transport_ms` | **1.705** | **30.2%** | **199.97** (`compact_actor`=193) | **最大のGPU無駄**: 7,332台の車両が半透明ウーバーシェーダへ全落ち |
| `gpu_early_buildings_ms` | **2.035** | **36.0%** | 16.89(Prepass)+16.89(Color) | Prepass (`0.889ms`) + Color (`1.067ms`) + FallbackDepth (`0.078ms`) |
| `gpu_road_pages_ms` | **0.651** | 11.5% | **956.60** | 11,534ページ中 約957ページを1枚ずつDrawCall |
| `gpu_post_ms` | **0.601** | 10.6% | 14.00 | AO(0.054), Temporal(0.120), Bloom(0.023), Composite(0.367) |
| `gpu_terrain_detail_ms` | **0.302** | 5.3% | **54.60** (`visible_pages`=17.77) | VirtualMaterial のフォールバック切替で1ページあたり約3 Drawに分裂 |
| `gpu_late_buildings_ms` | **0.208** | 3.7% | (~96 / 191.85分割) | 建物フォールバックインスタンスのカラーパスが地形/道路の後に遅れて描画 |
| `gpu_shadow_ms` | **0.107** | 1.9% | 130.56(static) + 1(live) | GPU仕事は極小 (CPU側のキー生成が **1.684ms** と15倍重い) |
| `gpu_glass_authored_ms` | **0.023** | 0.4% | **84.26** | Far Glass 自体は高速化したが、CPU側で114.8万レンジを毎回列挙・ソート |
| `gpu_transport_opaque_ms` | **0.010** | 0.2% | **1.00** | 車両が不透明パスでほぼ1台も描かれていない証拠 |

---

## 3. AAA基準と比べた「無駄な描画処理」の詳細分析

### 【無駄 1 / 最重要 GPU+Shader】距離フェード車両 7,332台の「不透明パス全除外 → 巨大透明ウーバーシェーダ強制実行」
- **実測値**: `gpu_glass_transport_ms = 1.705 ms` (**全GPU時間の30.2%**)、`api_draw_transport_opaque = 1` vs `api_draw_transport_transparent = 199.97` (`compact_actor_draws = 193`, `compact_actor_visible = 7332`)、`camera_height = 450`。
- **コード根拠**:
  - [road_activity.h](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/graphics/road_activity.h#L25-L26) と [frame_presentation.inc](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/app/main_parts/frame_presentation.inc#L788-L843) により、`camera_world_height > 320.0` では `road_activity_visibility.individual < 1.0` となる（本ベンチは `camera_height = 450`）。
  - [road_activity.cpp](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/graphics/road_activity.cpp#L1312) → [road_activity.cpp](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/graphics/road_activity.cpp#L1863) により、**全車両・歩行者の `instance.tint[3]` が `< 0.999F`** になる。
  - [dx12_renderer.cpp](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/graphics/dx12/dx12_renderer.cpp#L11613-L11623) の不透明パス (`draw_transport_overlays(false)`) が `maximum_source_alpha * tint[3] < .999F` で **全7,332台の車両を丸ごとスキップ** する（結果 `api_draw_transport_opaque = 1`）。
  - 続く透明パス (`draw_transport_overlays(true)`) の [dx12_renderer.cpp](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/graphics/dx12/dx12_renderer.cpp#L11639-L11657) では、`!opaque_tint` (`tint[3] < 1.F`) 時にガラス部分 (`glass_index_count`) ではなく **車両メッシュ全体 (`actor_template.index_count`)** を描画し、さらに `tint[3]` の切り替わりごとにドローコールを分割する。
  - しかも `material_scale = 0.65` (`>= 0.5F`) のため [dx12_renderer.cpp](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/graphics/dx12/dx12_renderer.cpp#L8807) の `aerial_materials` が `false` になり、軽量な `aerialActorTransparentPS` ではなく [dx12_renderer.cpp](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/graphics/dx12/dx12_renderer.cpp#L1944-L1955) の `road_actor_instance_transparent_pipeline_state_`（**`DepthWriteMask = ZERO`**・αブレンド有効・ピクセルシェーダは [basic.hlsl](file:///c:/Users/toru3700X/Desktop/Metroplex/shaders/basic.hlsl#L4899-L4904) `transparentOverlayPS` → [basic.hlsl](file:///c:/Users/toru3700X/Desktop/Metroplex/shaders/basic.hlsl#L2385-L4725) **約2,340行の巨大ウーバーシェーダ `shadeSurface`**）で描画される。
- **何がAAAと比べて無駄か**:
  - **Depth-Write 無効による自己・相互オーバードロー**: 車の天井・ボンネットの奥にあるシャーシ・タイヤ・内装・反対側の車輪までZテストで棄却できず全フラグメントをシェーディングしている。
  - **本来不透明であるべき距離フェードにαブレンドを使用**: UE5 / Forza / Cities系やAAAオープンワールドでは、LOD/距離フェードは **ディザリング (Screen-Door / Stipple Transparency + TAA)** で処理して不透明パスに留めるため、シェーダコスト・Zカリング・シャドウ整合性を失わない。
  - **ウーバーシェーダ分岐**: 数ピクセルサイズの遠景車両1台1台に対し、火炎・煙・日本道路標識・駅点字ブロック・水面・芝生・情報オーバーレイ分岐を含む巨大 `shadeSurface()` を実行している。

---

### 【無駄 2 / 重大 CPU】98.2%再利用している静的シャドウキャッシュの毎フレーム全走査キー生成
- **実測値**: `renderer_shadow_ms = 1.684 ms` (CPU) に対し `gpu_shadow_ms = 0.107 ms` (GPU)。`shadow_cache_reuse_ratio = 0.9819` (`reused=3851`, `rendered=71`), `shadow_static_redraw_cascades_per_frame = 0.022`。
- **コード根拠**:
  - [dx12_renderer.cpp](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/graphics/dx12/dx12_renderer.cpp#L9399-L9653): シャドウが有効な毎フレーム、各カスケードごとに全 `terrain_pages_`、`road_pages_`、`building_details_`、`authored_building_tiles_`、`instance_batches_`（833バッチ）をイテレートし、フラスタム判定・リビジョン・バウンズ・定数を `shadow_key_scratch_[cascade]` へ詰め込み全要素比較している。
  - さらに [dx12_renderer.cpp](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/graphics/dx12/dx12_renderer.cpp#L10006-L10039) のライブシャドウ判定では、**毎フレーム・毎カスケードでローカルの `std::vector<std::uint64_t> key` をヒープ確保**して `road_actor_instance_templates_` を走査後 `std::move` している。
- **AAA標準との比較**:
  - AAAエンジンは「毎フレーム全シーンを走査して同値チェックする」のではなく、オブジェクト/チャンク側の **Dirty Flag / Spatial Hash / バウンディングボリュームツリー (BVH) の変更通知（Push型無効化）** でカスケードを無効化する。98%以上変更が起きない静的シャドウなら判定コストは 0.02 ms 未満になるべき領域に **1.684 ms（フレーム予算の10%）** を消費している。

---

### 【無駄 3 / 重大 CPU+VRAM】ヒット率 0.92% の Virtual Material Atlas と 100% 無効な Terrain Material Cache
- **実測値**:
  - `virtual_material_selected_frames = 1728 / 1754`、`virtual_material_bytes_peak = 276,301,312` (**約263.5 MiB**)、`virtual_material_fill_count = 417`、`virtual_material_invalidations = 304`。
  - しかし **`virtual_material_cached_triangles = 16,964,544` vs `virtual_material_fallback_triangles = 1,825,613,016`** → **キャッシュ実効ヒット率はわずか 0.92%**（99.08%がフォールバック描画）。
  - さらに `api_draw_terrain = 54.60`（可視地形ページ `visible_terrain_pages = 17.77` の **約3.07倍** のドローコール）。
  - 一方、`terrain_material_cache_enabled_frames = 1754` に対し **`hit_frames = 0`, `fill_frames = 0`, `early_occluder_frames = 1754`**（**100% 休眠**）。
- **コード根拠**:
  - **Terrain Material Cache の常時無効化**: [dx12_renderer.cpp](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/graphics/dx12/dx12_renderer.cpp#L10674-L10681) で `opaque_buildings_first_ && draw_buildings` が真（＝建物がある通常都市シーン全て）だと `material_cache_early_occluders = true` となり、`material_cache_eligible = false` で完全に無効化される。
  - **Virtual Material の厳しすぎる幾何/異方性ゲート**: [virtual_material_projection.h](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/graphics/virtual_material_projection.h#L87-L105) にて `virtual_material_screen_density_` がデフォルト OFF ([dx12_renderer.cpp](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/graphics/dx12/dx12_renderer.cpp#L2061)) の場合、`material_fade_begin = 0.18` m と傾斜伸長 `major_world_upper * surface_stretch > 0.18`、さらに `filter_world_upper <= texel * 3.` の三重ゲートが斜め俯瞰 (`pan`, `pitch=0.96`, `height=450`) の地形範囲の大半を `reject(6)` で弾く。
  - **CPU計画オーバーヘッドとドローコール分裂**: それでも毎フレーム [dx12_renderer.cpp](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/graphics/dx12/dx12_renderer.cpp#L10811-L11181) で可視範囲収集・オーナー境界計算・リクエストソート・`atlas.plan.plan` を実行し、描画側 [dx12_renderer.cpp](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/graphics/dx12/dx12_renderer.cpp#L11236-L11257) がキャッシュ命中区間とフォールバック区間が切り替わるたびに **PSO切替＋`flush()`（DrawIndexedInstanced分割）** を発生させ、17.8ページの地形に 54.6回の Draw Call を費やしている。
- **AAA標準との比較**:
  - Unreal Engine (RVT / Virtual Texture) や Frostbite 等では、GPU側のサーフェスフィードバックまたは距離/ミップ基準でタイルの大部分（70〜95%以上）をページングし、**フォールバック側とは別パスではなく単一VTシェーダ＋ミップフェールセーフ** で処理するため、1%未満のキャッシュのために 263 MB のVRAM・毎フレームCPUプランニング・PSO切替を払うことはない。

---

### 【無駄 4 / 重大 CPU+ヒッチ】128mグリッドごとの道路ジオメトリ同期再構築と 957回の個別ページ描画
- **実測値**:
  - `api_draw_roads = 956.60` (`visible_road_pages = 956.60`, `gpu_road_pages_ms = 0.651 ms` → 1 Draw Call あたりわずか **0.68 µs** の極小ドロー乱発)。全 API Draw Call (`1,678.73`) の **57.0%** を道路ページが単独で占める。
  - ヒッチ上位2フレーム:
    - `slow_frame_0_ms = 651.06 ms` (`prepare_draw_ms = 610.17 ms`, `upload_bytes = 27.20 MB`, `rebuild_count = 324`) → ログ `Road render update: 347 dirty segments, 324 pages, 187.574 ms`
    - `slow_frame_1_ms = 436.82 ms` (`upload_bytes = 24.90 MB`, `rebuild_count = 315`) → ログ `Road render update: 337 dirty segments, 315 pages, 128.819 ms`
- **コード根拠**:
  - [frame_presentation.inc](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/app/main_parts/frame_presentation.inc#L1766-L1819): `road_source.segments().size() >= 8192U`（Hachiyo は 15,130 セグメント）時、カメラ中心を `128.0 m` 単位に丸めたフォーカス半径 640m の変更で `geometry_dirty = true` となり、**メインスレッド上で同期的に `road_cache.rebuild_geometry()` ＋ `build_road_visual_snapshot()` ＋ 25〜27 MB の GPU再アップロード** が走る。
  - [dx12_renderer.cpp](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/graphics/dx12/dx12_renderer.cpp#L11675-L11696): 全 11,534 ページを CPU で毎フレーム走査し、可視約 957 ページごとに `IASetVertexBuffers`・`IASetIndexBuffer`・`DrawIndexedInstanced` を個別に発行している。
- **AAA標準との比較**:
  - **描画発行**: 同一マテリアル・同一PSOの静的な道路チャンク群は、巨大バッファへパック済み (`packed=true, resources=3`) であるにもかかわらず CPU から 957 回個別描画しており、**`ExecuteIndirect` (MultiDrawIndirect)＋GPUフラスタムカリング** や **遠距離道路ページの空間統合（HLODマージ）** を行えば 1〜数 Draw Call に圧縮できる。
  - **ストリーミング**: 128m境界での数百ミリ秒ブロッキング再構築は AAA では厳禁であり、ワーカースレッド非同期生成＋フレーム当たりアップロード上限（例: 2〜4 MB/frame または距離ヒステリシス付きリング更新）で平準化される。なお [frame_presentation.inc](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/app/main_parts/frame_presentation.inc#L1821-L1822) の `run_render_prewarm` は `segments >= 8192` で早期リターンし、巨大都市ほど事前ウォームアップが機能せず一括同期再構築に落ちる設計になっている。

---

### 【無駄 5 / 中〜大 GPU+メモリ】12,854棟の「非インスタンス・3,031万頂点単一メッシュ」と二重頂点処理 (Z-Prepass常時ON)
- **実測値**:
  - `fixture_buildings = 12,854`, `authored_building_instances = 0`, `authored_building_vertices = 30,316,215`, `authored_building_triangles = 32,169,343`, `authored_upload_requested_bytes = 2,103,913,011` (**約 2.10 GB**)。
  - 起動時空間分割に `initial authored mesh CPU: total=9463.068ms` (`authored_spatial_ms = 6000.52ms`, `rebuilt = 3927`)。
  - 毎フレーム描画三角形 **`22.41 M triangles/frame`**（1080p Mid）。内訳は早期建物 Prepass (`0.889 ms`, `16.89 draws`) + Color (`1.067 ms`, `16.89 draws`) + Fallback Depth (`0.078 ms`) + Late Buildings (`0.208 ms`)。
  - メモリ: `working_set` 最大 **10.53 GB**, `private_bytes` 最大 **14.82 GB**, `local_vram` 最大 **3.51 GB**。
- **コード根拠**:
  - [dx12_renderer.cpp](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/graphics/dx12/dx12_renderer.cpp#L10343-L10365): タイリング済みパス (`authored_building_tiles_visible_`) ではなく、単一の巨大頂点/インデックスバッファ (`authored_building_vertex_buffer_`, `authored_building_index_buffer_`) を粗いレンジカリング (`16.89 draws`) のみで全描画している。同型・類似棟のハードウェアインスタンシングも、中〜遠距離向けの建物メッシュLOD / HLOD も効いていない。
  - [dx12_renderer.cpp](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/graphics/dx12/dx12_renderer.cpp#L1639-L1669): `building_depth_prepass_enabled_` は環境変数 `0` 指定時以外は **デフォルトON**（ログ出力は誤って `default OFF; exact 1 enables` になっている）。カットアウト無しの不透明壁面を含め全可視メッシュの頂点を Prepass ([authored_prepass_ps.hlsl](file:///c:/Users/toru3700X/Desktop/Metroplex/shaders/authored_prepass_ps.hlsl#L6-L8) は全ピクセルで `evaluateAuthoredOpaqueCoverage` 内 `mainPS` 依存をコンパイルし、実質カラーパスと同等のクリップ評価を要求) とカラーパスの **2回変換** しているため、毎フレーム 2,241万三角形に膨らんでいる。
  - さらに [dx12_renderer.cpp](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/graphics/dx12/dx12_renderer.cpp#L10457-L10506) の `draw_fallback_buildings` でも Depth-only パスと Color パスの2回描画が発生し、Color パス側が地形・道路より後ろ（Line 11821）に回されているため初期Z遮蔽の効率も落ちている。
- **AAA標準との比較**:
  - 都市規模のレンダリングでは **アセットプロトタイプ単位の GPU Instancing / DrawIndirect + 距離別 LOD / 街区単位 HLOD (Merged Proxy)** が標準であり、全建物ポリゴンを 2.1 GB の展開済み非インスタンスバッファとして CPU/GPU 両面に常駐させることはない（Private Bytes 14.8 GB 膨張の主要因）。
  - RTX 3080 / 1080p 環境で画面ピクセル数（約207万px）の **10倍以上** の 2,241万三角形を毎フレーム変換しており、Meshlet / Cluster Culling や HZB Occlusion Culling がないため遮蔽された建物背面・裏路地もそのまま変換されている。

---

### 【無駄 6 / 中 CPU】Far Glass 有効後も残る「114.8万ガラスレンジのCPU全列挙・ソート」と ExecuteIndirect 未使用
- **実測値**: `default` では `explicit-off` の `api_draw_glass = 117,559` (`5.17ms sort + 3.94ms submit`) から `api_draw_glass = 84.26` (`gpu_glass_authored_ms = 0.023ms`) まで劇的に改善した。しかし依然として **`glass_range_candidates = 1,147,972`、`glass_blocks_tested = 8,969`、`glass_enumeration_ms = 0.508 ms`、`glass_sort_ms = 0.264 ms`（計約 0.78 ms CPU）、`glass_indirect_calls = 0`** が残存している。
- **コード根拠**:
  - [dx12_renderer.cpp](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/graphics/dx12/dx12_renderer.cpp#L573-L576): `METROPLEX_EXPERIMENTAL_GLASS_INDIRECT` はデフォルト OFF (`experimental_glass_indirect_ = false`)。
  - [dx12_renderer.cpp](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/graphics/dx12/dx12_renderer.cpp#L11929-L12285): Far Glass のピクセル閾値 (12 px) 以下の遠景ブロックは `far_draws` (約20 draws) に統合されたが、閾値内と判定された近〜中景の **約16.5万〜114.8万レンジ候補に対するCPU側での走査・ブロック深度テスト・可視距離ソート** が毎フレーム走っている。
- **AAA標準との比較**:
  - 近景窓ガラスのソートやカリングもコンピュートシェーダ（GPUカリング＋`ExecuteIndirect`）へ逃がすか、同一建物内ガラスのバッチ粒度を高めることで CPU 0.78 ms をほぼ 0 ms にできる。

---

### 【無駄 7 / 中 CPU+制御ロジック】毎フレーム Descriptor 全再書込と、CPU律速下で意味をなさない GPU Budget 降格
1. **Texture Pool Descriptor の毎フレーム全再書込** ([dx12_renderer.cpp](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/graphics/dx12/dx12_renderer.cpp#L8614-L8664)):
   - `material_pool_upload_bytes_total = 0`（30秒間アップロード0回）であるにもかかわらず、毎フレーム `material_requests` ベクタを構築し、`road_texture_heap_` と `building_texture_heap_` の両方に `write_descriptors` / `write_legacy_alias` を実行している。Bindless 化または `texture_pool_generation_` が変化した時だけの再書込で済む処理。
2. **CPU負荷で Tier 2 へ常時降格し続ける `VisualGpuBudgetController`** ([visual_tuning.h](file:///c:/Users/toru3700X/Desktop/Metroplex/engine/graphics/visual_tuning.h#L120-L131,L185)):
   - `gpu_ms` は **5.654 ms** でターゲット (`16 ms`) に対して圧倒的に余裕があるのに、`observe_cpu` が CPU 18.4 ms 超えを検知して `cpu_tier_ = 2` へ引き上げている（全1,754フレーム中 **1,703フレームが Tier 2**）。
   - 結果、`detail_scale = 0.64`, `material_scale = 0.65`, `post_scale = 0.60`, `shadow_cascades = 2` に画質を落とすものの、**真のCPUボトルネック（Shadowキー走査・Road 957 DrawCall・VirtualMaterial計画・`post_sim_ms`）は Tier 2 にしてもほぼ減らない** ため、画質だけ下がって Tier 0 へ復帰できない悪循環に陥っている。
3. **`post_sim_ms` (平均 4.570 ms / p95 11.717 ms) と `web_snapshot_ms` (平均 0.986 ms / max 9.648 ms)**:
   - 描画コール以前の準備フェーズ (`frame_presentation.inc`) で `road_activity_ms` (1.623 ms, max 13.60 ms: エンティティピックインデックス構築・アクター結果受け渡し) や `advisor_cpu_ms` (0.839 ms)、WebUI向けスナップショット構築（全ポスト時 24.4 MB、デルタ含む送信 11.3 MB）がメインスレッドを占有し、60 FPS のCPU予算 (16.67 ms) を食いつぶしている。

---

## 4. 改善優先度ロードマップ（推定効果付き）

| 優先度 | 対象 | 施策概要 | 期待効果 |
|---|---|---|---|
| **P0 (最優先)** | 車両透明フォールバック | `road_activity` の遠距離フェード (`camera_height > 320`) にαブレンドを使わず **不透明パス + Dithered Alpha** 化し、遠景車両を軽量 `aerialActorPS` へルーティング | GPU **`-1.3〜1.5 ms`** (`gpu_glass_transport_ms` 1.71ms の大部分を削減) |
| **P0 (最優先)** | 道路ページ同期再構築 & 957 Draws | ①128m境界での `road_cache.rebuild_geometry` をワーカースレッド非同期化＋分割アップロード、②`road_pages_` の統合 / `ExecuteIndirect` 化 | **1% Low 9.54 FPS / 651ms スパイクの根絶** + CPU描画時間大幅削減 |
| **P1 (高)** | Shadow Cache キー全走査 | 毎フレーム全ページ/全バッチを走査・`std::vector` 生成する比較方式を廃止し、変更イベント/Dirty Flag駆動へ置換 | CPU `renderer_shadow_ms` **1.68 ms → <0.1 ms** |
| **P1 (高)** | Virtual Material / Terrain Cache 整理 | 現状 0.92% しか使われていない Virtual Material Atlas（263 MB VRAM）のゲート見直し（または無効化検証）と、建物有無で Terrain Cache が完全停止する条件の見直し | CPU `renderer_ground_ms` **約1〜2 ms 削減** + Terrain DrawCall 54.6→18 + VRAM **263 MB 削減** |
| **P2 (中)** | 建物メッシュ構造 & Prepass | ①`authored_building` のタイル/HLOD/インスタンシング移行による 2.1 GB 単一メッシュ廃止、②カットアウト不要建物の Z-Prepass 回避または近景限定化 | 三角形数 **2,241万 → 半減以下** + CPU/GPU/メモリ (14.8 GB) 大幅削減 |
| **P2 (中)** | Far Glass / Texture Pool / CPU Budget | ①`experimental_glass_indirect_` 検証・有効化と近景ブロック粒度調整、②Texture Pool の変更時のみ Descriptor 更新、③`VisualGpuBudgetController::observe_cpu` と描画負荷の分離、④`road_activity` / `web_snapshot` の頻度制御 | CPU **+1.5〜2.5 ms 削減** ＋ Tier 2 誤降格の解消 |

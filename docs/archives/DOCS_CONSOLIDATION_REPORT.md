# ドキュメント統合レポート（実行ログ）

正本ではない。2026-09-16 後続パスで DELETE を実行し、本ファイルを `docs/archives/` へ移した。ダンプ先は `docs/archives`（Windows 上 `docs/Archive` と同じ）。`docs/SUPPORT.md` / `docs/KNOWN_ISSUES.md` はルートへ再作成。Steam パックと `docs/model_catalog/images/` は残した。

## 1. 方法

コード先行。`CMakeLists.txt`、`cmake/`、`engine/`、`tests/`、`workplace/`、`assets_source/`、`scripts/package_release.ps1`、`VERSION` を正とし、旧 docs は矛盾検出と分類にだけ使った。日付付き都市レポート（Shinkyo / Hachiyo / Machi / `*_YYYYMMDD.md`）は正本へ移植していない。

ディスク上の `docs/` 直下 Markdown は本作業開始時すでに空に近く、実体は `docs/archives/`（140 md）、`docs/model_catalog/`、`docs/steam_achievements/`。Git はなお `docs/*.md` を追跡し、作業ツリーでは `D`（削除）。Windows 上 `docs/Archive` と `docs/archives` は同一フォルダに見えるが、実パスは `archives`。

## 2. 分類（インベントリ）

| 分類 | 件数（概数） | 意味 |
| --- | ---: | --- |
| canonical_candidate | ~45 | 現行製品を述べ、5 正本へ吸収したサブシステム文書 |
| current_reference | ~50 | コマンド表・台帳画像・Steam 登録パック。正本はポインタのみ |
| historical_report | ~70 | 都市名・日付付き作業ログ |
| obsolete | ~15 | コードと明確に矛盾、または二重定義 |
| uncertain | 下記 §7 | コード未確認 |

ルート（docs 外、未移動）: `README.md`、`THIRD_PARTY.md`、`go_to_release.md`、`Instruction.md`、`3d_models.md`、`super_document_claude.md`。`DEVELOPMENT_HANDOFF.md` は作業ツリーに無い。

## 3. 主な矛盾（旧 docs / README → コード）

| 旧記述 | コード |
| --- | --- |
| ワールドセーブ format 20、Chronology v5、ParcelBuildings v3 | `SaveFormatVersion = 23`。Chronology **7**、ParcelBuildings **4**、Rail 11。互換下限 14 |
| README「22 CTest」 | CMake の `add_test` はそれを大幅に超える |
| README / 旧資料「成長建物 30」またはギャラリー 43 | `growable_buildings.cpp` の `SeedDefinition` は **58** |
| `TRANSPORT.md`「車両は将来」 | 個体エージェントは今も無い。表示サンプル `road_activity` とリンク配分は実装済み |
| `MunicipalFinanceConfig::initial_cash = 10000` | 製品の開始資金は `GameSession::difficulty_config_for`（Normal $500,000） |
| 専用 BGM 6 枠が意図的無音 | Music スロットは ambient WAV を割り当て。欠落時のみ無音クリップ |
| ソースツリー `source/` | 実体は `engine/`。`game/` はスタブ |
| CMake / `package_release.ps1` が `docs/SUPPORT.md` をコピー | 作業ツリーにそのパスが無い（`docs/archives/SUPPORT.md` にある） |
| Steam ダッシュボード登録済み | コードと `registration.json` はクライアント実装。公開はコード外で未完了と旧 STEAM 文書が述べる |
| `BUILDING_DEVELOPMENT.md` を現行成長の権威とする | 製品 tick は `ParcelBuildingSystem`。`BuildingDevelopmentSystem` はセーブされるが tick されない |
| `UtilitySystem` / `LogisticsSystem` / `RegionalSystem` / バス列挙を現行プレイとする | `main.cpp` は電力・上下水線網、`AggregateGoodsFlow`、単一都市。バスは `ActiveTravelModeCount = 2` |
| MTX をゲームメッシュとする | `.mtx` はメタデータのみ。OBJ 以外のインポータ無し |
| 遅延レンダラ / フレームグラフ / Vulkan | `Dx12Renderer::render_frame` のフォワード HDR 直書き |

## 4. 正本 5 ファイルの分担

| ファイル | 範囲 |
| --- | --- |
| `docs/00_PROJECT.md` | 製品定義、レイアウト、build.bat、規約、都市名フィクスチャの意味 |
| `docs/01_GAME_DESIGN.md` | プレイヤー規則（ゾーン、建物、道路、鉄道、ユーティリティ、経済、UI） |
| `docs/02_TECHNICAL.md` | 層、sim/render 分離、セーブ版、モジュールパス、コード上の性能制約 |
| `docs/03_CONTENT_VISUAL.md` | オーサ vs 生成、フォーマット、アイコン、音、シェーダ。カタログ非複製 |
| `docs/04_RELEASE.md` | パッケージ、Steam、実績、サポート。チェックリストの日付付き合格は再掲しない |

## 5. 旧ファイルへの推奨（DELETE / ARCHIVE / KEEP）

**このパスでは削除していない。** 次は後続クリーンの推奨。

### KEEP（衛星。正本に中身を貼らない）

| パス | 理由 |
| --- | --- |
| `docs/steam_achievements/**` | Steam 登録パック（JSON は参考、アイコン実体） |
| `docs/model_catalog/images/**` | 連絡シート。台帳 md 本文は古い |
| `docs/archives/SUPPORT.md` | パッケージが同梱するサポート文。CMake が `docs/SUPPORT.md` を指すため、ルートへ戻すか CMake 修正が必要 |
| `docs/archives/KNOWN_ISSUES.md` | 同上 |

### DELETE（作業ログ。正本へ不要）

`docs/archives/` の日付付き・都市名レポート:

- `SHINKYO.md` および `SHINKYO_*.md`（17）
- `HACHIYO.md` および `HACHIYO_*.md`（8）
- `MACHI_FIXES_20260915.md`、`MACHI_ROAD_CONTINUITY_20260915.md`、`MACHI_WIRES_ZONING_20260915.md`
- `TAMAGAWA_100K.md`、`STORE_LEAD_20260911.md`
- `*_20260905.md` … `*_20260916.md` のビジュアル/地形作業ログ（G0、LANDSCAPE、NIGHT、WINDOW、VEHICLE、PEDESTRIAN、CINEMATIC、HORIZON、PRODUCT_STAGE45、VISUAL_DEEPENING、VISUAL_TEN_PASS、ROAD_CONSTRUCTION、ROAD_UTILITIES、RELEASE_STAGE1、AAA_VISUAL_OVERHAUL_CHECKLIST、CITY_VISUAL_PRODUCTION_PHASE1、CONSTRUCTION_REVIEW、COMPLETION_REPORT）
- `STEAM_VISUAL_V01_V05.md`、`STEAM_VISUAL_V06_V10.md`、`STEAM_999_PRODUCTION_PLAN.md`
- `STATION_EDGE_POCKETS.md`、`STATION_LIFE.md`、`STATION_PHOTO_MODE.md`、`STATION_SHOP_EDGES.md`（実装はコード。文書は作業メモ）
- `VISUAL_GOLDEN_SCENE.md`（固定キャプチャ作業）

Git が追跡する同名の削除済み `docs/*.md` も **復元しない**（DELETE 相当）。

### ARCHIVE（吸収済みの設計メモ。当面 `docs/archives/` に残してよい）

`ARCHITECTURE`、`SIMULATION`、`INTEGRATED_SIMULATION`、`GAME_LOOP`、`ECONOMY`、`TRANSPORT*`、`CIVIC_SERVICES`、`UTILITIES`、`WATER_SEWAGE`、`MUNICIPAL_FINANCE`、`MUNICIPAL_REGIONAL`、`LAND_*`、`HOUSING_LAND_USE`、`PROPERTY_MARKET`、`MIGRATION`、`FREIGHT_LOGISTICS`、`GOODS_FLOW`、`HUMAN_CAPITAL_HEALTH`、`HYDROLOGY`、`ENVIRONMENT`、`EVENT_SYSTEM`、`DIFFICULTY`、`PROGRESSION`、`TUTORIAL`、`DEMO`、`BUILDING*`、`BUILTIN_GROWABLE_BUILDINGS`、`CONSTRUCTION_TOOLS`、`PLAYER_*`、`PRODUCTION_UI`、`UI_*`、`WEB_UI`、`DATA_VISUALIZATION`、`CHART_GROWTH_VIEW`、`ADVISOR_NEWS`、`CITY_NEWS`、`NOTIFICATIONS`、`AUDIO*`、`ASSET_*`、`MTX_FORMAT`、`MATERIAL_TEXTURE_RUNTIME`、`RENDERING`、`VISUAL_RENDERING`、`VISUAL_STYLE`、`GPU_INSTANCING`、`METROPOLITAN_VIEW`、`INTERACTION_PRESENTATION`、`TERRAIN_*`、`ROAD_INFRASTRUCTURE_VISUALS`、`PUBLIC_TRANSIT_RAIL`、`STATION_TRAIN_BUILDERS`、`SAVE_COMPATIBILITY`、`WORLD_FORMAT`、`WORLD_SCALE`、`SHIPPING`、`RELEASE_CHECKLIST`、`STANDARD_NEW_GAME_ACCEPTANCE`、`PERFORMANCE_BUDGET`、`BALANCE_BASELINE`、`CODING_STYLE`、`ABSTRACT_SYSTEM`、`UTILITY_CHARTS`、`STEAM_INTEGRATION`。

### ファイル単位アクション（ディスク上の docs）

凡例: A = ARCHIVE、D = DELETE 推奨、K = KEEP。

**steam_achievements（K 一括）:** `index.html`、`preview.png`、`registration.json`、`icons/MP_*_{locked,unlocked}.{png,svg}`（10 実績 × 4）。

**model_catalog/images（K 一括、36 ファイル）:** 連絡シート・ページ画像・`growable_capture_manifest.txt`。

**archives/*.md**

| ファイル | 旧分類 | 推奨 |
| --- | --- | --- |
| 3D_MODEL_CATALOG.md | current_reference | A（画像は K。本文件数は古い） |
| AAA_VISUAL_OVERHAUL_CHECKLIST.md | historical_report | D |
| ABSTRACT_SYSTEM.md | canonical_candidate | A |
| ADVISOR_NEWS.md | canonical_candidate | A |
| ARCHITECTURE.md | canonical_candidate | A |
| ASSET_ART_GUIDE.md | current_reference | A |
| ASSET_BUILDER.md | canonical_candidate | A |
| ASSET_COMMANDS.md | current_reference | A（CLI は 03 と examples） |
| ASSET_FORMAT.md | canonical_candidate | A |
| ASSET_RUNTIME.md | canonical_candidate | A |
| AUDIO.md | canonical_candidate | A |
| AUDIO_RUNTIME.md | canonical_candidate | A |
| BALANCE_BASELINE.md | current_reference | A |
| BUILDING.md | obsolete（BUILDINGS と重複） | A |
| BUILDING_DEVELOPMENT.md | canonical_candidate | A |
| BUILDING_VISUAL_PIPELINE.md | canonical_candidate | A |
| BUILDINGS.md | canonical_candidate | A |
| BUILDINGS_DEVELOPMENT.md | obsolete（重複） | A |
| BUILTIN_GROWABLE_BUILDINGS.md | current_reference | A（件数はコード） |
| CHART_GROWTH_VIEW.md | canonical_candidate | A |
| CINEMATIC_RASTER_20260915.md | historical_report | D |
| CITY_NEWS.md | canonical_candidate | A |
| CITY_VISUAL_PRODUCTION_PHASE1.md | historical_report | D |
| CIVIC_SERVICES.md | canonical_candidate | A |
| CODING_STYLE.md | canonical_candidate | A（要約は 00） |
| COMPLETION_REPORT.md | historical_report | D |
| CONSTRUCTION_REVIEW_20260905.md | historical_report | D |
| CONSTRUCTION_TOOLS.md | canonical_candidate | A |
| DATA_VISUALIZATION.md | canonical_candidate | A |
| DEMO.md | canonical_candidate | A |
| DIFFICULTY.md | canonical_candidate | A |
| ECONOMY.md | canonical_candidate | A |
| ENVIRONMENT.md | canonical_candidate | A |
| EVENT_SYSTEM.md | canonical_candidate | A |
| FREIGHT_LOGISTICS.md | canonical_candidate | A |
| G0_NATURAL_DAYLIGHT_20260915.md | historical_report | D |
| GAME_LOOP.md | canonical_candidate | A |
| GOODS_FLOW.md | canonical_candidate | A |
| GPU_INSTANCING.md | canonical_candidate | A |
| HACHIYO.md | historical_report | D |
| HACHIYO_CIVIC_SNAPSHOT_20260914.md | historical_report | D |
| HACHIYO_CPU_CULLING_20260914.md | historical_report | D |
| HACHIYO_FRAME_PACING_20260914.md | historical_report | D |
| HACHIYO_REGION_20260913.md | historical_report | D |
| HACHIYO_SIMULATION_CAPACITY_20260914.md | historical_report | D |
| HACHIYO_STREAMING_20260914.md | historical_report | D |
| HACHIYO_TRAFFIC_DELTA_20260914.md | historical_report | D |
| HORIZON_CONTINUITY_20260915.md | historical_report | D |
| HOUSING_LAND_USE.md | canonical_candidate | A |
| HUMAN_CAPITAL_HEALTH.md | canonical_candidate | A |
| HYDROLOGY.md | canonical_candidate | A |
| INTEGRATED_SIMULATION.md | canonical_candidate | A |
| INTERACTION_PRESENTATION.md | canonical_candidate | A |
| KNOWN_ISSUES.md | current_reference | K |
| LAND_USE.md | canonical_candidate | A |
| LAND_VALUE.md | canonical_candidate | A |
| LANDSCAPE_STAGE123_20260916.md | historical_report | D |
| LANDSCAPE_VISUAL_REPAIR_20260915.md | historical_report | D |
| MACHI_FIXES_20260915.md | historical_report | D |
| MACHI_ROAD_CONTINUITY_20260915.md | historical_report | D |
| MACHI_WIRES_ZONING_20260915.md | historical_report | D |
| MATERIAL_TEXTURE_RUNTIME.md | canonical_candidate | A |
| METROPOLITAN_VIEW.md | canonical_candidate | A |
| MIGRATION.md | canonical_candidate | A |
| MTX_FORMAT.md | current_reference | A |
| MUNICIPAL_FINANCE.md | canonical_candidate | A |
| MUNICIPAL_REGIONAL.md | canonical_candidate | A |
| NIGHT_LIGHTING_CONSISTENCY_20260915.md | historical_report | D |
| NOTIFICATIONS.md | canonical_candidate | A |
| PEDESTRIAN_GEOMETRY_20260916.md | historical_report | D |
| PERFORMANCE_BUDGET.md | obsolete（目標≠達成） | A |
| PLAYER_INTERACTION.md | canonical_candidate | A |
| PLAYER_UI.md | canonical_candidate | A |
| PRODUCT_STAGE45_20260916.md | historical_report | D |
| PRODUCTION_UI.md | canonical_candidate | A |
| PROGRESSION.md | canonical_candidate | A |
| PROPERTY_MARKET.md | canonical_candidate | A |
| PUBLIC_TRANSIT_RAIL.md | canonical_candidate | A |
| RELEASE_CHECKLIST.md | obsolete（日付付き合格） | A |
| RELEASE_STAGE1_20260914.md | historical_report | D |
| RENDERING.md | canonical_candidate | A |
| ROAD_CONSTRUCTION_QUALITY_20260915.md | historical_report | D |
| ROAD_INFRASTRUCTURE_VISUALS.md | canonical_candidate | A |
| ROAD_UTILITIES_20260914.md | historical_report | D |
| SAVE_COMPATIBILITY.md | obsolete（版番号遅れ） | A |
| SHINKYO.md | historical_report | D |
| SHINKYO_ACTOR_WORKER_20260913.md | historical_report | D |
| SHINKYO_ASYNC_TRANSPORT_20260913.md | historical_report | D |
| SHINKYO_AUDIT.md | historical_report | D |
| SHINKYO_FAST_TRAVERSAL_20260913.md | historical_report | D |
| SHINKYO_FRAME_TAILS_20260913.md | historical_report | D |
| SHINKYO_HORIZON_HITCH_20260913.md | historical_report | D |
| SHINKYO_INNER_PROFILE_20260913.md | historical_report | D |
| SHINKYO_LINEAR_ROADS_20260913.md | historical_report | D |
| SHINKYO_LOD_20260913.md | historical_report | D |
| SHINKYO_LOOKUP_BATCHING_20260913.md | historical_report | D |
| SHINKYO_NEAR_DETAIL_STREAMING_20260913.md | historical_report | D |
| SHINKYO_PLAYER_VIEW_20260913.md | historical_report | D |
| SHINKYO_RUNTIME_20260912.md | historical_report | D |
| SHINKYO_SIMULATION_LINEAR_20260913.md | historical_report | D |
| SHINKYO_SMOOTHNESS_20260913.md | historical_report | D |
| SHINKYO_TRANSPORT_PIPELINE_20260913.md | historical_report | D |
| SHIPPING.md | canonical_candidate | A |
| SIMULATION.md | canonical_candidate | A |
| STANDARD_NEW_GAME_ACCEPTANCE.md | canonical_candidate | A |
| STATION_EDGE_POCKETS.md | historical_report | D |
| STATION_LIFE.md | historical_report | D |
| STATION_PHOTO_MODE.md | historical_report | D |
| STATION_SHOP_EDGES.md | historical_report | D |
| STATION_TRAIN_BUILDERS.md | canonical_candidate | A |
| STEAM_999_PRODUCTION_PLAN.md | historical_report | D |
| STEAM_INTEGRATION.md | canonical_candidate | A（04 が現行要約） |
| STEAM_VISUAL_V01_V05.md | historical_report | D |
| STEAM_VISUAL_V06_V10.md | historical_report | D |
| STORE_LEAD_20260911.md | historical_report | D |
| SUPPORT.md | current_reference | K |
| TAMAGAWA_100K.md | historical_report | D |
| TERRAIN_BLUEPRINT_V4.md | canonical_candidate | A |
| TERRAIN_ROAD_VISUAL_COMPLETION.md | historical_report | A（計測ポインタとして残すなら A） |
| TERRAIN_WATER.md | canonical_candidate | A |
| TRANSPORT.md | obsolete（「車両は将来」） | A |
| TRANSPORTATION.md | obsolete（TRANSPORT 重複） | A |
| TRANSPORTATION_ECONOMY.md | canonical_candidate | A |
| TUTORIAL.md | canonical_candidate | A |
| UI_ARCHITECTURE.md | canonical_candidate | A |
| UI_ICONS.md | current_reference | A |
| UI_TYPOGRAPHY.md | current_reference | A |
| UTILITIES.md | canonical_candidate | A |
| UTILITY_CHARTS.md | current_reference | A |
| VEHICLE_MATERIALS_20260916.md | historical_report | D |
| VISUAL_DEEPENING_20260916.md | historical_report | D |
| VISUAL_GOLDEN_SCENE.md | historical_report | D |
| VISUAL_RENDERING.md | canonical_candidate | A |
| VISUAL_STYLE.md | canonical_candidate | A |
| VISUAL_TEN_PASS_20260915.md | historical_report | D |
| WATER_SEWAGE.md | canonical_candidate | A |
| WEB_UI.md | canonical_candidate | A |
| WINDOW_LIFE_20260915.md | historical_report | D |
| WORLD_FORMAT.md | obsolete（版遅れ） | A |
| WORLD_SCALE.md | canonical_candidate | A |

Git 追跡の削除済み `docs/<同名>.md` は上表と同じ推奨（SUPPORT / KNOWN_ISSUES だけルート復元を検討）。

**推奨件数（ディスク上、このパスでは未実行）:** DELETE 57 / ARCHIVE 81 / KEEP 81（Steam パック 43 + カタログ画像 36 + SUPPORT/KNOWN_ISSUES）。正本 5 + 本レポートは KEEP 対象外（新規）。

## 6. 削除していないこと

本パスは `docs/00_PROJECT.md` … `04_RELEASE.md` と本レポートだけを書いた。`docs/archives/`、`steam_achievements/`、`model_catalog/`、Git の削除インデックスは変更していない。

## 7. 未確認

- Steamworks ダッシュボード上の実績スキーマ公開状態（コード外）
- ストア起動オプションに `--steam` が付いているか
- `cmake --preset dev` が WebView probe 無しで CTest 生成できるか
- 現行バイナリでの 50K/200K/1M の建物数・FPS（README の suite_v24x はスナップショット）
- `go_to_release.md` の 25 項目のうち、どれが 2026-09-16 時点でコード完了か
- 成長 58 シードがすべて `GrowableBuildingCatalog::select` に載るか（配列はある）
- `RoadVisualLod` が現行 `main.cpp` の描画に残っているか（回廊 LOD と並存）

フォローアップで解消: `RegionalSystem` / `LogisticsSystem` / `UtilitySystem` は製品 tick に無い。Port/Airport と石炭/原子力は列挙・例のみ。WebView は子コントローラ。オーバーレイ API は無い。

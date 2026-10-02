# 技術（現行実装）

製品概要とビルドは `00_PROJECT.md`。プレイヤー規則は `01_GAME_DESIGN.md`。資産は `03_CONTENT_VISUAL.md`。

## 層

```
GameSession / 建設コマンド / WebView ブリッジ
        →  platform-neutral engine（world, sim, persist, graphics 生成）
                →  RHI（engine/graphics/rhi）
                        →  Dx12Renderer（engine/graphics/dx12）
```

Win32 は `engine/platform/windows`。音声バックエンドは XAudio2。ジョブは `engine/jobs/job_system.h`（汎用ワーカー。ECS ではない）。

フレーム: シミュレーション 20 Hz と描画が分離。追いつきは最大 **64 tick/フレーム**、バッチ途中で約 8 ms（優先モード 20 ms）超えると yield（`simulation_time_budget`）。太陽提示は別クロック。ゾーン名 `frame` / `simulation` / `rendering`。

## シミュレーションの向き

一方向パイプライン（`ChunkWorld` 人口集約 → 経済 → 輸送 OD → リンク配分）。交通は第二の人口台帳ではない。人口 LOD: Hot / Warm / Cold（`engine/simulation/population_lod.h`、`ChunkState`）。

チャンク座標と地形ページ座標は別。既定の製品フィクスチャでは `chunk_world_size` が小さい格子（50K は 4 チャンク）になり、大規模ベンチマークの 1024 チャンク想定とは別物。

製品 `main.cpp` で **tick されない**（試験・セーブに残る）: `BuildingDevelopmentSystem`、`utilities::UtilitySystem`、`freight::LogisticsSystem`、`MultimodalTransportSystem`、`regional::RegionalSystem`。コアセーブ `MPLXCORE`（`core_simulation_save.h`）は試験用で都市コンテナとは別。

鉄道だけが車両積分。道路アクターは表示。非同期ワーカーは専用プール（地形 2、道路 LOD 1、道路アクター 1、レールメッシュ 1、建物ディテール 1）。輸送 async は人口 **≥ 5e6** かつ smoke/benchmark 以外。失敗は `JobSystem::take_failures`。表示ワーカーは権威 tick を進めない。

地形編集はサンプル undo ジャーナル。非居住ページも backing に残る。`RoadTerrainDependencyIndex` が地形ページ変更を道路セグメントへ戻す。CSR の隣接は変えず延長・自由流コストを更新しうる。

水文: `engine/terrain/hydrology.h`（流域・河川クラス）。地理水域 `water_geography.h`。ゲームプレイの「洪水シミュレーション」ではなく、生成・除外・描画の入力。

## 描画

`Dx12Renderer`: DX12 のみ（FL 11_0）。**フォワード HDR**（`R16G16B16A16_FLOAT`）。2 フレーム。平行光シャドウは3カスケードと境界ブレンド。ポスト: 半解像度 SSAO、TAA、ブルーム、トーンマップ、DOF。通常プレイの DOF・ブラー・色調は Inspector で調整でき、DOF は既定で無効。`shaders/*.hlsl` → `bin/shaders/*.cso`。`scripts/compile_shaders.py` は basic だけなので CMake を正とする。

生成系（ランタイムメッシュ）: 地形 `terrain_render`、道路 `road_render` / `junction_render` / `corridor_render`、鉄道 `rail_render`、成長建物 `growable_building_mesh`、フォールバック `fallback_building_mesh`、公共/インフラ施設、`parcel_life_dressing`、植生 `terrain_vegetation`、静的インスタンス `static_instances`。アップロードはデルタ（`upload_delta.h`）。可視性 `mesh_visibility.h`。

カメラ: `engine/graphics/product_camera.h`、`metro_view.h`。画質 `GraphicsPreset`。prewarm は表示を飛ばさないソフト予算（`prewarm_budget.h`）。VRAM 数値目標の古いドキュメントは再計測していない。

WebView2 は子ウィンドウコントローラ（CompositionController ではない）。透明領域の入力をネイティブへ転送。道路プレビュー・ゾーンブラシ・選択・ヒートマップは DX12 のまま。

## セーブ

コンテナ `MPLXCITY` version **1**（`engine/shipping/city_save.cpp`）。中身:

- セッション: magic `MPGAMES1`、**v7**（実績資格ビット）。v1–6 は読み込み可、実績は ineligible
- ワールド: magic `MPLXSAVE`、`SaveFormatVersion = 26`、互換下限 **14**（`engine/persistence/world_save.h`）

都市ライブラリ: `saves/cities/<city-id>/city.mplxsave` + `autosave_0..2`。同一ディレクトリ temp → 検証 → 原子置換。失敗時は既存を残し `.bak` を試す。`.meta` はカタログ用キャッシュ。レガシー root の manual/quick/autosave は読み込み移行。

ワールドセクション ID は `SaveSectionId`。現行書き込みバージョン（`section_version`）:

| Section | Ver |
| --- | ---: |
| 多くの基本（World, Roads, Migration, Sewage, TransportDemand, GoodsFlow, Corridors, PlacedProps, PlacedAssets, RoadDistribution） | 1 |
| Water, BuildingDevelopment, Civic, HousingLandUse, Outcomes, UtilityFacilities | 2 |
| Terrain, Power | 3 |
| LandValue | 5 |
| Zoning | 4 |
| ParcelBuildings（`BuildingSaveVersion`） | 12 |
| MunicipalFinance | 10 |
| Economy | 19 |
| Disasters | 4 |
| Chronology | 8 |
| Demography | 1 |
| Rail | 12 |

`RoadDistribution` はワールド format **≥23**、`Disasters` は **≥25**、`Demography` は **≥26** で必須。Chronology v8 は人口動態 5 系列を末尾追加し、v1–7 の欠測を -1 として復元する（純増減 -1 は他の4系列が有効なら実値）。Demography は月途中の実転入出・端数・最終適用 tick を永続化し、旧セーブはロード時点から追跡する。旧文書のワールド v20 / Chronology v5 は古い。GPU キャッシュは権威外。`BuildingDevelopment` セクションは復元されるが製品は tick しない。

## 主要モジュール

| 領域 | パス |
| --- | --- |
| セッション・実績カタログ | `engine/game/game_session.*`, `achievement_catalog.h` |
| チャンク人口 | `engine/world/chunk_world.*` |
| 経済 | `engine/economy/aggregate_economy.*` |
| 土地利用一式 | `engine/land_use/` |
| 建物 | `engine/building/` |
| 道路・配分 | `engine/transport/`, `engine/corridor/` |
| 鉄道 | `engine/rail/` |
| 電力/水 | `engine/power/`, `engine/water/`, `engine/utilities/` |
| 公共 | `engine/civic/` |
| 財政 | `engine/finance/` |
| 貨物・地域 | `engine/freight/`, `engine/regional/` |
| 永続化 | `engine/persistence/`, `engine/shipping/` |
| 地形 | `engine/terrain/`（blueprint preset: RiverTerrace, MountainBasin, LakesideBasin） |
| UI 契約 | `engine/ui/web_message_contract.*`, `player_ui.*` |
| Steam | `engine/platform/steam/` |

エントリの都市ループは `engine/app/main.cpp`（巨大。契約はヘッダ側を先に読む）。フィクスチャ生成は `population_city_fixture.cpp`。

## 性能（コードに残っている制約だけ）

- 通常プレイは設定の FPS 上限（既定 60）。計測は VSync off の Release
- 道路アクター数は `RoadActivityConfig` の上限。巨大都市でも個体は増えない
- 道路メッシュ LOD は `CorridorRenderLod`（`corridor_render.cpp`、カメラ高）。`RoadVisualLod`（`road_visuals.cpp`）は活動/ゲートウェイ表示用で、現行道路スイープとは別
- CTest は `CMakeLists.txt` の `add_test` が正（数十件）
- DXGI 予算に対するバッファ prewarm キャップ（失敗時 512 MiB 保守値）
- `metroplex.exe` は MSVC `/STACK:8388608`（セーブ検証のスタック）
- 旧 `PERFORMANCE_BUDGET.md` の 10M / 6GB / 120 FPS は **目標メモ**。達成宣言ではない

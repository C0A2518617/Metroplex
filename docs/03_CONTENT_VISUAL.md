# コンテンツとビジュアル（現行）

描画パイプラインの位置づけは `02_TECHNICAL.md`。プレイヤーが何を置くかは `01_GAME_DESIGN.md`。

ランタイムが読むのは実行ファイル横の `assets/`（CMake が `assets_source/` からステージ）。ソース SVG や `assets_source/audio_sources/` の原音はパッケージに入れない。

## 何が手作業で、何が生成か

| 手作業（オーサ） | ランタイム生成 |
| --- | --- |
| 建物テクスチャと `textures.manifest` / `materials/buildings.manifest` | 地形ハイトフィールドと水文メッシュ |
| Asset Builder の Box/Plane/Cylinder（と OBJ インポート） | 道路・交差点・沿道格子 |
| アイコン SVG + `icon_manifest.inc` | 成長建物の配置選択と建設プロキシ |
| 駅・車両の低ポリプロジェクト、MTX メタデータ | 区画小物 `parcel_life_dressing`、夜窓、一部植生 |
| 環境 WAV（`scripts/prepare_audio_assets.ps1`） | SFX（`scripts/generate_project_sfx.py`、`sfx/generated.manifest`） |
| 例: `examples/asset_builder/` | フォールバック建物メッシュ |

カタログをここに複製しない。件数はコード: 成長 58 件は `engine/assets/growable_buildings.cpp` の `SeedDefinition`。施設メッシュは `civic_facility_render.cpp` / `utility_facility_render.cpp`。連絡シート画像は `docs/model_catalog/images/`（日付付き台帳本文は古い）。

## フォーマット

- `.masset` — `MPLX` ヘッダ、`engine/assets/runtime_asset.h`（Texture/Mesh/Definition/Map/UiIconAtlas）
- Asset Builder プロジェクト — テキスト `MPLX_ASSET_BUILDER 5`（2–4 は読める）。拡張子 `.massetproj`。公開物は互換のため `.mplxasset`
- ランタイム公開カタログ — `published_asset_catalog.h`。不変リビジョン
- `.mtx` — 建物メタデータと LOD **名前だけ**。メッシュペイロードは無い（`assets_source/buildings/` に 7 件）
- OBJ — プレビュー/インポート可能なメッシュ。glTF/GLB/FBX はメタデータ契約のみ（インポータ無し）
- マテリアル — `engine/assets/material_runtime.h`。スロットは Opaque と depth-write の Alpha Mask（ブレンドソートではない）

`metroplex_asset_compiler` が汎用コンパイルと UI アイコンラスタ。`metroplex_asset_cli` が JSON コマンド（`engine/assets/asset_command.h`、バッチ `version: 1`）。同一バリデーションをゲーム内ビルダーと共有。

```powershell
.\build\web-ui-release\bin\metroplex_asset_cli.exe apply examples\asset_builder\ai_office.commands.json out.massetproj --asset-root assets_source
```

操作の詳細はコードと `examples/asset_builder/`。旧 `ASSET_COMMANDS.md` はアーカイブ。下書き `%LOCALAPPDATA%\Metroplex\assets\drafts`、公開 `...\published`。

## 建物・施設・小物

成長建物は用途×密度×レベルで決定論選択。テクスチャ配列をサンプリングする低ポリ。都市ディテールは `urban_building_details.h` / `product_building_details.h`。

施設メッシュは多くがプロシージャル。**MegaSolar / WindTurbine / LargeWindTurbine** だけコンパイル済み `.massetproj`。石炭/原子力・ポンプはオーサ例のみ（`assets_source/projects/utilities/README.md`）。区画パスの GPU LOD は現状 Near 固定。夜窓は `building.hlsl`。車両材質 ID は `shaders/vehicle_material.h`。沿道電線は `road_render`（Near）。鉄道縦断メッシュは `rail_render`。

区画ライフ: `parcel_life_dressing.h`（33 ファミリー）。Props は `placed_props.h`。夜窓の部屋ハッシュは `building.hlsl`。`window_lighting.h` は試験専用。道路アクターは輸送権威ではない。鉄道車両は `rail_vehicle_runtime` + `rail_render`。

## 地形・水・植生・大気

Blueprint プリセット `RiverTerrace` / `MountainBasin` / `LakesideBasin`（`terrain_blueprint.h`）。ハイト `terrain_heightfield.h`。マテリアル `terrain_material.h`。植生 `terrain_vegetation.cpp`。水域ストリーミングは `water_streaming` テストが契約。遠景連続性は地形ページと水文の現行コード。矩形マップ端の処理を「無限オープンワールド」と仮定しない。

環境: `environment.cpp`（セル 128 m、ゲーム指数）。天候 `weather_visual.h`。ブルーム/グレーディングは `post_process.hlsl` + `cinematic.hlsli`。遠景帯は `MetroZoomBand`（`metro_view.h`）。フォトは `photo_effects.h`。詳細水面は Close 帯のみ。

## UI ビジュアル

意味アイコン: `icon_manifest.inc` → `metroplex_ui_icons.masset` と WebView PNG/JS。マークアップは `data-ui-icon="SemanticName"`。絵文字・実行時 SVG パース禁止。更新: `python3 tools/update_ui_icons.py --fetch`（明示ネット）。

フォント: ネイティブ `engine/ui/font.h`（フォールバック HUD）。本番は Web CSS（`workplace/`）。Typographic の旧独立仕様書は正本にしない。

## 音声

`engine/audio/audio_system.h` + `audio_runtime.h`。イベント（UI、建設、通知、列車）。カテゴリとダッキングあり。

ステージ済みは `assets_source/audio/`（手順は同ディレクトリ `README.md`）。由来は `assets_source/audio_sources/PROVENANCE.md`。Music は ambient WAV を流用。`register_clip` は `.ogg` も受け付けるが XAudio2 デコードは WAV PCM / MS-ADPCM のみ。音量 5 系統とミュートは `settings.ini`。

## シェーダ一覧

`basic`（汎用色）、`building`、`terrain`、`ui`、`post_process`（SSAO / TAA / bloom / tone map / photo）。変更したら `metroplex_runtime_shaders` が `bin/shaders` を同期する前提。

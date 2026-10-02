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

カタログをここに複製しない。件数はコード: 成長 81 件（基本 58 + 追加 23）は `engine/assets/growable_buildings.cpp` の `SeedDefinition`。施設メッシュは `civic_facility_render.cpp` / `utility_facility_render.cpp`。連絡シート画像は `docs/model_catalog/images/`（日付付き台帳本文は古い）。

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

### 近景の制作方針と Inspector

屋内の制作は、Near で店舗の入口・窓越しの営業内容が読める範囲を中心にする。全棟へ詳細な内装を追加しない。CompactBase と NearDetails を分け、広域表示では都市の輪郭と用途の違いを優先する。

画面右上の Inspector は対象を選択せず開ける。描画距離、投影画素の閾値、切替の余裕、影、材質、汚れ、雲・霞、水面、夜窓、近景設備密度、縁石、通常プレイのレンズ効果、電車モーター音量、災害の揺れを変更できる。保存先は設定フォルダーの `visual_inspector.ini`。既定値への復帰は項目単位／一括で可能。見た目の値は都市セーブのシミュレーション状態に含めない。

`VisualDetailBand` の UltraNear / Near / Mid / Far / Metro は物体品質の共通判定。地表被覆・広域ページ管理の `MetroZoomBand` は National を含む別の契約として残す。メートルの値だけでなく表示解像度・画素サイズ・ヒステリシスを使う。Near の建物／道路 Normal Map は独立した線形テクスチャと正規化 mip を使い、遠景では処理を省略する。

瓦礫は保存建物の本体メッシュから、位置を溶接した連結3〜4三角形の小片を作る。孤立面はそれ以下になる。表示予算内の決定論的な動きで地形へ落ち着かせる演出であり、破片の剛体衝突シミュレーションではない。全壊した建物の資産参照は撤去まで保持し、ロード後は静止した瓦礫を再生成する。

成長建物は用途×密度×レベルで決定論選択。テクスチャ配列をサンプリングする低ポリ。都市ディテールは `urban_building_details.h` / `product_building_details.h`。

施設メッシュは多くがプロシージャル。**MegaSolar / WindTurbine / LargeWindTurbine** だけコンパイル済み `.massetproj`。石炭/原子力・ポンプはオーサ例のみ（`assets_source/projects/utilities/README.md`）。区画パスの GPU LOD は現状 Near 固定。夜窓は `building.hlsl`。車両材質 ID は `shaders/vehicle_material.h`。沿道電線は `road_render`（Near）。鉄道縦断メッシュは `rail_render`。

区画ライフ: `parcel_life_dressing.h`（34 ファミリー）。Props は `placed_props.h`。夜窓の部屋ハッシュは `building.hlsl`。`window_lighting.h` は試験専用。道路アクターは輸送権威ではない。鉄道車両は `rail_vehicle_runtime` + `rail_render`。

## 地形・水・植生・大気

Blueprint プリセット `RiverTerrace` / `MountainBasin` / `LakesideBasin`（`terrain_blueprint.h`）。ハイト `terrain_heightfield.h`。マテリアル `terrain_material.h`。植生 `terrain_vegetation.cpp`。水域ストリーミングは `water_streaming` テストが契約。遠景連続性は地形ページと水文の現行コード。矩形マップ端の処理を「無限オープンワールド」と仮定しない。

環境: `environment.cpp`（セル 128 m、ゲーム指数）。天候 `weather_visual.h`。ブルーム/グレーディングは `post_process.hlsl` + `cinematic.hlsli`。遠景帯は `MetroZoomBand`（`metro_view.h`）。フォトは `photo_effects.h`。詳細水面は Close 帯のみ。

## UI ビジュアル

意味アイコン: `icon_manifest.inc` → `metroplex_ui_icons.masset` と WebView PNG/JS。マークアップは `data-ui-icon="SemanticName"`。絵文字・実行時 SVG パース禁止。更新: `python3 tools/update_ui_icons.py --fetch`（明示ネット）。

フォント: ネイティブ `engine/ui/font.h`（フォールバック HUD）。本番は Web CSS（`workplace/`）。Typographic の旧独立仕様書は正本にしない。

## 音声

`engine/audio/audio_system.h` + `audio_runtime.h`。イベント（UI、建設、通知、列車）。カテゴリとダッキングあり。

ステージ済みは `assets_source/audio/`（手順は同ディレクトリ `README.md`）。由来は `assets_source/audio_sources/PROVENANCE.md`。Music は ambient WAV を流用。`register_clip` は `.ogg` も受け付けるが XAudio2 デコードは WAV PCM / MS-ADPCM のみ。音量 5 系統とミュートは `settings.ini`。

設定画面の BGM Player は同梱環境録音を Nature / City のアルバムに整理し、曲選択・前後移動・一時停止／再開・都市状況による自動選曲を行う。専用作曲音源が追加されたことを意味しない。XAudio2 の一時停止は Music の声だけを停止し、環境音や列車音を維持する。

## シェーダ一覧

`basic`（汎用色）、`building`、`terrain`、`ui`、`post_process`（SSAO / TAA / bloom / tone map / photo）。変更したら `metroplex_runtime_shaders` が `bin/shaders` を同期する前提。

### 2026-09-16 街の実機キャプチャに基づく照明修正

- 道路と共用される電柱・電線の深度バイアスを除去。局所光の位置復元と、実際に見えている面とのずれを抑える。地形との分離は既存の高さ契約を使う。
- 交差点の電線にも道路ハードウェア材質を指定。交通表示の灰色フォールバックへ落ちる不整合を修正し、頂点の材質経路をユニットテストで検証。
- 近距離の局所光と遠距離の道路集約光の強度を下げ、暗い材質を白い受光面へ増幅する近似を抑制。夜が昼と同程度まで明るくなる回帰を解消。
- 局所光の画面内遮蔽に隣接深度と滑らかな判定を使い、細い電線による極端な帯状の影を軽減。画面外遮蔽や材質G-bufferの実装ではない。
- 遠景の霞の距離をズーム依存の閾値から固定メートル基準へ変更。読み込み待ち地形にも通常の昼夜照明を適用し、非Cinematic時の夜中の緑色背景を修正。
- 50K/100K撮影用heroの構図を駅と街並みの奥行きが分かる斜め俯瞰へ変更。ゲーム内カメラの既定値は変更しない。

検証: `build.bat build`（web-ui-release）成功、`ctest --test-dir build/web-ui-release -C Release --output-on-failure` **76/76成功**。以前失敗していた昼夜キャプチャゲートも成功。閾値は変更していない。

無加工の1920×1080キャプチャ: `out/visual-repair/final-night/`（21時のstreet/hero）、`out/visual-repair/final-evening/`（17.1時のstreet/rooftops/hero）。生成物はGit管理外。再生成は `scripts/capture_tamagawa_100k.ps1 -SkipBuild -Hour 21` 等で可能。対象は10万人の生成都市であり、Machiセーブそのものの再現確認ではない。

美術完成の判定とは別: 遠距離の細線のエイリアシング、局所光の遮蔽境界、敷地内の低ポリ樹木、建物の反復は残る。今回は実装不整合と照明過剰の修正であり、樹木/建物のアセット刷新やFPS改善の完了宣言ではない。

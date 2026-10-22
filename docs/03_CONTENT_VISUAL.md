# コンテンツとビジュアル（現行）

描画パイプラインの位置づけは `02_TECHNICAL.md`。プレイヤーが何を置くかは `01_GAME_DESIGN.md`。

建物の制作手順は [建物制作教科書](make_building.md)、修正の根拠は [事例集](make_building_cases.md)、着手・引渡しは [記入テンプレート](make_building_templates.md)。住宅小物APIと既存実装の詳細は [現行実装リファレンス](make_building_implementation.md)。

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

カタログをここに複製しない。成長建物は91件（住宅25・商業29・オフィス23・工業14）。正本は `engine/assets/growable_buildings.cpp` の基本定義と追加・改修文書。施設メッシュは `civic_facility_render.cpp` / `utility_facility_render.cpp`。連絡シート画像は `docs/model_catalog/images/`。専門的な制作メモは `references/production_guides/` にあるが、現行仕様の根拠にはしない。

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

住宅の制作と共通小物API、別住宅の実行例、支持・LOD・カタログ接続は [make_building.md](make_building.md) を参照。

### 通常の街を歩く市民10種

通常の道路アクティビティは `citizen_appearance.h` の10種を使う。ジャケットと鞄、ボブとスカート、作業着とヘルメット、パーカーとリュック、カーディガンと長髪、ロングコートと帽子、配達ベストと肩掛け鞄、ダウンとマフラー、エプロンと結んだ髪、スポーツウェアと短パンを、それぞれ別の形状として生成する。色違いだけの追加ではない。既存の軽量な群衆表現を拡張したもので、下記の独立した人物モデル試用とは別の経路。

外見は既存の安定した人物IDから選び、移動・経路・人数・衝突・保存の権威は変えない。通常のメッシュ描画とコンパクトインスタンス描画で同じ生成器を使い、Near/Mid/Far は8/4/2歩行位相を共有する。キャッシュする人物メッシュは最大140個（以前は144個）。Near は976〜1,168、Mid は252〜320、Far は104〜144三角形で、形を追加した分だけ旧市民より中・遠景の三角形数が増える場合がある。実際のDX12負荷は実機計測を要する。

インスタンスのテンプレート番号は `shaders/road_actor_layout.h` をCPU/GPUで共用し、車の塗装と試用人物の歩行変形を正しく区別する。市民の共有メッシュは原点で生成し、最初に表示した人物の大きなワールド座標・向き・透明度が形状を変えない。`--quality-kind=pedestrian-style --quality-index=0..9` は通常の市民のNearメッシュを表示する。車両用の `--quality-lod` / `--quality-view` / `--quality-paint` はこの人物プレビューの対応範囲に含めない。

### New200K 人物モデル試用

`--play-city=new200k --npc-reference-man` で道路アクティビティの全歩行者を、
`assets_source/characters/reference_man_180cm/` から書き出した同一人物に差し替える。
`scripts/play_new200k_reference_man.bat` は必須の `web-ui-release` ビルド後にこの状態で起動する。
近・中・遠の頂点色メッシュは `assets_source/models/reference_man_180cm/` にあり、
`export_npc_meshes.py` で Blender から再生成する。GPU インスタンスは各LODでメッシュを共有し、
個体ごとの移動距離から脚・腕の歩行位相を補間する。静止モデルへの簡易変形で、スケルトンや足元IKはない。
群衆用LODは約44,985 / 3,811 / 1,151三角形。96px以上を近景、24px以上を中景とし、
近景32人・中景256人を超えた人物は次のLODへ下げる。遠景の人物表示は維持する。
不透明NPCは透明パスで再描画せず、境界のフェードは不透明パスのディザで行う。
動的な影は近景人物だけが落とし、遠景LODの輪郭を影用メッシュとして共有する。
歩行と向きの三角関数は各人物の更新時に計算し、64バイトのインスタンスへ格納する。
起動スクリプトは `--npc-fast-shadows` も指定して街全体の影を1カスケードへ抑える。
この指定を外せば通常の影品質で比較できる。
この引数を付けない通常の都市では上記の市民10種を使う。

### 近景の制作方針と Inspector

屋内の制作は、Near で店舗の入口・窓越しの営業内容が読める範囲を中心にする。全棟へ詳細な内装を追加しない。CompactBase と NearDetails を分け、広域表示では都市の輪郭と用途の違いを優先する。

画面右上の Inspector は対象を選択せず開ける。描画距離、投影画素の閾値、切替の余裕、影、材質、汚れ、雲・霞、水面、夜窓、近景設備密度、縁石、通常プレイのレンズ効果、電車モーター音量、災害の揺れを変更できる。保存先は設定フォルダーの `visual_inspector.ini`。既定値への復帰は項目単位／一括で可能。見た目の値は都市セーブのシミュレーション状態に含めない。

`VisualDetailBand` の UltraNear / Near / Mid / Far / Metro は物体品質の共通判定。地表被覆・広域ページ管理の `MetroZoomBand` は National を含む別の契約として残す。メートルの値だけでなく表示解像度・画素サイズ・ヒステリシスを使う。Near の建物／道路 Normal Map は独立した線形テクスチャと正規化 mip を使い、遠景では処理を省略する。

瓦礫は保存建物の本体メッシュから、位置を溶接した連結3〜4三角形の小片を作る。孤立面はそれ以下になる。表示予算内の決定論的な動きで地形へ落ち着かせる演出であり、破片の剛体衝突シミュレーションではない。全壊した建物の資産参照は撤去まで保持し、ロード後は静止した瓦礫を再生成する。

火災は既存の屋根・壁の発生点に黄白色の芯と上昇する橙色の炎を接続する。煙は発生点ごとの位相を保った3つの生涯をずらし、上昇・膨張・風の揺らぎ・太陽と空からの明るさを共用する。火災煙と工場煙の共通契約は `shaders/combustion_effects.h`。LODが変わっても残る発生点の種・位相・半径は変えない。ランダムな粒子フラグを道路小物として消してしまわないよう、正確なエフェクト材質を区別する。

同時火災は最大128件、1件あたりNear/Mid/Farのビルボードは88/32/8枚、工場煙は既存の4/8/12枚を維持する。追加のライト・テクスチャ・描画呼出し・毎粒子のCPU状態は持たない。Lowや遠景では細部ノイズを削り、火の粉はLowで消し180mまでに減衰させる。周囲への暖色は既存HDR bloomと画面内の夜間spillによる近似で、画面外を照らす物理ライトではない。炎の面積や煙の照明計算は変わるため、個数維持だけでGPU時間が同じとはみなさない。

成長建物は用途×密度×レベルで決定論選択。テクスチャ配列をサンプリングする低ポリ。都市ディテールは `urban_building_details.h` / `product_building_details.h`。

施設メッシュは多くがプロシージャル。**MegaSolar / WindTurbine / LargeWindTurbine** だけコンパイル済み `.massetproj`。石炭/原子力・ポンプはオーサ例のみ（`assets_source/projects/utilities/README.md`）。区画パスの GPU LOD は現状 Near 固定。夜窓は `building.hlsl`。車両材質 ID は `shaders/vehicle_material.h`。沿道電線は `road_render`（Near）。鉄道縦断メッシュは `rail_render`。

区画ライフ: `parcel_life_dressing.h`（34 ファミリー）。Props は `placed_props.h`。夜窓の部屋ハッシュは `building.hlsl`。`window_lighting.h` は試験専用。道路アクターは輸送権威ではない。鉄道車両は `rail_vehicle_runtime` + `rail_render`。

### New200K の沿線・生活密度

`new200k_railside_lots.inl` は通常区画の生成後、線路側の細い残地に奥行き5.6〜6.6mの店舗・住宅と小型駐車場を作る。既存の道路・線路・駅・河川・隣地のクリアランス判定を共用する。道路網と駅サイズは変えない。区画配置の変更は新規 `--play-city=new200k` に反映される。

`new200k_railside_ground.inl` は沿線の未占有地を砂利・側溝・小さな雑草帯・管理箱に置き換える。駅舎・ホーム・歩行リンク・道路・敷地を避け、地表の占有範囲を区画描画にも渡す。`new200k_station_cycle_courts.inl` は駅広場・反対側出口へ幅1.5mの歩道でつながる小型の屋根付き駐輪場を最大8か所追加する。小型駐車場は道路へ直接出入りできる一列の実寸区画とする。

`japanese_building_life.h` は実際に選ばれた建物カタログへ室外機・袖看板・給水タンク・間口の分節を追加する。既存の窓・階段・屋上設備との衝突、敷地範囲、屋根の支持面を確認し、棟ごとに個数を制限する。敷地小物は入口を空けた戸口脇や隅を探し、前面塀と他の小物にも重ならない位置を使う。

駐車場の前面は道路外縁まで連続した舗装として予約し、同じ入口データを道路キャッシュ・LODへ渡して歩道と縁石を切り下げる。P標識は車の出入口から外した奥の端へ配置する。住宅の玄関通路は `Entrance step` を含む実モデルの入口位置を使う。沿線の砂利は道路・敷地・駅・駐輪場の輪郭を差し引いて生成し、粗いセル除外による階段状の芝生を残さない。標識の文字方向は観察者のカメラ投影で検証する。

交差点や橋の段差で有効な車両入口を確保できない空き区画は、駐車場ではなく砂利・菜園の空地として扱う。New200Kの駐車車両には走行車両と共通のセダンLOD1を等倍で配置し、実メッシュの外形と歩行者通路を照合する。実寸で入らない敷地だけ軽自動車へ切り替え、タイヤを舗装面へ接地させる。歩行者の足元も入口の切り下げ・摺り付けへ追従させ、通常描画と非同期描画で同じ入口情報を参照する。

セダン（style 1）の正本は `engine/graphics/liftback_geometry.h`、曲面定義は `liftback_surfaces.h`、車輪は `liftback_wheels.h`。全長4.60m・車体幅1.78m・ルーフ高1.43m、ホイールベース2.75mのロゴなしリフトバックで、駐車・走行・3段階LODで同じ生成器と実寸を使う。ボンネット、フェンダー、ドア、ルーフ、窓、灯体を独立した曲面として接続し、タイヤ開口がドアやボンネットの法線を歪めない。前面の灯体には奥まった灯室・プロジェクターレンズとC字LED、バンパーには開口したグリルと独立した横桟を持つ。車輪は丸いタイヤ肩、厚みのあるエアロスポーク、奥のリム・ブレーキ・固定キャリパーを持ち、走行時はスポークとボルトが回転し、キャリパーは固定したまま前輪の操舵へ追従する。

塗装・ガラス・ゴム・樹脂・金属の材質は通常画質でも有効。実車参照の全車種で塗装にクリアコートを指定する。近景・中景の窓は透明描画へ明示的に登録し、背後の座席、ヘッドレスト、ダッシュボード、右ハンドルなどを実形状で描く。ミラーと灯体は不透明を維持する。遠景は窓の材質・輪郭を保ち、透過と室内を省略する。リフトバックの頂点／三角形数は近景16,797／21,225、中景8,744／9,901、遠景1,608／1,499。上限はそれぞれ17,000／22,000、9,000／10,000、1,800／1,600で、共用性・法線・灯体位置・両側の窓越しに内装が見えることを `async_road_activity_tests` で検証する。

残る6車種は `passenger_fleet_geometry.h` と `commercial_fleet_geometry.h`、ミニパトは `patrol_geometry.h` を正本とする。メーカー写真と実車写真を前後・側面から確認し、以下のロゴなしモデルを作成した。車体を拡大縮小して別車種に見せるのではなく、車種ごとに車体断面・窓開口・灯体・車軸・荷室を定義する。

| style | 参照車・写真 | 車体寸法（全長×全幅×全高、m） | 固有形状 |
|---|---|---|---|
| 0 | [Honda N-BOX 標準顔](https://www.honda.co.jp/Nbox/webcatalog/design/) | 3.395×1.475×1.790 | 高い水平ルーフ、丸い灯体、スライドドア、縦後灯 |
| 2 | [Toyota Yaris](https://toyota.jp/yaris/design/) | 3.950×1.695×1.495 | 丸い短いハッチ、鋭い前灯、大きな台形グリル |
| 3 | [Toyota Corolla Fielder](https://global.toyota/en/album/images/22998915/) | 4.400×1.695×1.475 | 長いルーフと荷室窓、細い上グリル、分割後灯 |
| 4 | [Toyota Hiace 200 標準ボディ](https://toyota.jp/hiacevan/gallery/) | 4.695×1.695×1.980 | 立ったキャブ、横長の側窓、スライドレール |
| 5 | [Isuzu ELF 標準キャブ・アルミバン架装](https://www.isuzu.co.jp/product/elf/model/d_van/) | 5.000×1.890×2.850 | 二段グリル、コルゲート箱、観音扉とロック棒 |
| 6 | [Suzuki Carry 標準キャブ](https://www.suzuki.co.jp/car/carry/) | 3.395×1.475×1.765 | 短いキャブ、開いた荷台、三方アオリ |
| 7（施設専用） | [Suzuki Solio MA15S](https://www.suzuki.co.jp/release/a/2010/1224/)・[実車ミニパト写真](https://minkara.carview.co.jp/userid/227005/blog/25259922/) | 3.710×1.620×1.765（赤色灯等を除く） | 白黒塗装、白い窓柱、赤色のみの灯火バー |

エルフは架装で寸法が変わるため、上表は参照写真と箱内寸から構成した標準幅アルミバンのゲーム内寸法。車種ごとの写真URLと観察記録は `out/visual_review/fleet/` に保存する。走行と公共・私有地の駐車は同じ生成器を使い、旧都市の箱型駐車プロップも共通モデルへ統合する。駐車判定は近景メッシュからミラー・バンパーを含む実外形を一度測定し、入らない場所では車体を縮めない。警察施設の標準・大規模の両方にミニパトを横向きの実寸枠へ配置し、配置プレビューでも同じタグ・法線・透明窓を保つ。

塗装は `liftback_palette.h` の白・シルバー・グラファイト・黒・赤・青・緑・シャンパンの8色を共用する。走行車は車両ID、駐車車は区画と駐車位置に基づいて選び、フレーム・LOD・再生成で色を変えない。ボディとボディ色のミラー・ドアハンドルだけを着色し、窓・灯体・タイヤなどの材質色を保つ。

モデル撮影は `--quality-kind=vehicle-style --quality-index=1` に `--quality-view=reference|front|side|rear|rear-quarter`、`--quality-lod=0|1|2`、`--quality-paint=white|silver|graphite|black|red|blue|green|champagne`（`dark` は `black` の別名）、`--quality-zoom=.5..2` を指定できる。参照斜め視点の仰角は0.16rad、正面・側面・背面は0.07rad。既存の `--quality-close` も低い前方3/4視点へ対応する。`scripts/capture_vehicle_quality.ps1` は `web-ui-release` を使用し、同じカメラ・時刻条件で8色、昼／夜、各LODのPNGを保存する。各画像のmanifestと一覧CSVに実際のカメラ値を残し、指定後のカメラ上書きも検出する。

道路素材は作業場の提供PNGから `python3 scripts/import_japanese_road_art.py` で取り込む。`--check` は原画・透過・出典ハッシュとの一致を検証する。一時停止・横断歩道・踏切注意・駐車場の標識と「止まれ」を使用。文字は一時停止制御のある十分に長い進入路だけに置き、信号交差点や短いリンクへ無理に縮めて描かない。標識は道路・建物の混在描画でも同じ専用テクスチャ参照を使う。

## 地形・水・植生・大気

Blueprint プリセット `RiverTerrace` / `MountainBasin` / `LakesideBasin`（`terrain_blueprint.h`）。ハイト `terrain_heightfield.h`。マテリアル `terrain_material.h`。植生 `terrain_vegetation.cpp`。水域ストリーミングは `water_streaming` テストが契約。遠景連続性は地形ページと水文の現行コード。矩形マップ端の処理を「無限オープンワールド」と仮定しない。

環境: `environment.cpp`（セル 128 m、ゲーム指数）。天候 `weather_visual.h`。ブルーム/グレーディングは `post_process.hlsl` + `cinematic.hlsli`。遠景帯は `MetroZoomBand`（`metro_view.h`）。フォトは `photo_effects.h`。詳細水面は Close 帯のみ。

水面は既存の水文・水域メッシュを使い、空と雲の反射、Fresnel、水深による青緑の吸収、浅瀬の泡を重ねる。波の法線は解析的なノイズ勾配で求め、画素サイズ・距離・画質で段階を減らす。画面空間反射は Low で省略し、420mより遠方では解析的な空反射へ切り替える。周囲の全建物を正確に反射する方式ではない。

通常の空と水面は同じ移動する雲場を参照する。地上から見上げる方向、地平線、時刻、雲量を連続的に扱い、Low は少数のノイズ評価、Cinematic の積算も最大12層に抑える。窓の周辺光は HDR 発光と既存の深度を利用した近距離スクリーン空間の拡散近似で、窓ごとのライトや CPU 更新を作らない。昼・Low では追加拡散を省略し、Medium は2、High は4サンプル、180m以内へ限定する。

`smart_color_filter.h` は表示太陽時計と都市暦の年内位置から控えめな色温度・彩度を補間する。月替わり・年越し・深夜に不連続な色変更を入れず、既存の固定的な朝夕補正との重複を避ける。Off / Standard / Strong の内部モードを持ち、通常は Standard。権威シミュレーションやセーブへ追加状態を持たない。

沿道・交差点の電線は静的メッシュに支持点間の位置と安定した位相だけを持ち、GPU で中央ほど僅かに動かす。支持点・電柱は固定。変位は雨天でも約1.92cm以下で距離とともに消す。静的な影キャッシュは毎フレーム破棄せず、電線の影だけ最大約3.84cmの位相差を許容する。

道路表面は回廊と交差点で同じ surface 材質を使う。交差点への別の明色アルベドと強制 profile を除き、道路階級による偶発的な色差を作らない。車両ナンバープレートの左右方向と表裏の面向きを読者側のカメラ基準に揃える。既存の正しく読める鉄道・駅・道路・建物の表示は維持する。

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


### 2026-10-03 new200kの入力・住宅・近距離交通

new200kは戸建て1棟1住戸、集合住宅は共用部を除いた延床面積と65m²/戸から容量を求める。中心街を保ちながら5.12×2.56kmへ拡張し、91,810住戸を確保し、初期人口200,000人と人口構成から推定した世帯需要の両方を収容する。建物の住戸占有率は各地区の実世帯数に合わせる。従来の人数を住戸数へ直接割り当てる処理はnew200kで使わない。

`persistent_local_traffic`ではカメラ・需要更新から個体IDと走行距離を独立させる。信号・停止線・横断歩道アンカーは交差点描画と共用する。80秒周期の信号位相はCPU/HLSLで同じ関数を使い、描画定数だけで表示灯を更新する。信号交差点では歩行者専用の青で入場し、渡り終えるまでその横断歩道を通る車の進入を抑制する。無信号の横断歩道では車列がある場合、歩行者の新規入場を2秒のまとまりにし、渡り終えた後に6秒以上の車の通行機会を作る。停止中の車も待機需要として保持する。近距離の重複車両を描画リストから消す処理に代えて、車線の追従、出口の空き確認、交差点・曲がり角・Uターンの通行予約、空間分割による移動制限を使う。視野外からの引き継ぎ等で競合進入が残った場合は、3秒以上停止している譲る側だけが停止線まで0.6m/sで後退し、先行車を退出させる。車の巻き戻しは確定後の位置を再参照し、後続車へ必要な停止を伝播する。

操作入力はGPUの描画スロット待ちの後に取得する。入力取得後の待ち時間を減らす順序は[Microsoftの入力遅延低減ガイド](https://learn.microsoft.com/en-us/windows/uwp/gaming/reduce-latency-with-dxgi-1-3-swap-chains)と同じ原則に基づく。本実装は既存のD3D12 fenceを再利用する。`--perf-late-input-wait`で旧順序とのA/B、`--perf-pointer-sweep`で道路ツールのカーソル移動負荷を再現する。性能CSVの`input_frame_wait_ms`は入力前へ移した待ち、`input_to_submit_ms`は入力処理終了からGPU送信までであり、実際のマウスイベント発生から画面表示までの全遅延ではない。

WebViewの移動通知を処理した後、実マウス座標との差分を右・中ボタンドラッグへ反映する。遅れて届いた座標と補正の合計が現在位置までの変位になるため、カメラ移動を二重に加算しない。入力無効中は補正を行わない。同じビルド、1920×1080、道路ツールのカーソル移動、NPC参照モデル・軽量影の12秒比較では、入力処理からGPU送信までの平均が旧順序25.33msから11.51ms、FPSは38.71から38.44だった。記録は `out/reference_npc_new200k/input_sweep_late_final/` と `input_sweep_early/`。これは交差点の渋滞修正前の比較であり、実マウスから表示までの全遅延の計測ではない。

近距離個体は20Hzの物理処理、視野外の先読み領域は粗い更新を使い、見える前に同じIDを物理処理へ引き継ぐ。見えている範囲で需要更新による生成・削除は行わず、画面外で1分以上経った個体だけ退去する。先読み領域を超える瞬間的なカメラ移動では、可視範囲への新規生成を抑えるため、一時的に交通の少ない場所が生じ得る。都市全人口を個別交通として計算する機能ではない。

出口の車列で20秒以上停止した車は、停止線の手前から空きのある別の合法な出口へ経路を組み直す。ID・累積走行距離と現在の道路を保持し、車を削除して閉塞を解消しない。`local_road_traffic_tests`は45m格子の信号あり／優先交差点を6周期動かし、実位置の移動距離、後半3周期の通行量、全IDの維持、0.1秒の更新で2.1m未満の移動を検証する。最終の `build.bat build` と、入力・D3D12個体描画・交差点制御・近距離交通・new200k・住宅成長・基幹シミュレーションの対象7試験が成功した。

交差点停止修正後の実new200k、1920×1080、同じ近景位置と道路ツールの12秒計測は39.06FPS、入力処理からGPU送信まで平均12.45msだった（`out/reference_npc_new200k/input_sweep_traffic_final/`）。終端スナップショットの車は1,664台中357台が移動中、歩行者は1,252人中18人が横断中。修正前の同視点では車1,998台中23台が移動中だった。車台数と信号位相が異なるため、これは渋滞修正の確認であり厳密な通行量倍率の比較ではない。約39FPSのGPU負荷は残り、今回の入力変更による効果をFPS増加と同一視しない。

### 既製駅の乗降・敷地表現

LocalThreeCar / CentralTenCar の乗降床は線路 formation 基準 +1.24 m（車輪接触 +0.22 m、客用ドア下端 +1.02 m）を共有し、実体のあるホームと接続したアクセスを生成する。ホームの家具・群衆・乗降表示も同じ床基準を使う。黄帯は通常の舗装ではなく点状誘導ブロック material を使う。駅の塗装金属・ベンチ木材は別の roughness、垂直コンクリートは面に応じた world projection を使う。

Linux の RGB メッシュ書き出しは形状・高さ・範囲の診断用。Windows フォントの文字、DX12/HLSL の実テクスチャ・ガラス・照明・地形との統合結果を証明しない。新しい station boarding/site/formation CTests と実ランタイム列車の書き出しで幾何を確認し、Windows の web-ui-release と実画面の確認を別に行う。

### 2026-10-04 写真参照の駅設備

近距離のホームに、I形断面の梁と接合板・限定数のボルト、方杖、配管、電気箱、支持金具付きスピーカー/カメラ、器具枠に収めた長い照明を追加する。吊り案内板は柱間の空いている区間に固定し、中央駅の階段・昇降路開口を避ける。短い旧型駅では筐体幅も区間内へ縮める。駅名板は金属枠・路線色帯・番線・実在する隣接停車駅を持つ。入口には厚い庇縁・軒天の桟・ガラス戸枠/取手・壁灯・厚みのある駅名文字を持たせる。

電光案内板の内容は、営業中かつ編成割当のある最初の該当サービスの路線名、隣接停車駅、概算の運転間隔である。整数分へ切り上げた間隔は `~ N MIN INTERVAL` と明記する。営業サービスがなければ `NO SERVICE`。リアルタイムの発車時刻・到着予測ではなく、未登録の地名・かな・英語表記・駅コードや他社ロゴは作らない。複数路線の時刻表を網羅する機能ではない。

中距離では小物と文字を省き、照明器具・看板筐体・天井まで届く支持部を残す。遠距離は従来のシルエットを使う。新しい設備は既存の静的駅メッシュに含め、追加の描画呼出や毎フレームのメッシュ再生成は要求しない。道路共通シェーダーの駅 surface 8 と案内文字専用マーカーに限って昼間LED発光を加え、微細パターンは微分で距離フィルタする。

Linux CPU検証は実フォント由来の文字を含むが、Blender再構成画像はDX12/HLSL実行結果ではない。実ゲームの材質・テクスチャ・透明反射・発光の最終確認はWindows側に残る。

### 2026-10-05 小駅ホームの背面・端部

通常の LocalThreeCar 側式ホームだけに、背面の金網フェンスと両端の折返しを置く。線路に面した長辺は乗降用に開ける。地上の通常Localでは共通入口の導入に伴い、旧外階段へ直通した長手4.75〜7.55mの開口は両ホームとも閉じる。駅舎側は有料側の出口に対応する部分だけを支持された連絡床で接続する。島式 CentralTenCar、中央駅舎付き、旧型、作者付き、地下駅に同じ囲いを自動転用しない。

金網は両方向の斜め線材を枠内へ1本ずつクリップした実形状で、セル単位の立方体列や不透明板ではない。Nearは約0.32mピッチ、Mediumは約0.90mピッチ、Farは基部・支柱・上桟だけを残す。支柱足元はホーム面へ接し、網の端は枠へ接続する。点字帯、中央の通行域、駅名板、列車外形、駅舎入口と保護領域を回帰検証する。

囲い追加時に通常Localの駅名板を長手9.35mへ移した。共通入口化後もこの案内位置を維持し、脚だけでなく看板面を含む家具の三角形で通行域を検査する。これは静的形状の通行余裕の検証で、全乗客の経路シミュレーションを証明するものではない。

### 2026-10-05 小駅の鉄骨・吊り案内板の近景実験

通常Localの屋根柱は、Nearで中実角柱からウェブと2枚のフランジを持つH断面へ置き換える。既存の長手I形屋根梁とは別の変更であり、以前の飾りフランジや箱形ボルトを重ねない。Mediumでは簡略柱、Farでは従来のシルエットを維持する。

六角ボルト頭は隠れた背面を省いた16三角形（表面4、側面12）とする。各ホーム2組まで、1組あたり継手4個＋脚元4個の計8個、通常の2ホーム駅で最大32個・512三角形のNear限定予算。ねじ山やワッシャーの多重分割は追加しない。

小型吊り案内板は線路と直角の面を持ち、両面に実際のホーム番号を表示する。塗装板と通常の文字材質を使用し、LED発光や根拠のない出口矢印は追加しない。支持材は屋根へ接続し、通行者の頭上余裕と既存の階段・線路・点字帯・家具を保つ。

Localの初期値は長さ65m・幅2.9mの側式ホーム2面、2線、標準3両の小駅である。ホーム長は線路配置から独立し、既存駅を165/205/245/305mへ延長してもホーム幅と2線を保つ。駅生成時の容量1200/2400はシミュレーション内部の制約値であり、実在駅の1日乗降客数へ読み替えない。

同じ屋根設備のスピーカーホーンで、駅用ではないパック法線が道路材質へ分岐させていた不具合も修正する。ホーンの形状は変えず、その頂点だけ通常の駅用メタデータへ正規化する。この材質修正のみ同ヘルパーを使う他レイアウトにも適用する。


### 延長可能な駅の反復構造

駅ごとの `rail_station_spec` により床、屋根、柵、架線柱と敷地の長さを共有する。屋根柱は最大9m、長い照明は最大12m、側式ホーム背面の柵はNear/Medium最大3.25mを目安に反復し、15両時に部材間隔だけが広がる固定個数上限を設けない。細かい六角ボルトは長さによらず32個・512三角形のNear限定予算を保持する。架線柱は側式ホームの背面外に置き、点字帯を塞がない。短い島式のベンチは階段開口へ入り込まない位置に収める。

長い駅の端だけが表示領域に入る場合も、駅中心だけではなく回転した敷地と表示領域の交差で描画対象を判定する。駅名・案内文字も実フォントのまま生成する。長さを変更しても固定ドキュメント資産の形状は自動生成し直せないため、作者付きドキュメントを持つ駅の延長は拒否する。


### 小駅の共通入口・簡易IC改札・跨線橋

地上の通常Localの駅舎は中実箱をやめ、ホームと同じ+1.24m床を持つ通り抜け可能な内部にする。駅舎側の外階段1本だけを共通入口へ接続し、その踊り場からホームへ直接抜ける旧開口を閉じる。反対ホームの外階段は撤去する。駅舎内に独自デザインのIN/OUT簡易ICスタンドと開放通路を置き、有料側出口から駅舎側ホームへ、さらに跨線橋と両ホームの階段で反対ホームへつなぐ。

ホーム幅2.9m全体を通行幅とは呼ばない。跨線橋階段を背面側へ寄せ、線路側に残る通路の実幅と頭上余裕を検査する。階段と上部通路を通す部分はホーム屋根に実際の開口を設け、柱・照明・案内板・柵が塞がないようにする。橋下面は列車・パンタグラフ・架線設備の実外形より上に確保する。

通常Localの最短75×22mの保護領域と既存駅舎の平面位置・寸法は変えない。ホーム長を伸ばしても駅舎、IC入口、跨線橋の規模は自動的に大型化しない。固定ドキュメント、中央駅舎付き、別レイアウト、高架・橋梁・地下駅へこの形状を自動転用しない。

これは通れる形状と入出場方向の表現である。実在のICブランド、読み取り・認証・課金連携、乗客の改札通過シミュレーションは追加しない。Localの従来の待機乗客表示を妨げないことを検査するが、駅入口を起終点とする個別歩行者経路探索は存在しない。階段のみのアクセスであり、エレベーターやスロープを含む段差のない経路を完成したとは主張しない。

### 写真参照のホーム・端部・架線ディテール

ユーザー提供の3枚を参照し、地上・通常Local・作者付き資産なしの駅に次を追加する。写真の駅名や未知の機器用途を別の架空設備名へ読み替えない。

- ホーム縁の溝付き板、控えめな赤橙の注意線、アスファルトの局所継ぎ目と補修差。側ホームの警告用点字帯は線路側だけに残し、ベンチ下を通る不適切な背面帯を撤去
- 側面の弛むケーブル・実際に届くクランプ・排水格子と水抜き。線路側の新部材は列車外形へ入れない
- 両端6mだけを220mmの連続床板、縦桁・横桁・支柱・基礎・斜材で支持する床下開口。中央の擁壁を保ち、床高や敷地予約を変更しない
- 端部の角形ミラー、支えられた機器箱、斜めの黄黒塗装、閉じた保守側の柵と進入禁止表示。新しい一般入口にはしない
- 隙間のある木製座板・背板、曲がった脚と肘掛け。ベンチ背面には縦桟、長い外周には従来の金網を使い分ける
- 屋根の取付金具、梁に沿って曲がる管、支持されたオパール調パネル。実際の透過レンダリングを追加したわけではない
- 接続したトラス架線柱、碍子、腕金、吊り線。接触線5.05mを維持し、高い門形トラスは跨線橋・階段の領域から外す。干渉する配置は従来の低い横梁へ戻す

乗車位置・数字標識は飾りとして6/8/10を並べない。JR東日本の[運転操縦支援方策の研究](https://www.jreast.co.jp/development/tech/pdf_3/23-28.pdf)でも、編成両数ごとの停止目標の識別が扱われている。ゲームでは停止点が編成中心なので、既知の標準3両・19.35m車体・0.42m連結間隔の運行が確認できる番線だけ、実ドア位置12箇所と先頭外形位置の「3」を描く。車体長・ドア位置は実車両描画と定数を共有する。作者付き・独自・混在・運休・無配置・通過だけの番線は情報を推測せず表示しない。ホームの最大両数から運行中の編成を推定しない。 排水格子と水抜きの位置は建設時に固定し、標準の乗車待機領域を避ける。運行や車両資産の変更で実設備を移動しない。

`shaders/station_material.h` はC++/HLSL共通の材質定数と有界なスカラー関数である。surface12は縁板、13は自身の笠木から下への距離を用いたコンクリート汚れ、14はアスファルト、15は解析的な空色の鏡面近似、16は不透明オパール屋根。12/13/16は沿線方向と幅または下向きのローカルm座標、14は既存夜間光源プールの幅/長さ座標を保持しshader内で入れ替える。既存の塗装金属9・木材10の仕上げ調整は非作者付きの駅で共有するが、道路・列車・作者付き材質には流用しない。写真テクスチャはコピーしない。

鏡は実物の枠・面・取付の形状と解析的な空色までで、列車を写すライブ映像や運転保安用反射ではない。屋根も実透過・新しい雨水シミュレーションは持たない。溝・汚れ・継ぎ目は画素微分でフィルタし、材質のCPU数値試験と模様見本は実HLSL/DX12画面の検証に代わるものではない。

Nearは細部を実形状に、Mediumは取付・輪郭を残して簡略化する。Farは小物と細線を省き、橋・駅舎・ホームの形を残す。Farの階段は閉じた低ポリゴン斜面で始点・終点・踊り場を保ち、個別の段はNear/Mediumだけに残す。Near/Mediumの実階段試験は維持し、Farは別の斜面支持・頭上余裕を検査する。Farの濃い床面とコンクリート壁は別の面色で近景の大まかな配色を保つ。

写真③の平面横断通路は別案の検討資料のみで、現在の共通IC入口・跨線橋へ混ぜない。列車検知、遮断連動、視認性、レール溝、非常時退避、段差解消を伴う運用設計がないまま一般客用の線路横断を開放しない。

### Local近景の階段・案内・文字整理

通常地上LocalのNear/Medium階段は、従来の床まで埋まった段形ブロックを100mmの踏板、閉じた蹴上げ、横受け材、一定断面の斜め桁に置き換える。踊り場は薄い床板と縁梁・4本の支持柱で支える。段の高さ・奥行き・踊り場・橋の出入口は変えず、実三角形による足元支持と2.10mの人体余裕を保つ。Farの閉じた簡略斜面は維持する。

NearだけIC筐体と案内板ケースの角に面取りを付ける。駅舎の有料側出口には直接行ける番線と階段経由の番線、街側の実開口にはEXIT、各階段口には反対ホームの行先を示す。駅舎内の小さい床矢印は入場を有料側、出場を街側へ向ける。これらは実在ブランドや自動改札機構を追加するものではない。

`WorldTextShapeCache` はNearの駅文字に1pxの実フォント形状を使い、Medium/既存の遠い表示には2pxの形状を使う。日本語の穴・画線と字送りを保持し、長い同一幅の縦画はまとめる。共有する低精細文字も同じ見た目のまま再分割されることがある。文字列128・字形256・保持run数81,920までのスレッド単位LRUとfont atlas変更時の破棄を持つ。文字だけのCPU試験は全フレームやGPUの高速化を証明しない。形状増加はNearの文字、アクセス部材、その他に分けて予算を検査する。

Localメッシュの容量予約改善は、27番目の駅回帰試験でcold/warmの初期化済み全頂点フィールド・index・構造タグの一致、名前/LOD別の容量、不可視・混在・運行案内・上限超過時のfallbackを検査する。画質・面数・Far形状を削ってCPU値を下げる変更ではないため、49497f2の形状画像は引き続き有効である。

## HDR bloom tuning

The Visual Inspector exposes independent `bloomThreshold`, `bloomKnee`, and
`bloomRadius` controls alongside the existing `bloomStrength`. Each new control
is a multiplier with a default of `1.0`, preserving the existing High/Cinematic
bright-pass and blur response. Geometry, text, sign artwork and material assets
are unaffected.

| Control | Range | Effect |
| --- | --- | --- |
| `bloomThreshold` | 0.5–2.0 | Scales the day/night HDR extraction threshold; raise it before reducing scene exposure if white paving blooms. |
| `bloomKnee` | 0.1–2.0 | Scales the soft transition into the bright pass; the positive lower bound prevents division by zero. |
| `bloomRadius` | 0.25–2.0 | Scales the quarter-resolution halo footprint, independently of the tight half-resolution glow and overall strength. |

The default retains the original normalized nine-tap downsample at every
post-quality tier. Opt-in `bloomLowCost=1` uses a normalized five-tap cross
only at effective post-budget tiers 2/3. This adds no texture allocation or full-resolution pass. It is
an artistic control surface, not screen-space/global illumination or a promise
of reference-image matching. Validate daytime white signs/paving, emissive
night signs, glass interiors and thin trim at the target resolution before
choosing non-default values. GPU cost and visual quality require runtime
measurement; compilation alone does not validate either.
### Reference daylight response controls

`indirectLight` scales ambient sky radiance independently of direct sun and
emission. This is analytic fill plus existing depth-based AO, not GI or ray
tracing. `aoRadius` scales the broad AO footprint; `aoMinimumVisibility` bounds
the final AO proxy to preserve indoor and shaded detail. `contactStrength`
continues to control the existing depth/normal-guided contact term.

`shadowSoftness` scales the finite-sun penumbra on High/Cinematic. Defaults
retain the original four-blocker/nine-filter path and 2.5-texel radius limit.
Opt-in `softShadowFilter=1` uses 12 fixed disk blocker/filter samples and a
bounded six-texel radius on these tiers;
Medium retains weighted nine-tap PCF and Low four taps. This changes filtering,
not caster eligibility, and does not fix unidentified caster artifacts.

Clear authored glazing uses the existing shared material tag, including on
non-cafe buildings. That tag also routes alpha-one clear panes into the
transparent pass. Opaque glass artwork, road actors and untagged materials do
not acquire this response. `glassReflection` controls coating coverage and
`glassTransmission` the view of actual geometry behind it. It does not create
screen-space reflected buildings or invented room images.

Cinematic `materialMicroDetail` adds derivative-faded grain only to close,
untextured opaque surfaces. Clear glass, sign artwork, photographic atlases,
existing textures and bark are excluded. `specularAntiAliasing` filters normal
variance into roughness, preserving the original letter texture. Both controls
default to zero, honor the material budget scale, and exclude translucent
surfaces. Grain fades out before its procedural footprint reaches half a cell
per pixel. The AO visibility floor also defaults to zero so old profiles keep
the existing response. The existing
High/Cinematic temporal resolve is separately adjustable through
`temporalStability` (0.50–0.95); higher values need motion/ghosting checks.

The opt-in `examples/visual_inspector_soft_daylight.ini` is a starting candidate
for a separate test profile. It does not alter user settings or automatically
replace defaults. Check the same building at noon/night, at moving camera and
at Near/Mid transitions; inspect white signs, window floors, canopy glass,
roof contact and grass. Compare Low/Medium/High/Cinematic and record GPU timings.
These controls and their compiled shaders are not evidence of a visual match;
a runtime comparison remains required before accepting the candidate values.

## Render purposes (opt-in)

The visual Inspector performance control `renderPurpose` selects an effective
rendering purpose without changing the existing Low/Medium/High/Cinematic enum.
`0` restores the saved custom controls; `1` is low PC, `2` high PC, and `3` photo.
Inspector Save/Load persists this selection with the normal visual INI. Switching
purpose derives effective values without overwriting the stored custom values.
The Inspector reports both stored and effective controls.

| Purpose | Suggested existing graphics preset | Clear glazing | Extra HDR snapshot |
| --- | --- | --- | --- |
| Low PC (`1`) | Low | Legacy coverage | None |
| High PC (`2`) | Cinematic | Authored colour absorption, dielectric reflection | None |
| Photo (`3`) | Cinematic | Absorption plus validated screen-space scene reflection | One when visible glass requires it |

Examples are `examples/visual_purpose_low_pc.ini`,
`examples/visual_purpose_high_pc.ini`, and `examples/visual_purpose_photo.ini`.
These files are optional examples; they are never installed over a user profile.
Advanced glazing is part of the Cinematic shading path. Choosing an existing
non-Cinematic preset still works and keeps its existing shading path.

Low PC forces scene reflection, absorption, opaque grain and specular filtering
off, limits material/post quality to 0.5 and shadow cascades to one, and uses the
low-cost bloom filter. High PC enables absorption and bounded material detail,
retains three cascades, and forces scene reflection off even if the saved custom
controls came from photo work. Photo enables scene reflection, the full bloom
filter, and a wider geometry-based screen-space AO contact response. A zero
purpose retains the pre-existing custom behaviour and no new effects are enabled
by default.

Clear absorption uses the authored tint and view angle. A dual-source blend
composes reflected radiance plus per-channel transmission directly over the
existing destination, avoiding the earlier HDR copy needed just for tinting.
Photo reflection reuses the existing water HDR snapshot allocation, validates
depth crossings, refines the first hit, and falls back to the analytic environment
for missing/offscreen geometry. It does not reflect offscreen objects or provide
ray-traced GI. The opaque snapshot excludes later transparent layers. Existing
glass ordering is retained; arbitrary intersecting panes are not order-independent.

The AO adjustment is an approximation from visible opaque depth. It adds contact
depth where the camera sees the room geometry; it cannot measure hidden ceiling
occlusion or replace baked/ray-traced interior sky visibility. No room-shaped image
masks, authored geometry changes or sign-text substitutions are involved.

Performance must be measured for the actual scene and machine. A photo result on
the Ryzen 5 7530U integrated GPU does not establish high-PC FPS. GPU timestamp
samples exclude CPU startup, PNG encoding and display wait; they are not city
simulation performance or a thermal soak test.


### Steady capture timing

The default 32-frame building-reference capture is a screenshot warmup, not a
steady-performance acceptance window. For performance use a fixed view with
`--quality-reference-warmup=160` (32..600, fixed-reference mode only), take the last
16 GPU samples, and compare an earlier settled window to detect drift. Record AC
state and saver/plan state, exact shader/executable hashes, camera, resolution and
lighting. Never compare an independent launch's startup window against a later
quality-sweep window as evidence of a rendering regression.

The CSV labels GPU timestamp results as delayed readback. CPU submission is a
separate measurement; process launch wall time also includes initialization and
PNG capture. Per-phase GPU values share the delayed frame; draw/triangle counters
belong to the current submitted frame. Screenshot/transition frames and two-frame
timestamp latency must be accounted for. GPU phase boundaries include barriers
and queue effects, not just pure shader execution.

For shader isolation use an independent runtime copy, retain assets and the same
executable, validate old shader hashes, and alternate old/new order. Preserve the
working tree and user's runtime profiles. Unavailable clock/temperature telemetry
must be reported as unavailable rather than inferred from frame time.


### Asset-local interior floor sky visibility

`interiorSkyOcclusion` (0..1, custom default 0) modulates daylight sky fill on
explicit opaque horizontal interior/display/showroom floor parts of high/medium
commercial documents. Purpose 1/2/3 selects strength 0.55/0.85/1.0. Authored RGB,
geometry, signs, direct sunlight, emission and night lighting are preserved.
This is a limited ambient correction; it does not guarantee that bright floors
are solved when direct sunlight or unoccluded environment reflection dominates.

Mesh preparation traces 32 deterministic cosine-weighted sky samples through a
temporary triangle BVH of the complete asset. Clear glazing and alpha masks do
not become opaque sky blockers. Compact/detail receivers use complete-document
occluders, so their visibility agrees with the full mesh. Only vertex alpha
temporarily carries `2 + visibility`; Basic VS restores opacity and reuses the
existing material-tint varying. There is no new per-frame ray pass, render target
or vertex stride. A 25% residual approximates unresolved local bounce; this is
not multi-bounce GI, neighbouring-building occlusion or dynamic sun visibility.
Fully enclosed authored shells correctly produce zero direct sky visibility;
real openings require actual geometry rather than a lighting mask.

SceneLightConstants remain 496 bytes. The fractional quarter of materialResponse.w
carries sky strength while rounded integer bits preserve glazing switches.
The reference-only `--quality-reference-oblique` camera is available for checking
view independence. Synthetic room tests use `--sky-visibility-only`; the test
executable's `--sky-catalog-audit <asset-root>` also verifies full/compact/detail
receiver agreement for the two sampled real buildings. The existing unrelated
catalogue material-count failure is still reported by the complete preview test.


### Minamo display-room geometry

Current Minamo revision4 keeps its exterior wing faces, window framing, campaign
artwork and lettering while its21 furnished display bays use3.02m floor depth,
real80mm ceiling slabs and coherent matte stone/oak/terrazzo floor finishes.
Atrium plaster remains separate. Revisions1..3 and user project files are not
rewritten. The three existing render purposes and exposure/grade controls are
unchanged.

The explicitly named Minamo interior-aperture wing is compiled with rectangular
openings in its internal front construction face. Retained front infill maps
back to the original full-face UV plane; the other five box faces are unchanged.
These are real mesh openings, not alpha or screen-coordinate masks. Full and
Compact+Detail geometry partition, exterior bounds/UVs, real rear/edge sun rays,
LOD budgets and save/revision restoration are covered by minamo_polish_review.
The coplanar audit also passes.

The noon reference submits430 additional triangles with unchanged draw count;
there is no new shader, render target or per-frame CPU ray pass. Sky baking
continues to run during mesh generation and use existing template caches.
Daytime low/high/photo GPU comparisons from the AC-connected local verification
session were too variable for acceptance. Keep those raw timings distinct from
earlier battery-session results and from visual acceptance.


### Combined render-preset buttons

The Inspector now offers Low PC, High PC and Photo buttons before its detailed
controls. Each explicit preset applies the tested pair together: Low + purpose1,
Cinematic + purpose2, or Cinematic + purpose3. No lighting/shader parameter values
are retuned. The preset changes only the graphics quality and purpose, retaining
all stored manual detail values, VSync and frame-limit settings.

Save settings persists both the graphics settings and visual Inspector INI so the
pair survives a restart. Detailed controls remain available under Custom details;
the legacy numeric purpose control and old INI files retain their independent
semantics. A manual quality/purpose combination that differs from a paired preset
is shown as Custom rather than being silently changed.


### Native 1440p reference photos

Building-reference capture accepts `--quality-resolution=2560x1440` (or explicit
`1920x1080`). The default remains 1080p. This flag is rejected outside the isolated
building-reference capture path; it does not change normal play or desktop display
settings. The capture-only borderless window is created at the requested client
size before DX12 initialization, so the scene HDR target and final backbuffer
render at that size rather than upscaling an earlier PNG. Camera composition stays
16:9. The capture log records actual GPU resource dimensions and the manifest
records requested and exported dimensions. A 400-frame fixed-view warmup allows
TAA to settle before export.

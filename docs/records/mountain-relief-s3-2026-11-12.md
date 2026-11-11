# S3 山の尾根・岩肌（2026-11-12）

目標画像 `IKEBUKURO_GENERATED.png` と [契約](night-signage-contract-2026-11-12.md) を確認。暗い岩山、深い谷、細い青い稜線を優先した。ゲームの起動・撮影・コミットは行わない。

## 滑らかだった理由と描画経路

- **Hachiyo は Japan DEM ではない。** `engine/app/main_parts/startup_options.inc:1671` が 0.5 m のハイトフィールドと V10 を選ぶ。`engine/terrain/hachiyo_region.h:76` の滑らかな sin / smoothstep の山に、`:127` の解析的な流域・細部を重ねる。細かな元高さがあっても、遠景の頂点が間引かれると輪郭に残らない。
- Japan 用は `engine/terrain/japan_playable_dem.cpp:112` の 1025²（東アジア 112–160°E / 20–49°N）の低解像度 DEM。`:66` 以降の双線形補間と `:24` の水平・垂直縮尺で滑らかな面になる。国土全体を覆う元データなので、新しい頂点を増やすだけでは失われた岩肌を復元できない。1:1 用の別 DEM は 2049²。
- 近景は `engine/graphics/terrain_render.h:38` の位置・法線を持つページメッシュ。`terrain_render.cpp:479` の render step が格子を間引き、`:502` の法線サンプル幅を使う。`:779` の LOD は高さ 48 m から最低4サンプル、240 m から最低8サンプル。`engine/terrain/terrain_heightfield.cpp:1425` は連続地形で8 m、その他の粗い地形で32/96 mの法線幅を選ぶ。
- 遠景・永久 fallback は `engine/graphics/metro_view.cpp:1018` の `build_metro_overview`。通常の97²格子に加え、Hachiyo は `:1325` 付近から world 座標固定の quadtree を作る。従来の `:1355` は外周距離×0.25、最大2048 mまで粗くした。共有頂点と境界ノットで異なる細かさの隣接面を接続し、`:1450` 付近で物理高さから法線を取る。
- `shaders/terrain.hlsl:521` 以降の VS が位置・法線を PS へ渡す。既存の `terrainStructuralRelief` は3–7 mの近景岩肌用で、`:1456` の画素 footprint フィルタにより遠景で消える。強度も小さく、山全体の尾根にはならなかった。
- `shaders/terrain_virtual_material.hlsl` は同じ `terrain.hlsl` を含み、ベイク時の色・法線を保存して読む。追加の山表現は**キャッシュ公開後の共通描画部分**に置き、native、画面キャッシュ、virtual / resident のいずれも一度だけ適用する。カメラ依存の footprint や月光をベイクに固定しない。

## 実装と主なパラメータ

`shaders/terrain_mountain_relief.hlsli` を追加。座標と既存 terrain seed のハッシュだけで再現する ridged noise の解析勾配を使う。高さを流下方向の軸とし、X/高さ・Z/高さの2方向を元地形の勾配で混ぜる。絶対座標を可変法線で回転させず、尾根から下る長いしわを作る。

| 項目 | 値・選択 |
|---|---|
| 山の選択 | 水域を除外、相対標高45–170 m、法線XZ長0.10–0.42（約6–25°）で連続的に有効化。平らな高原・都市・平野では0 |
| ノイズ | 最大3 octave、横スケール180 / 72 / 28 m、法線用の相当振幅32 / 14 / 5 m（**実変位ではない**） |
| ridged形状 | `(1 - abs(2n - 1))³`、合成重み0.57 / 0.28 / 0.15 |
| domain warp | 520 mの場で横へ最大±47.5 m。標高軸を0.38倍にして流下方向へ筋を伸ばす |
| 法線 | 元法線の接平面へ勾配を投影、強度0.85、傾き量を制限して元の大斜面を維持 |
| 岩色 | 線形RGBの灰青 `(0.105, 0.135, 0.175)` ～灰茶 `(0.205, 0.178, 0.148)`、310 mの鉱物むら、谷～尾根の明度0.38–1.12 |
| 雪 | 標高650–1450 m、高い露出尾根・上向き面に薄い堆積。既存の季節雪を後から適用。Hachiyo低山には常時雪を強制しない |
| 陰影 | 既存の太陽・月照明に、谷の追加遮蔽、視線に対して浅い角度の尾根だけに青い空/月のリム |
| 大気遠近 | 1.8–18 kmで青く霞む。補助hazeは昼最大24%、夜最大8%で暗い稜線を保持。既存post-process大気は維持 |
| 画素フィルタ | 各octaveの幅×0.055～0.22で滑らかに消す。遠景では大きい筋を残し、微細ノイズをちらつかせない |
| 極遠景 | cameraWorldHeight 180–500 kmで追加表現を退かせ、既存の全国表示に渡す |

Hachiyo の quadtree は西・北の山側かつ都市外周から8 km以内で追加制限。外周4 kmまではセル幅最大64 m、その外8 kmまでは128 m。内側の既存32 mや、編集済み地面・水際の細分化はそのまま優先する。overview と永久 fallback に同じ木を使い、元の境界接続処理も保つ。

## 接地と性能

**物理高さの変更なし。** `sample_render_height`、DEM、保存地形、水文、道路・建物の接地、VSの位置、depth / shadow pass を変更していない。メッシュ細分化は同じ高さ関数を細かく評価するだけ。稜線の低周波位置を保ち、情報量・深い陰影・冷たい岩色を強める選択とした。

追加テクスチャ・ディスクリプタ・draw call は0。ID1460も未使用。頂点シェーダーのノイズ計算は0。PS は山画素だけで最大3 octave、2方向が混ざる最悪時32 corner hash（warp・鉱物むらを含む）、主方向1つなら20。解析勾配なので数値微分のためのノイズ再評価は不要。細かいoctaveは画素幅で省略する。メッシュ増分は有限の山側帯に限定し、全域を高解像度化しない。7530UでのGPU時間・FPSの実測は未実施。

Hachiyo V10、seed 1000、0.5 m間隔、overview中心 `(3840,3072)`、岩肌focus `(560,2080)`、coarse_only=true のCPU比較。HEAD版と変更版を同じ最適化設定で一時プローブにリンクした。

| バンド | 頂点 変更前→後 | 三角形 変更前→後 | CPU生成時間 変更前→後 |
|---|---|---|---|
| Block | 137,499→144,697（+5.2%） | 247,127→260,880 | 974→1,046 ms |
| Metropolitan | 574,906→585,015（+1.8%） | 1,022,295→1,042,513 | 2,705→2,918 ms |

CPU時間は他のビルドと並行した1回ずつの値で、通常フレーム時間や7530Uの性能保証ではない。頂点増分からは恒常的な頂点処理の増加を約2–5%と見積もる（この2条件の地形メッシュ部分のみ）。両バンドとも生成前後の物理状態ハッシュ一致を確認。比較ソース・プローブ・ログは `out/mountain-*` にのみ保存した。

## Claude用の撮影

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/mv/render_cut.ps1 -Cut mountain-day -Json scripts/mv/mountain.json
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/mv/render_cut.ps1 -Cut mountain-night -Json scripts/mv/mountain-night.json
```

昼15時・夜22時、同じ静止カメラ。1920×1080、各1枚、出力は `out/mv/mountain-day` / `out/mv/mountain-night`。再撮影は `-Overwrite`。Hachiyo 西側の裾から西（Z正方向へ少し振る）を向く。製品JSONパーサとカメラ式によるCPU確認では、目の位置は約 `(607.78, 68.52, 2066.73)`、地面0 m、地面から68.52 m。建物や樹木による遮蔽は撮影で確認する。

## 検証と未対応

- 製品 `web-ui-release` ビルド成功。最終ログ `out/mountain-build-final.log`。初回の外部依存・BC7ツール取得はネットワーク制限で失敗したため、既存チェックアウトの同じ依存ソース、固定版texconv、BC7キャッシュをこのworktreeのbuild下へコピーして再実行。texconvの指定SHA-256一致、BC7建物408枚・道路29枚のソースhash／mip検証を通過（再変換0枚）。ソースのビルド設定は変えていない。
- 製品ビルド内のWeb UIテスト309件成功。配置後のWeb UI検証も成功。
- 通常/native、画面キャッシュ、normal、small-noise、virtual bake/read、packed、compact、residentを含む製品の地形シェーダー生成成功。
- 地形・水文・footprint・撮影パス関連のCPUテスト **21/21成功**（20.45秒）。`out/mountain-tests.txt` に選択名、`out/mountain-tests.log` に結果。`terrain_blueprint`、`terrain_lod_extent`、`terrain_render_staging`、`terrain_footprint`、`sparse_hydrology`、`async_terrain_water`、`japan_playable_dem`、`metro_overview_surface_water`、`mv_path`、`mv_camera_path` などを含む。ゲームexe・GPU・起動テストは選択していない。
- 共通CPU実行ファイルの `--metro-view-only`、`--resident-landscape-only`、`--terrain-edit-only` も成功。JSON・カメラとHachiyoの前後比較もCPU実行。実行中はエラーダイアログ監視を有効化し、検出なし。
- `git diff --check` 成功。新しい見た目固定テストは追加していない。

ゲームは起動していないため、最終の実機画質・7530Uのフレーム時間はClaudeによる撮影・計測が必要。法線と陰影の追加なので、元地形に存在しない突起をシルエットへ生やす変位は行っていない。コミット・統合はClaude担当。

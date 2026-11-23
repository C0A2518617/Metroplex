# 地形の材質入力：描画経路別の棚卸し

## 調査範囲と結論

現行コードには、日本の近景ページの曲率を ±32 m・`/80` にする変更と、atlas 読み出し時の遠距離補正が入っている。ただし、**全経路の入力が同じ定義になったわけではない**。特に、日本用オーバービュー置換と adaptive fallback は曲率を原則 `0.5` に固定し、法線の基準長も経路によって異なる。

以下はコードから確認した内容。見た目への影響と修正案は、実行画像による検証を伴わない推測として記す。ファイル変更、ビルド、テスト、ゲーム起動は行っていない。

### 表の読み方

- **ページ**：近景 resident page。
- **通常 overview**：`build_metro_overview` の基本格子。日本用置換や細分化は別記する。
- **日本置換**：`replace_mini_japan_overview_ground`。
- **fallback**：`build_metro_resident_landscape` の adaptive な地形。
- **共通 VS/PS**：`terrain.hlsl` の `main` / `mainPS`。atlas bake も共通 VS と PS を呼ぶ。
- 法線の `N(dx,dz)` は `normalize(-dx, 1, -dz)`、`H` は各行に記した高さサンプル、`mean4` は東西南北の平均。
- 行番号は現在の作業ツリーで確認したもの。特に断りがなければ、式は地形頂点の代表経路を示し、水面専用メッシュの全生成経路を列挙したものではない。

## 共通の表現とシェーダ入力

| 入力 | 確認した定義 |
|---|---|
| visual byte | 下位 3 bit は `round(saturate(curvature)×7)`。上位 2 bit は乾燥 `0`、海 `1`、湖 `2`、川 `3`。中間 3 bit は水近傍なら量子化した proximity、乾燥なら土地被覆コード。`7` は未分類。コード `0..6` は湿地、開地、草地、河畔林、森林、疎林、岩。 [terrain_material.cpp:149](engine/terrain/terrain_material.cpp#L149)、[terrain_material.cpp:161](engine/terrain/terrain_material.cpp#L161) |
| VS 展開 | `proximity=((visual>>3)&7)/7`、`curvature=(visual&7)/7`。乾燥時の `woodlandWeights` は土地被覆 `3/4/5` に対する one-hot、湿潤時はゼロ。その後補間される。`materialAux=(nearWater ? 1-proximity : 0, curvature, nearWater ? type : -(cover+1))`。 [terrain.hlsl:550](shaders/terrain.hlsl#L550) |
| 水深・岸距離の既定値 | `TerrainRenderVertex` の既定は `water_depth=-1`、`shore_distance=-1`。後者の `-1` は利用不能を表す。 [terrain_render.h:38](engine/graphics/terrain_render.h#L38) |
| シェーダでの岸距離 | `shoreDistance>=0` なら実距離を水種別の幅で割り、湖ではノイズによる変動を加える。そうでなければ `1-shore_packed` を使う。 [terrain.hlsl:974](shaders/terrain.hlsl#L974) |
| シェーダでの水判定 | 通常は `waterDepth > -1.5 && water_type != 0 && (japan_ocean || shore_packed >= .78 || national_lod > 0)`。`RESIDENT_PROVEN_DRY` では常に false。したがって visual の水近傍と、反射する水面は同義ではない。 [terrain.hlsl:2012](shaders/terrain.hlsl#L2012) |
| 高さ・法線の引き渡し | VS は `input.position` を world position にし、`overviewMesh==1` のとき実際の描画オフセット `overviewDepthSeparation` を Y に戻す。法線は正規化する。 [terrain.hlsl:568](shaders/terrain.hlsl#L568) |
| 材質 field | 直接描画とキャッシュ読み出しの双方で `applyTerrainMaterialField(input,waterLevel)` を適用し、`woodlandWeights` に `woodlandSurfaceCover` を掛ける。後者は canopy とワールド位置の微分から求める。 [terrain.hlsl:539](shaders/terrain.hlsl#L539)、[terrain.hlsl:677](shaders/terrain.hlsl#L677)、[terrain.hlsl:714](shaders/terrain.hlsl#L714) |

## 地形メッシュごとの入力

| 入力 | ページ | 通常 overview・細分化 | 日本置換・fallback | カーテン |
|---|---|---|---|---|
| 頂点法線 | `normal_step=render_normal_sample_step(step)`、`dx=(H(x+s)-H(x-s))/(2×spacing×s)`、Z も同様で `N(dx,dz)`。日本の authored water は `(0,1,0)`。 [terrain_render.cpp:608](engine/graphics/terrain_render.cpp#L608) | 基本格子内部は隣接格子の高さ差を `2×overview spacing` で割る。外周は初期値 `(0,1,0)`。blueprint のみ ±8 m / 16 m で上書き。細分化頂点も ±8 m / 16 m。 [metro_view.cpp:1263](engine/graphics/metro_view.cpp#L1263)、[metro_view.cpp:1696](engine/graphics/metro_view.cpp#L1696) | 日本置換は ±16 m / 32 m。fallback の共有頂点経路は ±8 m / 16 m。別の leaf 経路は四隅の高さからセル平均勾配を作り、blueprint・hachiyo・focus から 2048 m 以内では ±8 m に上書き。 [metro_view.cpp:1035](engine/graphics/metro_view.cpp#L1035)、[metro_view.cpp:2646](engine/graphics/metro_view.cpp#L2646)、[metro_view.cpp:2736](engine/graphics/metro_view.cpp#L2736) | 頂点ごとの地表法線を引き継がず、全 4 頂点に渡された水平な `(normal_x,0,normal_z)`。 [metro_view.cpp:487](engine/graphics/metro_view.cpp#L487) |
| 曲率 | 通常 `clamp((H-mean4(±1 source sample))/1.5+.5)`。日本 fixture は `clamp((H-mean4(±32 m))/80+.5)`。 [terrain_render.cpp:422](engine/graphics/terrain_render.cpp#L422) | 基本格子内部は `clamp((H-mean4(±overview spacing))/80+.5)`、外周は `.5`。細分化の `landscape_visual` は `.5`。 [metro_view.cpp:1266](engine/graphics/metro_view.cpp#L1266)、[metro_view.cpp:1606](engine/graphics/metro_view.cpp#L1606) | 日本置換は `.5`。fallback 共有頂点は erosion blueprint の山・尾根だけ `clamp((H-mean4(±8 m))/1.5+.5)`、それ以外 `.5`。別 leaf 経路は `.5`。 [metro_view.cpp:1043](engine/graphics/metro_view.cpp#L1043)、[metro_view.cpp:2663](engine/graphics/metro_view.cpp#L2663)、[metro_view.cpp:2775](engine/graphics/metro_view.cpp#L2775) | 両上端の visual byte を下端にも複製するため、曲率も端点由来。 [metro_view.cpp:500](engine/graphics/metro_view.cpp#L500) |
| 土地被覆 | authored sample が利用可能な乾燥地では `authored.land_cover`。水近傍として pack された頂点では中間 3 bit は被覆でなく proximity。条件外は水分類・岸探索を経て乾燥なら authored cover、なければ未分類。 [terrain_render.cpp:395](engine/graphics/terrain_render.cpp#L395)、[terrain_render.cpp:452](engine/graphics/terrain_render.cpp#L452)、[terrain_render.cpp:469](engine/graphics/terrain_render.cpp#L469) | 基本格子では分類された水を優先し、それ以外で authored が利用可能かつ乾燥なら authored cover。細分化は `landscape_visual` の floodplain 特例以外で `bank.land_cover`。 [metro_view.cpp:1296](engine/graphics/metro_view.cpp#L1296)、[metro_view.cpp:1606](engine/graphics/metro_view.cpp#L1606) | 日本置換は水以外で `surface.authored.land_cover`。fallback は authored が利用可能かつ乾燥ならその cover、それ以外は `OpenLand`。ただし水・岸の分岐が優先。 [metro_view.cpp:1030](engine/graphics/metro_view.cpp#L1030)、[metro_view.cpp:2672](engine/graphics/metro_view.cpp#L2672) | 上端の visual を複製。 |
| `shore_distance` | 指定 fixture/generator で authored があれば `max(0, authored.river_bank_distance)`、それ以外は既定 `-1`。 [terrain_render.cpp:648](engine/graphics/terrain_render.cpp#L648) | 基本格子は blueprint の authored 乾燥地のみ同距離、それ以外 `-1`。細分化は authored 乾燥地なら同距離。 [metro_view.cpp:1291](engine/graphics/metro_view.cpp#L1291)、[metro_view.cpp:1701](engine/graphics/metro_view.cpp#L1701) | 日本置換は省略され既定 `-1`。fallback は authored があれば `max(0,natural_planar_bank(...))`。 [metro_view.cpp:1040](engine/graphics/metro_view.cpp#L1040)、[metro_view.cpp:2669](engine/graphics/metro_view.cpp#L2669)、[metro_view.cpp:2759](engine/graphics/metro_view.cpp#L2759) | 新規頂点では省略され既定 `-1`。visual は複製するが距離は複製しない。 [metro_view.cpp:492](engine/graphics/metro_view.cpp#L492) |
| `water_depth` | 通常既定 `-1`。Natural、blueprint、new200k、日本海岸 generator の地面は `-2` に設定。別途水面メッシュは水深を持ちうる。 [terrain_render.cpp:648](engine/graphics/terrain_render.cpp#L648) | 基本格子・細分化地面は明示的に `-1`。 [metro_view.cpp:1291](engine/graphics/metro_view.cpp#L1291)、[metro_view.cpp:1701](engine/graphics/metro_view.cpp#L1701) | 日本置換は `-1`、fallback 地面は `-2`。 [metro_view.cpp:1040](engine/graphics/metro_view.cpp#L1040)、[metro_view.cpp:2658](engine/graphics/metro_view.cpp#L2658)、[metro_view.cpp:2754](engine/graphics/metro_view.cpp#L2754) | 既定 `-1`。 |
| 頂点 Y | `memo.height(gx,gz)`。日本の authored water は設定済み `water_level` に置換。 [terrain_render.cpp:623](engine/graphics/terrain_render.cpp#L623) | 地形高さを基本とし、日本・hachiyo の条件に合う authored water は水面高さ。乾燥地では `conservative_landscape_height` を使う場合があり、描画時に `depth_separation` を減算。細分化の継ぎ目は `shared_edge_height`。 [metro_view.cpp:1256](engine/graphics/metro_view.cpp#L1256)、[metro_view.cpp:1683](engine/graphics/metro_view.cpp#L1683) | 日本置換は authored water の水面、他は `surface.height`、さらに `depth_separation` を減算。fallback は共有頂点で `lowered_height(x,z,cell_size)`、別経路で `stitched_height`。 [metro_view.cpp:1030](engine/graphics/metro_view.cpp#L1030)、[metro_view.cpp:2658](engine/graphics/metro_view.cpp#L2658)、[metro_view.cpp:2736](engine/graphics/metro_view.cpp#L2736) | 上端は元の Y、下端は `Y-depth`。 [metro_view.cpp:489](engine/graphics/metro_view.cpp#L489) |
| 水・陸の生成側判定 | authored が有効な対象では `authored.water` または岸距離が海 `<110 m`、他 `<36 m` なら水近傍。proximity は `max(max(0,bankDistance)/width, elevationProximity)`。他の場合は authoritative water と近傍探索を使用。 [terrain_render.cpp:452](engine/graphics/terrain_render.cpp#L452)、[terrain_render.cpp:471](engine/graphics/terrain_render.cpp#L471) | 基本格子は authored water と高さ、水 snapshot の Water/Dry、renderable 条件を考慮。blueprint は基本格子の水分類を消す。 [metro_view.cpp:1212](engine/graphics/metro_view.cpp#L1212) | 日本置換は `authored.available && authored.water` を海として pack。fallback は海岸距離 `<110 m`、日本の `bank.water`、floodplain の川岸距離 `<36 m` を順に扱う。川の proximity は `clamp(.30+.70×distance/36)`。 [metro_view.cpp:1031](engine/graphics/metro_view.cpp#L1031)、[metro_view.cpp:2672](engine/graphics/metro_view.cpp#L2672) | visual は上端を複製するが、水深は既定値になるため、上端と必ずしも同じ水面判定にならない。 |
| `woodlandWeights` | visual の乾燥被覆から共通 VS が生成。 | 同左。細分化や基本格子の被覆選択の違いは引き継ぐ。 | 同左。水近傍として pack した頂点は森林 weight がゼロ。 | コピーした visual から生成。下端でも上端と同じ被覆を使う。 |

**法線基準長の補足。** ページ側の `render_normal_sample_step` は、`natural_`、hachiyo、blueprint を continuous として約 8 m の片側距離を選び、それ以外は render step により 32 m、96 m または step を選ぶ。少なくともこの関数の条件には `terrain_fixture_is_japan` の明示はない。日本の個別構成が `natural_` に該当するかは、この条件だけからは断定できない。 [terrain_heightfield.cpp:1519](engine/terrain/terrain_heightfield.cpp#L1519)

## ノイズ、LOD、atlas、材質キャッシュ

| 入力・経路 | 生成・利用方法 |
|---|---|
| `terrain_hash01` | `world/max(scale,1)` の格子四隅を `seed` でハッシュし、`f²(3-2f)` で補間。材質の seed は `seedLo ^ seedHi`。代表値は macro 160 m、medium 12 m・seed XOR `0xa5a5a5a5`、far 320 m・XOR `0xc3c3c3c3`、地質 36/78/12 m・それぞれ `0x47454f31/32/33`。共通 PS の式で、経路別 seed は確認していない。 [terrain.hlsl:133](shaders/terrain.hlsl#L133)、[terrain.hlsl:747](shaders/terrain.hlsl#L747) |
| `cinemaNoise` | 格子点の dot、`sin`、`frac` を補間する固定ハッシュで、関数自体に seed 引数はない。例えば森林床は world XZ を 181/157 m で歪ませ、74/230/24 m の場を使う。高さを入力する用途もある。 [cinematic.hlsli:31](shaders/cinematic.hlsli#L31)、[terrain.hlsl:515](shaders/terrain.hlsl#L515)、[terrain.hlsl:1050](shaders/terrain.hlsl#L1050) |
| 直接描画の LOD | `metresPerPixel=max(length(ddx(worldPosition)),length(ddy(worldPosition)))`。`surfaceLod=saturate(max(smoothstep(.35,4.5,metresPerPixel), min(material_lod(cameraWorldHeight),.35)+.65×smoothstep(1200,5500,cameraWorldHeight)))`。曲率はさらに `lerp(curvature,.5,surfaceLod×.5)`。 [terrain.hlsl:721](shaders/terrain.hlsl#L721)、[terrain.hlsl:788](shaders/terrain.hlsl#L788) |
| atlas bake | `virtualBakeVS` は共通 `main(input)` 後、world XZ をタイル上に投影。`virtualBakePS` は共通 `mainPS` を呼び、材質色・粗さと材質法線・grass を保存する。したがって bake の微分はタイル投影のテクセル footprint に由来し、画面描画時の footprint と一般に異なる。 [terrain_virtual_material.hlsl:7](shaders/terrain_virtual_material.hlsl#L7)、[terrain.hlsl:1492](shaders/terrain.hlsl#L1492) |
| atlas read | world XZ からページ・UV を求め、`ddx/ddy(worldPosition.xz)` を渡して `SampleGrad`。法線はデコード後正規化。highland と岸・水種の一部は現頂点入力から再構成し、field と森林 weight も再適用する。 [terrain.hlsl:653](shaders/terrain.hlsl#L653)、[terrain.hlsl:677](shaders/terrain.hlsl#L677)、[terrain.hlsl:693](shaders/terrain.hlsl#L693) |
| atlas mip・補正 | タイル interior 256、gutter 32、extent 320、3 mip。色 mip はサンプル、compact 法線はデコードした 4 法線の和を正規化して再符号化。読み出しの最終 `lit` に、画面 footprint `.12→.45 m/pixel` で `1→1.13` の補正を掛ける。コードコメントは遠距離で 8–10% 暗かったと記すが、差の原因は未解明とも記す。 [virtual_material_atlas.h:15](engine/graphics/virtual_material_atlas.h#L15)、[terrain_virtual_material.hlsl:33](shaders/terrain_virtual_material.hlsl#L33)、[terrain.hlsl:643](shaders/terrain.hlsl#L643)、[terrain.hlsl:2252](shaders/terrain.hlsl#L2252) |
| 材質キャッシュ Fill | 同じ `mainPS` の途中結果として `(color,roughness)`、`(normal,grass)`、`(highland,shore_packed,water_type)` を保存し、同時にシーン色も出力する。 [terrain.hlsl:1492](shaders/terrain.hlsl#L1492)、[terrain.hlsl:2345](shaders/terrain.hlsl#L2345) |
| 材質キャッシュ Reuse | `SV_POSITION.xy` のピクセルを `Load` して保存値を取得し、field・森林 membership を再構成して後段の照明などを実行。カメラ・ジオメトリ・材質依存値を厳密比較し、利用不可なら fallback。 [terrain.hlsl:649](shaders/terrain.hlsl#L649)、[terrain.hlsl:671](shaders/terrain.hlsl#L671)、[dx12_renderer.cpp:12633](engine/graphics/dx12/dx12_renderer.cpp#L12633)、[dx12_renderer.cpp:12698](engine/graphics/dx12/dx12_renderer.cpp#L12698) |

## 残る食い違いと優先順位

順位は**コード上の差と、想定される画面影響からの推定**。実際の発生範囲・強さは未測定。

| 優先 | 確認した差と該当箇所 | 想定される見た目・修正案 |
|---|---|---|
| 1 | **曲率の定義がなお複数ある。** 日本ページは ±32 m `/80`、日本置換・多くの fallback は `.5`、通常 overview は実際の格子間隔で `/80`。 [terrain_render.cpp:437](engine/graphics/terrain_render.cpp#L437)、[metro_view.cpp:1266](engine/graphics/metro_view.cpp#L1266)、[metro_view.cpp:1043](engine/graphics/metro_view.cpp#L1043)、[metro_view.cpp:2663](engine/graphics/metro_view.cpp#L2663) | 曲率は色に直接掛かるため、切り替え境界で明暗差が生じうる。日本地形の共通 world-space 曲率を導入し、同一点での量子化値を比較してから置換・fallback に展開する。定数 `.5` の既存挙動は互換モードとして残す。 |
| 2 | **法線の基準長と水面法線が異なる。** 日本置換は ±16 m、fallback は主に ±8 m、通常 overview は格子間隔または blueprint の ±8 m。ページの日本水面だけ明示的に上向き。 [metro_view.cpp:1035](engine/graphics/metro_view.cpp#L1035)、[metro_view.cpp:1273](engine/graphics/metro_view.cpp#L1273)、[terrain_render.cpp:643](engine/graphics/terrain_render.cpp#L643) | 斜面の照明、岩や植生の傾斜判定、水面端に差が出うる。描画用の共通法線サンプル半径と水面の扱いを fixture ごとに定義し、ジオメトリ簡略化とは独立させる。通常 overview の日本条件も実際の到達経路を確認する。 |
| 3 | **atlas は別 footprint で材質を bake し mip 化する。** 現在は read の最終照明に最大 13% の補正がある。 [terrain_virtual_material.hlsl:9](shaders/terrain_virtual_material.hlsl#L9)、[terrain.hlsl:2252](shaders/terrain.hlsl#L2252) | 近景・遠景の明暗差は補正されるが、材質や光条件ごとに一致する保証はない。bake と直接描画の色・LOD・mip の寄与を分離して比較し、可能なら footprint に応じた材質の積分・再構成で補正係数を置き換える。原因は現コードから断定できない。 |
| 4 | **水近傍・被覆・岸距離の判断が異なる。** ページは authored 距離と高さ近接、fallback は `natural_planar_bank` や floodplain 特例、日本置換は水か乾燥かのみ。水近傍では同じ 3 bit が被覆の代わりに proximity になる。 [terrain_render.cpp:459](engine/graphics/terrain_render.cpp#L459)、[metro_view.cpp:1031](engine/graphics/metro_view.cpp#L1031)、[metro_view.cpp:2669](engine/graphics/metro_view.cpp#L2669) | 岸幅、砂・湿地・森林の消え方に段差が出うる。共通の水種・岸距離・被覆を先に算出し、各経路の既存 pack 方針はアダプタに分離する。水近傍と乾燥被覆を同時保持する形式変更は別段階にする。 |
| 5 | **`water_depth` のセンチネルと高さが違う。** ページの対象地面・fallback は `-2`、overview 地面は `-1`。日本水域の高さも設定水位と authored 水面を使い分ける。 [terrain_render.cpp:631](engine/graphics/terrain_render.cpp#L631)、[metro_view.cpp:1256](engine/graphics/metro_view.cpp#L1256)、[metro_view.cpp:2659](engine/graphics/metro_view.cpp#L2659) | 同じ水近傍 visual でもシェーダの `on_water` が変わり、水面・岸の照明に差が生じうる。地面／水面の意味を明示し、既存の `-1/-2` と各水面高さを fixture 別に照合して段階的に統一する。 |
| 6 | **カーテンは水平法線・下方向の高さ・既定の岸距離と水深を使う。** visual のみ端点から複製。 [metro_view.cpp:487](engine/graphics/metro_view.cpp#L487) | 地平線の縦面に地表と異なる陰影や岸の帯が出うる。ただしカーテンは地表と異なる形状なので水平法線自体は意図的な可能性がある。材質用入力と幾何法線を分離し、岸距離等の引き継ぎを評価する。 |

## 統一設計案

**提案**：C++ の描画用共有関数で、同じ world XZ と terrain snapshot から `TerrainMaterialSample` を生成する。高さ・表示用法線・曲率・被覆・水種・岸距離・水深の意味を明示し、既存の `TerrainRenderVertex` と visual byte への変換は経路別アダプタにする。シェーダには共通の decode、field 適用、footprint と材質評価の関数を残す。

- **材質の基準高さ**と、深度競合回避や継ぎ目接合のための**描画頂点高さ**を別値にする。カーテンの幾何法線も材質用地表法線と区別する。
- 同じ world-space ノイズ式と seed を維持する。atlas bake には bake footprint、直接描画には screen footprint があることを明示し、どの値を保存・再評価するか契約化する。
- 既存 byte の意味、セーブデータ、generator ごとの既定値は最初は変えない。float の共通値から既存形式へ pack し、量子化を含めて既存出力を比較する。

| 段階 | 変更候補ファイル | 内容 |
|---|---|---|
| 1：安全な第一歩 | 新規 `engine/graphics/terrain_material_input.h`、`terrain_render.cpp`、`metro_view.cpp`、関連テスト | **既存式を変えず**、曲率・法線・分類の入力と結果を共通構造に集める。まず日本ページと日本置換／fallback の同一点を比較可能にする。既存形式の byte と頂点値が変わらないことを確認する。 |
| 2 | 同上、必要なら `engine/terrain/terrain_heightfield.cpp` | 日本地形に限り共通の world-space 曲率・法線定義を選び、置換と fallback に順次適用する。旧定義を切り替え可能にし、編集地形・水際・LOD 境界を比較する。 |
| 3 | 同上、`engine/terrain/terrain_material.cpp` | 水種・岸距離・被覆の共通サンプルを導入。まず既存 visual byte に変換し、表現拡張は互換性とデータ経路を確認して別変更にする。 |
| 4 | `shaders/terrain.hlsl`、`shaders/terrain_virtual_material.hlsl`、`engine/graphics/dx12/dx12_renderer.cpp`、atlas 関連ヘッダ | 共通材質評価の入力と footprint を明文化し、直接・bake・read を比較する。atlas の遠距離補正を、測定結果に基づき調整または置換する。キャッシュキーと無効化条件も同時に更新する。 |

これらは設計案であり、今回変更や検証はしていない。将来実装時の build は指定どおり `web-ui-release` を使う。

## atlas と材質キャッシュの役割の重なり

両者とも材質評価の途中結果を保存し、後段の照明で再利用する。ただし再利用の座標と条件が異なる。

| | 仮想材質 atlas | 材質キャッシュ Fill / Reuse |
|---|---|---|
| 保存単位 | world XZ のタイルと mip。複数の地形 owner の範囲を審査し、準備できた範囲で使用。 [dx12_renderer.cpp:12949](engine/graphics/dx12/dx12_renderer.cpp#L12949) | scene 解像度の画面ピクセル。正確なカメラ・投影・依存値を比較。 [dx12_renderer.cpp:12638](engine/graphics/dx12/dx12_renderer.cpp#L12638) |
| 強み | タイルが有効な間、画面位置が変わっても world-space の材質を再利用できる設計。 | 同じ画面条件ではフィルタや再投影なしに保存値をロードできる。 |
| 制限 | bake と画面 footprint、mip、owner・水・被覆範囲の証明が必要。対象外は直接材質へ fallback。 | カメラ等の厳密一致が必要で、遮蔽物や表示モードなどに eligibility 制限がある。 |
| 現在の関係 | renderer は材質キャッシュが fallback の場合に atlas 読み出しを選ぶ経路を持つ。 [dx12_renderer.cpp:12750](engine/graphics/dx12/dx12_renderer.cpp#L12750)、[dx12_renderer.cpp:13258](engine/graphics/dx12/dx12_renderer.cpp#L13258) | Fill / Reuse と atlas は現行の選択処理では代替経路として扱われる。 |

**一本化の条件は推測**：atlas のみにするなら、画面キャッシュと同等の品質を各 footprint・水際・編集・無効化条件で満たし、再 bake とメモリのコストも許容できること。画面キャッシュのみにするなら、カメラ移動時の再評価コストが許容できること。どちらも、実測と表示比較なしに現コードから優劣や不要性は判断できない。
# Terrain Material Diagnosis / Improvement

## 目的

現在の Metroplex の地形描画を診断し、単色に近い「緑の高さ場」から、**都市計画上の意味を視覚的に読み取れる土地**へ改善する。

このフェーズでは UI、道路モデル、建物モデル、植生システム本体には原則として踏み込まない。

対象は主に以下。

* Terrain material
* Terrain shading
* Terrain texture / procedural surface variation
* Slope / altitude / water proximity による材質変化
* Terrain LOD に伴う材質表現
* モアレ・ちらつき・遠景ノイズ
* Terrain の可読性
* Terrain 描画コスト

最終目標は「綺麗な地面」ではない。

**プレイヤーが地形を見るだけで、平地・丘陵・急斜面・谷・水辺・開発適地を直感的に認識できる状態**を作ること。

---

# 0. 現状診断

現在の Terrain は高さ情報そのものは存在しているが、画面上では大部分が同系統の緑色として描画されている。

そのため以下の問題が発生している。

## 0.1 高低差の視認性不足

地形メッシュには起伏が存在しても、材質差と陰影差が弱いため、

* 平地
* 緩斜面
* 急斜面
* 尾根
* 谷

の区別が直感的に行えない。

---

## 0.2 土地利用判断につながらない

都市シミュレーションにおける Terrain は背景ではなく盤面である。

プレイヤーが視覚的に、

* 「この平地なら街を伸ばせそう」
* 「ここは急斜面だから道路建設が高そう」
* 「この谷沿いに交通軸を通したい」
* 「この水辺を都市の中心にしたい」

と判断できる必要がある。

現在は Terrain の物理形状と見た目の意味が十分対応していない。

---

## 0.3 材質が均質すぎる

現在は広大な範囲が同一または類似した緑色に見える。

最低限、

* grass
* dry grass / soil
* rock
* wet soil
* sand / shore

程度の視覚的分類が必要。

ただし大量の独立した高解像度テクスチャを導入する必要はない。

---

## 0.4 遠距離で形状が潰れる

Metroplex は非常に広いズームレンジを持つため、近距離だけ見栄えの良い Terrain shader は不可。

遠距離では細かいテクスチャ情報を消し、

* 標高
* 地形の大きな起伏
* 水系
* 土地被覆の大分類

だけが明瞭に残る必要がある。

---

# 1. Terrain Material の基本設計

Terrain material は最低限以下の入力値から決定する。

```text
height
slope
surfaceNormal
waterDistance
waterHeightDifference
terrainPreset
largeScaleNoise
mediumScaleNoise
```

将来拡張用として以下も追加可能な設計にしておく。

```text
temperature
moisture
biome
snowAmount
pollution
landModification
```

ただし今回のフェーズでは未使用でもよい。

---

# 2. Slope Based Material

地面の傾斜角に応じて材質を変化させる。

基本イメージ：

```text
0–15°   grass
15–30°  grass / soil blend
30–45°  soil / rock blend
45°+    rock dominant
```

固定境界で突然切り替えないこと。

smoothstep 等による連続的なブレンドを使用する。

例：

```text
rockFactor =
    smoothstep(rockSlopeStart,
               rockSlopeFull,
               slopeDegrees)
```

目的はリアリズムそのものではなく、急斜面を遠距離でも認識可能にすること。

---

# 3. Altitude Based Variation

標高によって地表色をわずかに変える。

例：

低地：

```text
slightly darker / wetter green
```

中高度：

```text
normal grass
```

高地：

```text
desaturated grass
rock influence increase
```

ただし標高だけで森林限界・雪などを勝手に導入しない。

Terrain preset ごとに閾値を変更可能にする。

---

# 4. Water Proximity Material

水辺の地形は通常地面と明確に区別できるようにする。

water edge 付近で、

```text
grass
→ wet soil
→ sand / shoreline
→ water
```

のような変化を許可する。

河川、湖、海のすべてで同じ固定幅を使用しない。

少なくとも以下を区別できる構造にする。

```text
Ocean
Lake
River
```

ただし今回、河床侵食等の本格的 geological simulation は不要。

---

# 5. Large Scale Surface Variation

Terrain を単色面に見せないため、大きなスケールの procedural noise を使用する。

重要：

**ピクセル単位の細かいノイズを大量に追加してはいけない。**

Metroplex はズームアウトが重要なため、細粒度ノイズはモアレと shimmer の原因になる。

推奨：

```text
large noise:
50–300 m

medium noise:
5–30 m
```

程度の複数スケール。

地表色への影響量は小さくする。

目的は「模様」ではなく均質感の除去。

---

# 6. Macro Color Variation

地形を遠景から見た際にも単一色面に見えないよう、数百メートル単位の色変化を導入する。

例：

```text
grassColor *=
    0.92 + macroNoise * 0.16
```

ただし極端な色差は禁止。

遠景で迷彩模様のようになってはいけない。

---

# 7. Terrain Normal / Lighting Readability

Terrain の高さを視認するため、surface normal がライティングへ正しく反映されることを確認する。

最低限、

```text
Directional Sun
Ambient / Sky contribution
```

を使用する。

Terrain material フェーズでは大規模な lighting renderer 再構築は不要。

ただし以下は診断すること。

* surface normal が正しいか
* triangle winding が一貫しているか
* normal interpolation が正常か
* slope と visible shading が一致するか
* steep slope が平地と同じ明るさになっていないか

---

# 8. Ambient Terrain Shading

完全な SSAO 実装を今回の必須条件にはしない。

代わりに terrain geometry から安価に得られる情報によって、谷部等をわずかに暗くする方式を検討する。

例：

* local height difference
* curvature approximation
* precomputed terrain ambient term

ただし Terrain update 時に高コストな再計算を要求してはいけない。

Terrain は基本的に static / infrequently modified データとして扱う。

---

# 9. Texture Strategy

巨大 Terrain に対して巨大な unique texture を割り当てない。

以下のどちらか、または組み合わせを採用する。

## A. Tiled texture

grass / soil / rock 等の小規模 repeatable texture。

## B. Procedural material

height / slope / noise から直接 base color を生成。

Metroplex の low-poly / large-scale 方針を考慮し、まずは

**procedural base color + optional small reusable texture**

を優先する。

---

# 10. Texture Repetition 対策

タイルテクスチャを使用する場合、遠景で繰り返し模様が見えてはいけない。

対策候補：

* texture rotation variation
* UV offset variation
* macro noise modulation
* multiple texture samples
* triplanar mapping

ただし shader cost と引き換えに blindly triplanar を全面使用しない。

GPU cost を計測した上で採用する。

---

# 11. Triplanar Mapping

急斜面で通常の top-down UV projection が引き延ばされる場合のみ、triplanar mapping を使用してよい。

特に rock material に有効。

推奨：

```text
grass:
mostly planar

rock:
triplanar allowed
```

Terrain 全体を高コスト triplanar shader にしない。

---

# 12. Mipmap / Anisotropic Filtering

現在のような遠距離モアレを Terrain material が発生させないこと。

必須確認：

* Mipmap generation
* correct mip selection
* sampler configuration
* anisotropic filtering
* LOD bias

遠距離で細かい地表模様が残り続けてはいけない。

---

# 13. Distance Based Material LOD

Terrain material に距離 LOD を導入する。

## Near

詳細：

* grass texture
* soil texture
* rock details
* small variation

## Medium

詳細：

* simplified texture
* slope distinction
* macro variation

## Far

詳細テクスチャをほぼ除去。

残す：

* base biome color
* slope / rock
* altitude variation
* water boundary
* macro terrain shape

## Extreme Far

原則として大分類だけ。

```text
land
rock
water
major elevation
```

細かい surface noise は完全に消してよい。

---

# 14. LOD Transition

LOD 切り替え時に、

* sudden color change
* texture popping
* material boundary jump

を発生させない。

距離による blend を使用する。

---

# 15. Terrain Preset 対応

既存の Terrain preset、

```text
Coastal
River Valley
Mountainous
```

について material parameter を個別に持てるようにする。

例：

## Coastal

* grass brighter
* shoreline wider
* rock moderate
* lowland moisture stronger

## River Valley

* lowland darker
* river proximity influence stronger
* fertile plain appearance

## Mountainous

* rock slope threshold lower
* stronger altitude desaturation
* grass coverage lower on steep slopes

ただし preset ごとに別 shader を作らない。

同じ material shader + parameter set とする。

---

# 16. Terrain Debug Views

診断のため以下の debug view を追加する。

最低限：

```text
Terrain Base Material
Terrain Height
Terrain Slope
Terrain Normal
Terrain Rock Factor
Terrain Water Proximity
Terrain Material LOD
```

可能なら：

```text
Terrain Macro Noise
Terrain Curvature
Terrain Texture Mip
```

も追加。

debug view は Release gameplay UI からは非表示でもよい。

---

# 17. Slope Debug

傾斜を色分けして表示できること。

例：

```text
green  = flat
yellow = moderate
red    = steep
```

これによって実際の geometry と material 判定が一致しているか確認する。

---

# 18. Material Classification Debug

最終 material contribution を可視化する。

例：

```text
grass = green
soil  = brown
rock  = gray
shore = yellow
```

blend area も確認できること。

---

# 19. Performance Requirements

Terrain material 改善によって、既存の巨大マップ描画能力を破壊してはいけない。

Release + VSync OFF で計測する。

比較対象：

```text
before terrain material
after terrain material
```

計測：

* CPU frame time
* GPU frame time
* terrain draw time
* terrain triangle count
* terrain draw call count
* VRAM
* texture memory

````

Terrain shader 改善による GPU frame time 増加は明確に報告する。

目標として、通常ビューで Terrain material 単体が主要ボトルネックにならないこと。

---

# 20. VRAM Requirements

Terrain 用に巨大な unique texture を生成しない。

Terrain material 用 texture memory は可能な限り固定サイズにする。

目安として、

```text
grass
soil
rock
shore
normal/details
````

等を再利用可能な texture set として保持する。

マップサイズ増加に比例して Terrain texture VRAM が増え続ける設計は禁止。

---

# 21. Determinism

procedural noise を利用する場合、同一 world seed では必ず同一結果になること。

禁止：

```text
frame time based randomness
non-deterministic random generation
```

Save / Load 後に Terrain の外見が変化してはいけない。

---

# 22. Terrain Modification Compatibility

将来的な、

* road cut
* fill
* flatten
* tunnel
* excavation

に対応できる構造を維持する。

material calculation は変更後 heightfield / terrain geometry を参照する。

道路実装のために Terrain material data を焼き直す必要がある場合でも、全世界を毎回 rebuild する設計にしない。

dirty region / dirty page 単位で更新できるようにする。

---

# 23. Visual Acceptance Criteria

以下を GUI で確認する。

## Test A: 平地

カメラを通常プレイ距離に置く。

平坦な場所が明確に草地として認識できること。

---

## Test B: 丘陵

緩やかな丘を見る。

陰影と材質変化によって起伏が即座に認識できること。

---

## Test C: 急斜面

Mountainous map の急斜面を見る。

rock material が自然に増加し、

「急斜面」であることが遠距離でも分かること。

---

## Test D: 谷

谷底と尾根の形状が、ワイヤーフレーム無しでも認識可能であること。

---

## Test E: 水辺

海岸・河川・湖岸で land / shoreline / water の境界が自然に認識できること。

---

## Test F: Zoom Out

大きくズームアウトする。

以下が発生しないこと。

* moiré
* shimmering
* pixel noise
* repeating texture pattern
* material flicker

---

## Test G: Camera Movement

Terrain 上を高速パンする。

resident 内で Terrain geometry / material の不要な rebuild を発生させない。

既存 Performance Foundation の要件を維持する。

---

# 24. Screenshot Acceptance

UI の評価は行わない。

Terrain だけを見て、スクリーンショット上で以下が判別可能であること。

```text
Where is flat land?
Where are the steep slopes?
Where is the valley?
Where is the water?
Which direction does the terrain rise?
Where would a city naturally develop?
```

これらが説明なしに概ね理解できれば合格。

---

# 25. やってはいけないこと

今回の改善で以下を行わない。

* 高解像度 4K/8K unique terrain textures
* マップサイズ比例の巨大 splat map
* Terrain 全面への高コスト displacement
* tessellation 前提設計
* polygon density の大幅増加
* grass blade の大量描画
* foliage system の本格実装
* weather system の追加
* season system の追加
* UI redesign
* building asset redesign
* road renderer の全面改修

Terrain material の責務を越えない。

---

# 26. 優先順位

実装順：

1. Terrain slope / normal 診断
2. Slope-based material
3. Altitude variation
4. Macro color variation
5. Water proximity material
6. Texture filtering / Mipmap 診断
7. Distance based material LOD
8. Terrain preset parameters
9. Debug views
10. Performance / VRAM benchmark
11. GUI visual validation

---

# 27. 完了条件

以下をすべて満たしたら Terrain Material フェーズ完了とする。

* 平地と斜面を材質だけでも区別できる
* 急斜面に rock 表現が現れる
* 高度による自然な色変化がある
* 水辺に shoreline variation がある
* 巨大な単色緑面に見えない
* 遠距離でモアレが発生しない
* Zoom Out 時に detail texture が適切に消える
* Terrain preset ごとの個性が存在する
* 同一 seed で描画結果が決定的
* Camera pan だけで terrain rebuild しない
* VRAM 消費が map size に比例して暴増しない
* Release benchmark で性能退行を記録・評価済み
* Debug views が存在する
* GUI screenshot による確認を実施する

---

# 28. 最終報告

完了時には以下を報告すること。

```text
Terrain Material Implementation Report

Implemented:
- slope material
- altitude variation
- shoreline material
- macro variation
- material LOD
- debug views
...

Performance:
Before:
CPU:
GPU:
VRAM:

After:
CPU:
GPU:
VRAM:

Visual Validation:
Coastal:
River Valley:
Mountainous:

Known Limitations:

Files Changed:

Tests:

Commit:
```

可能であれば以下の GUI 証跡も保存する。

```text
terrain-coastal.png
terrain-river-valley.png
terrain-mountainous.png
terrain-slope-debug.png
terrain-far-lod.png
```

---

## 基本方針

Terrain Material の成功条件は「リアルになった」ではない。

**低ポリ・低コストのまま、地形の意味が一目で分かるようになったか。**

Metroplex の Terrain は背景ではなく都市計画の盤面である。

したがって、

> 美術的ディテールより地形の可読性を優先する。

> 近景の精細さより、近距離から都市圏スケールまで破綻しないことを優先する。

> Terrain を見たプレイヤーが自然に「ここへ道路を通したい」「ここへ街を作りたい」と考えられることを最終基準とする。

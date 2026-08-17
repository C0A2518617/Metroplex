# Metroplex Corridor Builder 仕様たたき台

## 目的

Metroplex の道路・線路・路面軌道などの「線形交通インフラ」を、固定プリセットだけでなくプレイヤー自身が断面から設計できるようにする。

v1.0 では主に道路向けの **Road Builder** として提供してよいが、内部設計は将来的な鉄道・路面電車・BRT・専用軌道追加を前提とした **Corridor Builder** とする。

この機能は単なる外観エディターではなく、作成した断面がそのまま以下へ接続されることを必須とする。

* 道路・軌道ネットワーク
* 経路探索
* 容量
* 制限速度
* 通行可能交通モード
* 建設費
* 維持費
* ゾーニング
* 交差点
* 橋梁・高架・トンネル
* 公共交通
* 将来の信号・車線運用・鉄道運行

---

## 1. 基本思想

道路を「2車線道路」「4車線道路」といった固定クラスとして大量に持たない。

1本の Corridor を、

**Geometry + Cross Section + Network Rules + Simulation Rules + Visual Style**

として定義する。

概念例：

```text
CorridorDefinition
 ├─ GeometryRules
 ├─ CrossSection
 │   ├─ Element
 │   ├─ Element
 │   ├─ Element
 │   └─ ...
 ├─ NodeRules
 ├─ SimulationRules
 ├─ ConstructionRules
 └─ VisualStyle
```

v1.0 の UI 名称は `Road Builder` でもよい。

ただしコード・保存形式・Asset定義では道路専用名称へ強く依存させない。

---

## 2. Cross Section

Corridor の中心概念。

道路幅方向を複数の Element / Band の並びとして表現する。

例：

```text
[Sidewalk]
[VehicleLane ←]
[VehicleLane →]
[Median]
[VehicleLane ←]
[VehicleLane →]
[Sidewalk]
```

将来：

```text
[Sidewalk]
[VehicleLane]
[TramTrack]
[TramTrack]
[VehicleLane]
[Sidewalk]
```

鉄道：

```text
[RailTrack]
[RailTrack]
[Separator]
[RailTrack]
[RailTrack]
```

駅付近：

```text
[RailTrack]
[RailTrack]
[Platform]
[RailTrack]
[RailTrack]
```

Cross Section の順序は決定的に保存する。

---

## 3. Element 基底モデル

道路専用の `RoadLane` を最上位型にしない。

例えば以下のような汎用概念を使う。

```text
CorridorElement
```

最低限保持する属性：

```text
id
type
width
offset
direction
allowedModes
surface
elevationMode
visualStyle
simulationProperties
```

追加属性は type ごとに持てるようにする。

---

## 4. v1.0 で必要な Element

### Vehicle Lane

設定：

* 幅
* 方向

  * Forward
  * Backward
  * Bidirectional
* 制限速度
* 通行可能車種
* 一般車
* バス
* タクシー
* 貨物
* 緊急車両
* 将来的な時間帯制限
* 車線容量係数
* 左右折可否の基本ルール

### Sidewalk

設定：

* 幅
* 歩行者通行
* 植樹可否
* 街灯
* 道路沿い建物アクセス
* ゾーニング接続

### Median / Separator

設定：

* 幅
* 物理分離
* 植樹
* ガードレール
* 装飾
* 横断可能/不可能

### Shoulder

設定：

* 幅
* 車両通行可否
* 緊急利用
* 高速道路向け

### Parking Lane

可能なら v1.0、難しければ後回し。

* 路上駐車
* 左右
* 平行駐車
* 将来的な斜め駐車

### Decoration

シミュレーション上の主要交通帯とは独立させる。

* 街路樹
* 街灯
* 防護柵
* 標識
* ボラード
* その他道路家具

---

## 5. 将来追加する Element

初期実装しなくても保存形式と型システムでは追加可能にする。

### Bike Lane

* 通常
* 保護型
* 双方向
* 幅
* 車道との分離

### Bus Lane

Vehicle Lane の subtype または lane rule として実装可能。

* バス専用
* バス＋タクシー
* 時間帯制限

### Tram Track

* 専用軌道
* 併用軌道
* 軌間
* 架線
* 車両通行との共有
* 最高速度

### Rail Track

* 軌間
* 電化方式
* 最高速度
* 方向
* 信号系統
* 使用可能車両
* 将来的な線路等級

### Platform

* 幅
* 有効長
* 対応軌道
* ホーム方向
* 駅アクセス

### Utility Corridor

将来必要であれば：

* 電線
* 上下水
* 地下インフラ

ただし v1.0 のスコープ外。

---

## 6. Road Builder UI

Road Builder では断面を横から見る。

例：

```text
← 左側

[歩道][車線←][車線→][中央帯][車線←][車線→][歩道]

右側 →
```

プレイヤーは Element を追加・削除・並べ替えできる。

基本操作：

* 左右へ Element 追加
* Element 選択
* 幅変更
* 方向変更
* 制限速度変更
* 通行モード変更
* 複製
* 削除
* ドラッグによる並び替え
* 左右反転
* 道路全体反転
* 名前変更

---

## 7. プリセット

完全な空状態からしか作れない設計にはしない。

初期プリセット例：

* 2車線道路
* 4車線道路
* 6車線道路
* 2車線一方通行
* 4車線一方通行
* 住宅街道路
* 幹線道路
* 高速道路
* 高速道路ランプ
* 歩行者道路

プレイヤーは、

```text
4車線道路
↓
複製
↓
中央分離帯追加
↓
歩道拡幅
↓
保存
```

という流れで簡単に自作道路を作れる。

---

## 8. 保存

ユーザー作成 Corridor は Asset として保存する。

例：

```text
UserCorridorAsset
```

保存内容：

* UUID
* 名前
* version
* CrossSection
* 各 Element 設定
* NodeRules
* ConstructionRules
* SimulationRules
* VisualStyle
* thumbnail
* compatibility/version metadata

セーブデータ内では名前ではなく UUID を参照する。

道路定義を後から編集しても、既設道路が破損しない設計が必要。

候補：

### A. Asset revision 固定

既設 Corridor は配置時の revision を使用。

### B. 自動更新

Asset 修正時に既存道路も更新。

基本は A のほうが安全。

ユーザーが明示的に、

`都市内のこの道路タイプを新Revisionへ更新`

できるようにする。

---

## 9. シミュレーションへの接続

Road Builder は見た目だけを作る機能にしてはならない。

Vehicle Lane から自動生成：

* lane graph
* 方向
* 容量
* 最大速度
* allowed vehicle modes
* network assignment capacity
* lane count
* 道路分類
* 運用コスト

現在の Metroplex には roads / mobility / network_assignment 系の基盤があるため、生成道路をこれらへ接続する設計とする。

---

## 10. 道路幅

総 Corridor 幅は Element 幅の合計から計算する。

```text
totalWidth = Σ element.width
```

道路幅は以下へ影響する。

* 地形占有
* 建設可能空間
* ゾーニング開始位置
* 交差点サイズ
* 橋梁幅
* トンネル幅
* 建設費
* 維持費
* Mesh生成

任意幅を許可する場合でも合理的な min/max を設定する。

---

## 11. ゾーニングとの接続

Sidewalk または road edge から建物アクセス面を決定する。

道路のどの辺でもゾーン接続可能とはしない。

各 edge に、

```text
supportsBuildingAccess
supportsZoning
```

のような属性を持てるようにする。

例：

高速道路：

```text
supportsZoning = false
```

住宅街道路：

```text
supportsZoning = true
```

---

## 12. 曲線道路

Cross Section は道路曲線に沿って Sweep して Mesh 化する。

重要：

* 内側Elementが潰れない
* 外側Elementが過剰に伸びない
* 急曲線には最低半径制約
* 幅広道路では最低曲率半径を自動増加

Road Builder 側で最小曲線半径を設定または算出する。

---

## 13. 勾配

Corridor ごとに最大勾配を持つ。

例：

```text
local street      12%
arterial            8%
highway             6%
rail future         3%
high-speed rail     2%
```

数値は最終調整対象。

Builder は初期値を自動設定し、必要なら変更可能にする。

鉄道追加を考慮して、勾配ルールは `Road` 固有にしない。

---

## 14. Elevation Mode

同一 Corridor Definition を、

* 地上
* 盛土
* 高架
* 橋梁
* トンネル

へ展開可能にする。

Cross Section と構造物表現は分離する。

つまり、

```text
CrossSection = 4 lane arterial
Structure = Ground
```

と

```text
CrossSection = 4 lane arterial
Structure = Elevated
```

を別道路Assetとして完全複製する必要をなくす。

---

## 15. Mesh生成

Cross Section から道路Meshを自動生成する。

必要：

* 路面
* lane marking
* curb
* sidewalk
* median
* shoulder
* decoration anchors

マテリアルを道路Assetごとに完全Bakeするのではなく、Elementごとの共通Material / Decal / marking system を使う。

大量の道路プリセットが作られても draw call と VRAM が爆発しない設計にする。

---

## 16. Lane Marking

Vehicle Lane の境界関係から自動生成できるようにする。

例：

同方向：

```text
白破線
```

逆方向：

```text
中央線
```

道路端：

```text
外側線
```

高速道路：

```text
専用marking profile
```

手動overrideも将来可能にする。

v1.0 では自動生成優先。

---

## 17. Node / Intersection

最大の技術課題として扱う。

道路を Cross Section で生成できても、交差点が破綻すると製品として成立しない。

Node generator は接続された Corridor の情報から、

* 道路幅
* lane position
* lane direction
* turning movement
* sidewalk
* median
* marking

を取得する。

そして自動で、

* T字路
* 十字路
* Y字路
* 斜め交差
* 異幅員接続

を生成する。

---

## 18. Lane Connection

Node 内で、

```text
incoming lane
→
allowed outgoing lanes
```

を生成する。

初期はヒューリスティックでよい。

例：

* 左車線 → 左折・直進
* 中央 → 直進
* 右車線 → 右折・直進

ただし後から手動 lane connector を追加できる構造にする。

---

## 19. 異なる道路幅の接続

必須。

例：

```text
6車線
↓
4車線
↓
2車線
```

道路定義が異なっても接続可能にする。

Transition を自動生成する。

車線が減る場合、

* 左へmerge
* 右へmerge
* 均等merge

などを NodeRules から判断する。

---

## 20. Build Tool

保存した Corridor は通常の道路建設ツールへ出現する。

カテゴリ：

```text
Roads
 ├─ Default
 ├─ My Roads
 ├─ Highways
 └─ Favorites
```

将来：

```text
Corridors
 ├─ Roads
 ├─ Tram
 ├─ Rail
 └─ My Corridors
```

---

## 21. 建設中プレビュー

配置確定前に必ず表示：

* 実際の道路幅
* lane marking
* 接続予定Node
* 建設費
* 勾配
* 長さ
* 無効箇所
* ゾーン影響

道路メーカーで作った特殊幅員でも通常道路と同等の建設UXを維持する。

---

## 22. Cost Model

建設費を単純な道路カテゴリ固定値にしない。

Elementごとのコストをベースに算出できるようにする。

概念：

```text
base geometry cost
+ vehicle lane cost
+ sidewalk cost
+ median cost
+ decoration
+ structure multiplier
```

例：

```text
高架 multiplier > ground
bridge > elevated
tunnel >> ground
```

維持費も同様。

---

## 23. 性能

プレイヤーが数百種類の道路Assetを作っても、道路定義数そのものによって大幅な性能低下を起こさないこと。

シミュレーションでは道路Asset名や詳細UI情報を毎tick参照しない。

配置時に必要な runtime representation へ変換する。

例：

```text
CorridorAsset
↓ compile
RuntimeCorridorType
↓ placement
Network edges / lane graph / rendering instance
```

Asset definition と runtime data を分離する。

---

## 24. Determinism

同一：

* Corridor definition
* geometry
* seed
* network state

から生成した lane graph / intersection / mesh topology は決定的であること。

Save/Load 後に道路接続結果が変化しないようにする。

---

## 25. Mod / Workshop 対応

将来的にユーザー作成 Corridor を共有可能にする。

ただしv1.0でWorkshop UIまで作る必要はない。

Asset format は共有可能であること。

必要：

* stable UUID
* format version
* validation
* missing asset handling
* safe fallback

---

## 26. Missing Asset

他人の都市を読み込んだ際に Corridor Asset が存在しない場合でもセーブを破損扱いにしない。

最低限、

* Embedded runtime definition
* fallback rendering

のどちらかを用意する。

望ましい：

セーブ内に使用中 Corridor の最小 runtime definition を保存する。

---

# 将来の Rail Builder

鉄道アップデート時には別システムをゼロから作らず、Corridor Builder に Track Element を追加する。

例：

```text
[Rail][Rail]
```

複々線：

```text
[Rail][Rail][Separator][Rail][Rail]
```

駅：

```text
[Rail][Rail][Platform][Rail][Rail]
```

都市内複合回廊：

```text
[Sidewalk]
[VehicleLane]
[VehicleLane]
[TramTrack]
[TramTrack]
[VehicleLane]
[VehicleLane]
[Sidewalk]
```

---

## Rail Track 属性候補

```text
gauge
direction
electrification
maxSpeed
allowedTrainClasses
signalSystem
trackClass
platformCompatibility
```

将来的には線路単位で路線・種別・運行系統を割り当てられるようにする。

例：

```text
Track 1 = Local Down
Track 2 = Local Up
Track 3 = Express Down
Track 4 = Express Up
```

これにより、

* 複線
* 複々線
* 緩急分離
* 方向別複々線
* 路線別複々線

を表現可能にする。

---

# v1.0 Scope

必須：

* 汎用 Corridor data model
* Vehicle Lane
* Sidewalk
* Median / Separator
* Shoulder
* 道路断面Editor
* Preset複製
* User Road保存
* Mesh自動生成
* Lane marking
* Road network接続
* 基本交差点
* 異幅員接続
* コスト
* 維持費
* ゾーニング接続
* 地上/高架/橋/トンネルへの対応可能な構造
* Save/Load
* Determinism
* Runtime compilation

可能なら：

* Parking
* Decoration
* お気に入り
* thumbnail
* lane-specific restriction

v1.0では不要：

* Rail Track UI
* Tram
* Platform
* Railway signalling editor
* 時間帯車線規制
* 車線ごとの信号現示
* 高度なIntersection Editor
* Workshop公開UI

ただし、これらを後から追加するために基礎データ構造を壊す必要がない設計にする。

---

# 実装前に評価してほしい論点

この仕様をそのまま実装開始せず、現在の Metroplex コードベースを調査し、以下について評価・すり合わせを行うこと。

1. 現在の道路データ構造と Corridor Builder の相性
2. Road/Lane/Network のどこを抽象化すべきか
3. 現在の network_assignment へ lane-level 情報を入れる適切な方法
4. CrossSection からのMesh生成方式
5. 交差点自動生成方式
6. 道路幅変更とゾーニングの整合性
7. Bridge / Tunnel / Elevated を同一Corridorから派生させられるか
8. Save形式への影響
9. Determinismへの影響
10. 10M人口目標に対するruntime cost
11. 現在の道路実装で捨てるべきもの、再利用できるもの
12. Rail/Tram追加時に設計変更が必要になりそうな箇所
13. v1.0として過剰な箇所
14. 逆に今入れないと後で大規模破壊になる箇所

---

# 評価結果として要求する出力

実装前に次を報告すること。

```text
A. 現行道路アーキテクチャ要約

B. この仕様との一致点

C. 衝突点・問題点

D. 推奨データモデル

E. 推奨runtime model

F. 交差点生成方式

G. Mesh生成方式

H. Rail/Tram拡張性評価

I. Performanceリスク

J. Save/Load・Determinismリスク

K. v1.0に残す項目

L. v1.0から削る項目

M. 今実装しないが構造だけ確保する項目

N. 推奨実装順序

O. 変更予定ファイル一覧

P. 重大な設計判断で人間側の確認が必要な点
```

この評価が終わるまでは、大規模な実装・全面置換を開始しないこと。

特に、既存道路コードを不用意に破壊せず、

**「現在の道路基盤を活かしながら Corridor Builder へ進化できるか」**

を最優先で検討すること。

最終目標は単なる道路Asset Editorではなく、

**道路・路面電車・鉄道を同じ思想で設計可能な交通回廊システム**

とする。

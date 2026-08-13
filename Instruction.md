# Metroplex — Extreme Zoom-Out / Metropolitan View

## Goal

Metroplex のカメラを、建物・道路を観察する近距離ビューから、都市圏全体を観察できる超広域ビューまでシームレスにズーム可能にする。

最大ズームアウトは単なる「遠くから3D都市を見るモード」にしてはならない。

ズーム距離に応じて描画対象・LOD・統計表現を切り替え、

**Building → Block → District → City → Metropolitan Region**

というスケール変化を、一つの連続したカメラ操作として成立させること。

---

## 1. Zoom Range

目標となる画面横幅の目安：

| View         | Approx. visible width |
| ------------ | --------------------: |
| Close        |            0.2–0.5 km |
| Block        |                1–3 km |
| District     |               5–15 km |
| City         |              20–50 km |
| Metropolitan |             50–100 km |
| Maximum      |    **128 km minimum** |

### Required

* 最大ズームアウトで **最低128 km程度の横幅**を表示可能にする。
* 将来的に256 km級へ拡張できる設計にする。
* 近距離から最大ズームまで原則シームレスに操作できること。
* 現在の pan / zoom sensitivity 設定を尊重すること。
* ホイール入力に対するズーム速度は、ワールドスケールに応じて適応的に変化させる。
* 128 kmビューから近距離まで戻るために大量のホイール操作を要求しないこと。
* 急激なLOD切替やカメラ位置のジャンプを発生させないこと。

---

## 2. Rendering Strategy

128 kmビューで通常の近距離3D描画をそのまま維持してはならない。

距離に応じて描画コストを積極的に削減する。

### Near View

通常の3D都市描画。

表示対象：

* terrain
* water
* roads
* rails
* buildings
* vehicles
* props
* detailed infrastructure

### Medium View

小さいオブジェクトを段階的に省略する。

* props削減
* vehicles削減または非表示
* building LOD簡略化
* road / rail geometry簡略化
* shadow distance削減
* detail texture削減

### Metropolitan View

都市圏ビューでは個々の建物を描画する必要はない。

優先して表示するもの：

* terrain
* coastline
* rivers / lakes
* urbanized area
* major roads
* highways
* railways
* stations
* municipality boundaries
* major infrastructure

建物群は必要に応じて、

* simplified mass
* aggregated mesh
* density surface
* procedural urban footprint

などの集約表現へ切り替える。

**数百万棟の建物を128 kmビューで個別描画しないこと。**

---

## 3. Statistical Map Transition

遠距離ビューは単なるLODではなく、Metroplexの統計シミュレーションを観察するためのビューとして利用する。

既存および将来のheatmapと統合可能にする。

例：

* population density
* employment
* land value
* congestion
* transit usage
* income
* tax revenue
* crime
* healthcare
* education
* fire coverage
* pollution
* zoning / land use

ズームアウトすると、建物単位の情報からチャンク・地区・自治体単位の集約情報へ自然に切り替えられる設計にする。

シミュレーション精度やheightfield residencyをGraphics設定によって変更してはならない。

Graphics設定は原則として**描画LODとカリングのみ**に影響させる。

---

## 4. Camera Precision

100 km以上の表示範囲でも座標精度問題を起こさないこと。

確認対象：

* camera transform precision
* world transform precision
* depth precision
* projection matrix
* near/far plane
* terrain precision
* road/rail jitter
* building jitter
* z-fighting

必要なら camera-relative rendering / floating origin 等を採用する。

ただしシミュレーション座標そのものをカメラ移動に応じて変更してはならない。

---

## 5. Residency / Streaming

既存のPerformance Foundationを維持する。

重要：

**カメラをパン・ズームしただけでterrain / road geometryを毎フレーム再構築してはならない。**

residentなデータについては既存GPUリソースを再利用する。

遠距離ビューでは全世界の詳細ジオメトリをresidentにする必要はない。

必要に応じて、

* coarse terrain representation
* aggregated road network
* aggregated rail network
* urban footprint
* chunk-level statistical textures

を利用する。

詳細表示用データと広域表示用データを分離できる構造にする。

---

## 6. Performance Targets

性能計測は必ず：

**Release build + VSync OFF**

で行う。

Debug build / DX12 debug layer のFPSを性能基準にしてはならない。

### Target hardware class

最低性能評価では、統合GPUまたは低価格GPUでも広域ビューが実用になることを目標とする。

### Required performance

通常プレイ：

* **60 FPS target**
* **30 FPS minimum acceptable**

最大128 km Metropolitan View：

* **60 FPS target**
* **45 FPS preferred minimum**
* **30 FPS hard floor**

広域ビューは近距離ビューより大量の個別オブジェクトを描画しないため、原則として「ズームアウトすると極端にFPSが低下する」設計にしないこと。

むしろ適切なaggregation / LOD / cullingによって、最大ズームアウトでも安定したフレーム時間を目指す。

---

## 7. Frame-Time Diagnostics

既存HUDを使用して確認する。

表示：

* FPS
* CPU
* GPU
* SIM
* DRAW
* TRI
* upload
* visible/resident pages

128 kmビューで異常に増加する項目を確認する。

特に：

* draw calls
* triangle count
* upload traffic
* terrain rebuild
* road rebuild
* CPU culling cost

を監視する。

---

## 8. Regression Tests

以下を自動テストまたは診断テストとして追加する。

### Camera

* 最小ズームから最大ズームまで到達可能
* 最大表示幅が128 km以上
* zoom sensitivity設定が反映される
* pan sensitivity設定が反映される
* extreme zoomでNaN/Infが発生しない

### Residency

resident領域内で：

* panのみ → terrain rebuild = 0
* panのみ → road rebuild = 0
* zoomのみ → 不要なterrain rebuild = 0
* zoomのみ → 不要なroad rebuild = 0

### Rendering

最大ズームアウトで：

* building detailが適切にLOD/cullされる
* vehicle detailが適切にLOD/cullされる
* major roadsが視認可能
* railwayが視認可能
* water/terrainが正常
* depth artifactが発生しない

### Performance

Release + VSync OFFで広域ビュー用benchmarkを追加する。

最低限記録：

* average FPS
* 1% low FPS
* CPU frame time
* GPU frame time
* draw calls
* triangle count
* upload bytes/frame

---

## 9. Visual Requirement

最大ズームアウト時でも都市の構造が読めること。

128 kmビューで「灰色の点の集合」になってはならない。

プレイヤーが少なくとも、

* 都心
* 郊外
* 衛星都市
* 工業地帯
* 高速道路
* 鉄道幹線
* 河川
* 海岸線
* 未開発地域

を視覚的に判別できること。

道路・鉄道については実際の物理幅だけで描画すると遠距離で消失するため、必要なら遠距離専用の視認性補正を行う。

これはシミュレーション上の幅を変更するものではなく、表示上の補正として扱う。

---

## 10. UX Requirement

最終的に以下の操作を成立させる。

1. プレイヤーが交差点レベルで交通を見る。
2. ホイールアウトする。
3. 地区全体が見える。
4. さらにアウトする。
5. 都市全体の道路・鉄道・土地利用が見える。
6. さらにアウトする。
7. 複数都市・自治体を含む都市圏全体が見える。
8. heatmapを有効化すると都市圏規模の統計分布を確認できる。
9. 問題のある地域をクリックまたはズームインして再び詳細3Dビューへ戻れる。

この一連の操作でロード画面や別マップ画面を挟まないこと。

---

## Definition of Done

このフェーズは以下を満たした時点で完了とする。

* 128 km以上の最大表示幅
* シームレスな近距離 ↔ 都市圏ズーム
* 遠距離LOD / aggregation
* 広域terrain / water表示
* major road / rail視認性
* カメラ精度問題なし
* resident内pan/zoomによる不要なterrain/road rebuildなし
* Release + VSync OFFで性能測定
* Metropolitan View 30 FPS hard floor
* 60 FPS target
* 回帰テスト追加
* `metroplex_tests` 成功
* Debug / Release build成功

既存のPerformance Foundation、Camera、Settings、VRAM residency設計を破壊せず、その上に実装すること。

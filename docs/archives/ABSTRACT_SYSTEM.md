# Metroplex — Abstract System

AI / 開発者向けの全体地図。詳細は各 `docs/*.md` と型定義が権威。ここは用語・所有権・因果・境界だけを固定する。

---

## 0. 一言

Metroplex は **広域都市シミュレーション**。個人エージェントも車両も企業エンティティも持たない。世界はチャンク集計で動き、プレイヤーは道路・区画・上下水・電力・公共・鉄道を置き、市場と財政の遅延フィードバックを読む。描画はシミュレーションの投影であり、描画が容量や人口を持たない。

対象: Windows / C++20 / DX12。将来バックエンド差し替え可能な RHI。ECS・スクリプト言語・ネットワーキングは無い。

---

## 1. 設計原則（最重要）

1. **集計 (aggregate)**  
   人口・雇用・貨物・通勤はチャンク統計。1人1オブジェクトにしない。Hot 時だけ `PopulationRecord` バッチを実体化できる。
2. **権威 (authority) と導出 (derived) を分ける**  
   保存されるのは権威状態。CSR、水理、建物インスタンス、GPU バッファ、ヒートマップはロード後に再構築する。
3. **1 tick 遅延フィードバック**  
   サブシステムは「前区間の結果」を読む。同一 tick 内で経済↔インフラ↔移住を反復させない。
4. **カデンストランスファー分離**  
   ローカル更新頻度 (Hot/Warm/Cold) と、チャンク間の保存量移動は別問題。Cold だから移住・交易を捨ててはいけない。
5. **coverage ≠ capacity ≠ stock**  
   到達可能性、供給能力、蓄積ストックは別変数。学校が届いても教育ストックはすぐ上がらない。
6. **zoning ≠ development**  
   許可は建物を作らない。需要・地価・インフラ・資金が揃って初めて建設が始まる。
7. **決定性**  
   同一 seed / 同一コマンド列は同一 `state_hash`。乱数はセッション RNG。フレーム時間・FPS・UI hover はシミュレーションに入らない。
8. **継続契約**  
   `1000 tick → save/load → 1000 tick` は途切れない `2000 tick` と一致する。平滑化・建設キュー・スケジューラ位相を保存する理由。
9. **有限・有界**  
   価格・修飾子・圧力は clamp。イベント1件で発散させない。
10. **3つの LOD は独立**  
    Simulation LOD / Rendering LOD / Streaming residency。Hot チャンクが見えるとは限らない。非resident でも集計シミュレーションは続く。

---

## 2. 空間・単位・スケール

| 概念 | 内容 |
|---|---|
| 世界単位 | 1 unit = 1 m。近景数十 m 〜 都市圏 128 km まで同一座標 |
| `ChunkCoord` | シミュレーション空間分割。人口・経済・土地利用の単位。既定チャンク辺 ≈ 128 m |
| `TerrainPageCoord` | 高さ場のページ。チャンク座標とは別空間 |
| 道路ページ / 建物ページ | 描画用。シミュレーション ID を参照するだけ |
| 道路プロファイル | Local Street / Collector / Arterial / HighCapacity(Highway)。車線幅 3 m、床高 3.2 m |
| カメラ | 通常画面は連続Perspective orbit、右ドラッグで地面平行移動、Map/debug用にOrthographicを分離。Close / Block / District / City / Metropolitan。頂点は camera-relative XZ |

Terrain preset: `Flat`, `Rolling`, `Ridge` (mountainous), `Coastal`, `RiverValley`。

---

## 3. 権威マップ

| 量 | 権威 | 導出・投影 |
|---|---|---|
| 人口・世帯・年齢帯 | `ChunkWorld` | Hot 詳細レコード、ヒートマップ |
| 3部門経済・交易 | `AggregateEconomy` | 家計/企業診断 |
| 道路幾何・安定 ID | `RoadNetworkSource` | CSR (`RoadNetwork::compile`)、道路メッシュ |
| 旅客/貨物 OD | `AggregateMobilityDemand` / goods | リンクフロー、V/C 色 |
| 住宅戸数・賃料 | `ResidentialHousingSystem` | 住宅インスタンス |
| 土地利用シェア | `GeneralizedLandUseSystem` | 建物投影 |
| 区画指定 | `ZoningSystem` の rectangle | チャンク policy |
| 地価 | `LandValueSystem` | overlay |
| 建物ストック判断 | `BuildingDevelopmentSystem` | — |
| パーセル/棟 | `ParcelBuildingSystem` | `BuildingInstance` GPU |
| 公共施設 | `CivicFacility` | heatmap / preview |
| 水・下水・電力グラフ | 各 Network | サービス配列は次 tick 用に保存可 |
| 水文・水域 | 高さ場から派生 | 水面メッシュ。保存しない |
| 鉄道インフラ/運行 | `RailNetwork` | 視覚列車 transform |
| 財政 | `MunicipalFinanceSystem` | HUD |
| セッション進行 | `GameSession` | UI |
| UI / 通知表示 | 非権威 | セーブしない |
| Audio event / music / voice | 非権威 presentation | ユーザー音量設定以外はセーブしない |

Renderer・GPU・hydrology cache・診断時間は権威ではない。

---

## 4. 統合 tick 順

意図的な一方向パイプライン。括弧は「前区間の結果を読む」。

```text
1.  (前tickの) 交通アクセシビリティ / 貨物フィードバック → 経済へ公開
2.  外部条件 + AggregateEconomy
3.  Housing market
4.  旅客需要 + 道路 assignment + congestion (BPR/MSA)
5.  Goods flow / Freight OD / gateway / logistics
6.  Migration + housing reconciliation（人口保存）
7.  Water / Sewage / Power（設定カデンズ）
8.  インフラ service ratio → 次経済 tick 用に公開
9.  Land value → Generalized land use
10. Civic services
11. Human Capital / Health stock（遅延）
12. Building Development（着工・完成・衰退・再開発）
13. ParcelBuilding（パーセル形成・棟ライフサイクル）
14. Municipal finance / Regional aggregates
15. GameSession（暦・マイルストーン・イベント・失敗）
```

視覚投影・overlay・通知は tick 後の読み取り。

Audio も tick 後の一方向 presentation。`Simulation / UI / Player Action → AudioEventQueue → AudioSystem / AudioDirector → IAudioBackend` と流れ、再生成否は command 結果・simulation RNG・`state_hash` に戻らない。通知音は issue の新規発生または重大度上昇時だけ、マイルストーン音は一度だけ発火する。詳細は `docs/AUDIO.md`。

カデンズ既定: Hot 毎 tick、Warm 4、Cold 16。住宅・土地利用・civic・utility は独自 period（utility/civic はしばしば 8）。会計は `accounting_period_ticks`。

---

## 5. セッション層 (`GameSession`)

ゲームルールの箱。世界の真実は下位システム。

- **Mode**: `Standard` / `Sandbox` / `Demo`
- **Difficulty**: Easy / Normal / Hard → `DifficultyConfig`（初期現金、建設/維持倍率、税率耐性、需要感度、借入、金利、イベント強度、回復、マイルストーン倍率、失敗猶予）
- **Calendar**: 20 tick/s の決定的 tick。`ticks_per_month`（既定 2,400 = 1xで実時間120秒）× 12月。開始年1950
- **Sandbox**: 全 unlock、イベント無し、失敗無し
- **Demo**: 同一シミュレーション + 経過 tick 上限。`Active → Ending → Ended`。セーブ形式は Full と共通
- **開始**: Standard は生活道路・住居/商業区・基本上下水電力。外部接続あり

### マイルストーン（後退しない）

`Settlement → Town → City → Regional Center → Metropolis`  
人口・床面積・歳入・サービス被覆・鉄道 Ridership・貨物アクセス等。完了で次の `UnlockId` グループ。

Unlock 例: LocalStreet, Residential, Commercial, BasicElectricity/Water/Sewage, Collector, Arterial, Industrial, CivicServices, Rail, Highway, RapidRail, AdvancedUtilities, AdvancedCivic, RegionalTools。

### 目標 `ObjectiveType`

`ReachPopulation`, `MaintainBudget`, `ReachEmployment`, `ProvideServiceCoverage`, `ReachTransitRidership`, `ReduceCongestion`。進捗 0..1、一度完了したら維持。

### 失敗ラダー

`Healthy → Warning → FiscalDistress → Critical → FailureCandidate → Failed`  
倒産・返済不能・人口ゼロは猶予カウンタ。回復指標で減少。Critical は自動ポーズ可。

### イベント (`EventState`)

データ。スクリプト無し。最大8同時。四半月（既定600 tick）ごとに条件判定し、同種イベントは解決後6か月のクールダウン。Sandboxでは発生しない。
型: 不況、工業ブーム、商業需要シフト、インフラ事故、鉄道/道路途絶、移住急増、人口減、投資ブーム、交易機会、域外流入。  
`EventModifier` は需要・輸出容量・失業・建設/維持コスト。`effective_modifiers()` が difficulty と合成。建物やパイプを直接壊さない。

### チュートリアル

タイトル画面のTutorial Libraryから、基本操作3段、都市基盤7段、はじめての都市12段を選ぶ。通常のNew Cityでは開始しない。完全版は Camera, Road, Zoning, Electricity, Water, Sewage, First Residents, Inspection, DataViews, Finance, Civic, Rail。Demoでは完全版を有効化でき、Sandbox fixtureでは無効。`GameSession::record_action()` は成功して状態を変更した通常コマンド/APIの意味イベントだけを観測し、失敗・preview・cancel・空クリック・重複では進まない。Camera は pan+zoom、Rail は track+2 stations+depot+有効 service の substep。Tutorial は world/cash/unlock を直接変更しない。

`TutorialState`（current/substep/flags/active/completed/skipped）と選択コースは session save format 6 で保存し、load 後に途中から再開する。format 6 は中盤プログラムの継続月数と完了時刻も保存する。`TutorialSnapshot` は instruction/hint/progress/step count/highlight/skip を UI へ渡す read-only model。hint の実時間、camera、hover、tutorial進捗は simulation `state_hash` 非依存。Advisor/News/Notification とは別レイヤで共存する。詳細は [TUTORIAL.md](TUTORIAL.md)。

---

## 6. シミュレーション各層

### 6.1 人口 `ChunkWorld`

- 集計: population, child / working-age / senior, households, employment, income buckets
- Hot 詳細: age band, employment, income band, chunk ownership
- Cold→Hot は seed + 座標から決定的に実体化。Hot 離脱で集計に戻し詳細を破棄
- **内部移住は人口保存**。外部移住は任意・既定オフ

### 6.2 移住 `MigrationFeedback`

魅力 = 経済・住宅空き/負担・雇用アクセス・通勤負荷・civic 成果・地価。  
候補は近傍 + 少数グローバル（O(N²) 禁止）。流出は率上限、流入は住宅受入容量。  
desired / realized / blocked を分ける。許可区でも需要が無ければ空のまま。

### 6.3 経済 `AggregateEconomy`

3 部門: Food/basic, Manufacturing, Services。  
チャンク労働配分 → 生産 → 所得 → 需要 → 在庫/価格平滑 → 地域交易（輸出入は全チャンク清算）。  

派生診断（経済を逆書きしない）:

- 家計コホート: low / middle / high
- 7 産業: Office, Logistics, Finance, Technology, Tourism, Resource Extraction, Heavy Industry

生産性:

```text
effective = base * infrastructure_modifier * human_capital[sector] * health
```

インフラ条件は Power 50% + Water 30% + Sewage 20%、かつ min の臨界。Food/Mfg/Services で感度が違う。雇用・人口はインフラ不足で直接減らさない。

`ExternalEconomyState`: 域外需要、労働/財供給、資本、交易容量、賃金参照、金利。

### 6.4 区画 `ZoningSystem`

指定 rectangle: Unrestricted / Residential / Commercial / Industrial / Mixed / Civic / NoDevelopment。  
チャンクに `ZoningChunkPolicy`（allowed fraction, preferred shares）を焼く。許可 ≠ 現況土地利用。

### 6.5 住宅 `ResidentialHousingSystem`

```text
zoning permission → potential pressure → realized pressure
  → construction starts → completion tick → housing stock
```

occupied ≤ capacity。vacant = capacity − occupied。人口減でもストックは残る（空室増）。  
価格/賃料は地価と別。所得対賃料で affordability。低負担能力は需要実現を落とすだけで世帯を消さない。  
建設はキュー。完成 tick まで容量は増えない。

### 6.6 一般土地利用 `GeneralizedLandUseSystem`

チャンク内の非排他シェア: Residential / Commercial / Industrial / Civic。合計 ≤ `max_developable_fraction`。残りは未開発。Mixed-use = R と C が同時に意味のあるシェア。第5ゾーン列挙ではない。

C 容量 ≈ サービス職スペース、I ≈ 製造スペース、Civic は予約。転換はヒステリシス付きで緩やか。

### 6.7 商業・工業不動産

C/I は床面積ストック、空室、賃料、実現雇用、建設キュー。  
経済の Services / Manufacturing 需要が床需要になる。ゾーニング阻害・土地競争・未完成で「需要あるのに空」があり得る。  
物流アクセス遅延が弱いと許可地でも空室のまま。

### 6.8 地価 `LandValueSystem`

R / C / I / Mixed を別シグナル `[0,1]`。単一 attractiveness に潰さない。

- R: 旅客アクセス、住宅圧、所得
- C: 顧客アクセス、サービス需要
- I: 貨物/道路、製造圧
- Mixed: R/C と旅客の幾何平均
- 混雑は用途別ペナルティ

開発修飾子と密度嗜好だけ土地利用へ。Civic 地価は変えない。禁止用途は潜在価値を保持し blocked pressure を出す。

### 6.9 建物開発 `BuildingDevelopmentSystem`

チャンク×用途のストック状態機械:

`Vacant / Developing / Occupied / Underutilized / Declining / Abandoned / Redeveloping`

密度 low/medium/high。着工は即容量増にしない。用途変更で既存は非適合になり、閾値を経て衰退。1 tick のノイズで街区を置き換えない。評価数・着工数・再開発数にレート制限。

### 6.10 パーセル `ParcelBuildingSystem`

道路フロントの区画幾何が権威。棟は asset / 用途シェア / 階数 / 容量 / 占有 / 状態 / 世代付き ID。

ライフサイクル: `Vacant → Planned → UnderConstruction → Active → Declining → Abandoned → RedevelopmentCandidate → Demolished`

拒否理由: NoDemand, NoRoadAccess, UtilityShortage, LandValueTooLow, ZoningMismatch, ParcelTooSmall, FreightConstraint, RateLimited。  
所有者・賃貸契約・建設労働は無い。視覚は `project_parcel_buildings` → `BuildingInstance`。

Archetype (MTX): DetachedHouse, Apartment, Office, Retail, Factory, Warehouse, Civic。

### 6.11 交通 — 道路

二層:

1. **Source**: 安定 `RoadSegmentId`、直線 / polyline / cubic Bezier、方向、profile、容量、自由流コスト。空間バケット索引
2. **CSR**: `compile()` で有向エッジ。双方向は2辺。トポロジ版とコスト/容量版は別

プロファイル: Local / Arterial / HighCapacity。編集はスナップ・交差分割。プレビュー幾何は権威ではない。

標高: 地形の消費者。切土盛土・勾配で Surface / Bridge / Tunnel を助言。地形ページ変更は `RoadTerrainDependencyIndex` で 3D コストだけ更新し、隣接関係は維持。

### 6.12 交通 — 需要と混雑

```text
人口+経済 → AggregateMobilityDemand (sparse passenger/freight OD)
  → AggregateNetworkAssignment (リンクフロー)
  → AggregateCongestionAssignment (BPR/MSA、V/C)
  → AggregateTransportDemand (雇用アクセス、通勤負荷)
  → 次 tick の移住・住宅
```

車両はシミュレートしない。貨物は経済の今区間 exports/imports を消費し、累積交易を二重計上しない。

### 6.13 マルチモーダル `MultimodalTransportSystem`

通勤・商業/サービス・貨物需要に対し **私道 vs 鉄道** のモード選択。Bus/Tram/Metro/Walk/Cycle/Ferry/Air は enum 予約。  
一般化費用: 時間、アクセス、頻度/待ち、容量、乗換、運賃。固定小数点反復で mode share 平滑。鉄道は unmet demand を残す。道路緩和は既存道路需要への外部指標。

### 6.14 鉄道 `RailNetwork`

道路と別グラフ。`RailNode` / `RailEdge`、Station、Depot、Service。  
Service: Local / Rapid / Express / Freight。Stop/Pass パターン独立。同一回廊で Local と Rapid 共存可。  
時刻表・信号閉塞は無い。cycle time × 編成数 → frequency/headway → 待ち・容量・ridership・営業費。  
建設: 2点クリック。勾配 >3% の Surface 拒否。水域は Bridge 昇格可。Elevated / Bridge / Underground。視覚列車は state hash に入らない。

### 6.15 貨物・物流

商品カテゴリ: Consumer, Industrial Input, Industrial Output, Bulk。  
割当: 地場 → 近傍/上位供給 → 有限 gateway。非ローカルは `FreightODFlow`。道路換算フローで旅客と同じ混雑モデル。  
Gateway: 輸出入容量、外部需要、費用、接続。切断は供給ゼロ。在庫バッファと保全残差あり。  
遅延 logistics access が C/I 実現へ戻る。

### 6.16 地形 `TerrainHeightfield`

権威は sparse 高さページ（33×33 float、辺サンプル共有、グローバル整数座標）。  
`sample_height` は bilinear。未編集ページは seed から再生成。編集ページは非resident でも backing に残る。  
編集: raise/lower, flatten, two-pass smooth。ジャーナル付き。  
手続きノイズは決定的。フレーム乱数禁止。

### 6.17 水文・水域

高さ場の派生。降雨・洪水・侵食・管圧は無い。  
D8 下流、寄与面積、watershed ID。河川候補は蓄積閾値。resident 範囲に限定。  
`WaterGeographySnapshot`: Ocean / Lake / River。水面メッシュの入力。保存しない。

### 6.18 上下水

容量+接続モデル。CFD ではない。

- Water: ソース容量・管容量・接続で delivery。coverage と capacity は別
- Sewage: `generated = water_delivered * return_fraction`（≈0.8）。`generated = treated + unhandled`
- 需要は人口＋業務/工業活動。住宅開発は `blocked_by_water` / `blocked_by_sewage`
- 信頼性は平滑。不足期間は Health ターゲットへの遅延ペナルティ
- 切断地区は余剰施設があっても 0

### 6.19 電力 `PowerNetwork`

ノード、線路、発電機 (Generic / Baseload / Variable)、需要（住居/サービス/製造）。  
島 (island) ごとに発電を割当。Unpowered / PartiallyServed / Powered。

### 6.20 統合インフラ `UtilitySystem`

5 種: Electricity, Water, Sewage, SolidWaste, Telecommunications。  
coverage と capacity 独立。廃棄物未処理はチャンク backlog（個人ゴミオブジェクト無し）。  
電力需要クラス: Residential, Commercial, Industrial, Civic, RailTransit。  
経済修飾子に床（shortage floor ≈ 0.40）。人口サイズに比例する状態を持たない。

プレイヤー建設 UI の二点リンクは主に Water / Sewage / Power。Waste/Telecom は集計レイヤ。

### 6.21 公共 `CivicServices`

Fire / Police / Healthcare / Education。  
`CivicFacility`: 安定 ID、種別、チャンク、容量、enabled、archetype。

チャンク状態（潰さない）:

- `demand`
- `coverage_ratio` — 道路到達ポテンシャル（容量非消費）
- `accessible_capacity`
- `delivered` / `unmet` / `service_ratio` — 容量制約後

アクセシビリティ: CSR 自由流コストの multi-source、top-K、`exp(-(c/s)^p)`。ユークリッド距離は使わない。  
割当: チャンク安定順、施設はコスト→ID。財政の civic funding は √ 修飾で実効容量を変え、到達範囲は道路ソルバのまま。

### 6.22 人的資本・健康 `CivicOutcomes`

Education → Human Capital ストック、Healthcare → Health ストック。  
サービスは即変、ストックは指数平滑（蓄積 ≪ 劣化より遅い/速い設定あり）。出生死亡・学歴履歴は無い。  
経済は前公開の bounded modifier を読む。人口は直接変えない。

### 6.23 市政財政 `MunicipalFinanceSystem`

1 自治体集計。納税者口座は無い。

- 税: 住居 / 商業 / 工業（＋任意の所得・売上）。法定税率 ≠ 実収（徴収効率、高税率による税基減衰）
- 歳出: civic（サービス別）、道路（区間×容量）、utility、その他。資本支出は営業と別、次会計期に計上
- 現金 → 不足は準備金 → 自動市債発行（期制限、債務/歳入天井、債務サービス）。市債は元本、固定年利、発行会計期、期間を持ち、満期元金を会計処理する
- 任意発行は5年・10年・20年。提示金利 = 基準 + 債務リスク + 期間premium。銘柄単位で全額繰上償還または現在条件へ借換えできる
- 税負担は平滑して住宅賃料・C/I 存続へ。人口を直接減らさない

コマンド: `set_tax_rate`, `set_civic_funding`, `borrow`, `repay`, `issue_bond`, `redeem_bond`, `refinance_bond`, `record_capital_expenditure`。

### 6.24 地域 `RegionalSystem`

チャンク ≠ 行政界。自治体は複数チャンクを所有。未割当セーブは `ensure_default_municipality`。  
Municipality 0 = 域外。域内 OD は regional flow、片端 0 は external。  
通勤・貨物は市境を越える。均等成長の正規化はしない。  
協定 (agreement) で civic/utility/transit の費用分担。政治シミュレーションは無い。

---

## 7. プレイヤー操作

入力 → `PlayerCommand`（連番）→ 検証 `CommandResultCode` → シミュレーション API → 通知。  
失敗は部分適用しない。UI タイミングは hash に入らない。`PlayerUiState` はセーブしない。

建設カテゴリ: Roads, Rail (track/station/depot/service), Zoning, Utilities, Civic, Demolition, Inspect, Data Views。  
道路は直線2クリック、曲線/道路グリッド3クリック（角→幅→奥行）。軌道は2クリック、施設・駅は1クリック。Escでツール終了、右クリック（未ドラッグ）は道路グリッド等の入力を一段戻す。推定費用は HUD。成功は資本支出を財政へ。

速度: 0キーで停止、1～9キーで1× / 2× / 10× / 20× / 30× / 40× / 50× / 75× / 100×。`SetSimulationSpeedCommand`。

カメラ: WASD／右ドラッグ移動、ホイールズーム、Q/E水平回転、R/F上下回転。公共施設・インフラ施設・駅・車庫の配置中はRが90度回転、中ドラッグが移動しながらの連続回転になり、配置ステータスへ角度を表示する。Settings: pan/zoom 倍率、edge scroll、VSync、Graphics Low/Medium/High（視覚 LOD のみ。高さ場 residency は変えない）、任意のFPS/CPU/GPU/SIM表示。

Inspect: Building, Parcel, Road, RailTrack, Station, Depot, Service, Utility, Civic, Municipality。generation 付き参照。Why = problem / cause / action。

管理画面: Statistics, Finance, Region, Services, Alerts。  
メニュー: Main / Pause / DemoEnding。New / Load / Save / Settings / Credits。

通知 `NotificationCenter`: `AdvisorSystem` の active message snapshot を共通 IssueKey と移動先で重複排除する。短い緊急通知を担当し、Advisor の2回連続欠落による解決猶予と、解決後の cooldown を共有する。詳細は [ADVISOR_NEWS.md](ADVISOR_NEWS.md)。

`AdvisorSystem`: utility、transport、rail/logistics、economy/development、civic、finance の既存診断値から problem / 最大3原因 / recommended action / navigation target を決定論的に生成する。severity は Info/Notice/Warning/Critical、trend は平滑化した badness の Improving/Stable/Worsening/Unknown。`AdvisorSnapshot` は read-only UI model。

`NewsFeed`: milestone、boom/recession、混雑・utility・財政危機と回復、新 rail service、開発波、vacancy、GameSession event の threshold/edge のみを記事化する。one-shot key と latch で tick spam を防ぎ、history は上限付き、event name は active event 分だけ保持し、`NewsSnapshot` は未期限切れ記事だけを公開する。Advisor/News は presentation cache で save 非対象、state hash 非依存。

---

## 8. 視覚・描画

方針: 低ポリ・可読性。地形は計画盤面。リアルタイム草ブレードや 4K splat は禁止。

パイプライン: Terrain → Water → Roads/Rail → Buildings → スクリーン UI。

- Terrain material: height / slope / water proximity / preset / 大中ノイズ → grass, soil, rock, shore。距離 LOD。VRAM はマップサイズに比例させない
- Roads: `RoadRenderPageCache`。DEFAULT heap。交通色は別 `R8_UINT` ストリーム（5 段階 V/C）。パンで幾何 rebuild しない
- Buildings: GPU instancing。安定 BuildingId。容量増は候補スロット末尾追加。人口減だけで再配置しない。VisualLot は法的パーセルではない
- Metropolitan: 256 km overview メッシュ、実parcel由来の簡略建物シルエット、中立色の主要道路/鉄道リボン。City 以上は詳細建物をカリングし簡略表現へ連続移行
- オーディオ: フィードバックのみ。UI/Construction/Notification/Transport/Ambient/Music。hash 非依存
- アセット: `.masset` (`MPLX` ヘッダ)、建物 `.mtx`、テクスチャ manifest。実行ファイル相対で解決

データビュー `DataViewDefinition`: 人口、地価、開発圧、空室、雇用、渋滞、貨物、上下水電力、civic。正規化 linear/log/diverging。HistoryStore は別カデンズのリングバッファ。

開発 overlay（本番必須ではない）: F1–F4 地価、F5–F8 civic、Shift+F11/F12–F14 住宅、F21–F24 移住、Insert 開発、Home/End 貨物 等。F11 はウィンドウ／フルスクリーン切替。

---

## 9. 永続化

ワールドコンテナ magic `MPLXSAVE`、現行 format **20**（minimum compatible 14）、little-endian、セクション checksum、トランザクション読込（壊れたら live を部分置換しない）。Terrain section v2 は generator version を保存し、format 14 は legacy generator として読み込む。Rail section v11は駅内edgeの駅ID・track index、車両仕様、路線ID、種別別運賃を保持する。

必須セクション概略: World, Economy, Terrain (設定+編集ページ), Roads (source), Zoning, Housing/LandUse, LandValue, Migration, TransportDemand, GoodsFlow, Water, Sewage, Power, Civic, Outcomes, MunicipalFinance, BuildingDevelopment, Rail。

別: session セーブ（暦・unlock・イベント・チュートリアル・失敗）、`.mplxbuild` パーセル、`core_simulation_save`（Utilities / Freight / Multimodal / Regional）。

スロット: autosave / quick / manual under `%LOCALAPPDATA%/Metroplex`。書き込みは temp → 検証 → 原子置換、旧ファイル `.bak`。コマンドキューはセーブ前に drain。GPU・CSR・水理・視覚列車は保存しない。

継続に必要なもの: 平滑状態、建設キュー、スケジューラ位相、service generation/age、移住フロー。診断ミリ秒は正規化して落とす。

---

## 10. 明示的にやらないこと（現行境界）

個人市民・車両・企業・店舗エンティティ、経路探索の毎人実行、時刻表/信号、本格水理/洪水/侵食、季節・天候、政治、債券市場、累進課税、住宅ローン、建設調達の詳細、歩行者モードの運用忠実度、ECS、ゲーム内スクリプト。

All-Hot はベンチマーク参照であり、通常プレイの全世界 Hot ではない。

---

## 11. プレイヤーが触る因果（短縮）

```text
道路を置く → CSR 到達と通勤費用が変わる
区画を塗る → 許可だけ。需要が無ければ空地
上下水電力 → 信頼性 → 住宅/不動産 viability → 地価・開発
学校病院 → coverage と capacity は別 → 遅れて HC/Health → 生産性
工場需要 → 貨物 OD と gateway → 混雑と物流コスト → 工業実現
税を上げる → すぐ現金、遅れて税基・賃料負担・存続
建設費は財政の資本支出。維持は営業費
マイルストーンで道具が開く。破産は猶予付きラダー
```

---

## 12. コード地図

```text
engine/world          ChunkWorld
engine/economy        AggregateEconomy
engine/simulation     LOD, migration
engine/land_use       zoning, housing, generalized LU, land value
engine/building       development, parcels
engine/transport      roads, OD, assignment, congestion, goods, multimodal
engine/rail           track, station, depot, service
engine/freight        logistics
engine/terrain        heightfield, hydrology, water geography, material
engine/water, power, utilities
engine/civic          services, outcomes
engine/finance        municipal
engine/regional       municipalities
engine/game           GameSession
engine/persistence    world_save, building_save, core_simulation_save
engine/graphics       RHI, DX12, metro view, projections
engine/ui             commands, HUD, inspect, data views, notifications, menu
engine/audio          semantic events, queue, director, asset mapping, backend boundary
engine/assets, shipping
```

ベンチマーク: `metroplex_benchmark`（population, economy, mobility, housing, land_use, land_value, lifecycle 等）と `metroplex_core_benchmark`。lifecycle が閉じた都市寿命の統合検証。

詳細ドキュメントは同ディレクトリの個別 md。矛盾したら **コードの型と `validate_invariants()`** を優先する。

# ゲームデザイン（現行実装）

プレイヤーは市長としてインフラと土地利用を置き、集約シミュレーションが人口・経済・交通・財政を進める。個別市民・個別車のエージェントシミュレーションではない。鉄道車両だけは権威あるランタイム物体。道路上の車・歩行者はリンク流量を基に生成する（`engine/graphics/road_activity.h`）。new200kでは近距離の個体を保持し、車間・信号・一時停止・踏切・横断歩道を20Hzで処理する。遠距離の都市交通・需要は集約シミュレーションを継続し、個別家族や全市民の通勤先台帳は持たない。

「計画」と書いた箇所以外は現行実装。バス・路面電車・空港の建設ツールは無い。

## モード・進行

`engine/game/game_session.h` — `GameSession`。

- モード: `Standard` / `Sandbox` / `Demo`（Demo は実時間 1 時間 = 72,000 tick で終了）
- 難易度: `Easy` / `Normal` / `Hard`。`difficulty_config_for`。Normal 開始資金 $500,000。Easy 650k / Hard 400k。製品はこれを `MunicipalFinanceConfig.initial_cash` にコピーする（ヘッダ既定 10000 は New Game 資金ではない）
- 暦: シミュレーション 20 Hz（`realtime_simulation_ticks_per_second`）。都市月 = 2400 tick = x1 で 120 秒。開始年 1950
- 表示用太陽時計はシミュレーション速度から独立（1 日 = 実時間 120 分。一時停止で止まる）
- マイルストーン（順次）: Settlement → Town → City → RegionalCenter → Metropolis。人口・歳入・サービス・鉄道 ridership 等の組み合わせ
- 初期アンロック: 生活道路、住居/商業、基本電気・上水・下水。Settlement で Collector/Arterial/工業/公共/鉄道。Town で Highway/RapidRail/`AdvancedUtilities`/`AdvancedCivic`/`RegionalTools`。**トレイに高度公共・地域協定の別カタログは無い。** Sandbox は全解放
- 目標（City 到達後、一部は 3 ヶ月持続）: 人口 5000、雇用 2500、サービス被覆 0.80、鉄道 ridership 500、混雑 V/C≤0.70、健全財政
- 危機: 現金<0 または未払い支出かつ stress>0.80、過大債務かつ stress>0.90 は財政危機へ進むが運営を終了しない。債券側の信用状態は Default → 再編 → Recovery を管理する。元本削減・満期延長と信用プレミアム付き金利により再建する。人口を持った都市が開発後に人口0になる終端条件は残る。空の New Game は Healthy。Critical は一度自動一時停止。Sandbox は失敗しない
- チュートリアル: `TutorialCourse::FirstCity`（12 ステップ）。鉄道は各駅停車 1 系統まで
- イベント（実際にスポーンする）: 高失業→Regional Recession、好況→Industrial Boom、被覆不足→Utility Incident、混雑→Major Road Disruption、鉄道 ridership 高＋低混雑→Trade Opportunity。列挙にあっても **Rail Disruption / Migration Surge 等はスポーンしない**。Sandbox ではオフ

`RegionalSystem` は通常プレイで更新する。「自治体・協定」から自治体を作り、実在するチャンクの所属、資産・所得・消費税率、公共・ユーティリティ・交通の共同利用協定を編集する。初期値は1自治体で、既存都市の税率を変えない。個別税率は都市全体の政策税率に初期値との差分を加える。協定は提供側の余力と受入側の不足に限定し、維持費分担は自治体間のゼロサム移転。市全体へ二重の支出・収入は作らない。電力・上水・下水は種別ごとに融通し、物理ネットワークの到達・容量を引き続き必要とする。

## 操作ツール

`PlayerTool`: Select, Road, Rail, Zoning, Utility, Civic, Demolition, Inspect, Props。`BuildCategory` が対応（`engine/ui/player_ui.h`）。地形ブラシは同列挙に無く、Web が `terrainTool` を送り `TerrainToolMode`（Raise/Lower/Level/Smooth/Slope）と undo を `main.cpp` / `terrain_edit.h` が処理する。

カメラ: 地形追従オービット。WASD / 右ドラッグ、ホイール、Q/E、R/F。道路建設中 `[`/`]` で目標標高 ±1 m。勾配上限 20%。`V` で運行中列車の前面視点（補間表示。権威ポーズは鉄道ランタイム）。

設定: `%LOCALAPPDATA%\Metroplex\settings.ini`。既定 60 FPS キャップ（ベンチマークは除外）。`GraphicsPreset`: Low / Medium / High / Cinematic。`F11` ボーダレス。

## 道路

権威: `engine/transport/road_network_source.h`（安定 ID のソースセグメント）→ CSR `RoadNetwork`。回廊定義 `engine/corridor/`。組み込み `BuiltInCorridorPreset`: LocalStreet, Collector, Arterial, Highway, JapaneseOneLane, Japanese2/4/6/8Lane, Japanese2LaneMarked。

建設: `RoadToolMode` Straight / Curve / Freeform / Grid。`engine/transport/road_tool.h`、プレビュー `road_preview`。標高は地形の派生（水平トポロジが権威）。Highway / 立体交差は **沿道ゾーニング格子を作らない**。

交通需要: 製品ループは `AggregateTransportDemand` + `congestion_assignment`。個体車は作らない。表示上限: 車両 320、歩行者 192（`RoadActivityConfig`）。`TravelMode` に Bus/Tram があっても `ActiveTravelModeCount = 2`（道路私有・鉄道）。`MultimodalTransportSystem` は `CityNetworkSystems` を通じて120 tickごとに更新する。運賃・所要時間・混雑と実際の道路・駅への到達性に基づくモード選択を既存の道路需要へ戻す。

バス系統の建設・運行 UI は無い。

## 区画・建物

住宅トレイの RCIO Auto / RCO Auto / RC Auto は許容用途を限定した自動用途指定。沿道自動塗装を有効にすると、新設道路の空いている沿道だけに指定する。既存指定と施設の占有を保持し、高速道路等の格子除外条件に従う。実際の地価・利益・空室・アクセス等から1〜5年に分散して再評価し、利益差と持続期間を確認して用途を切り替える。

ゾーニング: トレイは住居/商業/工業/オフィス/混合/消去。密度 Low/Medium/High は成長の **天井**（`zoning_density` → `ParcelRecord::maximum_density`）。Inspect が上限を表示する。sim の `Civic` / `NoDevelopment` / `Unrestricted` はペイント項目ではない。矩形は回転可。ペイントはセル上書き。沿道格子のみ（`zoning_placement.h`、Brush / Marquee / Fill、既定 4 セル・1〜7）。公共・施設・鉄道フットプリントは除外。Highway / 立体交差は沿道格子を作らない。

成長の権威は `ParcelBuildingSystem`（プレイヤーは棟を直接置かない）。許可は最大 2 件/tick。建設 400/800/1500 tick。`starter_bootstrap` は空都市の最初の住居/混合だけ地価・需要閾値を緩和（接道とユーティリティは必須）。

`BuildingDevelopmentSystem::plan_parcels` が実在する敷地建物から地区ごとの開発圧力・採算・再開発圧力を更新し、次の敷地許可需要へ反映する。「都市ネットワーク」で地区の状態を確認できる。容量・入居・建設・衰退・再開発の権威は `ParcelBuildingSystem` に一本化し、チャンク側が別の見えない建物を建てない。`property_development_rate = 0` は二重建設を防ぐため維持する。

建物用途: `BuildingUse` R/C/I/Mixed/Office。密度は天井。カタログ 81 件（基本 58 + 追加 23）（`growable_buildings.cpp`）。不足時フォールバック。ランドマーク/ワンダーカタログは無い。

プレイヤー設置: 公共 4 種とユーティリティ施設。Props は装飾のみ（上限 2000、sim 効果なし）。

Workshop / プレイヤー公開カタログは未実装。

## ユーティリティ

製品ループの権威は **線網**: `PowerNetwork` / `WaterNetwork` / `SewageNetwork`（`engine/power/`、`engine/water/`）。プレイヤーは電線・上下水管と施設を置く。島が繋がらないと余力は届かない。沿道分配 `road_distribution.h`。開発ハードゲートは概ね service ≳ 0.35。

`utilities::UtilitySystem` は実在施設を入力として更新し、地域診断へ接続する。物理的な電力・上下水を二重配給しない。建設の「通信」には基地局・通信タワー・サーバーファームがある。距離と地形による電波減衰、帯域容量と同時需要による混雑を計算し、住宅の生活環境と企業の生産性へ反映する。サーバーファームは既存の無線網の帯域を増やし、それ自体は電波を出さない。消費電力は基地局5・通信タワー25・サーバーファーム120（ゲーム内単位）で、道路沿いの実電力網から供給を受ける。電力不足では通信を提供しない。廃棄物容量は住民相当。公園/広場はコマンド上ユーティリティだが kWh ではない。

プレイヤー施設 `UtilityFacilityKind`: WaterPlant, SewagePlant, OilPowerPlant, Landfill, WasteIncinerator, PocketPark, StationPlaza, MegaSolar, WindTurbine, LargeWindTurbine, NuclearPowerPlant, RadioMast, TelecomTower, ServerFarm。石炭はこの列挙に無い。原子力は容量 20,000（ゲーム内単位）、建設費 60,000、基礎維持費 14/月、72×60 m。

## 公共サービス

`CivicServiceType`: Fire, Police, Healthcare, Education。トレイは Standard のみ（`Major` は描画スケール用）。到達は道路コスト、予算は出力。成果 `civic_outcomes.h` が経済修飾へ入る。政策は即時ターゲット、世帯・企業は都市月で半分ずつ近づく。

## 経済・住宅・地価・財政

- 経済: `engine/economy/aggregate_economy.h`。世帯 3 階級、企業業種、セクター Food/Manufacturing/Services。チャンク集約
- 住宅: `engine/land_use/residential_housing.h`
- 一般土地利用: `PropertyMarketState` は更新されるが建物は出さない（上記 rate=0）。圧力は区画需要へ
- 地価: `land_value.h`（品質スコアと別の市場局面）
- 移住: `migration_feedback.h`。外部は貨物ゲートウェイ接続が必要。住宅容量が上限
- 貨物: `AggregateGoodsFlow` が実際の在庫・出荷・調達の権威。`LogisticsSystem` は実際の外部接続と道路・営業鉄道に接続した品目別の在庫予測・不足・費用を更新し、土地利用への物流制約へ統合する。「都市ネットワーク」の貨物割当は既存道路・鉄道容量の使用割合で、施設・容量・収入を新たに生まない。Port/Airportは引き続き建設機能ではない。
- 財政: `engine/finance/municipal_finance.h`。用途別税率 4 + 所得税・消費税。消防/警察/医療/教育予算。市債・手数料。政策は即時ターゲット、実効は月次

`new200k` の初期住宅は実住戸数を持つ。幅10.5m以下・奥行13.1m以下の3階建て以下の戸建ては1住戸、幅の広い低層長屋は間口5.5mごとに1住戸、4階以上の集合住宅は各階の床面積から共有部28%を除き、65m²ごとに1住戸とする。人口容量への換算は1住戸3人。川瀬中心街の実寸・駅・4踏切を保ち、東側の住宅地区を追加して5.12km×2.56kmへ拡張した。既定seedでは住宅91,810住戸、うち戸建て6,925住戸で、20万人を住戸容量の範囲内へ配分する。個別家族の台帳は持たず、各建物の住戸容量と居住人数を保持する。新規 `--play-city=new200k` に適用し、既存セーブの建物・人口を再生成しない。 今後の新築・再開発・混合用途の住居テナント更新も同じ実住戸数の計算を使う。地区の完成住戸数は推定世帯数で水増しせず、住戸に収まらない世帯需要を住宅需要として残す。

人口の自然増減は `PopulationDemographySystem`。都市月 2400 tick ごとに出生・年齢別死亡を適用し、医療成果が死亡率に作用する。0–100歳の年齢コホートを保存し、年末に18歳・65歳の帯へ移す。出生は20–39歳の人口から男女比1:1を仮定して算出し、住宅不足でも消さず子供へ加算する。旧セーブの各年齢帯は初回のみ均等配分する。率はゲーム用の設定で現実人口の予測ではない。世帯数は年齢構成に応じた需要推定で、個別家族台帳ではない。転入余地は完成済みの空き住宅から算出し、地域人口の構成に応じて1戸あたり最大2.5人へ換算する。満室の住宅に他世帯の転入余地を作らない。

人口動態グラフは出生・死亡・実転入・実転出・純増減を分離する。表示は同じ月の人口時点値に対応した実績。当月は途中累計、月末に確定する。内部引越しは転入出に含めず、四要因と人口差分が合わない月・旧セーブの未記録期間・途中から追跡した月は欠測にする。小人口の端数は繰り越す。

移住は労働力人口の雇用率を使用し、市外の基準効用0.5と比較する。有限の地域人口プール（初期100万人）から転入し、転出はプールへ戻る。標準の移住摩擦は0.02。世帯の選好を±0.04の範囲で分散させ、同程度の効用でも小さな転入出を認める。外部転出には経済効用で説明しない家族等の移動として設定転出率の1%を加える。端数とプールは保存される。住宅の受入容量と外部接続は引き続き必須。

地価グラフは基準100の用途別市場価格指数で、実区画の面積加重平均。価格そのものや品質スコアではない。複合用途は独立区分とする。非住宅空室率は完成床面積に対する実空室面積で、供給がない市場は欠測。地価ヒートマップは地区単位の指数10–1200を表示し、基準100を色の中央に置く対数尺度。道路の色は需要／容量が50%・80%・100%・150%を超えるごとに変わる5段階で、最も暗い赤は150%超を含む。

都市総生産はモデル内の産出量を現在価格で評価し、輸入投入額を差し引いた名目付加価値。輸出を二重加算しない。中間財の完全な産業連関台帳や実質GDP系列はない。道路は最大方向V/C、方向別容量・延長で加重した平均V/C、混雑道路延長割合を分ける。鉄道輸送量は人/時、平均待ち時間・系統走行時間は乗車数で加重する。道路需要軽減は通勤需要の鉄道転換率という推定値。

ごみは1人1kg/日を基準にt/日で扱う集約モデル。施設までの道路到達性と混雑から収集率を求め、未収集・処理待ち・焼却灰・埋立済みを保存する。焼却は90%減量、灰は再焼却しない。埋立場の総容量は日処理能力×365日×20年。収集車個々の運行はモデル化しない。電力は1人1kWをMWで、上下水は1人200L/日をm³/日で表示する。

統計は月次最大 2400 サンプル。グラフは Web UI。現行セーブは都市全体スコープ。

## 鉄道

`engine/rail/`。軌道・駅・車庫・系統。建設駅は LocalThreeCar と CentralTenCar（`LegacyCompact` は旧セーブ専用）。UI の運行は Local / Rapid。型の Express / Freight は建設トレイに出さない。既定運賃 $2.50。

車両は固定 0.05s ステップ、180 m ブロック、編成長と 25 m クリアランス。駅停車は物理ホームに 0.05 m クランプ。ルートが編成に対し短すぎると拒否。縦断は `rail_vertical_alignment.h`（始終点高さの smoothstep サンプリング。地下は対象外）。

Select / Inspect で地上の運行中車両をクリックすると編成を選択し、輪郭・路線名・車両形式・運行種別・駅順を表示する。路線名は同じ `line_id` の系統で共有する `RailService.name`、運行種別の表示名は別の `display_name`。時刻表が存在するようには扱わず、現在の鉄道ランタイムから計算した到着見込みを表示する。信号待ちで見込みを出せない区間は欠測とする。

選択中の下部操作バーから、その編成だけの削除と既存の前面展望へ移れる。削除は系統への割当編成数にも反映して保存する。選択状態自体は一時的で、都市の切替・ロード・対象の再構成・ツール変更などで解除する。古い画面から遅れて届いた操作を、同じ番号の別の編成へ適用しない。

## UI・情報

本番 HUD は WebView2（`workplace/final.html`）。ネイティブ UI は WebView2 失敗時のフォールバック。言語 JA/EN。

ボトムバーの資金から既存の Finance 画面の公共サービス予算へ直接移動する。収支推移への Statistics 導線は維持する。需要 HUD は R / C / I / O の横棒4本を縦に並べ、同じスケールで比較する。表示値・色は既存の権威スナップショットを使用し、ゼロ需要の棒は伸ばさない。

グラフは既定で確定月のみを比較する。「当月を含む」を選ぶと、進行中の月の途中累計・時点値も表示する。当月は月初に累計がリセットされるため、前月の確定値との落差を景気悪化とは解釈しない。マウスを止めても選択月のツールチップを保持し、値の更新に追随する。

画面 `UiScreen`: City, Statistics, Finance, Municipalities, RailServices, Notifications, Settings, Credits, MainMenu, PauseMenu, ExitMenu, DemoEnding, NewGameSetup。

オーバーレイ `OverlayKind`: 開発・交通・鉄道・上下水電力・公共・経済・貨物・環境。敷地問題は画面空間マーカー（`building_problems.h`、最大 32、道路/電力/上水/下水/経営）。Inspect: `engine/ui/inspection.cpp`。Advisor / City Feed: `advisor_news.h`、`city_news_desk.h`。通知 `notification_center.h`。

New Game は地形プリセットを選ぶ（`RiverTerrace` / `MountainBasin` / `LakesideBasin`）。複数シードの自由探索マップではない。

環境暴露（空気・騒音・水質インデックス）: `engine/environment/environment.h`。物理濃度ではない。

Asset Builder は通常 HUD に出さない。`metroplex.exe --asset-builder`。

## 原子力事故の試験

災害・復旧パネルで実在する稼働中原子力発電機を選び、明示的にメルトダウンを発生できる。座標のみの架空原子炉事故は作らない。ランダム自動事故ではない。原子炉出力は直ちに停止し、近傍施設・交通へ被害を与える。250〜1000 m の範囲に強度に応じた健康負荷が発生し、6 都市月で減衰する。人口が均一に分布する地区集約モデルとして、汚染円と地区矩形の面積重なり・距離減衰を健康/医療負荷へ反映する。4,096 m 地区の中心に届かない事故も欠落させない。個体住民や物理的な放射線量のモデルではない。汚染期間は原子炉を修繕再稼働できず、終了後も有料の明示的復旧が必要。セーブ・ロード後も状態を保持する。

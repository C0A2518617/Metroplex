# Metroplex HUD v2 — データ対応表

`metroplex_ui_prototype_v2.html` の各表示が、本体（C++ → WebView2）のどのデータ・コマンドに対応するかの一覧。
調査範囲：`workplace/ui/src/bridge/protocol.ts`、`engine/app/main.cpp` のスナップショット生成部（`"type":"snapshot"` 付近）、`workplace/legacy/player-hud.js`、`workplace/legacy/adviser-portraits.js`。

**状態の凡例**
- **あり**：現行スナップショット／コマンドにそのまま存在する
- **一部**：近いデータはあるが、粒度・形・意味の確認か追加が必要
- **なし**：本体に見当たらない。プロトタイプ専用のモック

プロトタイプでは F3 → 「出典：表示」で、画面上の native（緑）と mock（桃）を色分けして確認できます。

## プロトタイプの構造

| 層 | 中身 | 本体移植時 |
|---|---|---|
| `GAME` | スナップショットと同じフィールド名で持つゲームデータ | `applySnapshot()` に WebView2 の message をそのまま渡す |
| `TARGETS` / `SCENES` | モックの世界（建物の詳細値、地図上の座標、ヒートマップの形） | 置き換え対象。本体では不要 |
| `derive()` | 表示用の算出（担当部署の判定、表情、日付、ニュースの並び） | そのまま使える。シミュレーションの再計算はしていない |
| `state` | UI の一時状態（開いているパネル、選択、強度スライダー） | そのまま使える |
| `MockEngine` | C++ の代役。`sendCommand()` を受けて `applySnapshot()` を呼ぶ | `window.chrome.webview.postMessage` に置き換え |

## 下部バー・時間操作

| 表示 | プロトタイプ | 本体 | 状態 | 備考 |
|---|---|---|---|---|
| 資金 | `GAME.cash` | `cash`（`available_construction_cash()`） | あり | |
| 月次収支 | `revenue − expenses` | `revenue`, `expenses` | あり | 期間（月次か）を要確認 |
| 人口 | `GAME.population` | `development.population` ほか | 一部 | トップレベルの人口フィールドがあるか要確認 |
| 人口の先月比 | `history.population` の末尾2件の差 | `history`（`dates` + 系列） | あり | 系列名（`HistoryMetric`）を要確認 |
| 日付 | `clock.year/month/day` | `year`, `month`, `hour`, `minute` | 一部 | 「日」のキーを要確認 |
| 一時停止・速度 | `sendCommand('speed')` | コマンド `speed`、フィールド `speed`／`paused` | あり | |
| 開発用表示 FPS・CPU・GPU・描画数・カメラ | `GAME.performance` | `performance.fps/cpuMs/gpuMs/simulationMs/drawCalls/camera*/cameraYawDegrees/cameraPitchDegrees` | あり | |
| 開発用表示 RAM | 固定値 | — | なし | |

## Advisor（8部門）

| 表示 | プロトタイプ | 本体 | 状態 | 備考 |
|---|---|---|---|---|
| 担当部署の判定 | `department()` | 現行 `player-hud.js` の `department()` と同じ規則 | あり | `sourceKey`／`category`／`title` のキーワード判定 |
| 表情（緊急・注意・通常・良好） | `tier` + `tone` から算出 | `cityFeed[].tier`, `tone` | あり | `tone` の並び（0=好転 … 3=重大）は仮定。`ui::NotificationSeverity` の定義を要確認 |
| 見出し・本文 | advisor メッセージの `title` / `summary` | `advisor_system` の `headline` / `body` | あり | |
| 原因・推奨 | `cause` / `action` | `cause` / `recommended_action` | あり | |
| 数値（到達率・病床使用率など） | `facts` | `facts{key: value}` | あり | キーは課題ごとに異なる。表示名の対応表 `FACT_LABELS` を本体キーで作り直す必要あり |
| サービス水準 | `cityStatus[].quality` | `cityStatus`（power, water, sewage, fire, police, health, education, road, housing, employment, finance, rail） | あり | |
| 対策ボタン（消防署を建設 など） | `ISSUE_ACTIONS`（UI 設定） | 建設ツールを選ぶコマンド | 一部 | ツール選択の受け口（`directConstruction` など）を要確認 |
| 「渋滞区間を調べる」 | モック | — | なし | フィードに対象の位置・ID がない |

## ニュースフィード

| 表示 | プロトタイプ | 本体 | 状態 | 備考 |
|---|---|---|---|---|
| 出来事の一覧 | `cityFeed` のうち `news-*` | `city_news.history()` → `titleJa`, `summaryJa`, `category`, `importance`, `related_issue_key`, `archived` | あり | Advisor メッセージは下部の顔一覧に、ニュースは出来事だけに分けた |
| 重要度 | `tier` + `tone` | `importance` → `tier` | あり | |
| 日付 | `publishedTick` から算出 | `publishedTick` | 一部 | tick から日付への換算規則を要確認（各項目には時刻 `time` しかない） |
| 関連する担当者を開く | `related_issue_key` → 部署 | `related_issue_key` | あり | |
| 地図で見る | 部署 → インフォビュー | UI の対応表 | あり | |

## インフォビュー（ヒートマップ）

| 表示 | プロトタイプ | 本体 | 状態 | 備考 |
|---|---|---|---|---|
| ビューの切り替え | `sendCommand('infoView')` | `infoView`（`DataPower`, `DataWater`, `DataSewage`, `DataTransportation`, `DataRail`, `DataLandValue`, `DataDevelopment`, `DataAirPollution`, `DataNoise`, `DataWaterPollution`, `DataCivic`, `DataEconomy`, `DataFreight`） | あり | 切り替えコマンド名を要確認 |
| 消防・警察・医療・教育を別々に表示 | 4つの個別ビュー | `DataCivic` にまとまっている | 一部 | 分けるなら本体側の追加が必要 |
| 地図上の色分け | HTML の canvas（モック） | エンジンが描画 | — | 本体では HTML は描かない |
| 凡例の市全体値 | `cityStatus` の値 | `cityStatus` | 一部 | 電力・上水・交通・鉄道・消防・警察・医療・教育はあり。地価・人口密度・土地利用・環境はなし |
| 強度スライダー | 実データ | コマンド `infoOverlayOpacity{value, commit}`、スナップショット `infoOverlayOpacity` | あり | 25〜150%。色の不透明度と背景の退色量に掛かる。離した時点で設定ファイルに保存 |
| カーソル位置の値 | 実データ | `dataHover{visible,label,value}` | あり | エンジンが地図上のツールチップとして既に表示している |

## インスペクター

| 表示 | プロトタイプ | 本体 | 状態 | 備考 |
|---|---|---|---|---|
| 名前・種別 | `inspection.title` / `subtitle` | `inspection.title`, `subtitle`, `kind` | あり | |
| 小型表示の4項目 | `inspection.rows` の先頭4件 | `inspection.rows[{label, value}]` | あり | 値は文字列のみ。色分け（危険・良好）はできない |
| 詳細データ | `rows` + `advancedRows` | `rows`, `advancedRows` | あり | |
| 関連する問題 | `inspection.reasons` | `reasons[{problem, cause, action, severity}]` | あり | 相談先は `problem` / `cause` の文言から部署を判定 |
| 居住人口の推移・地価推移・住民構成 | モック | — | なし | 建物単位の時系列がない |
| 建物のサービス充足（7本のバー） | モック | — | 一部 | `rows` に文字列で入っている可能性あり。数値で必要なら追加 |
| 時間帯別交通量（24時間） | モック | — | なし | 道路区間ごとの時系列がない（`cached_max_road_vc` は市全体の最大値のみ） |
| 混雑率（区間） | `rows` の値 | `rows` | 一部 | 文字列として届くかを要確認 |
| 舗装状態 | 削除 | — | なし | v1 にはあったが本体にないため外した |
| 道路のアップグレード | 建設ツール選択 | コマンド `networkUpgrade`、スナップショット `upgrade{valid, reason, cost}` | あり | |
| 運行系統（駅） | `rail.services` | `rail.services[{displayName, color, headwayMinutes, load, riders, operatingBalance}]` | あり | 駅との紐付けは `line.stops[].stationId` で要確認 |
| 駅単位の乗降客数 | モック | — | なし | `riders` は系統単位 |
| カメラ追跡・退避 | `#city` を横にずらす | コマンド `focusBuilding` / `focusRoad` | 一部 | 「大型パネルに隠れない位置へ寄せる」規則は本体のカメラ側で実装 |

## 建設メニュー

| 表示 | プロトタイプ | 本体 | 状態 | 備考 |
|---|---|---|---|---|
| 項目・価格・維持費 | `BUILD`（モック） | `constructionCatalog.items[{id, feature, category, available, price, upkeep, capacity, footprint, condition}]` | あり | 価格は文字列で届く |
| 3階層の分類 | 固定の木構造 | `category` / `feature` | 一部 | 第1・第2階層に割り当てられるかを要確認 |
| 説明文 | モック | — | なし | |
| 解放状態 | なし | `unlocks`、`available` | あり | 未解放の表示はプロトタイプ未実装 |

## v3 で追加した表示

`metroplex_ui_prototype_v3.html` で追加した表示の対応です。v2 の表もそのまま有効です。

| 表示 | プロトタイプ | 本体 | 状態 | 備考 |
|---|---|---|---|---|
| UIの大きさ | HUD 全体を拡大・縮小（70〜130%、ブラウザに保存） | 現行HUDの `uiScale`（初期値85%） | あり | 1920×1080 の見え方を100%の基準にした |
| 建設メニューのアイコン化 | 第1〜第3階層をアイコンのみにし、名前・金額・説明はカーソルに追従するツールチップに表示 | `constructionCatalog`, `directConstruction.items[].thumbnail` | 一部 | 本番ではサムネイル画像を使う想定。プロトタイプでは建物ごとに絵を描き分けた |
| スマートゾーニング RCIO / RCO / RC | 区画の先頭の種類 | コマンド `zoneAuto`、`zoning.autoPreset`（"RCIO", "RCO", "RC"） | あり | |
| スマートゾーニング CIO / CI / CO | 同上 | — | なし | 本体のプリセット追加が必要。メニューには桃色の点と「本体未対応（モック）」を表示 |
| オフィス区画 | 区画 › オフィス | `zoning.category` に `office` | あり | |
| 建設オプションバー：道路 | 線形（直線・カーブ・自由曲線・グリッド）、スナップ、並行、高さ、地形に沿う、グリッド間隔 | `construction.roadMode`, `roadSnapEnabled`, `roadParallel`, `roadElevation`, `roadHeightMode`, `gridSpacing` | あり | 「地形に沿う」は `roadHeightMode`（FollowTerrain / KeepEndpoints）に対応 |
| 建設オプションバー：鉄道 | 単線・複線、地上・高架・地下、手動カーブ、なめらかな勾配、高さ | `rail.trackCount`, `elevationMode`, `manualCurve`, `smoothGrade`, `heightOffset` | あり | |
| 建設オプションバー：区画 | ブラシ・範囲・塗りつぶし、奥行き、道路沿いのみ | `zoning.paintMode`, `depth`, `roadside` | あり | |
| 建設オプションバー：建物 | 回転（R キー）、道路にスナップ、角度スナップ | `rotationDegrees`, `positionSnapEnabled`, `angleSnapEnabled` | あり | |
| 建設オプションバー：解体の「地下も対象」 | トグル | — | なし | モック |
| 元に戻す・やり直す | Ctrl+Z / Ctrl+Y とオプションバーのボタン | `infrastructureHistory`, `terrainHistory` | 一部 | 戻せるかどうか（canUndo）と操作名をスナップショットで受け取れるかを要確認 |
| 都市の推移グラフ（人口・資金・月次収支） | ニュース履歴ボタンの右 | `history`（`dates` + 系列。`cash` は確認済み） | 一部 | 人口と歳入・歳出の系列名を要確認 |
| 担当者とニュース・グラフの並列表示 | 幅が足りるときだけ並べる | UI 側の配置 | — | |
| 需要メーター（R/C/I/O） | 下部バー。クリックで需要パネル | `development.pressureByUse`, `vacancyByUse` | あり | 用途の並び順（R, C, I, O）を要確認。需要パネルの理由文はモック |
| 財政パネル：税率 | 用途別スライダー | コマンド `financeTax`、`finance.taxRates` | あり | 用途別の税収見込みは本体の値の有無を要確認 |
| 財政パネル：予算 | 部門別の予算スライダー | コマンド `financeFunding` | あり | 部門の区分を要確認 |
| 財政パネル：市債 | 発行・繰上返済 | コマンド `financeDebt`、`principal`, `interest`, `termYears`, `debtService` | あり | |
| 財政パネル：政策 | オン・オフ | コマンド `financeCitizenPolicy` | あり | 政策の一覧と効果の文言はモック |
| 鉄道の運行管理：運行系統 | 種別、間隔、編成数、運賃、運行・休止 | コマンド `railService`、`rail.services[{type, headwayMinutes, trainsets, fare, state, load, riders, operatingBalance}]` | あり | |
| 鉄道の運行管理：路線一覧 | 路線と停車駅の一覧 | `rail.line`（編集中の1路線のみ） | 一部 | 全路線の一覧が必要 |
| 新しい路線を作成 | 建設ツール | コマンド `railLine` | あり | |

## 本体側に追加が必要なもの（優先順）

1. **インスペクターの値に数値と状態を持たせる**：`rows` が文字列のみのため、色分けやバー表示ができない（例：`{label, value, number, unit, tone}`）。
2. **フィードに対象の位置・ID を持たせる**：Advisor やニュースから「その場所を調べる」導線が作れない。
4. **道路区間の交通量の時系列**：時間帯別グラフに必要。不要と判断するなら、グラフを外して混雑率だけにする。
5. **公共サービス別のインフォビュー**：消防・警察・医療・教育を個別に見たい場合。
6. **スマートゾーニングのプリセット CIO / CI / CO**（v3）。
7. **全路線の一覧**（v3）：運行管理画面の「路線」タブに必要。
8. **元に戻す操作の状態**（v3）：戻せるかどうかと操作名。

## 要確認（仮定を置いた箇所）

- `tone` の数値の並び（`ui::NotificationSeverity` の定義）
- tick から日付への換算規則
- 人口と日付（日）のトップレベルのフィールド名
- インフォビュー切り替えと建設ツール選択のコマンド名

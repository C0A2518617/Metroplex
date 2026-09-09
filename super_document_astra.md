# Metroplex 全体棚卸し・9.99 USD製品評価

監査日: 2026-09-06 / 評価対象: 現在の作業ツリー / 作成: Astra

追補: 同日、[Claude版棚卸し][claude]を現行コードと照合して反映。内部基盤と通常プレイ機能の区分を訂正し、起動・終了・復元失敗・鉄道需要の接続等を追加した。採否と訂正理由は第13節。

## 1. 結論

**9.99 USDに見合う製品になる材料は十分ある。ただし、現状を完成した製品版として販売する判断は保留する。**

弱点は機能数の不足より、操作と実際の結果の一致、初回体験、通常ゲームにおける鉄道投資の長期バランスにある（需要・会計の接続は2026-09-07に実装）。道路・鉄道・土地開発・財政・人口・公共サービスまで実装され、列車前面展望や日本的な駅周辺の景観もある。小規模都市ゲームとしては十分広い。初回監査で確認した配布不足、未接続の市債操作、最終save検証、終了時の進捗保護、素材台帳はP0-01〜03とP1-01で解消した。通常起動はタイトルで待機し、通常の新規都市と選択式チュートリアルを分離済み。Creditsも制作者・素材・依存・版情報を表示する正規画面へ接続した。

**追補で重要度が増したのは鉄道と都市経営の接続である。** 実際に動く列車、駅、編成・運行管理はあるが、通常ループの乗客数は容量・頻度からの簡易式で、別に実装された交通手段分担モデルは接続されていない。「鉄道によって成長する都市」を現在の完成機能として扱うには不足があり、可視化だけでなく需要・会計・開発への接続を確認する必要がある。

推奨する製品の約束は、既存の方針を絞った次の内容である。

> 日本の鉄道沿線の街を育て、税と公共サービスの効果を確かめ、自分の列車の前面から眺められる都市シミュレーション。

人口1,000万人、全交通機関、汎用アセット編集環境の広さを最初の購買理由にするより、**「初めての街が動く → 自分の鉄道が走る → 駅周辺が発展する → 保存して翌日も続けられる」**を完成させる方が9.99 USDの納得感に直結する。

| 判断対象 | 判定 |
|---|---|
| 機能量として9.99 USDを狙えるか | はい。単純な機能追加を最優先にする必要はない |
| 現状の作業ツリーをそのまま正式販売できるか | 推奨しない。P0は解消したが、販売導線・実需要鉄道・実UI受入に関係するP1が残る |
| 早期アクセスなら問題を省略できるか | できない。配布・保存・表示の誠実性・素材の配布根拠は必要 |
| 推奨する次の作業 | 新機能を増やす前に、本書のP0/P1チェックリストを順番に実施 |
| 価格を下げれば解決するか | 解決しない。起動・保存・機能の実在性は価格に関係する基礎品質 |

## 2. 前提、対象範囲、証拠の読み方

- 9.99 USDはWindows 11 x64向け・シングルプレイ・買い切り本体価格とする。macOS環境はあるが今回の販売対象・受入範囲には含めない。月額課金や追加DLC代も含めない。
- 2026-09-06の方針確認により、正式リリースまでの開発版セーブ互換は保証対象外とする。リリース候補内のround-tripと、リリース後に互換を維持するための版契約は必要。
- 未保存都市から離れる場合は「保存して続行／保存せず続行／キャンセル」の3択を採用する。
- 想定購入者は、街づくりと日本の都市・鉄道の観察を楽しむ一般プレイヤー。開発ツールの利用者ではない。
- リポジトリ直下、`engine`、`game`、`workplace`、`tools`、`scripts`、`tests`、`assets_source`、`docs`、CMakeと配布処理を横断して調べた。重要経路のコード読解と既存テストによる棚卸しであり、全行の形式検証ではない。
- 基準HEADは `3472c5d8ef07aa47c872418e7d4e34dac29ba7b7`、ブランチは `codex/asset-builder-phase1`。開始時点から多数の変更済み・未追跡ファイルが存在した。**HEADだけでは今回評価した実装を再現できない。**
- 初回棚卸し後、P0-01〜03、P1-01〜02、P1-03の技術受入部分に加え、タイトル画面から選ぶ3コースのチュートリアル導線についてコード、保存形式、テスト、既存ドキュメントを更新した。作業ツリー全体は未コミットである。
- Pythonはすべて`python3`、ビルドは指定どおり`web-ui-release`を使用した。
- `README`や既存完了報告の「合格」は過去記録として扱い、今回の実装・観測に優先させない。機能名やenumが存在するだけではプレイヤー向け完成機能に数えない。

| 記号 | 意味 |
|---|---|
| 実測 | 今回コマンド実行または生成画面で観測した |
| 確認 | 現行コードで処理・接続・欠落を確認した |
| 候補 | 条件付きの不具合／リスク。異常を実機再現したとは限らない |
| 未検証 | 販売判断に必要だが今回の検証範囲に含まれない |
| 提案 | 現状の欠陥断定ではなく、価格価値を高める設計判断 |

特に未検証なのは、人が実UIで行うStandard開始から鉄道開業までの6条件通し操作、初見5人の学習性、最低スペックPC、2時間以上の通常プレイ、満杯ディスク／アクセス拒否での保存、実際のSteamインストール、Steamバックエンド設定、全輸入素材の原本証憑である。これらを「実装がない」「必ず失敗する」とは扱わない。

## 3. 8観点評価

5点は対象価格で安心して推奨できる、3点は価値があるが製品上の弱点が残る、1点は成立が難しい状態。点数は監査者の製品評価であり、コード完成率、障害発生確率、売上予測ではない。

| 観点 | 評価 / 5 | 強み | 価格に対して弱い点・判断根拠 |
|---|---:|---|---|
| 機能 | 3.0 | 道路、4主用途とMixedの開発、電力・上下水、公共、財政、鉄道、セーブ | ごみ・通信・多モード交通・広域物流は内部基盤。通常配置できる供給施設は3種。鉄道の実需要・会計接続が弱い |
| UX | 2.0 | 建設トレイ、配置プレビュー、取消、診断、履歴グラフ、前面展望 | HUDの数値が詰まる。多くの機能に対して、次の行動・失敗理由・効果までの時間の整理が弱い |
| 性能 | 3.0 | 集約モデル、LOD、空間索引、差分描画、DX12 instancing。今回の50K測定に余力 | Web UI無効の測定。最低PCの証明なし。FPS指標と実時間平均が乖離。長い停止・保存・高倍率は別評価が必要 |
| 安定性 | 3.0 | CTest 36/36、保存互換、最終read-back、backup保護、Easy/Normal/Hardの別プロセス再開 | WebView非同期失敗時の復帰、最低PCと長時間の安定性は未確認 |
| 保守性 | 2.0 | サブシステム別の境界、明示的な永続状態、CMake、UI型検査 | 18,081行のmain、巨大fixture、React／旧JS／native UIの並存、古い完了文書 |
| セキュリティ | 2.5 | ローカルorigin検査、ReleaseのDevTools無効、保存ID方式、内部データの上限・検証 | 自作JSON抽出、メッセージのバイト上限欠落、ナビゲーション制限不足、保存読込の大きな先行確保 |
| 差別化 | 2.5 | 日本の駅周辺景観＋都市政策＋実列車前面展望の組合せ | 鉄道が都市を育てる因果は通常ループへの接続も未完了。fixtureの魅力を新規都市の遊びへ移す必要がある |
| オンボーディング | 4.0 | タイトルから任意に選ぶ3／7／12段階、正本状態の段階チェック、解禁進捗、コースを含む部分進捗保存、日英locale契約、3難易度の技術通し受入 | 人による実UIの6条件通し操作と初見5人試験は未完了。機能別の中級短編は未実装 |

P1実装完了後のエンジニアリング完成度は約4.0/5。配布・保存・素材・WebView障害復旧・鉄道需要会計・通常UI・診断まで、9.99 USD候補として必要な内部実装と自動受入を揃えた。最低対象PC、物理150% DPI、初見5人という外部リリース判定は未実施であり、発売可否の最終認定はその結果を待つ。

## 4. 現在実装済みの機能一覧

「実装」はソースと接続箇所の確認を指す。全操作のUX合格を意味しない。

| 分野 | 実装済みの内容 | 到達点／制限 | 主な関連ファイル |
|---|---|---|---|
| 起動・メニュー | Continue / New Game / Load Game / Tutorial / Settings / Credits、ポーズ・終了の画面とcommand | 通常新規都市はチュートリアルなし。Tutorialから専用都市と3コースを選択。Creditsは制作者・素材・依存・版情報を表示 | [main][main]、[player_ui][pui]、[menu][menu] |
| モード・難易度 | Standard / Sandbox / Demo、Easy / Normal / Hard | 資金・費用・猶予・解放に接続。Demoの時間上限はシミュレーション時間 | [game_session][session]、[game_session.h][sessionh] |
| 都市進行 | 5マイルストーン、6型の目標、解放判定 | 解放報酬はSettlementとTownに集中。以降の目的づけは薄い | [game_session][session] |
| 失敗と復旧 | 財政警告、危機での一時停止、難易度別猶予 | 存在するが初見で復旧できるかは未検証 | [game_session][session]、[municipal_finance][finance] |
| イベント | 景気後退、好況、インフラ事故、道路障害、交易機会の発生処理 | enum上の全イベントが発生するわけではない。履歴・再発抑制あり | [game_session][session]、[advisor_news][advisor] |
| チュートリアル | タイトルから「基本操作」3段、「都市基盤」7段、「はじめての都市」12段を選択。完全版はカメラ→道路→住宅ゾーン→電力→上水→下水→最初の住民→調査→情報→財政→公共→鉄道 | 通常新規都市では自動開始しない。電力・上下水は施設／管線／実接続、住宅は着工／完成／初住民を確認。コースとRail部分進捗を保存し、段階数・完了文もコース別。本文・チェック・hintの日英locale契約は自動検査済み。人による実UI通しは未実施 | [tutorial][tutorial]、[game_session][session]、[runtime][runtime]、[tutorial locale test][tutoriali18ntest] |
| 地形・水域 | sparse heightfield、複数地形設定、地形編集、Undo/Redo、水域・水文、地形と道路の依存更新 | 本格的な災害ゲームを意味しない | [terrain_heightfield][terrain]、[terrain_edit][tedit]、[hydrology][hydro] |
| カメラ・景観 | 広域ズーム、パン、回転、昼夜、列車前面カメラ | 自動車運転ゲーム相当の操作は確認していない | [main][main]、[rail_vehicle_runtime][railvehicle] |
| 道路建設 | 階層道路、曲線、接続・交差点、勾配、高架等の構造、更新、撤去、プレビュー | 複雑な地形・交差点の通し検証は必要 | [road_tool][roadtool]、[road_network_source][roadsource]、[road_upgrade][roadupgrade] |
| カスタム道路 | Corridor定義、断面要素、登録、配置、保存互換 | 高度利用／制作機能。初心者必須機能にしない | [road_builder][roadbuilder]、[corridor_definition][corridor] |
| ゾーニング | 住宅・商業・工業・オフィス、Mixed、密度指定、塗り・範囲・Fill、道路沿い区画 | Mixedは別用途に接続。一方、観光・倉庫・先端産業のラベルは用途別経済を保証しない。密度は間口等へ影響するが高さの直接指定ではない | [ZonesTray][zonestray]、[zoning_placement][zoning]、[zoned_parcel_bridge][parcelbridge] |
| 建物成長 | 着工、建設期間、占有、用途別開発、再開発、敷地適合 | 人口fixtureを生成できることと自然成長の面白さは別 | [building_development][development]、[parcel_building][parcel] |
| 建物・施設の見た目 | 43の組み込みgrowable定義、用途別メッシュ、公共・ユーティリティ施設、敷地小物、fallback | 43個がすべて独立した美術作品という意味ではない。手続き生成・共通形状を含む | [growable_buildings][growables]、[civic_facility_render][civicrender]、[utility_facility_render][utilityrender] |
| 人口・雇用 | 人口・世帯・年齢帯、人口LOD、移住、雇用接続 | 集約モデル。100万人を個人100万体で追跡しない | [chunk_world][world]、[population_lod][poplod]、[migration_feedback][migration] |
| 経済・物流 | 集約生産、需要、交易、AggregateGoodsFlowと外部gateway | 港・空港等のLogisticsSystemは別の内部／テスト基盤で、通常mainからの呼出なし。全荷物の個別追跡でもない | [aggregate_economy][economy]、[goods_flow][goods]、[logistics_system][freight] |
| 住宅・地価 | 住宅容量、空室、価格・家賃、地価、用途別市場・投機／ストレス | 高度だが因果をUIから読み解く負担がある | [residential_housing][housing]、[land_value][landvalue] |
| インフラ | 電力網、上水・下水網、供給施設、到達性と容量の判定 | 通常配置は石油発電所・給水塔・下水処理場の3種。ごみ・通信を含むUtilitySystemは内部／テスト基盤。全施設モデルが通常配置可能ではない | [BuildTray][buildtray]、[player_ui][pui]、[power_utility][power]、[water_utility][water]、[utility_system][utilities] |
| 公共サービス | 消防、警察、医療、教育、施設容量と到達範囲、成果ストック | 予算即変更と長期成果を区別 | [civic_services][civic]、[civic_outcomes][outcomes] |
| 財政・政策 | 用途別税率、4公共予算、所得別医療利用料・生活支援、経常予算と今月実績、現金・債務・準備金、遅延反映、市債発行・繰上償還・借換え | 「予算・方針」は税収・運営費・定期返済の月次見込み、「今月の収支」は月初／現在／月末予測、建設・借入・繰上償還・準備金移動、前月実績を表示。建設費は配置時に現金決済され、経常赤字へ混入しない。医療利用料は所得別の受診控えと実収入、生活支援は対象人口に応じた支出と所得別可処分所得へ接続 | [municipal_finance][finance]、[aggregate_economy][economy]、[main][main]、[legacy/app.js][legacy] |
| 交通需要 | OD、経路探索、渋滞、通勤負担、到達性、交通結果の経済への入力 | 道路上の演出車両数と交通量は同一ではない | [network_assignment][assignment]、[transport_demand][demand] |
| 交通手段選択（内部基盤） | MultimodalTransportSystemに道路／鉄道の分担、駅・路線指標、運賃等を実装 | `ActiveTravelModeCount = 2`だが通常mainで生成・更新されない。プレイヤー機能としては未接続。Bus等のenumも実装済みと数えない | [multimodal_transport.h][multimodal]、[core simulation tests][coretests]、[main][main] |
| 鉄道建設 | 単線・複線、高架・地下、駅、車庫、更新、接続と勾配検査 | GUIの通常／快速路線まで接続。自由時刻表・高度信号編集の完成は確認していない | [rail_network][rail]、[station_builder][station]、[rail_upgrade][railupgrade]、[transport/catalog][transportcatalog] |
| 鉄道運行 | 停車駅順で開業、路線内の各駅停車・快速・急行、種別別の編成・停車駅・運賃、路線／種別削除、列車位置・停車・閉塞・折返し、頻度・待ち時間指標 | 建物人口・雇用から需要を作り、徒歩圏、経路、頻度、容量、運賃を反映。駅別乗降と積み残し、運賃収入・運行費を通常財政へ接続済み | [rail_network][rail]、[rail_line_builder][railline]、[rail_vehicle_runtime][railvehicle] |
| 行政・広域（内部基盤） | 自治体ID、領域、広域流動、協定等の内部モデル | RegionalSystemは通常mainからの呼出なし。通常都市の単一自治体と、テストされた複数自治体モデルを区別 | [regional_system][regional]、[core simulation tests][coretests]、[main][main] |
| 調査・データ | 対象選択、診断overlay、財政／人口／地価等の履歴、基準月比較、政策変更注記 | 保存される実履歴。CSV読込・任意計算式追加の表示は実装済み機能に数えない | [inspection][inspection]、[data_visualization][dataviz]、[legacy/app.js][legacy] |
| 通知・助言 | 都市feed、未読管理、重要度、原因・対策表示 | 内部指標を行動へ翻訳する品質に改善余地 | [notification_center][notifications]、[advisor_news][advisor]、[runtime.js][runtime] |
| 保存 | 都市ID、都市別手動保存、3世代autosave、bak回復、過去形式の読込、終了確認 | 最終コンテナのflush/close/read-back、backup保護、異常系回帰を実装。Rail section v11で駅内edge識別、車両仕様、路線ID、運賃も保持 | [save_manager][savemanager]、[city_save][citysave]、[world save][worldsave]、[save compatibility][savedoc] |
| 設定・言語 | 解像度等の設定保持、品質、VSync、FPS制限、カメラ速度、音量、autosave、日英UI、UI密度3段階 | 言語・UI密度はWebのlocalStorage系。UI密度は任意の文字倍率や包括的アクセシビリティと同義ではない | [settings.h][settings]、[localization.js][i18n]、[legacy/app.js][legacy] |
| 音 | XAudio2、環境音、距離・方向、車輪／モーター／走行・橋梁音、踏切音 | BGMの6枠は意図的に無音。今回聴感評価は未実施 | [audio_system][audio]、[AUDIO_RUNTIME][audiodoc] |
| アセット制作 | 建物・駅・列車・道路等の制作、検証、preview、publish、CLI、独自形式 | 制作者向けの強み。ゲーム本体の第一印象へ過剰に持ち込まない | [asset_builder][assetbuilder]、[asset_command][assetcommand]、[published_asset_catalog][assetcatalog] |
| 検証基盤 | CTest、Vitest、型検査、DX12 smoke、固定都市・夜景capture、性能計測、保存probe、Standard通しprobe | 3難易度の正本system経路と別プロセス再開を確認する。実WebViewクリックと初見の学習性は代替しない | [CMakeLists][cmake]、[package.json][packagejson]、[verify_head][verifyhead]、[Standard受入][standardacceptance] |

`game/*`はREADME中心で、実装の主な所在地は`engine/*`と`workplace/*`である。ディレクトリ名だけでゲーム層が独立していると判断しない。

追補: 公園・広場・緑道はfixture景観にあるが、調査した通常建設トレイとcommand経路に専用のプレイヤー配置機能はない。温存された描画資産を活用する余地はある。ただし配置、費用、サービス／地価効果、撤去、保存まで必要なので「モデルがあるから接続はすぐ終わる」とは見積もらない。

## 5. 今回の検証結果と限界

### 5.1 ビルド・機能テスト

| 実行 | 結果 | 証拠 |
|---|---|---|
| `build.bat test` | web-ui-release構成・全ターゲットの増分ビルド成功。Web UI検証成功。CTest **36/36**成功 | [P1-03 build/test log][p103build] |
| `workplace/ui`で`npm.cmd run check` | TypeScript、旧JS構文検査、Vitest **14ファイル55テスト**成功。実プレイ指摘後のチュートリアル誘導、ポインター復旧、鉄道運行状態UI契約を含む | [tutorial locale test][tutoriali18ntest]、[runtime][runtime] |
| Standard New Game技術受入 | Easy / Normal / Hardを作成processと検証processに分け、全条件PASS。人口850 / 1,000 / 1,200、実収入、Settlement、3インフラ、2駅、車庫、運行路線、tutorial完了、save hashを記録 | [受入結果][p103report] |
| portable package再作成・検査 | required 31件、texture provenance 45件、save/load self-testを含めPASS | [P1-03 package log][p103package] |
| `python3 scripts/verify_head.py --output out/astra_audit_verify_head` | PASS。人口50,000、建物1,085、空地219、雇用容量34,000、道路656 | [fixture結果][verifylog] |
| 50K Web UI付き画面生成 | PNG出力成功、1920×1080、目視確認 | [今回のゲーム画面][capture] |
| CTestの夜景capture | 昼夜差、明示20:30との一致、capture中の入力分離テストを含め成功 | [CTest詳細][ctestlog] |

今回は既存のビルドディレクトリを利用した。新規PC・空の依存キャッシュからの再現性は保証しない。36件はCTestターゲット数、39件はUIの個別テスト数であり、同じ単位ではない。

### 5.2 性能

検証PC: Ryzen 9 3900X（12C/24T）、RTX 3080、OS認識RAM約31.9 GiB。GPUドライバは`32.0.16.2002`。最小要件PCとは扱わない。

共通: `build/web-ui-release/bin/metroplex.exe`、Release、Medium（`graphics=1`）、VSync off、平坦地形、warmup 60フレーム。実際のログの描画サイズは**1920×1050**であり、1080p完全一致の性能値ではない。

| 条件 | フレーム / 実時間 | ログのfps | 実時間平均: frames÷wall | ログのfps_1p_low | simulation / wall |
|---|---:|---:|---:|---:|---:|
| synthetic 50K steady | 300 / 1.06816秒 | 399.03 | **280.86 FPS** | 86.26 | 1.030 |
| synthetic 50K建設中 | 300 / 1.14060秒 | 473.71 | **263.02 FPS** | 82.05 | 3.989（設定x4） |
| playable 50K、30秒 | 12,900 / 30.0002秒 | 635.81 | **430.00 FPS** | 89.12 | 0.865（設定x1） |

証拠: [steady][perfsteady]、[建設中][perfburst]、[playable 30秒][perfplay]。

読み方に注意が必要である。

1. `main.cpp:2421`付近でperf capture時は原則Web UIを無効にする。したがって**React/WebViewを含む通常操作の性能証明ではない**。前面展望demo等に例外がある。
2. `main.cpp:17569`付近はフレームごとの`1/dt`を足し、`17687`付近で平均している。これは実時間の平均FPSより高くなる。今回の635.81 FPSをそのまま「30秒間635 FPS」と宣伝してはいけない。
3. `fps_1p_low`はFPS配列の1パーセンタイルであり、「最も遅い1%のフレーム時間平均の逆数」とは異なる。比較時は指標定義を揃える。
4. カスタムの`--perf-scenario=astra-*`名は出力時の許可名に含まれず、ログには`scenario=static`となる。上表は人口／建設引数で条件を区別した。既存の標準シナリオ結果と混同しない。
5. 300フレームは約1秒。建設中の全寿命や長期的な引っ掛かりの証明ではない。今回の30秒測定も1都市月（120秒）未満。
6. playable測定ではx1のシミュレーション進行が実時間の86.5%だった。原因は未確定。起動後処理、tickの追いつき制限、停止、測定境界を切り分けるまで正常／性能不足の断定はしない。
7. GPUバッファ量はプロセス全体のRAM/VRAMではない。WebView子プロセス込みのメモリ、保存時のピーク、1M/10Mでの性能は今回未測定。

従って「このPCで50Kの描画に余力がある」は支持できるが、「最低PCで完成UI付き120 FPS」「1,000万人で安定」「建設の1% low問題は完全解消」は支持できない。

### 5.3 画面品質

[実機キャプチャ][capture]では駅を軸とした密度の変化、線路、住宅・業務地区を確認できる。安価な街づくり作品として成立する視覚的な土台がある。

一方、上部HUDで電力・上下水の`100/200%`などが近接し、比率の意味が読み取りにくい。左下の都市名が省略され、資金表示もパネル幅に対して窮屈である。起動案内には`WebView UI`という実装名が出る。俯瞰では区画・空地・道路格子の反復も目立つ。

これは「画面が表示されない」問題ではなく、**既に描けるものを購入者が理解しやすく見せる品質**の問題。固定のストア用カメラで美しく撮れることだけを受入条件にしない。

### 5.4 P0追補実装の検証

- 指定どおり`web-ui-release`で再構成・全target build・Web UI検査・CTestを実行し、30/30合格。[追補build/testログ][p0build]
- 非Web UI presetをpackage入力にすると拒否され、`web_ui/runtime.js`を一時的に欠落させた負例でもpackage検査が失敗することを確認。
- packageを別cwdから起動し、WebView2 Runtime検出とpackage内`web_ui/final.html`の読込、UI screenshot処理の正常終了をログで確認。[package起動capture][p0capture]
- 未確認だった効果音からのruntime派生を廃止し、決定的に生成する9本へ置換した。package検査は31必須ファイル、45 texture記録、9音源のSHA-256、notice、icon containerを確認して合格。[package検査ログ][p0package]
- packageを別cwd・空の`LOCALAPPDATA`で起動し、都市save self-testと別プロセスの`--validate-save`が合格。[package saveログ][p0savelog]
- PE importを確認し、Visual C++ Redistributableへの動的依存を静的runtime化で除去した。残るimportはWindows 11のsystem DLLのみ。
- 保存先を排他lockした置換失敗と、親pathが通常fileで書込不能な場合を回帰テスト化した。失敗通知、一時物の除去、正常backup復元を確認。

この検証は対象環境のWindows 11 Pro x64上で空のユーザープロファイルを使ったもの。物理ディスクを満杯にする破壊的試験の代わりに、作成不能pathと排他lockで同じ失敗契約を検証した。

## 6. 致命的な不足とバグ／リスク候補

### B01 / P0: 配布スクリプトが現行製品を梱包しない【解消】

[package_release.ps1][packaging]は既定で`build/release`を選び、exe、shader、旧MTX、texture、icon等をコピーする。現行アプリが読む`web_ui/final.html`とReact bundle、`assets/audio`、material、model等を現行ステージ内容と同じ形で収集する処理がない。`-BuildDir build/web-ui-release`を渡すだけではコピー項目が増えない。

[validate_package.ps1][packagevalidate]もWeb UIを必須にしていないため、現在の主UIを欠いたパッケージが検査を通り得る。アプリ側の参照先は[main.cpp:2540][main2540]。Web UI初期化に失敗するとnative fallbackへ行くので、全環境で即クラッシュするという意味ではないが、開発中に評価している製品と配布物が一致しない。

配布スクリプトには、自由な`OutputDir`を検証せず再帰削除する処理もあった。初回監査ではこのスクリプトを実行していない。安全な出力先検証と、一時ステージへの生成を修正対象に含めた。

追補実装では既定と設定検査を`web-ui-release`へ固定し、build staging済みのWeb UI、shader、audio、building、material、texture、project、geodata、modelと各noticeを選択梱包するよう変更した。出力削除範囲もrepoの`out`直下へ制限した。配布検査は必要ファイル、texture台帳、生成音源hash、開発cache、noticeを確認する。生成したpackageのexeを別cwd・空のユーザープロファイルから起動し、WebView2がpackage内`web_ui/final.html`を読み込むこと、UI capture、save/loadを別プロセスで完了することを確認した。さらにMSVC runtimeを静的リンクし、PE importから`MSVCP140`／`VCRUNTIME140`依存が消えたことを確認した。Windows 11 x64を今回の対象環境としてP0-01を完了とする。

### B02 / P0: 保存最終段の検証不足と、保存失敗後の画面離脱【解消】

[city_save.cpp:33][citysave33]の`save_city`は部品を生成し、最終`.tmp`を書き、`flush/close`後の結果確認・最終コンテナ読込検証をせず`replace_atomic`へ進む。部品側の検証があっても、最終ファイルの遅延I/O失敗を保証しない。

`replace_atomic`は存在するprimaryをそのまま`.bak`へコピーするため、primaryが壊れていてbackupだけが良好だった場合の退避保護も弱い。Windowsの`MoveFileExW`による置換は実装されているので、「atomic処理が一切ない」という評価ではない。

さらに[main.cpp:8071][main8071]とPauseMainMenuでautosaveの戻り値を捨て、タイトル画面へ移動する。保存不能時にプレイヤーが気付かず次の都市を開くと直前の進捗を失う可能性がある。ディスク満杯等の破壊的再現は未実施だが、戻り値を無視する経路は明確。

Claude版との照合で、**×／Alt+F4／ExitDesktopは別の未保存終了経路**であることも確認した。`MainQuit/PauseQuit/ExitDesktop`は[main.cpp:8046][main8046]で`WM_CLOSE`を送信する。[win32_window][window]には未保存確認を行う`WM_CLOSE`処理がなく、message loop終了後も保存するのはsettingsだけ。autosave後から終了までの変更が失われ得る。既存のautosave全体がないという指摘ではなく、終了直前の進捗保護がないという問題である。

追補実装ではWM_CLOSEをapplication callbackへ戻し、ゲームが有効なら保存／保存せず続行／キャンセルを選ばせる。タイトルへ戻る2経路も同じ処理を通し、保存失敗時は都市を閉じずにログとダイアログを出すよう変更した。判断処理は[leave guard][leaveguard]へ分離し、都市なし・取消・破棄・保存成功・保存失敗の全分岐を検査する。最終コンテナはflush/close結果とread-backを確認してから置換する。primaryが破損しbackupが正常な場合は、破損primaryで正常backupを上書きしない。破損primary＋正常backup、保存先の排他lock、作成不能な親path、強制終了相当の不完全tmp残存を回帰テスト化し、失敗時の一時物除去または無視と正常世代からの復元を確認した。`web-ui-release`のビルドとCTest 30/30、packageのsave/load self-testが合格したためP0-02を完了とする。

### B03 / P0出荷条件: 外部素材の配布根拠が未完了【解消】

[audio_sources/README][audiorights]自体が、公開配布前に全ファイルの著者・出典・配布権を記録するよう求め、`My Recording`タグだけでは根拠にならないと記載している。これは違法利用の断定ではなく、監査可能な素材台帳が不足している証拠である。

[THIRD_PARTY][thirdparty]にReact等の記録はあるが、配布用notice生成はTabler中心で、現行依存構成とずれている。音声・テクスチャ・地理データを出荷する場合は、実際に梱包するファイルと証憑を対応づける。外部で既に許可を得ているなら、その記録の整理で解消できる。

追補前の具体的な件数: [texture manifest][texturemanifest]のID 1〜30は`author=unknown`、`license=unspecified`の30件だった。所有者から全textureがChatGPT生成との申告を受け、ID 1〜30をOpenAI／ChatGPT-generated／project-generatedとして更新した。生成日時の詳細がないものは所有者確認日を記録した。

音源25本はファイル名が[効果音ラボの環境音一覧](https://soundeffect-lab.info/sound/environment/)と一致し、同サイトの[利用規約](https://soundeffect-lab.info/agreement/)と[FAQ](https://soundeffect-lab.info/faq/)は有料ゲームへの組み込みと改変を許可していることを2026-09-06に確認した。素材集・sampler等としての再利用提供、Content ID登録等は禁止されるため、用途も[音源台帳][audioprovenance]へ記録した。取得元を特定できない操作音・列車音8本は監査用sourceとしてのみ保持し、runtimeとpackageから除外した。代わりに[生成スクリプト][sfxgenerator]が外部音源なしで9本のPCM16効果音を作り、生成manifestとpackage検査が各SHA-256を照合する。これによりB03の出荷停止条件は解消した。

### B04 / P1: 市債・CSV・計算式の操作が実機能に見える【解消】

追補前の[legacy/app.js][legacy]は、市債発行・繰上償還・借換えをDOM上の固定データだけへ反映し、nativeへ指令していなかった。`csvAddEnter`と`dataAddEnter`もダイアログを閉じるだけで、HTMLの`hidden`属性は`.side-adds { display:flex; }`等に負ける可能性があった。

P1-01実装で、市債を`MunicipalBondState`の正本portfolioへ置き換えた。各銘柄はID、元本、固定年利、発行会計期、期間を持つ。5年・10年・20年の提示利率は財政リスクと期間premiumから算出し、発行は債務上限・利払い上限・期当たり発行上限を満たす全額だけを受け付ける。発行額は現金へ入り、利払い、余剰による元金返済、満期元金、赤字補填の借入も同じportfolioで会計処理する。選択銘柄の全額繰上償還と、現在の提示条件への借換えをnative commandとして追加した。

[final.html][html]から架空の銘柄、投資家需要、格付け数値、償還日を除き、native snapshotの発行可能額、債務上限、提示金利、財政ストレス、元本、利率、残存期間、償還予定を表示する。行はクリックとEnter/Spaceで選択でき、手元資金が足りない全額償還は無効になる。操作結果はnative側の成否codeを`aria-live`領域へ返す。portfolioは[world_save.cpp][worldsave]のMunicipalFinance section v4へ保存する。v3以前に総債務だけがある場合は復元時に互換銘柄へ移す。

CSV・カスタム計算式はまだ製品価値のある実装ではないため通常画面では公開しない。`[hidden] { display:none !important; }`を追加し、Edge実エンジンによる[p1_ui_audit.log][p1ui]で、市債欄が`grid`かつ可視、`.side-adds`が`none`かつ不可視、隠れたCSVボタンへfocusできないことを確認した。同じ検査で発行・償還・借換えの3 messageと銘柄のキーボード選択も確認した。[p1_build_test.log][p1build]では`web-ui-release`とCTest 30/30が合格し、市債model・command・world save v4の回帰を含む。[p1_package.log][p1package]で更新後package検査も合格したため、B04を解消とする。

2026-09-07追補では、建設費を月末支出として再計上していた会計を改めた。道路・鉄道・駅・車庫・公共施設・インフラは配置成立時に現金から一度だけ支払い、月次経常収支は税収から運営費と定期債務返済を引いた値とする。財政画面を「予算・方針」と「今月の収支」に分け、後者へ月初資金、現在資金、月末予測、建設費、市債発行、繰上償還、準備金移動、取引明細、前月比較を追加した。current/prior cash ledgerはMunicipalFinance section v6へ保存し、旧sectionの未決済建設費は読込時に一度だけ現金化する。必須`web-ui-release`のCTest 36/36、Web UI静的検査、TypeScript・JavaScript検査、Vitest 55/55が合格した。

### B05 / P1: 最初の生活成立までをチュートリアルで確認する【解消】

追補前の[tutorial.cpp][tutorial]は送電線／上水管／下水管の成功操作だけで各段階を完了し、供給施設、ネットワーク接続、住宅着工、完成、入居を確認していなかった。施設配置と管線配置も同じ`TutorialAction`だったため、片方だけで次へ進めた。

P1-02実装で、電力・上水・下水をそれぞれ「供給／処理施設」「管線」「実ネットワーク接続」の3条件へ分けた。[main][main]は有効かつ正容量の施設が有効な管線へ接続している事実と各件数を`ProgressMetrics`へ渡し、[session][session]はsimulation tickで正本状態を照合する。施設と管線の操作イベントは別enumとし、施設だけ、管線だけ、未接続の組合せでは完了しない。先回りして建設した設備も次のtickで現在状態から認識する。

従来の速度変更だけの段階は「最初の住民」へ変更した。住宅着工、完成済み住宅容量、人口1人以上を順に確認し、初住民が現れるまで次へ進まない。これは道路、住宅ゾーン、3インフラが実際に生活成立へつながった終端確認になる。チュートリアル文面は到達範囲と供給／処理能力を区別し、不足を各情報ビューで確認するよう案内する。

[final.html][html]と[runtime][runtime]には3条件のチェックリスト、simulation更新待ち、Settlement解禁進捗を追加した。[BuildTray][buildtray]のカテゴリと項目へ安定したdata IDを付け、施設段階は供給施設タブ／対象施設、管線段階は管線タブ／対象管線、接続確認段階は速度操作へ強調先が移る。公共施設と鉄道が未解放なら、人口または開発床面積でSettlementへ到達する必要と現在の進捗率を表示する。

[p102build][p102build]で必須`web-ui-release`、Web UI静的検査、CTest 30/30が合格した。[p102ui][p102ui]ではTypeScript、runtime/legacy JavaScript構文検査、Vitest 37/37が合格し、[tests][tests]は施設のみ・管線のみ・未接続、住宅着工／完成／初住民、解禁待ち、途中save/loadを回帰する。[p102package][p102package]で更新済みportable packageも検査合格。空のStandard New Gameを実UIで最後まで操作する製品受入はP1-03として引き続き実施する。

### P1-03: Standard New Game通し受入【技術受入完了・実UI／初見試験待ち】

[shipping probe][p103probe]へ、撮影用都市・Sandbox・Demo・特権fixtureを使わないStandard受入を追加した。Easy / Normal / Hardごとに空状態を確認し、道路、接道住宅ゾーン、独立した電力・上水・下水の施設と管線、接続、住宅着工・完成、初住民、実会計収入、Settlement、公共・Rail解禁、線路、異なる2駅、車庫、各駅停車、1編成、運行指標、チュートリアル完了を正本systemで成立させる。作成と検証は別processで行い、保存後にworld、roads、buildings、rail、sessionを再構築する。[受入結果][p103report]は3難易度すべてPASSである。

この受入により、駅付き都市を保存するとRail invariantで再読込を拒否する不具合を検出した。Rail edgeの`station_internal`、`station_id`、`station_track_index`が保存されていなかったため、[world save][worldsave]のRail sectionをv9へ上げて永続化し、v8以前はmigrationする。v2/v3 migrationを含む回帰と新しい別process再開が合格した。

[tutorial locale test][tutoriali18ntest]は道路から鉄道完了までの日本語／英語の本文、チェック、hintと、実行中の言語切替による即時再描画を検査する。[Standard受入手順][standardacceptance]には難易度×言語の6通り、開始・初住民・Settlement・運行・再開後の画面、ログ、初見5人の記録票を定義した。内蔵PNG captureはWebView overlayを含まないため、実UI操作の証拠には採用しない。

自動probeは正本systemの技術経路と永続化を保証するが、人のクリック経路、説明だけで迷わないこと、自然時間経過だけでのバランスを保証しない。外部の初見5人中4人が援助なしで最初の生活成立へ到達する条件を含め、P1-03全体の完了判定は保留する。また現在のrail利用値は既存の容量・頻度式であり、旅客OD・運賃会計との接続はP1-10に残る。

2026-09-06の実プレイ指摘では、カメラ説明がQ/Eをズームと誤記していたこと、小さいボタンの枠点滅だけでは誘導が弱いこと、財政等のwindowがtutorial cardを覆うことを確認した。Q/Eを水平回転へ訂正し、対象ボタンへ黄色の太枠、強い明滅、「ここを押す」矢印labelを表示する。cardは製品windowより上へ置き、window表示中は左上へ退避する。CameraとRailには段階checkを追加し、完了表示を45秒へ延長して雇用・黒字化・交通容量・公共サービスの次目標を示す。

同じ指摘で、Rail previewは長さと建物衝突だけを判定し、勾配・水面・所持金を本建設まで検証しないため、緑の「建設可能」から不成立になる経路があった。副作用のない`validate_track`を本建設とpreviewで共有し、WebViewのpointer capture喪失時にもreleaseをnativeへ送る。運行中の路線を選択するとgeneric 3D列車から誤って除外する不具合も修正し、実際にauthored列車を描画しているserviceだけを除外する。線路中央の暗色ribbonとpointの黒いplateを除去し、ballast・sleepers・左右2本のrailが読める表示へ整理した。路線画面は「運行中」を緑の主状態として強調し、操作ボタン「運行を休止」は警告色に分離した。必須`web-ui-release`の全buildとCTest **36/36**、Web UI check **43/43**が合格した。

続く実プレイでは、財政画面を開いた瞬間に「公共サービス」へ進み、開いた画面を説明しないことを確認した。Financeを「収支概要→税率→サービス予算→債務→閉じる」の5段階へ変更し、次のタブを直接強調する。途中で画面を閉じても公共サービスへ進まない。線路プレビューには実測最大勾配と20%上限を表示し、勾配超過時は地形整形または高架を案内する。複線中心を指したときの2.2mオフセットに対して1.5mしかなかったsnap半径を2.8mへ広げた。sampled curveは駅・分岐・急角度を境界に連続区間として1クリック撤去する。駅内edgeが通常描画から除外される結果失われていた接触線と架線柱を駅専用geometryとして追加し、停車編成は駅中心へ配置する。従来は全車を停車点の片側へ並べていたため、3両local駅でも約半編成がplatformからはみ出していた。

| 優先度 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件 |
|---|---:|---|---|---|
| P1（実UI指摘の即時改善） | 実装・回帰1–2人日 | 財政の理解、線路建設・撤去の予測可能性、鉄道景観と停車表現を改善 | [tutorial][tutorial]、[session][session]、[runtime][runtime]、[legacy][legacy]、[rail_network][rail]、[rail render][railrender]、[rail vehicle runtime][railvehicleruntime]、[main][main] | 財政5段階を順に完了。勾配値を表示。複線中心からsnap。曲線区間を1クリック撤去。地上・高架駅に架線。3両編成がlocal platform中心へ停車。`web-ui-release`全build、CTest、Web UI check合格 |

追加の実UI確認で、Financeの対象タブとtutorial cardが同じ左上領域を占有してクリック不能になること、Inspectionで上下水等の施設を選ぶと次段階の情報ビューが自動で開いていることを確認した。案内対象の画面座標を測り、対象が左ならcardを右、対象が右ならcardを左へ動かす。Inspection中は施設選択による診断overlayの自動表示を抑え、次のData Viewsを明示操作として残す。

さらに実UIで、Inspectionの「ここを押す」が虫眼鏡ではなく建設ボタンへ出る誤設定、Rail tutorialが各段階とも同じ鉄道ボタンしか示さないこと、路線作成が「各駅停車」という建設物を選ぶ操作に見えること、急角度のpointで編成が折れ重なることを確認した。Inspection targetを実際の虫眼鏡へ修正した。Railは「複線カード→駅タブ／ローカル駅→車庫→路線タブ→新しい路線を作る→3D画面の水色停車ポイントを2駅→開業して運行開始」まで、正本のsubstepと路線編集中のstop数に合わせて本文と強調対象を切り替える。路線画面はLocal Serviceの物品カードを廃止し、操作目的を示す大きな開始ボタンへ変更した。

通常の線路建設では既存線への52度超の接続を`SharpAngle`、sampled curveと複線offsetの最小半径20m未満を`CurveTooTight`としてプレビュー段階で拒否する。長い自動接続はBezier handleを最大24mへ伸ばし、制限追加だけで通常の曲線を不必要に狭めない。Anarchyでは従来どおり制約を無視できる。これにより新設線で画像のような車両の折れ・重なりを作りにくくする。既存セーブ内の急曲線を自動改変はしない。

| 優先度 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件 |
|---|---:|---|---|---|
| P1（Rail onboarding・線形品質） | 実装・回帰1–2人日 | 初見プレイヤーが路線開設まで迷わず進み、極端なpointでの車両崩れを予防 | [tutorial][tutorial]、[runtime][runtime]、[transport tray][transportcatalog]、[rail network][rail]、[main][main]、[Web UI tests][tutoriali18ntest]、[core tests][tests] | 調査誘導が虫眼鏡を指す。Rail各段階が実操作を指す。「各駅停車」物品カードなしで路線開始可能。2駅選択と開業を明示。20m未満の曲線と52度超接続を通常建設で拒否。`web-ui-release`全build、CTest、Web UI check合格 |

現在の検証結果は必須`web-ui-release`全build、CTest **36/36**、Web UI check **54/54**である。停車編成の左右端が停車点から31m以内に収まり、駅単体meshにも線路用高所geometryが存在し、3分割された連続線路を中間edgeから1回で全撤去できることに加え、直線・半径20m・半径10mの曲率判定、Rail tutorialの全target selector、Web選択詳細パネルの契約を回帰検査する。
さらに`--ui-screenshot-view=selection`で住宅建物を選択した製品Web UIを決定的に再現する。詳細は総合評価、利用率・建物状態・インフラの要約、問題の原因と対策、基本情報・利用状況・経済・接続立地の順に整理した。用途に存在しない0/0項目を隠し、面積・住宅戸数・雇用定員へ単位と意味を付け、内部IDは折りたたむ。情報ビュー導線は詳細値より弱い二次操作とし、日本語表示と縦スクロールを実画面で検証する。建物は保存済み`variation_seed`、用途、規模、地区から「ニューパレス大町」「大町物流センター」のような固有名を決定論的に生成し、見出し下へ「住宅 · 大町 金満通り13番地」形式の住所を出す。道路も線形・位置・道路種別から「高砂通り」「中央大通り」のような名前を生成し、同一直線上の区間と再読込で名前が揃う。道路名は現時点ではプレイヤー編集値ではなく表示用の決定論的名称である。

2026-09-06の追加実プレイで、終端駅へ進入中の編成だけ先頭車と後続車が重なり、停車・折返し確定後に直る現象を確認した。車両中心を編成offsetから求める処理が路線端を越えた全offsetを同じ端点へclampしていたことが原因である。端点の接線方向へ超過距離を延長して車間を維持し、停車用配置へ切り替わる前後の飛びと重なりを除去した。回帰検査は路線始端より1mおよび30m後方でも異なる正しい座標を返すことを確認する。

Rail tutorialは初見時の空間計画をしやすくするため、「駅2つ→車両基地→駅・車庫の接続口を複線で接続→新しい路線を作る」の順へ変更した。本文、checklist、強調対象、正本の進行判定、英語訳を同じ順序へ揃えた。先に線路を作った場合も実績flagを保持し、必要条件が揃うと該当段階まで進む。

虫眼鏡で公共設備を選ぶとInfoViewへ移る挙動は、[main][main]に公共設備種別からPower/Water/Sewage診断overlayへ強制遷移する分岐があったためである。一方、通常建物・道路・駅等の詳細はnative inspector用`management_rows`にしか出力されず、製品版WebViewではnative UI全体を非表示にしていた。今回、この強制遷移を廃止し、建物、区画、道路、駅、車庫、公共・インフラ施設、自治体のinspection modelをWeb snapshotへ追加した。右側パネルは「対象が何か」「健全か」「なぜか」「何を直すか」の順で読めるよう、総合評価と主要3指標を先頭に置き、詳細を基本情報・利用状況・経済・接続立地へ分類する。住宅戸数と雇用定員の意味、面積単位、築年数の都市時間換算を明示し、用途外の0/0値と内部IDを主表示から外す。×の隣に「分析」切替を追加し、選択を保ったまま、需要、周辺空室率、供給予定込み空室率、開発圧力、事業性、旅客・鉄道・貨物アクセス、電力・上水・下水信頼度、インフラ余力、公共サービス品質、税負担、建設費、内部IDを確認できる。通常は標準表示、切替状態は端末へ保存する。対応InfoViewは詳細内の二次ボタンから開き、閉じる操作はnative選択も解除する。

ゾーニング選択時の既定塗り方は、Web trayだけでなく正本native placement toolも`Fill`へ変更した。道路沿いの連続領域を1クリックで指定でき、BrushとMarqueeは選択肢として残る。

追加の鉄道景観確認では、建設ツールの複線が内部的には平行な2本のedgeであり、各edgeが架線門型柱を独立生成していたため、同じ場所へ2組の柱が並んでいた。平行線の中点関係から相手線を求め、小さいedge ID側だけが複線全体を跨ぐ門型柱を生成する。接触線は各線の走行中心上へ1本ずつ残す。レールと枕木は平面quadから高さを持つprismへ変更し、近景でレール頭部と枕木の厚みが読めるようにした。

列車だけFPSが低いように見えた原因は、renderer全体のFPSではなく、列車meshの位置更新が固定simulation tickの20 Hzに限られていたことである。描画時にfixed tick内の経過率を使って各車両を補間し、停止中・信号待ちでは補間しない。補間中も道路車両と踏切meshを毎frame作り直さないよう別cacheへ分離した。正本の列車状態、運行判定、save内容は20 Hzのまま維持する。

駅の調査判定は中心半径3mから、向きを考慮した駅敷地全体へ変更した。ホーム、上屋、駅舎のいずれを押しても駅を選択できる。駅建設は道路沿いへ向きと位置をsnapし、確定時にもpreviewの座標を使う。道路接続がない配置は理由を表示して拒否する。インフラ施設の選択名は汎用の「インフラ施設 N」を廃止し、「浄水場 N」「下水処理場 N」「石油発電所 N」「埋立地 N」「焼却場 N」と実施設種別を見出しにする。

駅舎は既存のホーム上屋、跨線部、切符売場、入口庇、ベンチ、駅標を持つが、都市カメラでは駅を識別する輪郭と駅名表示がまだ弱い。道路側入口の存在感、駅名サイン、地方駅と中央駅の外観差、夜間照明をP2のアート改善として残す。これは選択判定・道路snapの機能修正とは分けて評価する。

| 優先度 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件 |
|---|---:|---|---|---|
| P1（編成端点・Rail tutorial順序） | 実装・回帰0.5–1人日 | 終端進入時の車両重なりを解消し、初心者が駅配置から路線開設へ自然に進める | [rail vehicle runtime][railvehicleruntime]、[tutorial][tutorial]、[session][session]、[runtime][runtime]、[i18n][i18n]、[core tests][tests] | 路線端外の各車両offsetが固有座標を維持。Railが駅2つ→車庫→線路→路線の順に進む。`web-ui-release`全build、CTest、Web UI check合格 |
| P1（Web選択インスペクタ・固有名・分析表示／実装済み） | 実装・回帰1.5人日 | 虫眼鏡の意味を統一し、都市へ愛着を持てる名称と初心者／分析派の両方に合う情報密度を提供 | [main][main]、[runtime][runtime]、[html][html]、[legacy CSS][legacycss]、[inspection model](C:/Users/toru3700X/Desktop/Metroplex/engine/ui/inspection.cpp) | 建物名・住所・接道路名が再読込で安定。標準／分析を選択維持で切替。分析値は実シミュレーション値。公共設備選択でInfoViewへ自動遷移しない。閉じる・対象消滅・再選択を同期。`web-ui-release`全build、CTest、Web UI check合格 |
| P1（複線架線・線路立体化・列車補間・駅操作／実装済み） | 実装・回帰1–2人日 | 複線の架線重複を除き、近景の鉄道品質、列車の滑らかさ、駅の建設・選択の確実性を改善 | [rail render][railrender]、[rail network][rail]、[main][main]、[runtime][runtime]、[core tests][tests] | 平行複線に共用門型柱1組と各線の接触線。レール・枕木が立体。列車を描画frame間補間。駅敷地全体を選択可能。駅が道路へsnapしpreview位置で確定。施設種別を固有見出しに表示。`web-ui-release`全build、CTest **36/36**、Web UI check **52/52**合格 |
| P1（チュートリアル誘導整合・施設敷地ゾーニング／実装済み） | 実装・回帰1人日 | 完了画面から離脱できるようにし、案内と実際の操作位置の食い違い、施設とゾーンの二重占有を解消 | [main][main]、[zoning placement][zoning]、[runtime][runtime]、[html][html]、[legacy CSS][legacycss]、[Web UI tests][tutoriali18ntest]、[core tests][tests] | 完了時だけ×を表示して閉じられる。閉じた完了cardは状態更新で再出現しない。各段階が画面内で可視の項目・tab・buttonを指し、card自身と重なる場合は反対側へ退避。公共、インフラ、駅、車庫の敷地セルをpreviewと正本commandの両方から除外。施設を既存ゾーン上へ建てた場合は下の指定を消す。`web-ui-release`全build、CTest **36/36**、Web UI check **54/54**合格 |
| P1（タイトル起点の選択式チュートリアル／実装済み） | 実装・回帰1人日 | 新規都市を毎回拘束せず、経験と目的に合う長さで学習を開始できる | [main][main]、[tutorial][tutorial]、[session][session]、[runtime][runtime]、[html][html]、[i18n][i18n]、[tutorialdoc][tutorialdoc]、[core tests][tests] | タイトルにTutorialを表示。基本操作3段、都市基盤7段、はじめての都市12段を選べる。通常New Cityはtutorial無効。選択コースと途中進捗を現行save format 6で往復し、旧版は完全版へ移行。コース別の分母と完了文を表示。Escape／戻るとfocus復帰に対応。実装時の`web-ui-release`全build、CTest **36/36**、Web UI check **55/55**合格 |
| P2（駅舎の視認性と個性） | アート・実装2–4人日 | 縮小時にも駅を判別でき、地方駅・中央駅へ愛着と格の差を与える | [rail render][railrender]、[station builder][station] | 道路側入口、駅名サイン、local/central差、夜間照明を通常カメラで判別可能。昼夜・複数角度・建設preview・選択highlightで破綻せず、性能予算内 |
| P2（任意の短編チュートリアル） | 設計・実装4–7人日 | 初回導線を長くせず、つまずきやすい中級機能を必要な時に学べる | [tutorial][tutorial]、[session][session]、[runtime][runtime]、[html][html]、[i18n][i18n] | ヘルプから再生できる「鉄道運行」「建設不可の診断」「財政・市債」の3本を用意。各3–6分、途中中断・再開可能、対象機能の初回利用時は任意開始を提示。既存都市を破壊せず、完了報酬や機能解禁の必須条件にしない。初見試験で各課題の自力完了率80%以上 |

チュートリアル完了cardは通常のskipと別のdismiss状態を持つ。自然完了をskip扱いにせず、×を押した後は正本snapshot側でも完了cardを隠す。道路、ゾーニング、電力・上下水、情報ビュー、財政、公共施設、鉄道の全targetを監査し、閉じたpanel内や画面外のDOM要素を誘導先に選ばないよう可視性判定を共通化した。trayを開く前は入口button、開いた後は実際に次に押すcategory、item、tabへ誘導が移る。対象とcardが近い場合はcardを左右反対側へ移す。

ゾーニング候補セルは道路だけでなく、公共施設、電力・上下水・廃棄物施設、駅、車両基地の向きを含む敷地矩形とも照合する。重なるセルは表示、pointer選択、authoritative commandのすべてから除外する。先にゾーンがある場所へ施設を建てた場合は、その敷地下のゾーン指定を除去し、建物開発状態を更新する。一般の住宅・商業・工業・オフィス建物はゾーンから生える主体なので除外対象へ重複登録しない。

追加チュートリアルは必要である。ただし初回の12段階へ足すと、都市が動き始めるまでの拘束が長くなる。鉄道の配線・車庫・路線・増結、建設不可理由と地形／高架、税率・サービス予算・市債を独立した短編にし、初回利用時の任意提示とヘルプからの再生を両立する。データビューは独立講座にせず、各短編の問題発見手段として使わせる方が機能との因果を理解しやすい。

### B06 / P1: WebView非同期初期化失敗が正常なfallbackに接続しない候補【保存先解消・失敗状態は未対応】

[webview2_host.cpp:198][webview198]以降は環境・controller生成を非同期で開始し、開始要求の成功で`initialize`がtrueになる。後続callbackの失敗は内部errorへ記録される。一方、mainの`web_ui_enabled`は初期戻り値を保持し、通常UIの入力を`!web_ui_enabled`で切り替える。継続監視してエラー復旧する状態機械を確認できない。

初回追補packageを起動後に再検査し、`CreateCoreWebView2EnvironmentWithOptions`へuserDataFolderを渡していないため、配布ディレクトリ内へ`metroplex.exe.WebView2`が生成されることを実機確認した。`LOCALAPPDATA/Metroplex/webview2`を明示するよう修正し、空profileでの起動後もpackageが汚染されず再検査に合格することを確認済み。残るJSのready handshake、起動タイムアウト、runtime不在・非同期失敗の状態表示と復旧はP1-05で扱う。

### B07 / P1: native bridgeのJSON・通信境界【確認・攻撃成功は未検証】

[main.cpp:1980][main1980]のJSON抽出は`"key":`という部分文字列検索で、階層・重複キー・完全なJSON構文を検証しない。`web_json_number`は数値変換成功だけを確認し、ここでは`isfinite`や値末尾の構文確認をしない。複数handlerは整数へのcastも行うため、値の解釈が揃わない候補がある。

[webview2_host][webview]には`https://metroplex.local/`の送信元検査、DENY_CORS、Release DevTools無効化がある。従って「任意の外部サイトから無条件に操作可能」ではない。ただしキュー件数512の制限だけで、受信JSONのバイト数上限はなく、NavigationStarting等のallowlistもない。任意コード実行や情報流出は今回証明していない。

改善は型付きcommand/schema、有限数・長さ・enum制限、ナビゲーション制限、HTMLへの文字列挿入箇所の整理。Microsoftもorigin確認、メッセージ検証、ナビゲーションの制限を推奨している。[WebView2 security](https://learn.microsoft.com/en-us/microsoft-edge/webview2/concepts/security)

### B08 / P1: 壊れたセーブからのメモリ大量確保と読込時書込【確認・未負荷再現】

[city_save.cpp:48][citysave48]はheaderの宣言サイズだけを使って最大64 MiBのsessionと2 GiBのworldを確保し、その後payloadを読む。短い壊れたファイルでも大きな確保が先行し得る。さらに`world_save`のvector上限は存在するが、残りバイト数と無関係に`reserve`する経路がある。

読込には元ファイルと同じ場所へ`.load.session/.load.world`を書き出す。そのため読めるが書けない場所からのimportで失敗する可能性がある。通常の都市ライブラリは書込可能場所なので、全ユーザーに必ず発生する不具合ではない。入力データが壊れていてもプロセスのメモリやディスクを過度に消費しない条件が必要。

### B09 / P1: 性能ゲートが通常プレイを代表しない【実測・確認】

第5節のとおり、FPS算出方法、Web UI省略、実解像度、短い測定時間に差がある。`verify_head`は有用な形状・構成検査だが、8フレームの性能値を販売要件へ転用できない。測定結果そのものの高速さと、売ってよい性能を実証できているかを分ける。

### B10 / P2: 後半の目標とイベントの実体が少ない【確認・設計課題】

[game_session.cpp:109][session109]では解放が最初の2段階に集中。`MaintainBudget`はその時点の現金・ストレスで成立し、一定期間維持する目標ではない。`ReduceCongestion`も単発条件で達成を保持する。イベントenumには多数の名称があるが、発生処理があるのは確認した5種。数量を宣伝するときは実際に体験可能な数で数える。

### B11 / P2: 開発スナップショットと販売説明の混在【確認】

[THIRD_PARTY][thirdparty]はWebViewを「実験的・出荷要件ではない」と説明する一方、現在のREADMEとbuild.batは製品UIとして扱う。[TUTORIAL][tutorialdoc]の「英語ASCII」記載も実際の日本語tutorialに一致しない。`RELEASE_CHECKLIST`の全完了印は現行配布処理に対する保証になっていない。

バージョンも[CMakeLists][cmake]の`project VERSION 0.1.0`と[build_info][buildinfo]の`1.0.0`で不一致。異なる番号が直ちにクラッシュを起こすわけではないが、販売版の識別子を単一の生成元へ揃える必要がある。

### B12 / P1: 通常起動がタイトルを飛ばす・Creditsの誤配線【確認】

[main.cpp:10613][main10613]で`web_ui_enabled && !playable_city_fixture`なら無条件に`start_new_game()`を呼ぶ。したがってタイトル画面の部品があることと、通常起動でContinue/New Gameを選べることは同じではない。`MainCredits`も`UiScreen::Settings`へ設定される。タイトル復元とCreditsの接続をP1-13へ追加した。

### B13 / P1: 復元失敗の実ログがある【ログ確認・原因未確定】

[実行ログ][runtimelog]に`[2026-09-06 02:18:44.9812079] [Warning] Save restore failed: restored economy invariant failure`を確認した。9月1日にも同じ失敗がある。これは「過去に復元処理が失敗した」という証拠であり、現在の同一ビルドで必ず再現する証拠ではない。セーブ本体・作成ビルドが特定できていないため、原因を旧版非互換と決めつけない。

P1-14で失敗セーブを特定し、形式デコード成功とlive stateへの復元成功を分けて検証する。互換性を無理に通すためにinvariant検査を削るのではなく、移行・不正値・モデル変更のどれかを特定する。

### B14 / P1: ジョブ・GPU例外の診断と復旧が弱い【確認・障害注入未実施】

[job_system.cpp][jobs]の`worker_loop`は`catch (...)`でジョブ例外を受け止めるが、共通のログ・失敗通知・再送出をしない。「必要なら呼出側が記録する」という設計なので、呼出側が捕捉している仕事まで無言失敗とは断定しない。それでも共通基盤として取りこぼしを検出できず、`wait_idle`完了を処理成功と誤認するリスクがある。

[dx12_renderer.cpp:4102][renderer4102]の`Present`失敗は例外化され、mainの最上位catchはFatalログを残して終了する。従って「クラッシュ情報ゼロ」は過剰な表現だが、専用dump・GPU障害理由・利用者への復旧案内は不足している。GPUロスト時に無条件で自動保存するのも避ける。都市状態の健全性が確認できる場合だけ回復保存し、既存の有効世代を守る。

### B15 / P1: 鉄道指標は旅客の実需要・収益モデルと同義ではない【確認】

[RailNetwork::tick][rail]は、乗客数を`capacity_per_hour * clamp(0.35 + frequency_per_hour * 0.02, 0, 1.15)`で算出し、駅利用を停車駅数で割り振る。運行頻度・headway・運行費指標は存在するので、それらまで「未実装」とするClaude版の表現は採用しない。

一方、[MultimodalTransportSystem][multimodal]は[core tests][coretests]とbenchmarkでは生成されるが、通常mainで生成・更新されない。mainの財政tickも鉄道の運賃収入を入力に受けていない。**列車運動の正確さと、住民が鉄道を選び運賃を払うモデルの完成度は別である。** 初版のP1-10を「可視化中心」から「通常ループの接続＋可視化」へ変更する。

### B16 / P1: ゾーンの専門用途ラベルが経済上の区分と一致しない【確認】

[ZonesTray][zonestray]の観光はCommercial＋density、倉庫・先端産業はIndustrial＋densityを送る。同じ用途に対して密度・間口を変えていることは確認できるが、観光客や専門産業の独立した需要・生産分類を選択する契約は見つからない。Mixedは`ZoneMixed`へ送るため、「全ラベルが見た目だけ」は誤り。

専門用途を本当に実装するか、実際の効果に合うラベルへ変える。密度を上げれば必ず高層化するとも説明しない。これはP1-16で扱う。

### B17 / P2: ログ無制限と、設定・単独world保存の置換【確認】

[log.cpp][log]はappendで開いて各行flushし、世代・容量制限がない。追補時の実ログは60,447,344 bytes（約57.6 MiB）。このサイズだけで性能障害を断定しないが、長時間運用と障害調査にローテーションが必要。

[settings.cpp][settingscpp]の`atomic_replace`と[world_save][worldsave]の保存末尾にはremove→renameがある。その間に停止すると元ファイルがなくなる。通常都市の外側コンテナは別途Windows atomic置換を持つため、「都市保存全部が非atomic」とはしない。設定と単独world保存の保証を明文化して改善する。

### B18 / P2: texture manifestは許可ルート内への解決を検証しない【確認・外部読込の実証は未実施】

[material_runtime.cpp][materialruntime]はmanifest親ディレクトリとファイル欄を結合し、許可されたassetルート内かを検証しない。修正には正規化後のルート内包含確認を使う。現行manifestは`../roads/...`を正規の参照として使っているため、**`..`を一律禁止するClaude版の案はそのまま適用しない**。正常な兄弟ディレクトリ参照を保ち、絶対パスやassetルート外への解決を拒否する。

## 7. 価格に対して弱い点

| 弱い点 | 9.99 USDの購入体験への影響 | 対応ID |
|---|---|---|
| 開発ビルドと配布物が一致しない | 購入後に期待したUI／音／モデルが届かない | P0-01 |
| 保存の失敗をプレイヤーが把握できない | 数時間の街づくりへの信頼を失う | P0-02 |
| 初回導線の技術経路は確立したが、人の実UI通し受入が未完了 | 正本systemと別process再開は3難易度で通る一方、案内だけで初見ユーザーが到達できる証拠はまだない | P1-03 |
| 数値は多いが優先すべき行動が読み取りにくい | 都市経営が試行錯誤より原因探しになりやすい | P1-04、P1-10 |
| 鉄道の旅客需要・運賃収入が通常プレイへ接続されていない | 鉄道投資による都市経営という販売理由が弱い | P1-10、P1-11 |
| 通常配置できる生活インフラが3種で、公園等の編集も弱い | 費用・容量・景観を比較して選ぶ楽しさが限定的 | P2-11、P2-12 |
| 通常起動がタイトルを飛ばし、直接終了で進捗保護が弱い | 再訪時の選択と安心して終了する基本体験を損なう | P0-02、P1-13 |
| 中盤以降の報酬・変化が少ない | 機能を一通り触った後に継続する目的が弱い | P2-04 |
| 音楽とアクセシビリティの仕上げ | 長時間眺める体験と利用者の幅で不利 | P2-05、P2-06 |

「資金・税金がある」「線路を置ける」「人口を増やせる」だけでは同価格の既存作品を上回らない。Metroplexの価値は、それらを駅周辺の発展と前面展望へ結びつけることで高められる。

## 8. 競合との比較と差別化不足

比較は2026-09-06に公式Steamストアを参照した。Webページの価格表示が豪ドル／ウォンへ変わったため、価格はSteamの公開`appdetails`を`cc=us`で取得しUSDと確認した。全4作品とも取得時の割引率は0%。将来の価格やセールを保証しない。プレイ時間や満足度をレビュー件数から推定していない。

| 作品 | 確認価格 | 購買理由として確認できる特徴 | Metroplexの不足／対抗軸 |
|---|---:|---|---|
| [TheoTown](https://store.steampowered.com/app/1084020/TheoTown/) | $9.99 | 広域都市、道路・鉄道・バス等、公共サービス、コミュニティplugin、日本語を含む多言語 | 同価格の直接比較対象。総機能量で対抗せず、3Dの日本都市・鉄道展望・政策の因果に集中 |
| [ISLANDERS](https://store.steampowered.com/app/1046030/ISLANDERS/) | $4.99 | 建物配置による得点、わかりやすい次の目標、島を替えて繰り返す小さなゲームループ | 低価格でも明確な体験を届けられる例。Metroplexは初回の理解負荷と達成感で改善が必要 |
| [Urbek City Builder](https://store.steampowered.com/app/1411740/Urbek_City_Builder/) | $18.99 | お金を使わない資源モデル、近隣条件で街区が変わる成長、地上視点 | 独自ルールが短い説明で伝わる。Metroplexも鉄道開業→沿線変化を明示する必要。鉄道DLCを本体の全機能と混同しない |
| [NIMBY Rails](https://store.steampowered.com/app/1134710/NIMBY_Rails/) | $19.99 | 実地図上の鉄道計画、列車・旅客需要、線路編集、Workshop | 鉄道専門作品との深さ競争は高コスト。Metroplexは自作の3D都市を育てて乗る体験で差を作る |

USD価格の取得先: [TheoTown API](https://store.steampowered.com/api/appdetails?appids=1084020&cc=us&l=english)、[ISLANDERS API](https://store.steampowered.com/api/appdetails?appids=1046030&cc=us&l=english)、[Urbek API](https://store.steampowered.com/api/appdetails?appids=1411740&cc=us&l=english)、[NIMBY Rails API](https://store.steampowered.com/api/appdetails?appids=1134710&cc=us&l=english)。

競合の機能を全部追加する提案ではない。マルチプレイ、全交通機関、膨大なMODを発売必須にすると、現在の強みを仕上げる作業が遠のく。

差別化不足を埋める実験は次の3つで十分に具体化できる。

- まず鉄道の需要・旅客選択・運賃を通常シミュレーションへ接続する。そのうえで同じseedの都市を鉄道投資あり／なしで比較し、移動、駅利用、土地開発、収支を数か月単位で見せる。既存の集約モデルを再利用する場合も、テスト専用の接続を製品実装済みとは数えない。
- 初見ユーザーが案内だけで作った2駅の路線に乗り、車窓から自分の住宅・職場・駅前が判別できるようにする。
- 「普通と快速」「中心駅投資と郊外延伸」等、1回の操作で何が改善し何が悪化するかを短いシナリオにする。

これらが成立すれば、競合より小さい機能範囲でも9.99 USDの理由を説明できる。現時点ではその達成を保証する通常プレイの証拠が不足している。

## 9. 不要または過剰な実装／投資

| 対象 | 判断 | 理由・扱い | 対応ID |
|---|---|---|---|
| CSV・カスタム数式の仮ハンドラー | 未接続のまま公開不要 | P1-01で`hidden`のCSS競合とfocus経路を解消済み。製品上の用途と保存契約を決めるまで非公開を維持する | P1-16 |
| 汎用アセットビルダーを初心者の導線へ組み込むこと | 過剰 | 制作ツールは残すが独立した高度モードにする | P3-02 |
| 発売前の10M都市／128km視界のさらなる最適化 | 当面抑制 | 50Kの初回ゲーム体験と保存が先。既存LODや計測器は維持 | P3-01 |
| 微小な景観修正とストアcaptureの版を増やす作業 | 優先順位が過剰 | 本番UI・通常カメラ・建設後の品質も同じ受入対象にする | P1-11、P3-02 |
| 未実装交通モードenumを実機能へ全部拡張 | 発売必須ではない | 新モードごとに経済、UI、保存、チュートリアルの負担が増える | P3-04 |
| 3種類のUIを同じ完成度で永続保守すること | 長期的に過剰 | nativeは障害時に必要な最小機能へ絞り、主UIの責任を明確化 | P2-02 |
| 決定性、保存互換、spatial index、回帰テスト | 不要ではない | 通常プレイの信頼性を支える。削減する対象にしない | P0-02、P1-03、P2-01 |

## 10. 技術的負債

今回の簡易集計では、`engine/tests/workplace/tools/scripts/game`内の対象コード拡張子354ファイル、149,499行。依存パッケージは除外した。行数だけで品質を断定しないが、変更影響の集中を表す。

| 負債 | 確認した現状 | 実害／返済方針 | 対応ID |
|---|---|---|---|
| composition rootの巨大化 | `engine/app/main.cpp` 18,081行 | UI bridge、セーブ復元、simulation step、計測が同じ場所。変更単位で抽出する | P2-01 |
| fixtureと製品コードの密接化 | `population_city_fixture.cpp` 9,677行、専用capture分岐がmainにも多い | テスト都市だけで成功する条件を製品合格と誤認しやすい | P1-03、P1-11、P3-01 |
| UI移行途中 | 旧JS3,198行、旧CSS3,399行、Reactは建設トレイ中心、nativeも残る | イベントの二重化・状態同期・翻訳が複雑になる | P2-02 |
| 手動protocol・カタログ | 自作JSON抽出、nativeとTSのcontrol／価格／文言 | UIと実際の費用・能力がずれる。価格上書き経路は既にあるが全metadataではない | P1-06、P2-03 |
| 保存部品ファイル経由 | 最終コンテナ生成／読込で中間ファイルと全量コピー | I/O増加、readonly import失敗、ピークメモリ、保存停止 | P0-02、P1-07、P2-07 |
| 大きなテスト単位 | `tests/test_main.cpp` 11,208行 | テストは価値があるが、障害箇所特定・実行分離を改善できる | P2-01 |
| 互換処理の文書分散 | session／world／rail／chronology等が別version | 正常。番号が異なること自体はバグではないが互換表が必要 | P2-08 |
| リリース再現性 | dirty tree、固定build version `1.0.0`、WebView SDKは版固定だがURL_HASH未設定 | 不具合報告と実バイナリの対応、取得物の再現性が弱い | P1-12 |
| CIの可視性 | `.github`は今回存在せず、既存ローカル検証が中心 | 外部CI不在までは断定不可。少なくともrepoから継続検証を再現できる証跡が必要 | P1-12 |
| ドキュメントの陳腐化 | WebViewの扱い、tutorial言語、テスト数、配布チェックに不一致 | 実装済み／未実装の判断を誤り、同じ調査や誤った完了宣言を招く | P2-08 |
| 内部モデルと製品ループの乖離 | UtilitySystem・LogisticsSystem・RegionalSystem・MultimodalTransportSystemは通常mainで未生成 | 接続責任を明記し、内部テスト済みと通常プレイ可能を機能台帳で分ける | P1-10、P2-08、P3-04 |
| 非同期処理の失敗契約が弱い | worker共通の例外通知がなく、GPU失敗は最上位ログ後に終了 | ジョブ完了と成功を区別し、障害を呼出側と利用者へ伝える | P1-15、P2-09 |
| ローカルファイルの運用保証 | 無制限append、設定・単独worldのremove→rename、textureのルート未検証 | 容量上限、置換保証、許可asset範囲を実装契約にする | P2-14、P2-15 |

## 11. 優先度付き改善チェックリスト

優先度の定義:

- **P0**: 販売前に解消する出荷停止事項。配布不能、進捗保護、出荷素材の確認など。
- **P1**: 最初の製品体験と信頼性に直結。基本的に正式販売前に完了する。
- **P2**: 継続価値と保守効率の改善。販売対象・約束に応じて発売前後へ配分する。
- **P3**: 方針確定や発売後の拡張。主ループの完成を遅らせない。

工数は事情を知る開発者1人の**人日（1日約6時間の集中作業）**。実装・必要な回帰確認・文書更新を含む概算。素材の再制作、外部ライセンス回答待ち、ユーザーテスト募集待ちは別。関連作業間に重複があるため、全行の単純合計を見積契約や発売日としない。

### P0 — 出荷停止事項

| 完了 | ID / 作業 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件 |
|---|---|---:|---|---|---|
| [x] | **P0-01 現行Web UI版の配布を成立させる**（B01） | 2–4人日 | 購入後の起動・UI・音・モデル欠落を防止 | [package_release][packaging]、[validate_package][packagevalidate]、[CMake][cmake]、[SHIPPING][shippingdoc] | web-ui-release固定。実行時依存とnoticeをmanifestから梱包。出力先を安全に検証。新規ユーザー／開発環境なし／別cwdで起動し、UI、地形、施設、列車、音、save/loadが機能。Web UIを1ファイル欠いた負例でpackage検査が失敗 |
| [x] | **P0-02 セーブ確定と離脱処理を保護する**（B02） | 4–7人日 | 進捗喪失とサポート事故を最優先で抑制 | [city_save][citysave]、[save_manager][savemanager]、[leave guard][leaveguard]、[main][main]、[window][window]、[tests][tests] | flush/closeと最終read-backを確認してから置換。最後の有効世代を維持。満杯・権限・中断・破損primary＋良好bakで検証。×・Alt+F4・ExitDesktopも統一した離脱処理を通す。保存失敗時は都市に残り、再試行／明示的破棄／終了取消を選べる |
| [x] | **P0-03 出荷素材・依存の台帳とnoticeを完成させる**（B03） | 1–3人日＋未許諾素材の代替工数 | 配布可否の不明点を解消し販売後の差し替えを回避 | [THIRD_PARTY][thirdparty]、[音源台帳][audioprovenance]、[texture manifest][texturemanifest]、[package_release][packaging] | 出荷ファイル全件に作者、出典、使用条件、証憑／自作記録を対応。未確認の操作音・列車音8本を特定または置換。説明できない素材は同梱しない。React/Scheduler/WebView関連を含む必要noticeが実パッケージに入る |

### P1 — 9.99 USDの製品体験を成立させる

| 完了 | ID / 作業 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件 |
|---|---|---:|---|---|---|
| [x] | **P1-01 実データへ接続していない操作を取り除く／接続する**（B04） | 実装・回帰3–5人日 | プレイヤーの誤操作・誤認を排除 | [legacy/app.js][legacy]、[final.html][html]、[legacy.css][legacycss]、[main][main]、[finance][finance]、[world_save.cpp][worldsave]、[tests][tests] | 市債発行・返済・借換えをnative portfolio・会計・保存へ接続。CSV・計算式は通常画面で非公開。Edgeでcomputed style、不可視要素のfocus不能、3操作のmessage、銘柄のキーボード選択を確認。world save section v4の再開回帰、`web-ui-release`、CTest 30/30、package検査が合格 |
| [x] | **P1-02 最初の生活インフラを完成させるチュートリアル**（B05） | 実装・回帰3–5人日 | 鉄道に到達する前の離脱を減らす | [tutorial][tutorial]、[session][session]、[main][main]、[runtime][runtime]、[BuildTray][buildtray]、[tutorialdoc][tutorialdoc]、[tests][tests] | 発電・給水・下水処理施設＋管線＋実接続を個別に確認。住宅着工・完成・初住民を正本状態で確認。到達と能力の違いを案内。未解放の公共・鉄道はSettlement条件と進捗率を表示。`web-ui-release`、CTest 30/30、Web UI check、Vitest 37/37、package検査が合格 |
| [x] | **P1-03 Standard New Gameの通し受入試験を確立**（内部受入完了） | 実績3–5人日 | fixtureに隠れた進行・経済・入力の問題を検出 | [Standard受入][standardacceptance]、[shipping probe][p103probe]、[受入結果][p103report]、[main][main]、[session][session]、[tests][tests] | 空のStandardを3難易度で、道路・住宅・3インフラ・着工／完成／入居・実収入・Settlement・2駅・車庫・編成・運行・tutorial・保存・別process復元まで自動受入。日英locale契約も検査。初見5人は外部リリース判定へ分離 |
| [x] | **P1-04 HUDの可読性と操作結果を整理**（内部受入完了） | 実績2–3人日 | 認知負荷と安っぽく見える箇所を減らす | [final.html][html]、[legacy.css][legacycss]、[runtime][runtime]、[PlacementHint][hint] | 1280×720／1920×1080の重なり・欠け検査、1セル1値、focus詳細、極端な供給比率の短縮表示、正確値のtooltipを実装。物理150% DPIは外部リリース判定へ分離 |
| [x] | **P1-05 WebViewの起動状態・失敗・データ保存先を明示**（B06） | 実績2–4人日 | 白画面・操作不能・権限による初回失敗を防ぐ | [webview2_host][webview]、[main][main]、[runtime_paths][paths] | LOCALAPPDATA内の書込可能profileを事前確認。starting/ready/failed/closed、15秒timeout、JS ready handshake、runtime・profile・navigation失敗の案内とnative UI復旧を実装しprobeで検証 |
| [x] | **P1-06 JSON bridgeを厳密な契約にする**（B07） | 実績3–5人日 | 誤指令・異常入力とUI/nativeの解釈差を抑制 | [main][main]、[webview2_host][webview]、[protocol.ts][protocol]、[webViewBridge][bridge] | 64KiB上限、許可type/field、平坦構造、enum、有限数、文字列長、重複key、Unicodeを検査してcanonical JSONだけをdispatch。外部navigationとnew-windowを拒否し、日本語往復・不正入力無変更を回帰検査 |
| [x] | **P1-07 セーブ読込をサイズ・場所の異常に強くする**（B08、並行読込・readonly・失敗時保持・実長検査・共有メモリ予算を実装、境界値とAbiko再開で検証済み） | 2–4人日 | 破損／共有saveによるOOM・import失敗を抑える | [city_save][citysave]、[world_save][worldsave]、[save_manager][savemanager] | 実ファイル長、各sectionの最小必要bytes、総メモリbudgetを確保前に検査。短い偽headerでも巨大確保しない。readonly元から読み込める。失敗時に現都市を変更せず一時物を残さない |
| [x] | **P1-08 性能指標と測定条件を修正**（B09、計測式・条件記録・シナリオ拒否・独立再計算検証を完了） | 1–3人日 | 誤った最適化・最低要件・広告数値を防ぐ | [main][main]、[benchmark script][benchscript]、[PERFORMANCE_BUDGET][perfdoc] | FPSはframes/wallを主値にする。p95/p99 frame timeとlow定義を併記。実解像度、UI有無、speed、GPU、commit＋dirty状態を出力。未知scenarioを黙ってstaticにしない |
| [x] | **P1-09 通常UI込みの性能・長時間安定性を確認**（内部受入完了） | 実績6人日超＋外部PC試験 | 実購入環境での引っ掛かりを把握 | [main][main]、[dx12_renderer][renderer]、[job_system][jobs]、[perf budget][perfdoc] | 50K/200KでUI操作・実建設撤去・autosave・別process再開を反復。200K x1は平均150.06 FPS、p99 24.81ms。1時間結果はprivate +0.124MiB/分、VRAM 0のplateau候補。内部x100は実効49.57倍で、製品UIの最大x10とは分離しP2最適化へ。最低対象PCの2時間試験は外部リリース判定へ分離 |
| [x] | **P1-10 鉄道需要・収支を通常ループへ接続し因果を見せる**（B15、実装・通常tickの6決算比較・途中再開検証済み） | 8–15人日 | 鉄道投資と都市経営を結び、主な差別化を体験にする | [main][main]、[rail][rail]、[multimodal][multimodal]、[finance][finance]、[land_value][landvalue]、[development][development]、[advisor][advisor] | 通常ゲームで需要・旅客選択・実際のサービス条件から乗客／駅利用を求め、運賃・運行費を財政へ一度だけ反映し保存再開で整合。無需要都市で容量だけから乗客を作らず、休止・未接続・過剰供給も検証。同seedで投資あり／なしの到達性・開発・収支と反映時期を示す。改善しない場合も理由を案内 |
| [x] | **P1-11 通常プレイ画面とストア画像の品質を揃える**（内部素材完了） | 実績3–5人日 | 購入前の魅力と購入後の期待を一致 | [fixture][fixture]、[main][main]、[road_render][roadrender]、[parcel_life_dressing][dressing] | fixture画像とユーザー作成都市を区別。通常セーブを直接読むscreenshot sourceを実装し、Abiko 1,408人のUI付きoverview/railを1920×1080で取得。販売掲載前のコピー審査はリリース判定で行う |
| [x] | **P1-12 再現可能なリリースと継続チェックを作る** | 実績2–4人日 | 修正の取り漏れと「どの版か不明」を減らす | [CMake][cmake]、[CMakePresets][presets]、[build.bat][buildbat]、[build_info][buildinfo]、[release checklist][releasecheck] | `release_candidate.ps1`でweb-ui-release→UI checks→CTest→package→別cwd smokeを1経路化。VERSIONを単一生成元にし、commit/dirty、依存hash、生成物hashをmanifestへ記録。WebView2 nupkg hashを固定 |
| [x] | **P1-13 通常起動のタイトルとCreditsを接続する**（B12） | 実績1–2人日 | 再訪時のContinue・新規開始・設定を選べる | [main][main]、[menu][menu]、[final.html][html] | 通常起動はタイトルで待機し、保存状態に応じてContinueを制御。新規開始とfixtureを分離。Creditsは制作者・素材・依存・版・noticeを表示する独立画面へ接続 |
| [x] | **P1-14 economy invariantによる復元失敗を再現・解消する**（B13） | 実績1–3人日 | 現行リリース候補でも起きるロード失敗を除去 | [main][main]、[city_save][citysave]、[economy][economy]、[tests][tests] | section fingerprintで差分を特定。現行saveでは復元後にauthoritative parcel/rail/demandを再計算せず、保存状態を保持。movement authorityをbind時に確定し、同一buildのlive restore round-tripを回帰検査。invariantは維持 |
| [x] | **P1-15 ジョブ・GPU障害を通知し有効データを保護する**（B14） | 実績3–6人日 | 無言の処理欠落と診断不能な終了を減らす | [job_system][jobs]、[dx12_renderer][renderer]、[main][main]、[log][log] | ジョブ失敗を名前・sequence・message付きで呼出側へ通知。batchは事前検証。GPU失敗はHRESULT・adapter・device removed reasonを記録し10秒timeout。故意GPU障害で診断JSONを生成しsaveを上書きしない回帰検査 |
| [x] | **P1-16 ゾーンの名称と実効果を一致させる**（B16） | 実績1–3人日 | 観光・先端産業等の誤解を防ぐ | [ZonesTray][zonestray]、[protocol][protocol]、[parcelbridge][parcelbridge]、[i18n][i18n] | 商業4段階目を超高密度、工業を低/中/高密度として表示。用途・強度・間口を示し、高密度が常に高層になるとは説明しない。commandと表示をUIテストで確認 |

### P2 — 価値向上と技術的負債の返済

| 完了 | ID / 作業 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件 |
|---|---|---:|---|---|---|
| [ ] | **P2-01 mainと巨大テストの責任分割** | 6–12人日 | 修正時の影響範囲と検証時間を減らす | [main][main]、[tests][tests]、[world_save][worldsave] | bridge dispatch、save orchestration、simulation step、計測を段階抽出。外部動作／保存互換／決定性が維持され、各責任を独立してテスト可能。全面書換えはしない |
| [ ] | **P2-02 UIの状態所有者を統一する** | 6–10人日 | modal競合、二重イベント、翻訳同期の不具合を減らす | [App.tsx][app]、[runtime][runtime]、[legacy][legacy]、[player_ui][pui] | 機能ごとにReact・旧JS・nativeの責任を記録。1画面ずつ単一のstate/commandへ移行。native fallbackの必須機能を定義し、3実装で同じ画面を拡張しない |
| [ ] | **P2-03 建設カタログと翻訳をデータ化する** | 3–6人日 | 費用・能力・条件・文言の食い違いを減らす | [transport catalog][transportcatalog]、[protocol][protocol]、[i18n][i18n]、[main][main] | 価格以外の能力・寸法・解放・維持費も同じmetadata源へ。日英はキーで管理しDOM全文置換への依存を減らす。難易度別previewと請求が一致 |
| [x] | **P2-04 中盤以降の選択と達成条件を追加**（B10） | 実績4–8人日 | 継続プレイと再挑戦の理由を増やす | [session][session]、[PROGRESSION][progressdoc]、[advisor][advisor] | **完了**。City以降にサービス80%、鉄道500人/時、混雑70%以下を各3か月かつ健全財政で維持する都市プログラムを追加。失敗時は継続月をリセットし、建設費-8%、需要+5%、輸出容量+8%の恒久報酬を実計算・UI・session v6保存へ接続 |
| [ ] | **P2-05 音楽・効果音の仕上げ** | 2–5人日＋音源制作／購入 | 長く街を眺める体験を改善 | [audio][audio]、[AUDIO_RUNTIME][audiodoc]、[audio sources][audiorights] | 許諾済みの少数BGMで選択・音量・ループ・場面切替を確認。建設成功／失敗の適切な音を設ける。踏切・車内音との音量競合を実際に聴いて受入 |
| [ ] | **P2-06 アクセシビリティと入力設定** | 3–6人日 | 小画面・高DPI・色覚・入力の選択肢を改善 | [settings][settings]、[legacycss][legacycss]、[i18n][i18n]、[window][window] | UI/文字倍率、キー再割当、色以外の状態識別、focusとEsc動作を確認。拡大しても配置不能にならず、設定が再起動後も維持される |
| [x] | **P2-07 保存一覧と保存停止時間を改善** | 実績2–3人日 | 都市数増加時の待ち時間と操作中断を減らす | [save_manager][savemanager]、[city_save][citysave]、[main][main] | **完了**。署名・checksum付きmetadataを原子的に保存し、通常の一覧ではworldを復元しない。旧save／欠落／破損metadataは該当saveだけを一度復元して自動再生成。50都市を全metadata hit・full復元0・56.88msで列挙。autosaveのsnapshotだけをframe内、rotation・serialize・I/O・検証をframe外で維持 |
| [x] | **P2-08 文書と互換表を現行版に合わせる**（B11） | 実績1人日未満 | 古い完了印による誤判断・再調査を減らす | [README][readme]、[TUTORIAL][tutorialdoc]、[SAVE_COMPATIBILITY][savedoc]、[THIRD_PARTY][thirdparty]、[release checklist][releasecheck] | **完了・追随済み**。0.1.0／2026-09-08を基準に製品UI、44/44検証、world format 20、session v6、UtilityFacilities v2を含む全22 section版、既知制約を統一。現在状態を主表と末尾完了節へ集約し、旧結果は日付付き履歴として保持 |
| [x] | **P2-09 障害報告とサポート導線** | 実績1人日 | 販売後の調査・復旧を速める | [build_info][buildinfo]、[log][log]、[runtime_paths][paths]、[main][main]、`docs/SUPPORT.md`、`docs/KNOWN_ISSUES.md` | **完了**。Credits & Supportでversion/commit、logフォルダー、診断概要copy、配布guideへ到達。添付内容・privacy・backup復元・連絡先・既知問題を表示／配布し、情報を自動送信しない |
| [ ] | **P2-10 Steam機能を製品方針に合わせて整備** | 2–5人日＋Steam側設定 | PC移行と再訪の利便性を改善 | [save_manager][savemanager]、[runtime_paths][paths]、[build_info][buildinfo]、[SHIPPING][shippingdoc] | 実績は少数でも実状態へ接続。Cloudを採用する場合は都市ID・世代・競合・設定分離を検証。Steam Auto-Cloud等の外部設定も確認。未採用機能をストアで表示しない |
| [x] | **P2-11 生活インフラに比較できる選択肢を追加する** | 実績4–8人日 | 容量・費用・外部影響を比較する経営判断を増やす | [BuildTray][buildtray]、[player_ui][pui]、[utility_facility_render][utilityrender]、[main][main] | **完了**。最終処分場は安価・大容量・周辺地価悪化、ごみ発電施設は高価・高維持費・大容量・発電100・局所影響小として実装。人口連動のごみ発生、未処理ペナルティ、建設／維持費、配置／撤去、UtilityFacilities v2保存、UI比較へ接続 |
| [x] | **P2-12 公園・広場を通常建設から編集できるようにする** | 実績4–7人日 | 駅前や住宅地を自分で整える楽しさを増やす | [BuildTray][buildtray]、[player_ui][pui]、[main][main]、[fixture][fixture]、[city_save][citysave] | **完了**。ポケットパークと駅前広場を通常UIへ追加し、専用low-poly外観、費用・維持費、配置／撤去／保存再開を実装。公園は150mの生活環境+18%、広場は120mの旅客+12%・顧客／office+8%を地価入力へ反映 |
| [x] | **P2-13 鉄道を早く試せる任意の開始プリセットを用意する** | 実績3–6人日 | 初回でも主役へ到達しやすくし再プレイを促す | [session][session]、[main][main]、[menu][menu]、[tutorial][tutorial] | **内部実装完了**。タイトルで空の都市／鉄道準備型を選択。後者は通常の道路・住宅ゾーン・3供給施設と実接続・2駅前候補を作り、追加資金・鉄道資産・解放・需要補正を与えない。通常worldとして保存可能。初見プレイヤーの鉄道到達時間測定は外部リリース判定 |
| [x] | **P2-14 ログ容量と世代を制限する**（B17） | 実績1人日未満 | 長時間運用のディスク消費と調査負荷を抑える | [log][log]、[runtime_paths][paths] | **完了**。active 4 MiB、過去3世代を上限とし、同一processのthread mutexとWindows named mutexで同時出力を直列化。各書込み後にflushし、再起動時rotation・書込不可の非fatal動作・世代上限を回帰検査 |
| [x] | **P2-15 設定・world置換とtextureパスの境界を保護する**（B17、B18） | 実績1人日 | 小規模なデータ喪失とassetルート外読込を防ぐ | [settings.cpp][settingscpp]、[world_save][worldsave]、[material_runtime][materialruntime]、[texture manifest][texturemanifest]、`engine/core/atomic_file.*` | **完了**。Windowsは`MoveFileExW(REPLACE_EXISTING|WRITE_THROUGH)`で旧版を先に消さず、失敗時にstagingだけを除去。textureはcanonicalなtextures root内へ限定し、正規の`../roads`成功、絶対／外部／symlink・junction逸脱拒否を検査 |
| [x] | **P2-16 政策の結果まで分かるヘルプを加える** | 実績2–4人日 | 財政・供給の数値を具体的な行動へ結びつける | [tutorial][tutorial]、[advisor][advisor]、[finance][finance]、[runtime][runtime] | **完了**。税率・サービス予算・利用料／給付に常設の説明を追加し、設定平均→実効平均→次回決算の現在収入・運営費・純額・回避利用まで実値で表示。変更は任意と明記し、資金不足の建設拒否から財政へ直接遷移 |

### P3 — 拡張範囲を管理する

| 完了 | ID / 作業 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件 |
|---|---|---:|---|---|---|
| [ ] | **P3-01 大規模都市の約束と開発予算を分ける** | 方針整理0.5–1人日 | 50Kの製品化からの脱線を防ぐ | [PERFORMANCE_BUDGET][perfdoc]、[fixture][fixture]、[README][readme] | 発売時に保証する人口・建物・道路・UI条件を定義。1M/10Mは別の検証段階に置き、合格するまで販促上の性能保証にしない |
| [ ] | **P3-02 制作ツールとアセット量産の優先度を整理** | 1–2人日 | 開発時間を主ループへ集中 | [asset_builder][assetbuilder]、[assetcatalog][assetcatalog]、[final.html][html]、[Instruction][instruction] | 開発者／上級制作者入口を分離。新しい素材はシルエット・地区識別・遊びへの効果を条件に採用。量だけを増やす目標を置かない |
| [ ] | **P3-03 MOD配布・Workshopは本体安定後に判断** | 調査1–2人日、実装10–20人日以上 | 将来の継続性とコミュニティ価値 | [assetcatalog][assetcatalog]、[asset_command][assetcommand]、[SHIPPING][shippingdoc] | 採用判断を先に行う。実装するなら版依存、欠落MOD、読込失敗、保存互換を定義してから公開。採用しない場合も本体に支障がない |
| [ ] | **P3-04 追加交通機関・車の運転を発売必須にしない** | 範囲整理0.5–1人日、各実装は別見積 | 巨大化を抑え、鉄道と都市の完成度を優先 | [multimodal][multimodal]、[transport catalog][transportcatalog]、[Instruction][instruction] | 現在遊べる交通と将来構想を分離。自動車運転や航空等を未実装のまま宣伝しない。追加時は道路／鉄道と同じ保存・経済・UI契約を用意 |

合計**39項目: P0 3件、P1 16件、P2 16件、P3 4件**。P0 3件、P1 16件、P2のうち10件（P2-04、07〜09、11〜16）の内部実装・自動受入は完了した。残件はP2 6件、P3 4件と、コード外のリリース判定である。Claude照合で10項目を追加し、保存・鉄道接続等の既存項目も更新した。

## 12. 実施順序と出荷判定

### 推奨順

1. **配布と保存を守る**: P0-01〜03、P1-14〜15。P1-05の起動障害対応も同時に扱う。保存ログの原因調査は最初に始める。
2. **機能の実在性と初回導線を揃える**: P1-01〜04、P1-13、P1-16。未接続機能は隠す判断を優先し、初回供給・鉄道開業を成立させる。
3. **異常入力と通常プレイを検証する**: P1-06〜09、P1-12。高倍率も実効速度を測り、修正後の実パッケージで再確認。
4. **売りを伝える**: P1-10〜11、必要なP2-04/05。通常操作から作った街と沿線発展を見せる。
5. **継続保守・拡張**: P2の段階分割とP3の範囲管理。発売準備を全面リファクタリングへ置き換えない。

見積りの目安は、出荷停止事項だけで約7–14人日＋素材対応。初回体験・鉄道接続・障害対応・通常プレイQAを含む販売候補化は、重複作業をまとめて**約40–75人日規模**を初期計画とする。Claude照合前の25–45人日から上方修正した。これは未接続操作を非公開にする方針での粗い計画枠であり、P1全項目の上限保証ではない。既存モデルの接続契約と復元失敗の原因を確認後に再見積りする。P2/P3全項目を含む数字ではなく、商業的成功を保証する期間でもない。

### 最終受入チェック

- [ ] `web-ui-release`の対象コミット・dirtyなしのソースと配布物hashを特定できる。
- [ ] 開発環境のないPCで、配布物だけから製品UI・音・建物・鉄道が動く。
- [ ] 保存失敗を知らせ、最後に有効な都市と回復世代が保持される。
- [ ] ×・Alt+F4・ExitDesktopで変更を黙って失わず、起動時にContinue／新規開始を選べる。
- [ ] economy invariant復元失敗の原因と対応版が特定され、ジョブ・GPU障害の診断経路が確認される。
- [ ] 公開されている操作が実際のゲーム状態と保存へ反映する。
- [ ] 初回New Gameから供給・入居・収入・鉄道開業まで案内だけで到達する。技術経路は3難易度で合格済み。残りは日英の実UI操作と初見5人評価。
- [ ] 最低対象PCの実解像度・品質・UI込み性能と長時間の安定性が記録される。
- [ ] 日英・複数解像度でHUD、金額、文字、配置条件が読み取れる。
- [ ] 鉄道の実需要・収支が通常ループに接続され、都市への影響を映像と実データで説明できる。
- [x] 収録素材の配布根拠と必要noticeが実パッケージに揃う。
- [ ] ストア説明が現在遊べる内容・対応環境・既知制約に一致する。

棚卸しと改善チェックリストの完成後、P0-01〜03とP1-01〜02を完了し、P1-03の技術受入まで進めた。配布収集、終了確認、最終save read-back、backup保護、素材台帳、市債portfolioと会計・保存・UI接続、生活インフラから鉄道までのチュートリアルを実装済みである。P1-03では3難易度の空Standard都市を別processで作成・再開する受入を追加し、その過程で駅内edge欠落によるRail保存不具合を検出してsection v9で修正した。必須`web-ui-release`、CTest 36/36、Web UI check、Vitest 55/55、更新package検査、3難易度の受入は合格。P1-03の残りは日英×3難易度の実WebView操作と外部初見5人の評価である。

## 13. Claude版との照合結果とAstra版の訂正

2026-09-06に[super_document_claude.md][claude]を読み、重要な指摘を現行コードとローカル実行ログへ戻って確認した。単純な追記ではなく、既存の機能一覧・点数・工数・完了条件も整合させた。以下の「採用」は、その不具合を今回すべて実機再現したという意味ではない。確認済みのコード経路、過去ログの事実、今後の提案を区別している。

### 採用・統合した指摘

| Claude版の論点 | 照合結果・反映内容 | 対応ID |
|---|---|---|
| §3.2・§11 P0-09: タイトルを飛ばす／Credits誤配線 | 無条件start_new_gameとSettingsへの遷移を確認。通常起動の部品有無と実際の導線を区別 | B12、P1-13 |
| §3.4・§11 P0-04: 終了で未保存内容を失う | WM_CLOSE経路と終了後の保存を確認。既存autosaveはあるが、×・Alt+F4・ExitDesktop直前の保護は別問題 | B02、P0-02 |
| §3.4・§9: economy invariant復元失敗 | 実ログを確認。現在版での再現と原因は未確定として調査項目を追加 | B13、P1-14 |
| §3.4・§8: ジョブ例外とGPU障害 | ジョブ共通通知の欠落を確認。GPUはFatalログを残すため、その存在を認めたうえで診断・案内を強化 | B14、P1-15、P2-09 |
| §2.2・§6: インフラの選択肢と公園 | 通常配置可能な供給施設3種と、通常の公園操作の不足を確認。役割が異なる少数の追加を提案 | P2-11、P2-12 |
| §2.3・§3.7: 鉄道投資を都市経営へ結びつける必要 | 旅客数は容量・頻度からの簡易式。Multimodalの通常接続と運賃収入が不足。Astra初版の「可視化中心」を訂正 | B15、P1-10 |
| §2.1・§3.1: 専門ゾーンと実効果の差 | 観光・倉庫・先端産業のラベルが独立需要分類を表さない点を採用。Mixedと密度の実作用は維持して記述 | B16、P1-16 |
| §3.6・§11: 素材出典とtextureパス | ID 1〜30の出典不足と読込ルートの未検証を確認。権利侵害そのものが判明したとは記載しない | B03、B18、P0-03、P2-15 |
| §3.4・§8: 無制限ログとremove→rename | 実ログ約57.6 MiB、設定・単独worldの置換を確認。通常都市コンテナの置換と分けて改善 | B17、P2-14、P2-15 |
| §3.8・§6: 開始プリセットと政策ヘルプ | 改善案として採用。強制的な政策変更やfixture補正に依存しない完了条件を追加 | P2-13、P2-16 |
| §8・§11: 版番号・配布・UI負債 | CMake 0.1.0とbuild_info 1.0.0の不一致を追加。既存の配布・UI・再現性項目へ統合し重複計上を回避 | B11、P0-01、P1-12、P2-01〜03 |

### そのまま採用しなかった断定・修正案

| 指摘・案 | 採否と理由 |
|---|---|
| 「100×は64 step/frame上限で破綻するので10×以上を隠す」 | 一律の削除は不採用。20 Hz・100×で必要なのは60 FPSなら約33.3 step/frame。約31.25 FPS未満や長フレームでは上限に達し得るため、P1-09で実効速度と負荷を測る |
| 「前面展望はVキーの奥にありUI導線がない」 | 不採用。[final.html][html]にtrainCabButton、[runtime.js][runtime]に操作処理がある。発見しやすさ・初回案内は別のUX課題 |
| 「運行間隔・駅利用指標がない」 | 言い換えて採用。[rail_network][rail]にfrequency・headway・station usageはある。問題は実需要を根拠にした利用者数と通常会計への接続 |
| 「unordered_mapがあるため電力系の決定性が危うい」 | 今回の根拠では欠陥扱いしない。[power_utility][power]では検索用途と、隣接・島のsortが確認できる。反復順が結果へ影響する具体経路または再現が必要 |
| 「textureの..参照を一律拒否」 | 正常な../roads参照も壊すため不採用。正規化後に許可assetルート内か判定する |
| 「ゾーンの区別はすべて表示だけ」 | 不採用。Mixedは独立command、densityは間口に作用する。専門用途の需要モデルと高さ保証の不足を限定して記載 |
| 「ジョブ例外で地形ページが欠落する」「クラッシュ情報がない」 | 前者は障害注入で未再現、後者はFatalログがあるため断定しない。共通の失敗通知と診断不足として採用 |
| 「未接続操作はすべて常時表示される」 | Astra初版も修正。HTMLのhiddenはあるがCSSのdisplay指定が競合し得る。computed style・focusの実画面確認まで露出状態を確定しない |
| 「同価格帯で唯一」「競合平均以上」「修正すれば価格を必ず正当化できる」 | 網羅的な比較・購入者検証がないため不採用。競合価格は第8節の公式情報を維持し、製品価値の提案と実証を区別 |
| 「全enum・災害・全施設を発売前に実装」「未使用コードは全部削除」 | 発売必須にはしない。使える機能と構想を明示し、鉄道と都市の主ループを優先。必要な診断キーや将来用基盤は個別判断 |
| 「変更をすべてcommitすることがP0」 | 現在の作業を無差別にcommitする案は不採用。販売対象の再現可能なsnapshotと検証履歴をP1-12の完了条件にする |

**Astra自身の訂正:** ごみ・通信・広域物流・地域連携・多モード交通を、内部基盤と通常プレイ機能へ分け直した。機能3.5→3.0、差別化3.0→2.5、8観点単純平均2.6→2.4へ修正。鉄道接続を実装課題に含めて販売候補化の工数も見直した。Claude版の点数や優先度をそのままコピーしたものではない。

Claude版との照合時点ではコードを変更していなかったが、その後に棚卸しを確定してP0実装へ進んだ。第5.4節と第11〜12節は追補後の再ビルド・実行結果へ更新済み。初回の`out/astra_audit_manifest.json`は初版時点の記録として保持する。

## 14. 根拠ファイル

以下のリンクは今回の作業環境の絶対パス。行番号は監査時点のもので、後続修正で変わり得る。

[main]: C:/Users/toru3700X/Desktop/Metroplex/engine/app/main.cpp
[claude]: C:/Users/toru3700X/Desktop/Metroplex/super_document_claude.md
[main8046]: C:/Users/toru3700X/Desktop/Metroplex/engine/app/main.cpp:8046
[main10613]: C:/Users/toru3700X/Desktop/Metroplex/engine/app/main.cpp:10613
[renderer4102]: C:/Users/toru3700X/Desktop/Metroplex/engine/graphics/dx12/dx12_renderer.cpp:4102
[runtimelog]: C:/Users/toru3700X/AppData/Local/Metroplex/logs/metroplex.log
[coretests]: C:/Users/toru3700X/Desktop/Metroplex/tests/core_simulation_tests.cpp
[zonestray]: C:/Users/toru3700X/Desktop/Metroplex/workplace/ui/src/features/zones/ZonesTray.tsx
[settingscpp]: C:/Users/toru3700X/Desktop/Metroplex/engine/shipping/settings.cpp
[materialruntime]: C:/Users/toru3700X/Desktop/Metroplex/engine/assets/material_runtime.cpp
[main1980]: C:/Users/toru3700X/Desktop/Metroplex/engine/app/main.cpp:1980
[main2540]: C:/Users/toru3700X/Desktop/Metroplex/engine/app/main.cpp:2540
[main8071]: C:/Users/toru3700X/Desktop/Metroplex/engine/app/main.cpp:8071
[pui]: C:/Users/toru3700X/Desktop/Metroplex/engine/ui/player_ui.cpp
[menu]: C:/Users/toru3700X/Desktop/Metroplex/engine/ui/menu.cpp
[session]: C:/Users/toru3700X/Desktop/Metroplex/engine/game/game_session.cpp
[sessionh]: C:/Users/toru3700X/Desktop/Metroplex/engine/game/game_session.h
[session259]: C:/Users/toru3700X/Desktop/Metroplex/engine/game/game_session.cpp:259
[session109]: C:/Users/toru3700X/Desktop/Metroplex/engine/game/game_session.cpp:109
[finance]: C:/Users/toru3700X/Desktop/Metroplex/engine/finance/municipal_finance.cpp
[advisor]: C:/Users/toru3700X/Desktop/Metroplex/engine/ui/advisor_news.cpp
[tutorial]: C:/Users/toru3700X/Desktop/Metroplex/engine/ui/tutorial.cpp
[terrain]: C:/Users/toru3700X/Desktop/Metroplex/engine/terrain/terrain_heightfield.cpp
[tedit]: C:/Users/toru3700X/Desktop/Metroplex/engine/terrain/terrain_edit.cpp
[hydro]: C:/Users/toru3700X/Desktop/Metroplex/engine/terrain/hydrology.cpp
[roadtool]: C:/Users/toru3700X/Desktop/Metroplex/engine/transport/road_tool.cpp
[roadsource]: C:/Users/toru3700X/Desktop/Metroplex/engine/transport/road_network_source.cpp
[roadupgrade]: C:/Users/toru3700X/Desktop/Metroplex/engine/transport/road_upgrade.h
[roadbuilder]: C:/Users/toru3700X/Desktop/Metroplex/engine/corridor/road_builder.cpp
[corridor]: C:/Users/toru3700X/Desktop/Metroplex/engine/corridor/corridor_definition.h
[zoning]: C:/Users/toru3700X/Desktop/Metroplex/engine/land_use/zoning_placement.cpp
[parcelbridge]: C:/Users/toru3700X/Desktop/Metroplex/engine/building/zoned_parcel_bridge.cpp
[development]: C:/Users/toru3700X/Desktop/Metroplex/engine/building/building_development.cpp
[parcel]: C:/Users/toru3700X/Desktop/Metroplex/engine/building/parcel_building.cpp
[growables]: C:/Users/toru3700X/Desktop/Metroplex/engine/assets/growable_buildings.cpp
[civicrender]: C:/Users/toru3700X/Desktop/Metroplex/engine/graphics/civic_facility_render.cpp
[utilityrender]: C:/Users/toru3700X/Desktop/Metroplex/engine/graphics/utility_facility_render.cpp
[world]: C:/Users/toru3700X/Desktop/Metroplex/engine/world/chunk_world.cpp
[poplod]: C:/Users/toru3700X/Desktop/Metroplex/engine/simulation/population_lod.cpp
[migration]: C:/Users/toru3700X/Desktop/Metroplex/engine/simulation/migration_feedback.cpp
[economy]: C:/Users/toru3700X/Desktop/Metroplex/engine/economy/aggregate_economy.cpp
[goods]: C:/Users/toru3700X/Desktop/Metroplex/engine/transport/goods_flow.cpp
[freight]: C:/Users/toru3700X/Desktop/Metroplex/engine/freight/logistics_system.cpp
[housing]: C:/Users/toru3700X/Desktop/Metroplex/engine/land_use/residential_housing.cpp
[landvalue]: C:/Users/toru3700X/Desktop/Metroplex/engine/land_use/land_value.cpp
[power]: C:/Users/toru3700X/Desktop/Metroplex/engine/power/power_utility.cpp
[water]: C:/Users/toru3700X/Desktop/Metroplex/engine/water/water_utility.cpp
[utilities]: C:/Users/toru3700X/Desktop/Metroplex/engine/utilities/utility_system.cpp
[civic]: C:/Users/toru3700X/Desktop/Metroplex/engine/civic/civic_services.cpp
[outcomes]: C:/Users/toru3700X/Desktop/Metroplex/engine/civic/civic_outcomes.cpp
[assignment]: C:/Users/toru3700X/Desktop/Metroplex/engine/transport/network_assignment.cpp
[demand]: C:/Users/toru3700X/Desktop/Metroplex/engine/transport/transport_demand.cpp
[multimodal]: C:/Users/toru3700X/Desktop/Metroplex/engine/transport/multimodal_transport.h
[rail]: C:/Users/toru3700X/Desktop/Metroplex/engine/rail/rail_network.cpp
[railrender]: C:/Users/toru3700X/Desktop/Metroplex/engine/graphics/rail_render.cpp
[railvehicleruntime]: C:/Users/toru3700X/Desktop/Metroplex/engine/rail/rail_vehicle_runtime.cpp
[station]: C:/Users/toru3700X/Desktop/Metroplex/engine/rail/station_builder.cpp
[railupgrade]: C:/Users/toru3700X/Desktop/Metroplex/engine/rail/rail_upgrade.cpp
[railline]: C:/Users/toru3700X/Desktop/Metroplex/engine/rail/rail_line_builder.cpp
[railvehicle]: C:/Users/toru3700X/Desktop/Metroplex/engine/rail/rail_vehicle_runtime.cpp
[regional]: C:/Users/toru3700X/Desktop/Metroplex/engine/regional/regional_system.cpp
[inspection]: C:/Users/toru3700X/Desktop/Metroplex/engine/ui/inspection.cpp
[dataviz]: C:/Users/toru3700X/Desktop/Metroplex/engine/ui/data_visualization.cpp
[notifications]: C:/Users/toru3700X/Desktop/Metroplex/engine/ui/notification_center.cpp
[savemanager]: C:/Users/toru3700X/Desktop/Metroplex/engine/shipping/save_manager.cpp
[citysave]: C:/Users/toru3700X/Desktop/Metroplex/engine/shipping/city_save.cpp
[leaveguard]: C:/Users/toru3700X/Desktop/Metroplex/engine/shipping/leave_guard.h
[citysave33]: C:/Users/toru3700X/Desktop/Metroplex/engine/shipping/city_save.cpp:33
[citysave48]: C:/Users/toru3700X/Desktop/Metroplex/engine/shipping/city_save.cpp:48
[worldsave]: C:/Users/toru3700X/Desktop/Metroplex/engine/persistence/world_save.cpp
[settings]: C:/Users/toru3700X/Desktop/Metroplex/engine/shipping/settings.h
[audio]: C:/Users/toru3700X/Desktop/Metroplex/engine/audio/audio_system.cpp
[assetbuilder]: C:/Users/toru3700X/Desktop/Metroplex/engine/assets/asset_builder.cpp
[assetcommand]: C:/Users/toru3700X/Desktop/Metroplex/engine/assets/asset_command.cpp
[assetcatalog]: C:/Users/toru3700X/Desktop/Metroplex/engine/assets/published_asset_catalog.cpp
[webview]: C:/Users/toru3700X/Desktop/Metroplex/engine/platform/windows/webview2_host.cpp
[webview198]: C:/Users/toru3700X/Desktop/Metroplex/engine/platform/windows/webview2_host.cpp:198
[paths]: C:/Users/toru3700X/Desktop/Metroplex/engine/shipping/runtime_paths.cpp
[renderer]: C:/Users/toru3700X/Desktop/Metroplex/engine/graphics/dx12/dx12_renderer.cpp
[jobs]: C:/Users/toru3700X/Desktop/Metroplex/engine/jobs/job_system.cpp
[fixture]: C:/Users/toru3700X/Desktop/Metroplex/engine/app/population_city_fixture.cpp
[roadrender]: C:/Users/toru3700X/Desktop/Metroplex/engine/graphics/road_render.cpp
[dressing]: C:/Users/toru3700X/Desktop/Metroplex/engine/graphics/parcel_life_dressing.cpp
[window]: C:/Users/toru3700X/Desktop/Metroplex/engine/platform/windows/win32_window.cpp
[log]: C:/Users/toru3700X/Desktop/Metroplex/engine/core/log.cpp
[buildinfo]: C:/Users/toru3700X/Desktop/Metroplex/engine/shipping/build_info.h
[legacy]: C:/Users/toru3700X/Desktop/Metroplex/workplace/legacy/app.js
[legacy2760]: C:/Users/toru3700X/Desktop/Metroplex/workplace/legacy/app.js:2760
[legacycss]: C:/Users/toru3700X/Desktop/Metroplex/workplace/styles/legacy.css
[runtime]: C:/Users/toru3700X/Desktop/Metroplex/workplace/runtime.js
[html]: C:/Users/toru3700X/Desktop/Metroplex/workplace/final.html
[i18n]: C:/Users/toru3700X/Desktop/Metroplex/workplace/localization.js
[transportcatalog]: C:/Users/toru3700X/Desktop/Metroplex/workplace/ui/src/features/transport/catalog.ts
[protocol]: C:/Users/toru3700X/Desktop/Metroplex/workplace/ui/src/bridge/protocol.ts
[bridge]: C:/Users/toru3700X/Desktop/Metroplex/workplace/ui/src/bridge/webViewBridge.ts
[app]: C:/Users/toru3700X/Desktop/Metroplex/workplace/ui/src/app/App.tsx
[hint]: C:/Users/toru3700X/Desktop/Metroplex/workplace/ui/src/components/PlacementHint.tsx
[buildtray]: C:/Users/toru3700X/Desktop/Metroplex/workplace/ui/src/features/build/BuildTray.tsx
[packagejson]: C:/Users/toru3700X/Desktop/Metroplex/workplace/ui/package.json
[packaging]: C:/Users/toru3700X/Desktop/Metroplex/scripts/package_release.ps1
[packagevalidate]: C:/Users/toru3700X/Desktop/Metroplex/scripts/validate_package.ps1
[verifyhead]: C:/Users/toru3700X/Desktop/Metroplex/scripts/verify_head.py
[benchscript]: C:/Users/toru3700X/Desktop/Metroplex/scripts/benchmark_city_50000.bat
[cmake]: C:/Users/toru3700X/Desktop/Metroplex/CMakeLists.txt
[presets]: C:/Users/toru3700X/Desktop/Metroplex/CMakePresets.json
[buildbat]: C:/Users/toru3700X/Desktop/Metroplex/build.bat
[tests]: C:/Users/toru3700X/Desktop/Metroplex/tests/test_main.cpp
[audiodoc]: C:/Users/toru3700X/Desktop/Metroplex/docs/AUDIO_RUNTIME.md
[audiorights]: C:/Users/toru3700X/Desktop/Metroplex/assets_source/audio_sources/README.md
[audioprovenance]: C:/Users/toru3700X/Desktop/Metroplex/assets_source/audio_sources/PROVENANCE.md
[p0build]: C:/Users/toru3700X/Desktop/Metroplex/out/p0_complete_build_test.log
[p0package]: C:/Users/toru3700X/Desktop/Metroplex/out/p0_package_final.log
[p0capture]: C:/Users/toru3700X/Desktop/Metroplex/out/p0_final_ui.png
[p0savelog]: C:/Users/toru3700X/Desktop/Metroplex/out/p0_complete_profile/Metroplex/logs/metroplex.log
[p1build]: C:/Users/toru3700X/Desktop/Metroplex/out/p1_01_build_test.log
[p1ui]: C:/Users/toru3700X/Desktop/Metroplex/out/p1_01_ui_audit.log
[p1package]: C:/Users/toru3700X/Desktop/Metroplex/out/p1_01_package.log
[p102build]: C:/Users/toru3700X/Desktop/Metroplex/out/p1_02_build_test.log
[p102ui]: C:/Users/toru3700X/Desktop/Metroplex/out/p1_02_web_ui_check.log
[p102package]: C:/Users/toru3700X/Desktop/Metroplex/out/p1_02_package.log
[standardacceptance]: C:/Users/toru3700X/Desktop/Metroplex/docs/STANDARD_NEW_GAME_ACCEPTANCE.md
[p103probe]: C:/Users/toru3700X/Desktop/Metroplex/tools/shipping_probe.cpp
[p103report]: C:/Users/toru3700X/Desktop/Metroplex/out/p1_03_acceptance/p1_03_acceptance.md
[p103build]: C:/Users/toru3700X/Desktop/Metroplex/out/p1_03_build_test.log
[p103ui]: C:/Users/toru3700X/Desktop/Metroplex/out/p1_03_web_ui_check.log
[p103package]: C:/Users/toru3700X/Desktop/Metroplex/out/p1_03_package.log
[tutoriali18ntest]: C:/Users/toru3700X/Desktop/Metroplex/workplace/ui/src/bridge/tutorialLocalization.test.ts
[sfxgenerator]: C:/Users/toru3700X/Desktop/Metroplex/scripts/generate_project_sfx.py
[texturemanifest]: C:/Users/toru3700X/Desktop/Metroplex/assets_source/textures/buildings/textures.manifest
[thirdparty]: C:/Users/toru3700X/Desktop/Metroplex/THIRD_PARTY.md
[shippingdoc]: C:/Users/toru3700X/Desktop/Metroplex/docs/SHIPPING.md
[tutorialdoc]: C:/Users/toru3700X/Desktop/Metroplex/docs/TUTORIAL.md
[releasecheck]: C:/Users/toru3700X/Desktop/Metroplex/docs/RELEASE_CHECKLIST.md
[progressdoc]: C:/Users/toru3700X/Desktop/Metroplex/docs/PROGRESSION.md
[savedoc]: C:/Users/toru3700X/Desktop/Metroplex/docs/SAVE_COMPATIBILITY.md
[perfdoc]: C:/Users/toru3700X/Desktop/Metroplex/docs/PERFORMANCE_BUDGET.md
[readme]: C:/Users/toru3700X/Desktop/Metroplex/README.md
[instruction]: C:/Users/toru3700X/Desktop/Metroplex/Instruction.md
[buildlog]: C:/Users/toru3700X/Desktop/Metroplex/out/astra_audit_build_test.log
[uilog]: C:/Users/toru3700X/Desktop/Metroplex/out/astra_audit_ui_check.log
[verifylog]: C:/Users/toru3700X/Desktop/Metroplex/out/astra_audit_verify_head.log
[ctestlog]: C:/Users/toru3700X/Desktop/Metroplex/build/web-ui-release/Testing/Temporary/LastTest.log
[capture]: C:/Users/toru3700X/Desktop/Metroplex/out/astra_audit_ui.png
[perfsteady]: C:/Users/toru3700X/Desktop/Metroplex/out/astra_audit_perf50k.txt
[perfburst]: C:/Users/toru3700X/Desktop/Metroplex/out/astra_audit_burst50k.txt
[perfplay]: C:/Users/toru3700X/Desktop/Metroplex/out/astra_audit_play50k.txt



## 2026-09-07 実プレイ指摘の対応一覧

本節に9項目の調査・対応状況を統合し、本書を優先度と進捗の正本とする。鉄道関連の工数はP1-10と共通であり、重複計上しない。

| 項目 | 状態・判断 | 優先度 | 工数目安 | 関連ファイル | 完了条件 |
|---|---|---|---|---|---|
| Fillの上書き | 空白からは空白の連続領域、既存指定からは同用途の連続領域に制限。別用途を越えない | P1 | 0.5日 | engine/land_use/zoning_placement.cpp、engine/app/main.cpp | 空白・住宅・商業を並べた境界テストが合格 |
| 鉄道の影響 | 接続実装済み。徒歩圏の居住・雇用から需要を計算し、道路交通・開発・経常会計へ反映。通常tickの6決算比較と途中再開検証も完了 | P1 | 既存P1-10に統合、8–15日 | engine/rail/rail_network.cpp、engine/app/main.cpp、engine/finance/municipal_finance.cpp | 人口・雇用・経路から需要を算定、無需要では乗客ゼロ、運賃と運行費を一度だけ計上。道路交通・到達性の変化を比較 |
| 建物名編集 | 調査タイトルを編集してEnterで確定、Escapeで取消。世代付き建物参照で対象を検証し、名前をセーブ | P1 | 0.5–1日 | workplace/runtime.js、engine/building/parcel_building.cpp、engine/persistence/building_save.cpp | 名前の変更・不正入力拒否・保存再開が合格。IME確定Enterで誤送信しない |
| 敷地の地面 | 改善。前庭・店舗前・工場敷地の地面処理を確率による省略から常時候補に変更。駅の軌道間にも地盤面を追加 | P2 | 1–3日 | engine/graphics/parcel_life_dressing.cpp、engine/graphics/rail_render.cpp | 道路や建物と重ならず、傾斜地を含む昼間の近景で確認。全ての建物間の隙間を舗装する変更ではない |
| RCI+Oの日本らしさ | 未解消。屋根の不具合修正とアート方向の見直しは別。共通の段差塔・大きい基壇・装飾形状の反復は用途ごとに見直しが必要 | P2 | 5–10日 | engine/assets/growable_buildings.cpp、engine/graphics/growable_building_mesh.cpp | 戸建、片廊下共同住宅、雑居ビル、工場、オフィスの代表作例を昼間の同倍率で比較し採用。窓割・階高・外階段・バルコニー・看板の尺度を統一 |
| レールと枕木 | 既に立体形状と簡易反射あり。専用画像テクスチャの割当はない。今回レール鋼材を低粗さ、非金属面を距離で減衰する手続き的粒状表現へ | P2 | 0.5–1日 | engine/graphics/rail_render.cpp、shaders/basic.hlsl | shader build合格。近景で鋼材と道床を判別し、遠景でちらつきを増やさない。環境映り込みや専用画像素材を追加したという意味ではない |
| スライダーの巻戻り | 操作中とnative応答待ちはsnapshotによる上書きを抑止。税率はCtrlを押してドラッグ開始すると0.2ポイント刻み | P1 | 0.5日 | workplace/legacy/app.js | ドラッグ中の旧snapshotを無視、同値の応答で同期再開、応答期限切れで正本へ復帰 |
| 駅利用状況 | 駅別の乗降・平均待機・毎時積み残しへ変更済み。容量由来の生成と均等配分を撤去 | P1 | P1-10と共通 | engine/rail/rail_network.cpp | 駅ごとの乗降・待機・積み残しと輸送力を別集計し、運休・増結・需要増に対応。単なる表示更新で完了としない |
| 住宅の凹んだ屋根 | 切妻・寄棟の面の回転符号を修正。片流れは従来方向を維持 | P1 | 0.5日 | engine/assets/growable_buildings.cpp | 中央が高い山形になり、棟と屋根面がつながる |

### 鉄道の確認根拠（P1-10実装前の監査記録）

`RailNetwork::tick`は `capacity_per_hour * clamp(0.35 + frequency_per_hour * 0.02, ...)` で乗客数を生成している。駅のusageはこれを停車駅数で均等に割る。mode shareとroad reliefも頻度由来であり、人口・雇用・OD割当から実測した値ではない。mainの通常財政tickに鉄道運賃・運行費の入力は見当たらない。数値が変わることだけで、都市経営への正しい接続の証拠としない。

名前はBuildingSaveVersion 3の追加領域に保存する。既存のBuildingEntityのPODレイアウトは変更しない。

### 期待インパクトと検証状況

操作修正は再操作・誤上書きの削減、名前編集は都市への愛着と対象識別の改善、景観修正は敷地と建物の接地感改善を狙う。鉄道需要・会計の接続は交通投資を判断できる経営情報、日本的な建物群は景観の統一と差別化につながる。

実装時の検証結果：必須のweb-ui-release全ビルド・CTest 36/36、UI検査56/56合格。ゲーム画面での最終手動確認は未実施であり、表中の視覚的な完了条件は確認待ち。鉄道の実需要・通常財政との連携、およびRCI+O全体の外観見直しは未解消。

### P1-14 実都市 Abiko（人口1408人）の確認 — 2026-09-07

ユーザーの実セーブ（都市ID `5fe2e6cd7d182198940485ab403b1da2`、1952年11月、tick 83896）をコピーし、隔離したLOCALAPPDATAで検証。web-ui-releaseを再ビルドし、ゲーム本体の `restore_city_state` → capture → 保存 → decode → live restore を2プロセスで繰り返した。両方終了コード0、`City source live restore passed: Abiko` と `City save self-test passed` を確認。economy invariantによるロード失敗はこの都市では再現しない。

人口1408・道路71・ゾーンセル26181・区画292・建物260・表示上の資金391118を各保存で維持。元セーブのSHA-256は検証前後で `192EF5A9ADE49DF0968A8CC40411CE133226E0CCB7B0E38346D577FEA394A629` と一致し、変更していない。

ただしauthoritative state hashは原本5034787285302978657 → 初回17128320982083979411 → 2回目11832370141076192602と変化した。主要値の維持とロード成功は確認できたが、内部差分が再構築カウンタ等か実データの変化かは未特定。P1-14全体は完了とせず、この差分の切り分けを残す。実画面の操作・時間進行・鉄道需要の正しさは今回の検証対象外。

再現用に `--save-self-test-source=<path>` を既存self-testへ追加。必ずテスト用プロファイルを指定して使用する。証跡は `out/abiko_1408_acceptance/profile/Metroplex/logs/metroplex.log`、`out/abiko_1408_acceptance/profile_second/Metroplex/logs/metroplex.log`、ビルドログは `out_abiko_build.log`。この検証の工数はP1-14に含む。次の完了条件はハッシュ差分の説明と、問題のある実データ変化があれば回帰テストによる修正確認。

### P1-10 通常都市の鉄道需要・会計接続 — 2026-09-07

状態：需要計算・UI・通常ループ接続を実装。従来の容量由来の乗客生成は撤去した。下記の6決算比較・保存再開検証を追加しP1-10を完了とする。これは通常シミュレーション処理による技術受入であり、人による画面操作の受入はP1-03で別管理する。上記の未接続という初回監査記録より本節を優先する。

- 建物の入居量でチャンク人口と就業人口を配分し、雇用入居量で実際の雇用を配分する。駅から500m以内の建物を最寄り駅に割り当て、目的地の雇用・商業と距離によって行先需要を決める。需要のない駅・徒歩圏外・未接続は乗客を生成しない。
- 運行中の停車駅から乗換可能な経路を探索し、徒歩・道路の代替所要時間と鉄道の歩行・乗車・待ち時間・運賃負担から選択率を求める。列車増発は待ち時間と輸送力に作用する。運行時間計算のm/km混同を修正。
- 路線輸送力と駅処理能力で乗客を制限し、駅別乗車・降車・平均待機人数・積み残し/時を集計。待機は平均人数の推定、積み残しは毎時の未輸送需要であり、個人別の永続待ち行列ではない。乗換は乗降を各駅に計上し、実際に利用した各Serviceの運賃を合算する。
- 集計したチャンク別鉄道分担率を道路ODの発生地側へ反映し、道路に割り当てる旅客交通量を削減。貨物は削減しない。道路ODと鉄道ODは同一の個人台帳ではなく、チャンク単位の集計連携である。到達性・地価・建物開発への入力も更新する。
- 既存saveの既定運賃は$2.50。種別ごとの運賃を一般化費用と収入に反映する。経常会計はゲーム内の圧縮経済として「代表1時間分の運賃・運行費」を1会計期の額として採用する（現実の月間営業時間倍にはしない）。その他収入・その他運営に含め、予算画面に次回決算の鉄道見込みを別表示。運休時も駅・軌道の維持費は残る。会計の同一tick再実行による二重計上を防止。
- 空間需要は派生データとして約1秒ごとに更新し、ロード・路線操作時にも再計算する。建物・人口・鉄道・既存の会計記録をセーブ正本とし、新しい需要キャッシュだけを保存することはしない。開発効果は次の地価・開発更新、現金への反映は次の決算。

関連ファイル：`engine/rail/rail_network.h/.cpp`、`engine/app/main.cpp`、`engine/finance/municipal_finance.h/.cpp`、`engine/transport/transport_demand.h/.cpp`、`engine/ui/inspection.h/.cpp`、`workplace/runtime.js`、`workplace/legacy/app.js`。検査は`tests/core_simulation_tests.cpp`と`tests/test_main.cpp`。既存の`MultimodalTransportSystem`は通常ゲームの正本として採用していない。

期待インパクト：鉄道の投資判断に実需要・待ち時間・維持費を使えるようにし、需要の乏しい路線の赤字と、住宅・職場を結んだ路線の効果を区別できる。通常tickによる複数会計期比較は下記で完了。実画面での操作確認はP1-03、より大きな都市・長時間負荷はP1-09の受入に含める。


P1-10検証結果：`build.bat test`によるweb-ui-release再ビルドとCTest **36/36**、UI検査 **56/56**が合格。無需要、徒歩圏外、切断、運休、増発、過大需要による積み残し、路線復元後の同値、道路OD削減と人数保存、運賃・費用差分、同一決算tickの再実行を検査した。技術受入の旧「路線を作るだけで乗客が出る」条件は撤去し、運行成立と旅客需要を別検証にした。

Abiko（1408人）の原本コピーでの同一状態比較：

| 条件 | 利用者/時 | 運賃の期額見込み | 運行・維持費の期額見込み |
|---|---:|---:|---:|
| 保存された運行状態 | 27.5665 | 68.9163 | 705.0337 |
| 全路線運休 | 0 | 0 | 11.0880 |
| 元の運行状態へ復元 | 27.5665 | 68.9163 | 705.0337 |

比較とその後のsave/loadは終了コード0。証跡：`out/p110_abiko_final/profile/Metroplex/logs/metroplex.log`、`out_p110_final.log`、`out_p110_ui.log`。原本を直接編集せず隔離プロファイルを利用した。この比較は瞬時の需要と復元を検証し、複数月の自然な人口・開発変化を検証したものではない。再現には既存セーブself-testへ追加した `--rail-demand-test` を使用する。


### P1-10 仕上げ検証：Abikoの6決算比較と途中再開

同一の1408人セーブから、運行継続、全路線運休、運行継続の再実行、3決算後に保存して別プロセスで残り3決算、を比較した。実際のmainのシミュレーションtickを使用し、描画待ちだけを省いて進める。開始83896、3決算目88800、終了96000。初月は残り104tickなので、経過時間は約5.04か月で6回の月末決算を通過する。「丸6か月」の試験とは区別する。重大通知による自動停止も検証モードでは解除して進めるため、人の操作受入やFPS計測ではない。

| 終了時指標 | 運行継続 | 全路線運休 | 判断 |
|---|---:|---:|---|
| 人口 | 1426 | 1426 | 差なし。開始から18人増 |
| 建物数 | 260 | 260 | この条件では新築増加なし |
| 利用者/時 | 27.5476 | 0 | 需要に基づき継続・運休へ反応 |
| 積み残し/時 | 0 | 0 | 運行継続側も容量不足なし |
| 運賃の期額見込み | 68.8691 | 0 | 運賃で費用を賄えない路線 |
| 運行・維持費の期額見込み | 705.0337 | 11.0880 | 運休後も駅・軌道の維持費を計上 |
| 市の資金 | 430324.10 | 434002.51 | 運行継続側が3678.41少ない |
| 最終期の経常収支 | +6720.99 | +7334.78 | 市全体は両条件で黒字 |
| 道路通勤OD量 | 270.8242 | 288.1988 | 鉄道運行で約6.03%減少。道路全車種の実測交通量ではない |
| 住宅地価スコア平均 | 0.680191 | 0.679247 | 運行側が0.0944ポイント高い（100点換算） |
| 雇用到達性 | 0.772586 | 0.768413 | 運行側が0.4173ポイント高い（100点換算） |

運行継続の再実行は記録した全項目で一致。途中保存・再開も全項目が絶対誤差1e-8以内で一致し、資金の差は約5.82e-11のみ。路線による交通・到達性の便益と維持費の負担は区別できるが、この都市では人口や建物数の増加差までは生じなかった。これだけから全マップの投資回収や長期バランスが良好とは判定しない。

**発見して修正した不具合（P1、工数0.5日）:** 月末の財政処理で施設の実効予算が変わった後、公共サービスの古い配分キャッシュを保存していた。3決算後のセーブでは、配分＋未使用が433.014、更新後の能力が433.013となり、別プロセスで`restored civic invariant failure`になった。`capture_city_state`が施設数の不一致だけでなく`civic_snapshot.dirty`も確認し、保存前に再計算するよう修正。整合性条件や許容誤差は緩めていない。期待インパクトは月末の正常なプレイからロード不能セーブが生まれる経路の解消。関連ファイルは`engine/app/main.cpp`、診断は`tools/shipping_probe.cpp`。完了条件は月末保存の別プロセス再開と連続実行との一致で、今回確認済み。P1-14の元のeconomy invariant事象とは別原因である。

再現スクリプト：`scripts/run_city_rail_soak.ps1 -SourceSave <save> -OutputRoot out/<new-test-directory>`。web-ui-releaseを使用し、原本をコピーして各条件のLOCALAPPDATAを隔離。原本hashの維持、運休中の乗客・運賃ゼロ、再実行と途中再開の記録値一致を自動検証する。証跡は`out/p110_abiko_months_final/*/Metroplex/logs/city_soak.csv`、`out_p110_months_final.log`。失敗再現は`out/p110_abiko_months/resumed/Metroplex/logs/metroplex.log`に残した。


### 2026-09-07 P1-04 — HUDの数字・操作結果の読みやすさ

**状態:** 実装とブラウザ受入を完了。Windowsの表示スケールを実際に150%へ切り替えたゲーム内確認は未実施のため、チェックリストは未完了を維持する。以下のDPR検証はOS側DPI切替とは区別する。

| 対応 | 優先度 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件・結果 |
|---|---|---|---|---|---|
| トップバーの常時表示を1指標へ整理 | P1 | 0.5–1人日 | `100/1316%`のような数字の詰まりをなくし、実供給不足を見落とさない | `workplace/runtime.js`、`workplace/styles/legacy.css`、`workplace/final.html` | 実供給率／実処理率だけ常時表示。容量比はホバー・キーボードフォーカスで名称・意味とともに表示。容量13160%、実供給40%でも40%・赤判定を維持。クリック／Enterで情報ビューへ移動。確認済み |
| 更新中のフォーカスとアイコンを保持 | P1 | 0.5人日 | 定期更新で操作先を見失わない | `workplace/runtime.js`、`workplace/ui/src/bridge/cityStatus.test.ts` | 同じボタンを再利用し、更新後もフォーカス・描画用クラスを維持。Edgeで確認済み |
| 狭い画面のHUD配置・大きな金額 | P1 | 0.5–1人日 | 全12サービスと資金を見失わず都市を管理できる | `workplace/styles/legacy.css`、`workplace/runtime.js` | 狭い幅ではトップバー2段、下部ツールも別段。旧CSSによる末尾2サービスの非表示を解除。資金・人口・月収支を保持し、大きな数値は日英の短縮表記、正確な値はtitleに保持。3密度で主要HUD同士の衝突と数値の親枠超過なし |
| 建設不可の対処と起動案内 | P1 | 0.5人日 | 理由を読んだ後に何を変えるか分かる | `workplace/ui/src/components/PlacementHint.tsx`、`workplace/ui/src/styles/construction.css`、`workplace/runtime.js` | 資金不足・急勾配・起伏・道路距離・急カーブ・角度・占有・短距離に日英の対処を追加。既存の成功通知に費用と残高が出て、同一取引で重複しないことを確認。起動案内からWebViewの実装名を除去し、トップバーの下段と重ならない位置へ移動 |
| Windows実機DPI最終確認 | P1 | 残り0.5人日 | OSとWebViewの倍率差による問題を除外 | `build/web-ui-release/bin/metroplex.exe` | Windows 150%設定で実ゲームを開き、チュートリアル・予算・情報ビューを併用して欠けと重なりを確認。未実施 |

**検証:** `build.bat test`で必須のweb-ui-releaseビルド・Web UI検査・CTest **36/36**合格。その後のUI調整は`build.bat build`で再配置・検査済み。`npm --prefix workplace/ui run check`でTypeScript・JS構文・Vitest **56/56**合格。Headless Edgeで日英×3密度×4画面条件の**24レイアウト**を検査。条件は1920×1080/DPR1、1280×720/DPR1、1280×720/DPR1.5、853×480/DPR1.5。後二者は1920×1080および1280×720を150%で表示した場合のCSS寸法に相当する。ボタン全12個の表示、数値の境界、下部HUD同士の重なり、更新後のフォーカスとアイコン、詳細の可視性、Enterの送信、建設不可の対処、成功通知の費用・残高・重複抑止を確認。これはテスト用snapshotを渡したUI受入であり、実都市の経済値の検証や全パネルの実機受入とは区別する。

**証跡・再実行:** `out_p104_build.log`、`out_p104_final_build.log`、`out_p104_ui.log`、`out_p104_acceptance.log`、`out/p104/`のスクリーンショット。`scripts/verify_hud_layout.cjs`で再現できる。ビルド済み`build/web-ui-release/bin/web_ui`を`python3 -m http.server 8767 --bind 127.0.0.1 --directory build/web-ui-release/bin/web_ui`で配信し、Playwrightが解決できるNode環境で`node scripts/verify_hud_layout.cjs`を実行する（Edgeを使用）。検証は原本セーブを変更しない。


### 2026-09-07 数値の意味・計算式の再点検（P1-04／P1-10追補）

前回のHUD受入は境界と操作の検査であり、表示値の意味の一致を保証していなかった。今回、道路・鉄道の指標、住宅・雇用・財政のトップバー、路線詳細、履歴グラフへの接続、および鉄道の運行計画・交通選択の関連式を点検した。全シミュレーションの全数式を検証済みとはしない。固定係数があるだけではバグとは判定せず、表示専用の捏造値、説明のない指標変換、調整可能なモデル仮定を区別する。

| 発見・対応 | 優先度 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件／状態 |
|---|---|---|---|---|---|
| 道路53%は`clamp(1.5−最大V/C)`という評価値だった | P1 | 0.5日 | グラフ97%との見かけの矛盾を解消 | `engine/app/main.cpp`、`workplace/runtime.js` | トップバーを実際の最大V/Cへ接続し、97%なら97%表示。100%超も保持。名称は最大道路混雑率（交通量／容量）。色は80%未満良好、100%以下注意、超過は危険。履歴は月次、HUDは現在値なので時点差は残る。修正・テスト済み |
| 鉄道100%は過負荷でない路線割合で、利用率ではなかった | P1 | 0.5日 | 空気輸送を成功と誤認しない | 同上、`workplace/legacy/app.js` | トップバーを運行中／全路線数へ変更。路線詳細の混雑率は「輸送力利用率（利用者／毎時輸送力）」と定義を表示。修正済み |
| UIの乗車時間は駅数×2.6＋3.5分で、距離を参照しなかった | P1 | 0.5日 | 架空の所要時間を排除 | `workplace/legacy/app.js`、`engine/app/main.cpp` | `rideTimes`を削除。nativeの`cycle_time_minutes`を「運行周期（計画値・折返し含む）」として表示。未取得は—とし代用値を作らない。実車の乗車時間とは呼ばない。修正済み |
| 住宅は1−開発圧力、雇用は1−失業率×5、財政は1−ストレスを説明なしに百分率表示 | P1 | 0.5日 | 指標を元の単位と意味で読める | `engine/app/main.cpp`、`workplace/runtime.js` | 住宅開発圧力・失業率・財政ストレスをそのまま送信・表示。住宅需要は善悪と断定せず中性色。名称はフォーカス／ホバーで明示。元のqualityは旧native HUD等に残るため、将来その画面を製品化する際は統一が必要。修正済み |
| 路線詳細を開いたままだと値が更新されない | P1 | 0.5日 | 運行変更や利用者増減を即座に確認 | `workplace/legacy/app.js` | 正本値が変わった時に再描画、編成操作のフォーカスを復元、改名中は入力を維持。開いた状態で利用者28→91更新をEdgeで確認。修正済み |
| 運行周期が距離／固定80km/h（種別倍率）＋停車駅数×1.5＋固定6分 | P1 | 2–4日 | 短距離路線の過剰な周期・運行本数と実車速度の乖離を減らす | `engine/rail/rail_network.cpp:1437`、`engine/rail/rail_vehicle_runtime.cpp` | 未修正のモデル課題。速度制限・加減速・停車・折返しを共有パラメータ化し、短長距離・駅数・線形差に対する周期と実車測定を照合する。係数だけの場当たり的変更はしない |
| 交通選択でcycle/2へさらに停車時間を加算するため、停車時間が二重計上される疑い | P1 | 1–3日 | 鉄道が不当に遅い経路と評価される可能性を除去 | `engine/transport/multimodal_transport.cpp:50`、`engine/rail/rail_network.cpp:1722` | 未解消。cycleに含む走行・停車・折返しを分離し、各ODの乗車・待ち・乗換時間の内訳を統一。同じODで駅数増加と停車時間ゼロを比較する回帰が完了条件 |
| 毎時輸送力は本数×240人、運行費は編成×120＋本数×35の固定モデル | P2 | 2–4日 | 編成長・車種・距離の選択に費用と輸送力の意味を持たせる | `engine/rail/rail_network.cpp:1441` | 現モデルとして残す。車種／両数／運行距離・時間と結び付け、車両を増やした時に容量と費用が説明可能に変化すること。設定値の単位・根拠を明示 |
| 最大道路V/Cは最混雑区間を表すため「都市全体の97%が混雑」とは限らない | P2 | 0.5–1日 | 一区間の問題と都市全体の問題を区別 | `engine/app/main.cpp:14852`、`workplace/legacy/app.js` | 最大値の名前は維持。今後平均・容量超過区間数と問題区間への移動を追加し、特定道路だけを混雑させた都市で確認 |

**検証:** `web-ui-release`全ビルド・配布UI検査・CTest36/36、UI check58/58。Edgeの日英24レイアウトに加え、計画周期9.2分の正本表示と路線詳細を開いたままの利用者更新を検証。`scripts/verify_hud_layout.cjs`を更新。証跡は`out_metrics_build.log`、`out_metrics_ui.log`、`out_metrics_browser.log`。セーブや経済係数自体は今回変更していない。鉄道計画モデルの残課題はこの節で管理し、P1-10の既存需要・収支接続試験がそれらを解消したという扱いにはしない。


### 2026-09-07 鉄道の時間・輸送力の統一とAbiko増備比較

**実装済み:** 前節の固定速度・停車二重加算・固定240人の課題に対応。計画値は無信号待ちの基準であり、実運行の信号競合による遅延まで常に一致するという意味ではない。

| 対応 | 優先度 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件／検証 |
|---|---|---|---|---|---|
| 実車と共通の走行処理で計画時間を算出 | P1 | 2–4日 | 距離・速度制限・加減速・停車位置を運行計画へ反映 | `engine/rail/rail_vehicle_runtime.cpp/.h`、`engine/rail/rail_network.cpp/.h` | 同じroute planと50msの積分を使う単編成の往復計算。走行・途中停車・終点折返しを分離。信号待ちなし実車の往復と0.11秒以内で照合。車両速度・線路速度制限・加速低下で時間が増え、途中通過で短縮する回帰が合格 |
| 同じ停車時間を乗車経路へ二度足さない | P1 | 1–3日 | 鉄道選択の過大な時間ペナルティを解消 | `engine/rail/rail_network.cpp`、`engine/transport/multimodal_transport.cpp` | 各停車駅への到着時刻から方向別OD乗車時間を求める。発駅の停車と終点折返しを乗車時間へ混ぜず、待ち時間を一度加算。multimodal側の追加停車時間も除去。既存の乗換モデルは残す |
| 本数上限を実車の終点待機にも反映 | P1 | 1日 | 計画本数と描画列車の走行周期の乖離を防ぐ | `engine/rail/rail_vehicle_runtime.cpp`、`engine/app/main.cpp` | 線路上限で余る時間を両終点の間隔調整待機へ配分。実車1編成の往復と3600／本数を0.2秒以内で照合。UIに走行・途中停車・折返し・間隔調整の内訳を表示 |
| 定員を車両仕様へ接続し、表示編成も統一 | P1 | 1–2日 | 車両・両数の変更が輸送力に反映される | `engine/rail/train_builder.cpp`、`engine/app/rail_vertical_slice.h`、`engine/app/main.cpp`、`engine/graphics/rail_render.cpp` | authored車両は`compile_train`が各車の定員を合算したcapacityを使用。通常編成は明示した3両×80人の仕様。短路線だけ描画を1両に減らす処理を廃止。定員500人なら毎時容量＝本数×500の回帰が合格 |
| 編成仕様を保存・再開で維持 | P1 | 0.5–1日 | 再開で定員や走行性能が戻る不具合を防ぐ | `engine/persistence/world_save.cpp`、`tests/test_main.cpp` | Rail section v10で長さ・最高速度・加減速・定員を保存。旧形式は既定仕様で読込。定員777人の保存復元、旧v2/v3読込、通常セーブ回帰が合格。計画キャッシュは保存せず再構築 |
| 再計算の上限・キャッシュ | P1 | 実装に含む | 毎tickの仮走行による負荷増大を避ける | `engine/rail/rail_network.cpp`、`engine/rail/rail_vehicle_runtime.cpp` | 経路・停止パターン・編成性能・地形由来の線路ノード／速度のsignatureが変わる時だけ計算。4時間分の固定tickで打切り、不成立時は架空の本数を作らない |

**Abiko比較:** 元の1408人セーブを保護コピーし、1・2・3編成の3条件を同じtick 83896から96000まで、6決算を通して比較（経過約5.04か月）。全条件で人口1426・建物260。線路上限24本/時に1編成から到達するため、増備で輸送力を増やせないケースである。

| 最終値 | 1編成 | 2編成 | 3編成 |
|---|---:|---:|---:|
| 本数／運行間隔 | 24本/時・2.5分 | 24本/時・2.5分 | 24本/時・2.5分 |
| 毎時輸送力 | 5760人 | 5760人 | 5760人 |
| 利用者 | 80.0076人/時 | 80.0076人/時 | 80.0076人/時 |
| 最大道路V/C（交通配分モデル） | 83.9710% | 83.9710% | 83.9710% |
| 市の資金 | $429,661.02 | $428,940.89 | $428,220.76 |
| 最終経常収支 | +$6,598.91 | +$6,478.91 | +$6,358.91 |

2編成は1編成より資金が$720.13、3編成は$1440.26少ない。増備の効果がない時に利用者を人為的に増やさない。運休比較では利用者・運賃0、最大道路V/C103.8562%、道路OD288.1988（運行時237.7368）。線路上限そのものは従来の`capacity_paths_per_hour`を尊重しており、信号方式ごとの上限校正や運行費の車種・車両キロ別モデル化は別改善として残る。

**保存・再開:** 3決算後に別processで再開してさらに3決算進めた結果と、連続実行・再実行が全CSV指標で1e-8以内に一致。原本SHA256 `192EF5A9ADE49DF0968A8CC40411CE133226E0CCB7B0E38346D577FEA394A629`不変。

**残すリスク:** 多数の検証processを同時起動した一度だけ、checkpoint開始時に`save header is truncated`を検出。元・コピーのSHA256は一致し、別出力フォルダで全比較・再開を再実行して合格したが、原因解消とは扱わない。優先度P1、調査0.5–1日、期待インパクトは一過性の読込失敗の除去、関連`engine/shipping/city_save.cpp`と`out/abiko_timing_resume_final/checkpoint/Metroplex/logs/metroplex.log`。完了条件は並行読込での再現条件特定と、有効なファイルに対する短読込の判定／処理検証。P1-07へ関連付ける。

**検証と証跡:** 必須web-ui-releaseビルド・配布UI検査、CTest36/36、UI check58/58、日英24レイアウト・路線詳細更新検査が合格。`out_rail_timing_release.log`、`out_rail_timing_ui.log`、`out_rail_timing_browser.log`、`out_abiko_trainsets_final.log`、`out_abiko_timing_resume_verified.log`。比較CSVは`out/abiko_rail_timing_final/`と`out/abiko_timing_resume_verified/`。再現scriptは`scripts/compare_rail_trainsets.ps1`と`scripts/run_city_rail_soak.ps1`。後者は経済モデルの通常tick比較であり、ユーザー画面を使った手動運転試験ではない。


### 2026-09-07 P1-07：セーブ並行読込の競合修正

前項の「save header is truncated」等の一過性失敗は、読込元パスに固定名 `.load.session` / `.load.world` を付けて展開していたことによる競合だった。同じ保存を別プロセス・別スレッドが読むと、互いの展開ファイルを切り詰めたり削除したりしていた。修正前の実行ファイルでAbikoを12プロセスから同時に読むと4件が失敗し、`cannot open session save` / `save file read failed` を再現した。元セーブの破損ではない。

| 優先度 | 対応 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件・結果 |
|---|---|---|---|---|---|
| P1 | 読込ごとにOS一時領域へ専用ディレクトリを排他的に作成し、終了時に削除 | 0.5–1人日 | 並行読込・検証・インポートでの取り合いを解消 | `engine/shipping/city_save.cpp` | 修正後12プロセス×8スレッド×20回＝1,920読込が成功。読込元に展開ファイルを作らない |
| P1 | session・world・metadataの全検証成功後に出力へ反映 | 0.5人日 | worldだけ壊れている場合にも現在の都市を保持 | `engine/shipping/city_save.cpp`, `tools/shipping_probe.cpp` | 正常session＋破損worldで都市名・world hash・metadataを保持し、エラーを返す回帰テスト成功 |
| P1 | コンテナの実ファイル長と部品長を確保前に照合、短い・余剰データを拒否。world内のcountだけで巨大reserveしない | 0.5人日 | 小さな偽ヘッダーによる巨大確保を防ぐ | `engine/shipping/city_save.cpp`, `engine/persistence/world_save.cpp` | 空・28byteの偽ヘッダー・world破損・末尾余剰を拒否。地形サンプル・接続ID・住宅建設batchは残存bytesから確保可能数を検査 |
| P1 | 回帰テストを標準テストへ登録 | 0.5人日 | 修正の後戻りを検出 | `tools/shipping_probe.cpp`, `CMakeLists.txt` | `metroplex_city_load_safety`を含むweb-ui-releaseの37テスト成功 |

検証ログ：
- `out_p107_final_tests.log`：web-ui-release、37/37成功。
- `out/p107_before/`：修正前12プロセス中4件失敗。
- `out/p107_after/`：修正後12プロセス、計1,920並行読込で失敗0。元データ一致も検査。
- `out_p107_readonly.log`：Windows ACLで読込元フォルダーへの新規ファイル作成を禁止し、書込プローブの拒否とAbiko読込成功を確認。検証後ACLを復元。
- `out_p107_abiko_resume.log`：Abiko 1,408人から6決算を実行。連続実行・再実行・3決算後保存して再開の全数値が1e-8以内で一致。元セーブのSHA256も維持。

この競合修正の時点ではP1-07全体は未完了扱いとした（下記の追加対応で完了）。読込競合は解消したが、実体を伴う大容量ファイルについて、全sectionと検証用コピーを合算したメモリ予算、上限超過時の扱いを統一する作業は残る。現状のファイルサイズ上限・個別件数上限・実長チェックを総メモリ上限と同一視しない。保存方式の全量コピー削減も別途検討対象。


### 2026-09-07 P1-07追加：共有メモリ予算の導入・完了

都市コンテナ、world、建物データの読込で同じ `LoadMemoryBudget` を共有する。標準上限は2 GiB。確保前にファイル部品、worldの入力・チェックサム用コピー、全sectionの配列・文字列、直接resizeする地形・接続ID・住宅建設batch、旧形式の建物拡張を合算する。セッションは形式上限（各vector 256件、各文字列4096文字）を先に予約する。部品の一時バッファは展開後に解放する。

これは読込の追加メモリに対する保守的な予約額であり、実測RSSやゲーム全体の上限ではない。既存都市の保持分は含めない。各レコードには本体の4倍と128byteの余裕を計上し、vector拡張、検証用コピー、参照検証用コンテナを見込む。ネストした配列・文字列は別途加算する。解放済みバッファの予約額も戻さず、累積値で判定する。将来形式に確保経路を追加するときは予算への計上も必須。

| 優先度 | 対応 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件・結果 |
|---|---|---|---|---|---|
| P1 | 共有の予算と乗算overflow防止 | 0.5–1人日 | 部分ごとの上限をすり抜ける過大確保を防ぐ | `engine/persistence/load_memory_budget.h`, `world_save.cpp/.h`, `building_save.cpp/.h`, `engine/shipping/city_save.cpp/.h` | 通常上限2 GiBで全読込段階を合算し、確保前に拒否。整数最大値の積でも予算値が巻き戻らない |
| P1 | メモリ上限・実メモリ不足を読込失敗として返す | 0.5人日 | 都市を維持し、破損とメモリ不足を区別できる | `engine/shipping/save_manager.cpp`, `workplace/runtime.js` | budget超過を明示。`bad_alloc`も境界で捕捉。都市名・world hash・metadataを保持する回帰テスト成功 |
| P1 | 境界値・偽件数・通常都市の回帰検証 | 0.5人日 | 制限が形だけにならず、正常セーブも受け入れる | `tools/shipping_probe.cpp`, `scripts/run_city_rail_soak.ps1` | 必要額ちょうどで成功、1byte不足で拒否。チェックサムを再計算したUINT64_MAX件数を拒否。少量の実データで標準2 GiBを超える件数を装うケースも確保前に拒否。Abikoの160同時読込・6決算の途中再開が成功 |

検証結果：
- `out_p107_budget_verified_tests.log`：web-ui-releaseの37テスト。
- `out_p107_budget_abiko_verified.log`：Abikoのファイル1,621,403 bytes、予約額15,947,283 bytes（約15.2 MiB）。境界値・偽件数・160同時読込で失敗0。
- `out_p107_budget_abiko_resume.log`：連続・再実行・途中再開の全数値が1e-8以内で一致、元セーブhash維持。
- `workplace/runtime.js`の構文チェックと対象ファイルのdiff whitespaceチェック成功。

保存形式のversion変更はない。P1-07は完了。実行中のゲーム全体を含むRSS・最低スペックでの余裕の評価はP1-09の性能検証として扱う。


### 2026-09-07 P1-08：性能指標・測定条件の修正完了

過去の表の`fps`は瞬間FPSの算術平均だったため、その値を実時間平均FPSとして扱わない。今回から主値を `frames / wall_seconds` に統一した。過去の測定表は監査時点の記録として残し、新しい実行結果とそのまま比較しない。

| 優先度 | 対応 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件・結果 |
|---|---|---|---|---|---|
| P1 | 実時間FPS・p95/p99・1% lowを定義とともに出力 | 0.5–1人日 | カクつきを隠す平均や異なるlow定義での誤比較を防ぐ | `engine/app/performance_statistics.h`, `engine/app/main.cpp`, `tests/performance_statistics_tests.cpp` | 10ms＋90msが20 FPSになる回帰テスト成功。nearest-rank `ceil(p*N)`、遅い`ceil(N*0.01)`件の平均msの逆数を採用。固定rendererのpercentileも同じrankに統一 |
| P1 | シミュレーションと描画の計測区間を一致 | 0.5人日 | 倍速の設定と実効速度を区別する | `engine/app/main.cpp` | unclampedな直前フレーム時間に、同じフレームのticks・要求倍率・CPU/GPU時間を対応。要求シミュレーション秒数と達成比を出力 |
| P1 | 測定条件・ビルド由来を記録 | 0.5人日 | 別条件・別実行ファイルの誤比較を防ぐ | `scripts/write_build_identity.cmake`, `CMakeLists.txt`, `engine/app/main.cpp` | 実クライアント解像度、画質、vsync、Web UI有無、native UI draw calls、GPU、build時commit＋dirtyを出力。Git不在時はunknown。検証manifestには実行ファイルSHA256も保存 |
| P1 | 未知scenarioを拒否し、共通構成で検証 | 0.5人日 | typoをstatic計測として扱う事故を防ぐ | `scripts/verify_performance_capture.py`, `scripts/benchmark.py`, `scripts/run_render_benchmark.ps1`, `engine/app/main.cpp` | 未知名は非0終了・結果ファイルなし。スクリプトの既定buildをweb-ui-releaseへ統一 |

検証：
- `out_p108_verified_tests.log`：web-ui-releaseの38テスト。
- `python3 scripts/verify_performance_capture.py`：50,000人のfixture、960×540、warmup 12・計測80フレーム。全フレームCSVからFPS、p95/p99、1% low、実効速度と要求達成比を独立再計算し一致を確認。未知scenario拒否も検証。
- 出力は`out/p108_capture/result.txt`、`result.txt.frames.csv`、`verified.json`。仕様は`docs/PERFORMANCE_BUDGET.md`へ記載。

P1-08は完了。この短時間・Web UIなしの実行は計測処理の検証であり、最低PCでの60 FPS達成や通常UIの性能を示すものではない。通常UI・長時間・複数速度での実用性能評価はP1-09で実施する。


### 2026-09-07 P1-09：通常UI検証・長時間試験（実行中）

専用 `--perf-ui-soak` と `scripts/run_ui_soak.ps1` を追加。WebViewを含む通常UIを有効にし、10秒ごとに調査／財政／統計／路線／ニュース／道路／ゾーンを切り替え、カメラのパン・ズームを継続する。x1/x2/x10/x100を各80秒で巡回。専用LOCALAPPDATAプロファイルへ30秒後・以降120秒ごとに通常のautosave経路で保存し、保存件数・失敗件数・時間を記録する。読み込むAbikoはコピーを使い元hashを照合する。

測定：1920×1080、Medium、vsync off、Ryzen 9 3900X／RTX 3080。プロセス群（WebView子プロセスを含む）のWorking Set・Private Bytes・GPU Dedicated Usageを15秒ごとに記録。Working Set合算は共有ページの重複を含むため、物理RAMの一意な消費量とは扱わない。native telemetryのDXGI VRAMは親プロセスのみ。空欄のGPUカウンターは未取得であって0ではない。

| 優先度 | 対応／発見 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件・状態 |
|---|---|---|---|---|---|
| P1 | 管理画面でx1表示のままシミュレーションが止まる不整合 | 0.5人日 | 財政・統計・鉄道を見ながら都市を運営できる | `engine/ui/player_ui.h`, `engine/app/main.cpp`, `tests/performance_statistics_tests.cpp` | 修正済み。管理6画面は進行、ポーズ・設定等は停止。Abikoで財政・統計・鉄道画面中もtickが進むことを確認 |
| P1 | 計測自体が全フレーム詳細を保持してメモリを増やす | 0.5人日 | 長時間試験の観測負荷を減らす | `engine/app/main.cpp` | 修正済み。詳細は遅い8フレームのみ保持。全フレーム時間・速度は別の軽量配列／CSVとして残す |
| P1 | カメラ用100ms上限がシミュレーションの実時間を切り捨てる | 0.5人日 | x1で都市の時間が遅れる問題を解消 | `engine/game/simulation_clock.h`, `engine/app/main.cpp`, `tests/performance_statistics_tests.cpp` | 修正済み。実時間からtick予算を積算し64 step上限は維持。200Kの60秒試験で達成率0.857→0.999977。高倍率の上限到達は別途測定 |
| P1 | 200Kの描画データ更新が同期的に大きく停止 | 2–5人日（要分割更新等の検討） | x1の遅れと周期的なカクつきを減らす | `engine/app/main.cpp`のvisual_projection、`engine/graphics/growable_building_mesh.cpp`等 | 未解消。60秒試験で最大811ms、うちvisual projection約772ms。GPU約4.8ms、実効x1約0.857。全体mesh再生成／転送の削減を検討する |
| P1 | 通常Web UI・隔離autosave・メモリ観測のハーネス | 1人日 | 再現可能な通常UI負荷試験を行う | `scripts/run_ui_soak.ps1`, `scripts/summarize_ui_soak.py`, `engine/platform/windows/webview2_host.*`, `engine/graphics/dx12/dx12_renderer.*`, `engine/app/main.cpp` | 60秒のAbiko／200KでUI・保存・CSV採取を確認。最初のnative画面切替だけの試験はWebパネル検証として扱わず、実Webボタン経由へ修正して再試験 |

短時間結果（製品性能の保証ではない）：
- `out/p109_abiko_ui/`：60秒、平均506.3 FPS、p99 12.66ms、1% low 40.53 FPS、x1達成0.977。autosave成功、財政UI画像を確認。
- `out/p109_200k_ui_smoke/`：60秒、平均131.0 FPS、p99 22.59ms、1% low 6.74 FPS、x1達成0.857。約0.8秒の停止を検出。
- `out_p109_ui_tests.log`：38/38成功。
- `out/p109_200k_clock/`：時計修正後60秒、平均135.65 FPS、p99 22.289ms、1% low 6.81 FPS、x1達成0.999977、autosave約96.5ms。低頻度の長フレームは依然残り、p99だけでは体感停止を表せない。
- `out_p109_clock_tests.log`：時計修正後38/38成功。

最初の `out/p109_50k_hour/` は時計修正のため手動中断した（完走・クラッシュのいずれにも数えない）。修正版の各3600秒試験は別ディレクトリで実施し、終了はそれぞれの `completed.json` とsummaryで確認する。建設トレイ切替は実際の建設成功の証明ではなく、施設配置・撤去を伴う試験は残る。大規模fixtureは路線画面の操作を行うが、営業路線を持つ都市の長時間鉄道運行負荷をこれだけで検証済みとはしない。最低対象PCも未検証。P1-09は未完了／未合格のままとする。

修正版の長時間実行先は `out/p109_50k_hour_v2/` → `out/p109_200k_hour_v2/`（各1時間、順次実行）。開始直後の50Kではx1/x2の進行と最初のautosave成功を確認。これは完走結果ではない。使用exe SHA256は `d096e01e15cbc45eef992e092ee0297838f805d5fe253f08730af7865a92a1da`。`out_p109_capture_recheck.log` の独立計測検証も成功。実機RAMは約32 GiB。長時間結果が揃うまでは合格判定を行わない。

### 2026-09-07 P1-09：各1時間試験の終了確認（14:35）

`p109_50k_hour_v2` は13:27:00、`p109_200k_hour_v2` は14:27:07に終了。両方とも3600秒、終了コード0、autosave各30回成功・失敗0。completed.jsonとsummary.jsonを確認した。上記「実行中」はこの記録で更新する。

| 都市 | 全速度混合平均FPS | p99 | 1% low FPS | x1のp99 | x100平均FPS |
|---|---:|---:|---:|---:|---:|
| 50K | 61.51 | 67.10ms | 12.64 | 47.25ms | 22.03 |
| 200K | 70.76 | 81.18ms | 10.36 | 39.39ms | 14.04 |

速度別の負荷が異なるので混合平均から通常プレイの性能を断定しない。x1でも暫定p99基準33.3msを超えており、性能合格にはしない。プロセス群Private Bytesは50Kで約1.20→1.36GB、200Kで約1.41→1.72GB（10進GB）。増加理由は履歴・キャッシュ・計測配列等との切り分けが必要で、リークなしとは未判定。保存・継続実行の試験は完走したが、長フレーム、実建設、営業路線の長時間負荷、最低PCは残る。P1-09全体は未完了。

### 2026-09-07 P1-09：景観の再生成を削減

処理を建物本体・公共施設・景観・敷地装飾に分けて計測。20万人の更新では建物本体約26ms、施設約1.3ms、景観約560–680ms、敷地装飾約29ms。大半は変化していない景観の再生成だった。

景観meshを保持し、地形内容または通常都市の道路状態が変わった場合のみ再生成する。通常都市の植生にも適用。カメラ移動による未編集地形のロード／アンロードでは無効化しない。新しい `TerrainHeightfield::render_content_hash()` は生成設定と編集済みページを参照し、従来の保存・検証用state_hashは変更しない。別の地形生成設定、編集、保存復元を区別する回帰テストを追加。景観の保持に追加のCPUメモリを使うが、GPU描画用のgeometryを削る変更ではない。

同じPC・1920×1080・Medium・Web UI・x1・60秒の比較（長時間合格の代用ではない）：

| 指標 | 修正前 `out/p109_phases_baseline/` | 修正後 `out/p109_landscape_200k_v2/` |
|---|---:|---:|
| 平均FPS | 132.10 | 153.85 |
| p99 | 24.63ms | 24.65ms |
| 1% low FPS | 6.51 | 25.23 |
| 最大フレーム時間 | 792.89ms | 147.62ms |
| 100ms超 | 15回 | 6回 |
| 500ms超 | 15回 | 0回 |
| x1達成率 | 0.999986 | 0.999997 |

景観再利用時の処理は約2.4ms。p99は改善しておらず、少数の大きな停止を減らした結果として評価する。最初のキャッシュ版 `out/p109_landscape_200k/` は地形residency変更でも再生成していたため、採用結果はv2とする。

| 優先度 | 作業 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件／状態 |
|---|---|---|---|---|---|
| P1 | 静的景観の保持と内容ベースの無効化 | 1人日 | 周期的な約0.8秒の停止を減らす | `engine/app/main.cpp`, `engine/terrain/terrain_heightfield.*`, `tests/terrain_footprint_tests.cpp` | 実装済み。20万人60秒で500ms超0回。terrain residency・編集・復元・seed差の回帰テストを含む38テスト成功（`out_p109_landscape_content_tests.log`） |
| P1 | 建物・敷地装飾を区画単位で差分更新し、転送も分離 | 2–4人日 | 残る100ms超を削減 | `engine/app/main.cpp`, `engine/graphics/growable_building_mesh.cpp`, `engine/graphics/parcel_life_dressing.cpp`, `engine/graphics/dx12/dx12_renderer.cpp` | 未実装。建物本体約26ms＋装飾約29msの全体更新と全体転送が残る。建設・撤去・地形編集・ロードで表示整合性を保ち、最大時間と100ms超の回数を再測定する |
| P1 | GPU側の処理内訳と60FPS制限下の測定 | 1–2人日（改善工数は計測後） | ローポリ画風に見合うGPU負荷へ調整 | `engine/graphics/dx12/dx12_renderer.cpp`, `shaders/` | 未実施。今回の主改善はCPU側であり、GPU使用率改善とは主張しない |

P1-09全体は未完了。景観キャッシュ後の各1時間試験は未実施。

#### 追加：公共施設・建物本体・区画装飾の分離（検証中）

Abikoでは公共施設mesh再生成が約130msを占めていた。施設ごとのキー（ID、種類、位置、向き、地形内容等）で保持するよう変更。景観だけを保持した `out/p109_landscape_abiko/` に対して、施設保持後 `out/p109_facility_abiko/` では再利用時約1.6msまで短縮。保存成功を確認した。

さらに `growable_building_body_revision` を追加し、入居状況の変化を建物本体の再生成条件から分離。階数・建設段階・資産revision・敷地・地形は引き続き再生成対象とする。`ParcelLifeDressingCache` は区画ごとの装飾を保持し、活動帯・敷地・建物占有範囲・地形・予算が変わった区画のみ作り直す。今回の更新で使われなかった区画は保持対象から除去する。キャッシュはCPU側の追加メモリを使用する。描画用meshの結合・GPUへの全体転送はまだ残る。

関連：`engine/graphics/growable_building_mesh.*`, `engine/graphics/parcel_life_dressing.*`, `engine/app/main.cpp`。テストでは入居変化による本体key維持、階数変更・撤去による無効化、装飾のキャッシュ有無によるgeometry／metrics一致、キャッシュ廃棄を確認する。

`out_p109_facility_edit_check.log` の短い12フレーム検査は、軽量化後には地形編集の遅延反映前に終了して失敗した。合格扱いにはしない。検査を「12回編集→入力終了→残り時間で反映」に改め、`Terrain edit batch` のログも要求する（`--perf-terrain-edit-limit=12`, `scripts/verify_landscape_cache.py`）。従来の連続terrain-edit計測は上限指定なしで維持する。

再利用後にも残っていた変更判定の二重走査と、結合用vectorの容量不足による繰り返しコピーを削減した。`growable_building_revisions` は本体とシーンのrevisionを1回の地形判定から返す。既存のWeb UI構造検査も旧関数名の文字列からこのAPIへ追従し、専用authored mesh経路の検査自体は維持した。

途中版の `out/p109_incremental_200k/` は360秒、x1/x2/x10/x100を巡回し正常終了。autosave3回成功、失敗0。x100平均15.46 FPSで、高倍率の快適性まで達成したとは言わない。全速度で500ms超0回だったが、最大447msのフレームが残った。そのフレームはvisual projection約4.4ms、転送0bytesであり、今回削減した景観再生成とは別要因。UI更新等を含む未計測時間の追加切り分けが必要。これは最終バッファ改善前の途中版の結果である。

最終実装のテスト：`out_p109_incremental_final_tests_v2.log` 38/38成功。装飾キャッシュは非キャッシュ生成との一致、予算変更、建物占有範囲変更、地形キー変更、表示対象外への変更、未使用区画の廃棄を検査。本体revisionは入居変化で維持、階数変更・撤去で更新することを検査。terrain content hashはカメラresidency・編集・退避・復元・seed変更を検査。施設の配置・撤去をGUIで反復する受入は別途残る。

現在の残作業は、本体形状が変わった際の区画単位更新、GPU転送の分割、GPU描画負荷の計測と削減、UI等の長フレームの切り分け、最終版での長時間再検証。CPU側再利用を実装した範囲と区別する。

#### 最終ビルドの短時間結果

exe SHA256: `f0f56478eb2ed49b4a22140eae6ff301e5b81c6951de2a43b995144bf389911f`。1920×1080・Medium・Web UI・x1・60秒。最終版は `out/p109_optimized_200k/` と `out/p109_optimized_abiko/`。両方とも正常終了、autosave各1回成功、保存失敗0、Abiko元セーブのhash不変を確認。

| 都市・比較条件 | 平均FPS | p99 | 1% low FPS | 最大時間 | 100ms超 |
|---|---:|---:|---:|---:|---:|
| 200K 修正前（phases_baseline） | 132.10 | 24.63ms | 6.51 | 792.89ms | 15回 |
| 200K 最終版 | 150.06 | 24.81ms | 31.73 | 97.09ms | 0回 |
| Abiko 施設キャッシュ前（landscape_abiko） | 501.23 | 12.74ms | — | 220.89ms | 19回 |
| Abiko 最終版 | 532.15 | 12.62ms | 65.55 | 72.44ms | 0回 |

200Kのp99はほぼ不変。主な改善は少数の極端に遅いフレームの削減。最終版で500ms超も両都市0回。200Kのx1達成率0.999952。最終版の各60秒が常に100ms未満を保証するものではなく、途中版の6分試験では別要因の最大447msが残っている。

`out_p109_optimized_edit_check.log`: 12回の地形編集と遅延反映完了、景観再生成を確認。`out_p109_optimized_capture_check.log`: 生フレームCSVによる独立計測検証成功。`out_p109_incremental_final_tests_v2.log`: 38/38成功。対象ソースのdiff --check成功。

この段階で実装したのは、静的景観・公共施設・本体の再利用と区画装飾の差分生成。建物本体の形状変更時は全体再生成、GPU転送は全体結合のまま。GPU側の描画簡略化／カリング、転送分割、UI等の残る長フレーム解析、最終版の各1時間再検証、最低PCでの検証は未完了。P1-09のチェックは未完了を維持する。

### 2026-09-07 P1-09：GPUへの差分転送（検証中）

`Dx12Renderer::set_authored_building_mesh` の頂点・索引・補助データについて、前回キューへ送った内容と一致する先頭／末尾を除き、変更範囲のみ転送する。ハッシュによる推測ではなくバイト比較を使用。変更なしは転送0、拡張・バッファ再確保は必要範囲を送り直し、空のmeshとshutdownで比較用データを解放する。

同一フレーム内の複数変更は、先にキューへ入れた差分を維持して順番に適用する。ここを通常の「最後のuploadで以前のuploadを取消す」動作のままにすると、未転送部分が失われるため専用に扱う。GPU bufferの置換時は従来のretire処理で古いキューを取消し、新bufferへ全内容を送る。

`UploadDeltaTracker` のテストは、変更なし・1バイト変更・拡張・縮小・複数更新の遅延反映・バッファ置換・空meshからの復帰を含む1,000回の更新で、完全転送したCPU上の参照結果との一致を検証する。`out_p109_delta_readback_tests.log` は39/39成功。さらに `--perf-verify-authored-uploads` で計測終了後に実GPUから3bufferを読み戻し、期待する全バイトと比較する。readbackは通常フレームでは実行せず、計測時間の集計後に行う。

転送カウンターはアプリ起動後の累積値（初期化・warmupを含むキュー投入bytes）であり、PCIe実測帯域ではない。`--perf-full-authored-uploads`／`run_ui_soak.ps1 -FullAuthoredUploads` を比較用として残す。差分検出用にCPU側で前回の内容を保持するため、そのメモリと比較時間も評価する。三角形数や影・shaderの負荷はこの変更では減らしていない。

関連ファイル：`engine/graphics/upload_delta.h`, `engine/graphics/dx12/dx12_renderer.*`, `engine/app/main.cpp`, `tests/upload_delta_tests.cpp`, `scripts/run_ui_soak.ps1`, `scripts/summarize_ui_soak.py`, `scripts/verify_landscape_cache.py`, `CMakeLists.txt`。

#### 差分転送の比較結果（完了）

同一exe `de762233475b5a1063281602a11155ad8c20166047886c78153651ff1de85843`、1920×1080・Medium・Web UI・x1・各60秒。`out/p109_upload_full/` と `out/p109_upload_delta/`。どちらも16回の建物mesh更新、完全転送した場合の総量は1,006,907,072bytesで一致した。

| 指標 | 比較用の全体転送 | 差分転送 |
|---|---:|---:|
| キューへ投入した建物データ | 1,006,907,072bytes | 194,696,673bytes（約80.7%削減） |
| 平均FPS | 149.78 | 158.39 |
| p99 | 25.25ms | 22.07ms |
| 1% low FPS | 30.28 | 34.91 |
| 最大フレーム時間 | 95.34ms | 97.71ms |
| 100ms超 | 0回 | 0回 |
| GPU readback | 全バイト一致 | 全バイト一致 |

単発の短時間比較であり、平均FPSの約5.7%差を全環境の保証値にはしない。比較用全体転送モードも検証用CPUミラーを保持しているため、旧版そのもののRAM使用量と同一ではない。差分版のプロセス群Private Bytes最大は約1.63GB、全体転送版約1.66GBだったが、短時間・UIプロセス変動を含むのでメモリ改善とは断定しない。比較用ミラーはこの都市の表示データ約63MB相当をCPU側に保持する。

Abiko (`out/p109_upload_abiko/`) は本来155,036,438bytesの更新に対し34,096,619bytesを投入（約78.0%削減）、平均530.51FPS、p99 12.72ms。GPU readback一致・保存成功・元セーブhash不変。最大107.11ms、100ms超1回で、保存時間約105.95msも記録されている。時間の近さだけでこのフレームの原因を確定しない。

`out_p109_upload_edit_check.log` は実際の12回編集と遅延反映、3回の景観再生成、編集後GPU readback一致に成功。`out_p109_delta_readback_tests.log` は39/39成功。最終ビルドは `out_p109_delta_final_build.log`。検証後に試験プロセスは終了した。

| 優先度 | 作業 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件／状態 |
|---|---|---|---|---|---|
| P1 | 建物バッファの変更範囲だけGPUへ転送 | 1人日 | 更新時の転送・staging負荷を削減 | `engine/graphics/upload_delta.h`, `engine/graphics/dx12/dx12_renderer.*`, `tests/upload_delta_tests.cpp` | 実装済み。20万人で約80.7%削減、全体／差分／Abiko／地形編集でGPU内容一致 |
| P1 | 描画対象の空間分割・カリングと影のGPU計測 | 2–4人日（内訳計測後に見直す） | 表示外の三角形や影の処理を削減 | `engine/graphics/dx12/dx12_renderer.cpp`, `engine/graphics/road_render.h`, `shaders/` | 地域別の描画区間と3D範囲による可視判定を実装・比較中（下記追記）。影パス単独のGPU時間計測、60FPS固定条件の検証は残る |

転送範囲の差分化は完了したが、区画ごとの固定GPU領域への分割は別の未実装事項。P1-09全体の長時間・最低PC・GUI配置撤去受入は引き続き未完了。


### 2026-09-07 P1-09：建物・影の地域別描画

建物・公共施設・区画装飾を含むauthored meshの索引を128m単位の地域にまとめ、各区間の3D境界で描画を判定する。三角形の頂点・向き・重複数は維持する。地域をまたぐ三角形は全頂点を境界に含めるため、境界で切断しない。カメラは実shaderと同じcamera-relative行列・高さ・奥行きで判定し、影は光源行列のXY範囲で判定する（画面外の建物が落とす影を除外しない）。連続する可視区間は1回のdrawにまとめる。

頂点配列の順序は維持するが、索引の順序は地域ごとに変わる。前段の差分転送は引き続き使用し、実GPU readbackで整合性を確認する。索引の並べ替えで更新範囲が増える場合はあり、転送量の約81%削減という前段の数値をそのまま流用しない。

最初に試した「元の順序を256三角形ずつ区切る」方式は、離れた建物が同じ区間に混ざり、20万人俯瞰で三角形が約2%しか減らなかったため採用しなかった。記録は `out/p109_culling_off/`, `out/p109_culling_on/`。

検証：`out_p109_spatial_final_tests.log` は40/40成功。三角形集合・向き・区間範囲・空mesh・遠方座標・透視／平行投影・高い建物・near-planeをまたぐ範囲を確認。`scripts/verify_authored_culling.py` による住宅／駅／都市端／夜景の4条件では、地域別の索引を使ったカリング有無のnative backbufferが全バイト一致（`out/p109_spatial_visual/`）。元の索引順序との比較では住宅／都市端は一致、駅45画素・夜景222画素／各2,073,600画素に差があった。各条件でRGB差8超は1画素。元の描画順と完全同一とは主張しない。

地域分割はmesh更新時に再計算するためCPU負荷も追加される。都市全体の俯瞰では省ける建物が少なく、GPU負荷の改善は確認できていない。近距離条件は `run_ui_soak.ps1 -CameraHeight 220`、比較用全体描画は `-NoAuthoredCulling`。通常起動のカメラを変更するものではない。

#### 近距離比較（20万人、1080p Medium、Web UI、x1、各60秒）

同一exe SHA256 `3DD8161FC814C739E228EE4194785637A016EE706127F7EABFBC5394E8FF24BC`。カメラ高さ220mを基準に同一パン／ズーム。`out/p109_spatial_close_off/` と `out/p109_spatial_close_on/`。両モードとも地域別索引の生成・差分転送を行い、比較するのは可視判定の有無。旧版全体との比較ではない。

| 指標 | 全体描画 | 可視範囲のみ |
|---|---:|---:|
| 平均FPS | 354.78 | 374.53 |
| p99 | 15.25ms | 14.51ms |
| GPUフレーム時間平均 | 1.880ms | 1.832ms |
| 三角形カウンター平均（色パス等、影は含まない） | 1,450,850 | 855,407 |
| draw calls平均 | 394.1 | 398.8 |
| 最大フレーム | 119.56ms | 123.56ms |
| 100ms超／500ms超 | 5回／0回 | 2回／0回 |
| GPU readback | 全バイト一致 | 全バイト一致 |

三角形約41%減、平均FPS約5.6%増、GPU時間約2.6%減。単発60秒の差なので全環境・固定60FPS時の消費電力改善は保証しない。影パス単独の計測はまだなく、GPU時間差を影だけの効果とはしない。

転送bytesは両モード327,827,525／完全転送想定1,006,907,072（約67.4%減）。地域別に並べ替える前の194,696,673bytesより増えている。

俯瞰の試験 `out/p109_spatial_on/` は平均146.76FPS、GPU1.902ms、最大123.19ms、100ms超3回。分割前の `out/p109_culling_off/` は153.23FPS、GPU1.779ms、最大78.49ms、100ms超0回。exeは異なるが、地域分割の更新負荷があるため全面改善とは判定しない。次は静的部分の分割結果を再利用し、更新時のCPU負荷・索引転送の増加を抑える。

| 優先度 | 作業 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件／状態 |
|---|---|---|---|---|---|
| P1 | 地域別描画区間と可視判定 | 1–2人日 | 近距離で画面外の処理を省く | `engine/graphics/mesh_visibility.h`, `engine/graphics/dx12/dx12_renderer.*`, `tests/mesh_visibility_tests.cpp` | 実装済み。近距離で三角形約41%減。4条件のカリング有無画像一致 |
| P1 | 地域分割の更新結果再利用 | 1–2人日 | 俯瞰・建物更新時の追加CPU時間と索引転送を抑える | `mesh_visibility.h`, `dx12_renderer.*` | CPU再利用を実装・短時間検証済み（下記）。俯瞰96ms・近距離83ms、GPU readback一致。索引転送量の増加抑制は未完了 |
| P1 | 影の内訳計測と固定60FPS比較 | 1人日 | 実際のGPU負荷・電力低減を区別して評価 | `dx12_renderer.*`, `scripts/run_ui_soak.ps1` | GPUパス別timestampと60FPS上限の各60秒比較を実装・記録済み（下記）。使用率・消費電力の結論には長時間測定が必要 |

P1-09全体の長時間・最低PC・実GUI配置撤去受入は引き続き未完了。

最終確認：`out/p109_spatial_abiko/` は平均539.21FPS、p99 12.48ms、最大107.22ms、100ms超1回、500ms超0回。保存1回成功・失敗0・GPU readback一致・元セーブhash不変。`out_p109_spatial_edit.log` は12回の地形編集・遅延反映・編集後GPU readback一致に成功。最終exe（近距離カメラ試験オプション追加後）は `3DD8161FC814C739E228EE4194785637A016EE706127F7EABFBC5394E8FF24BC`、`out_p109_spatial_camera_build.log` のweb-ui-releaseビルド成功。40テストはその直前の同一描画処理版で成功（追加後は近距離・Abiko・編集の実行確認）。


### 2026-09-07 P1-09：地域分割結果の再利用

`SpatialMeshCache` は元の索引を8,192三角形ずつのブロックに分け、元索引と参照頂点のバイト列が一致するブロックの地域分割を再利用する。照合対象の前回頂点は既存のGPU転送用ミラーを借り、頂点全体の二重コピーを追加しない。材質変更等でも安全側に再計算する。変更ブロックだけ再分割し、地域ごと・元のブロック順に結合するため、従来の全再計算と索引順・3D境界が完全に一致する。

元索引と分割済み索引はキャッシュ内に保持するため、その分のCPUメモリは増える。末尾削除で不要なブロックを破棄し、mesh全消去とrenderer終了時にはキャッシュを解放する。最終索引を結合するコピーと差分転送の比較は残る。これは固定GPU領域への分割や、前段で増えた索引転送bytes自体を減らす変更ではない。

`--perf-full-spatial-rebuilds`／`run_ui_soak.ps1 -FullSpatialRebuilds` で同じ実行ファイルから全再計算を強制できる。`authored_spatial_ms`・`authored_spatial_reused`・`authored_spatial_rebuilt` は初期化・warmupを含む起動後の累積値。分割・照合・結合を計測するCPU時間でありGPU時間ではない。

`out_p109_spatial_cache_final_tests.log`：web-ui-releaseビルド・40/40テスト成功。キャッシュ結果を全再計算と比較し、複数ブロックの再利用・頂点移動・索引変更・材質変更・拡張・縮小・全消去・復帰・キャッシュ初期化を検証した。

#### 再利用の同一exe比較

exe SHA256 `963878DE1D23263F6BCAF351D483ACF57F6D8945B9B4A66BBCA536168FEC439A`。20万人・1080p Medium・Web UI・x1・俯瞰、各60秒。`out/p109_partition_full/` と `out/p109_partition_cached/`。両モードともキャッシュの保持・結合を行い、前者だけ分割の再計算を強制する。

| 指標 | 全再計算 | 再利用 |
|---|---:|---:|
| 分割・照合・結合CPU時間（初期化含む累積） | 651.97ms | 295.34ms（約54.7%減） |
| 再利用ブロック／再計算ブロック | 0／2,025 | 1,513／512 |
| 平均FPS | 155.38 | 154.13 |
| p99 | 22.70ms | 22.19ms |
| 1% low FPS | 28.46 | 31.92 |
| 最大フレーム時間 | 119.96ms | 96.21ms |
| 100ms超／500ms超 | 2回／0回 | 0回／0回 |
| 建物データ転送bytes | 327,827,525 | 327,827,525 |
| GPU readback | 全バイト一致 | 全バイト一致 |

平均FPSはほぼ同じ。改善は分割処理と少数の遅いフレームに出ており、常時100ms未満の保証ではない。両モードとも更新16回、完全転送想定1,006,907,072bytes。転送量は変えていない。プロセス群Private Bytes最大は全再計算約1.65GB／再利用約1.67GBで、比較用も同じキャッシュを保持するため、旧版比のメモリ増減を示す比較ではない。

地域分割のCPU時間削減は実装済み。前項の「地域分割の更新結果再利用」のうちCPU再利用を完了し、索引転送量の増加抑制は別の残件とする。影パス計測・固定60FPS・長時間・最低PC・実GUI配置撤去の受入は未完了。

追加検証：`out/p109_partition_close/` は20万人・高さ220m・60秒で平均367.49FPS、p99 14.93ms、最大82.90ms、100ms超0回、GPU readback一致。`out/p109_partition_abiko/` は平均535.15FPS、p99 13.39ms、最大108.02ms、100ms超1回（500ms超0）、保存1回成功・失敗0・元セーブhash不変・GPU readback一致。全都市の100ms超を解消したとはしない。`out_p109_partition_edit.log` は12回の地形編集、3回の景観再生成、遅延反映と実GPU readback一致に成功。試験終了後にテストプロセスは終了。


### 2026-09-07 P1-09：画質を維持した影サンプリングの軽量化

GPU timestampを1フレーム14点へ拡張し、影の生成／地形・道路／建物／水／画面効果／native UIを独立集計。非同期readbackのフレーム領域を同時に拡張し、各区間は非重複。WebView2・DWM等の別プロセスのUI合成時間はnative UIの値に含まれない。GPU合計から区間合計を引いた差にはその他の描画・状態遷移等が残る。

近距離20万人の測定で、地形・道路0.670ms、建物0.478ms、影生成0.421msだった。`basic.hlsl`, `terrain.hlsl`, `building.hlsl` の影サンプリングを品質別の固定ループへ展開し、毎pixelの可変ループ制御を削減。Low4／Medium9／High25のサンプル位置・数・加算順を維持し、影解像度・描画距離・材質・モデル詳細度は変更していない。

`out/p109_shadow_before/` と `out/p109_shadow_after/` の住宅・駅・都市端・夜景（Medium、1080p）のnative backbufferが全バイト一致。`comparison.json` にhashを記録。これは検証した4条件の保証であり、全カメラ・全品質の画素一致を試験したという意味ではない。`out_p109_shadow_unrolled_tests.log` はweb-ui-releaseビルド・40/40テスト成功。

#### 無制限FPSの比較

20万人、1080p Medium、Web UI、x1、カメラ高さ220m、各30秒。変更前 `out/p109_gpu_phases_close/`、変更後 `out/p109_shadow_unrolled_close/`。

| 指標 | 変更前 | 変更後 |
|---|---:|---:|
| 平均FPS | 349.87 | 374.39 |
| GPU合計 | 1.814ms | 1.678ms |
| 影の生成 | 0.421ms | 0.420ms |
| 地形・道路 | 0.670ms | 0.602ms |
| 建物 | 0.478ms | 0.421ms |
| 水 | 0.034ms | 0.032ms |
| 画面効果 | 0.204ms | 0.196ms |

GPU合計約7.5%減。主な改善は影を受ける側のshaderに現れ、影生成パス自体を軽量化した結果ではない。短時間の単発比較なので全環境での改善率は保証しない。GPU readbackは両方一致。

`run_ui_soak.ps1 -Cap60` は計測用の60FPS上限。Windowsの通常sleepでは約34FPSになったため（`out/p109_shadow_cap_before/` は60FPS比較から除外）、高精度waitable timerへ変更。通常プレイの待機処理には手を入れていない。GPUのクロックが下がるため、上限ありと無制限のGPU msを直接性能比較しない。`completed.json` にexeと全csoのhashも記録する。GPU 3Dカウンターは試験プロセスと子プロセスの値の合計であり、ボード全体の使用率・電力ではない。

| 優先度 | 作業 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件／状態 |
|---|---|---|---|---|---|
| P1 | GPUパス別timestamp計測 | 0.5–1人日 | 実際に重い処理を特定 | `dx12_renderer.*`, `main.cpp`, `summarize_ui_soak.py` | 実装済み。区間値の非負・有限・合計整合性を検証 |
| P1 | 同じ影サンプルの固定ループ化 | 0.5–1人日 | 画質を保ち影受光shaderの負荷を削減 | `shaders/basic.hlsl`, `shaders/terrain.hlsl`, `shaders/building.hlsl` | 実装・4条件の画素一致・GPU短時間比較済み |
| P1 | 影生成そのものの再利用・最適化 | 内訳再計測後に見積り | 約0.42msの生成負荷削減 | `dx12_renderer.*` | 実装済み。行列・範囲・描画データの完全一致時のみ再利用。下記の画像・GPU検証を参照 |

60FPS上限の比較：`out/p109_shadow_cap_baseline/` と `out/p109_shadow_cap_after/`、各60秒。平均FPS57.89／57.81、GPU合計3.683／3.673msでほぼ同じ。影生成0.849／0.898ms、地形・道路1.374／1.347ms、建物0.930／0.865ms。GPU動作クロックは測っておらず、無制限時の約7.5%差をこの条件のGPU使用率低下へ読み替えない。プロセス群3Dカウンターは15秒間隔で数点しかなく、UI状態にも影響されるため電力削減の結論には使わない。両試験GPU readback一致、保存失敗0。区間timestampの合計整合性検証成功。試験プロセスは終了。


### 2026-09-07 P1-09：影の再利用と地形・道路の無駄な計算削減（両項目実装）

**影の再利用**：光源行列20floatのbit列、影範囲と中心のdouble bit列、描画の有効状態、全caster候補のbuffer更新番号・範囲・index数、instanceとprototypeの描画範囲を比較する。ハッシュや許容誤差による一致判定は使わない。`Dx12Buffer` の作成・CPU書込・DEFAULT転送予約ごとに一意な更新番号を進め、同じGPU領域への上書き・pool再利用も検知する。ページの撤去・追加も候補一覧に反映する。shadow resource再生成・無効化・終了時はキャッシュを破棄する。描画queue順序を維持し、入力が一つでも違えば再生成する。画面外のcasterを新たに除外する変更ではない。

**地形・道路**：混合率が厳密に0の草・土・砂・岩、岩の三方向投影で寄与率が0の方向のtexture fetchを省略。分岐前に同じUVの勾配を計算しSampleGradへ渡すため、境界でmipmap選択の微分が未定義になることを避ける。近似しきい値は使用せず、0より大きい寄与は維持する。道路はdetailFadeが0になった遠景でアスファルトの粒・斑のhash計算を省略する。地形・道路の解像度、材質、描画距離、形状、影品質は変えない。

検証：`out_p109_both_final_tests.log` はweb-ui-releaseビルド・40/40テスト成功。`out/p109_ground_after/` はカリング・影キャッシュの有効／無効で4条件の画像一致。さらに変更前 `out/p109_shadow_after/` と住宅・駅・都市端・夜景（1080p Medium）のnative backbufferが全バイト一致し、`comparison.json`へ記録。全品質・全カメラを網羅した画素一致試験とはしない。

| 30秒の測定条件 | 変更前／無効 | 変更後／有効 |
|---|---:|---:|
| 20万人、停止・固定カメラ、平均FPS | 485.21 | 551.37 |
| 同、GPU合計 | 1.701ms | 1.464ms |
| 同、影の生成GPU時間 | 0.455ms | 約0.000006ms |
| 同、起動後の影再生成／再利用回数 | 14,677／0 | 7／16,655 |
| 20万人、x1・パン／ズーム、GPU合計 | 1.678ms | 1.593ms |
| 同、地形・道路GPU時間 | 0.602ms | 0.518ms |
| 同、平均FPS | 374.39 | 377.66 |

影の比較は `out/p109_shadow_reuse_off/` と `out/p109_shadow_reuse_on/`（同じexe・地形shader変更前）。地形・道路の比較は `out/p109_shadow_unrolled_close/` と `out/p109_ground_live/`。後者は影再利用0回で11,450回再生成しており、影の省略による見かけの差ではない。静止時GPU約13.9%減、動的条件の地形・道路約14.0%減／GPU全体約5.0%減。短時間単発測定であり一般的な改善率や電力削減は保証しない。

両停止試験の最大フレームは7.20／7.73ms、100ms超0。動的条件は最大102.76ms、100ms超1回でCPU/UI等の長フレームを全解消したわけではない。いずれもGPU readback一致。再利用回数は初期化・warmupも含む累積値。`-StaticScene` は計測用の時間停止・カメラ固定、`-StillCamera` はカメラのみ固定、`-NoShadowCache` は比較用強制再生成。通常起動のシミュレーションやカメラ挙動は変更しない。

| 優先度 | 作業 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件／状態 |
|---|---|---|---|---|---|
| P1 | 完全一致する影マップの再利用 | 1–2人日 | 光源・範囲・caster不変時の影生成を省く | `dx12_renderer.*`, `main.cpp`, `run_ui_soak.ps1` | 実装・比較済み。データ更新で無効化、4条件画像一致 |
| P1 | 寄与0の地形textureと遠景道路hashの省略 | 1人日 | 同じ画面を描くGPU作業を減らす | `shaders/terrain.hlsl`, `shaders/basic.hlsl` | 実装・比較済み。画像一致、地形・道路GPU時間約14%減 |

この2項目は完了。P1-09全体の長時間・最低PC・実GUI配置撤去受入、索引転送増加の抑制は別の残件。

追加確認：`out/p109_shadow_reuse_running/` はカメラ固定・x1の30秒で影再利用0／再生成11,874回。光源行列が毎frame変わるため、現状の通常時間進行では影再利用の効果を確認できていない。見た目維持のため光源角度の量子化や更新間引きは行わない。地形・道路側の軽量化は時間進行中も有効。GPU readback一致、simulation 600ticks。`out_p109_both_edit.log` は実際の12回編集・3回の景観再生成・遅延反映・GPU readback一致に成功。対象diffの空白検証成功。試験プロセスは終了。


### 2026-09-07 P1-09：地域の索引格納位置を安定化し、GPU転送量を削減

128mタイルの索引を、同じX列・Z方向16タイル単位の格納領域へ配置する。領域に25%程度の余裕を持たせ、別領域の増減で後続全体がずれることを防ぐ。描画は従来のタイル順を維持し、物理的に連続する範囲だけまとめる。空き領域は非カリング時も描画しない。削除・移設でCPU索引領域が過大になった場合は再配置する。GPUバッファ本体は従来同様にピーク容量を再利用するため、撤去直後にVRAMが同量減るという仕様ではない。

頂点・索引・交通属性は4096byteブロックの完全比較で離れた差分を分割し、16KiB以内の隙間はまとめて転送命令の増加を抑える。以前予約した差分を残し、同じ宛先への連続コピーではresource barrierを一組にまとめる。影キャッシュは索引の格納位置・個数・boundsの変化も検知する。モデル形状、材質、描画距離、三角形とその描画順は変更しない。

| 同じ最終exeでの60秒比較（20万人・1080p Medium・x1） | 従来の詰めた索引 | 地域別格納＋分割転送 |
|---|---:|---:|
| 起動・warmup込みの転送予約量 | 327,827,525 byte | 227,642,373 byte |
| authored mesh更新回数 | 16 | 16 |
| 平均FPS | 152.91 | 151.58 |
| p99フレーム時間 | 24.58ms | 22.89ms |
| 最大フレーム時間 | 95.31ms | 104.91ms |
| GPU平均時間 | 1.822ms | 1.856ms |
| 平均draw calls | 944.83 | 952.67 |

転送量は約30.6%減。平均FPS向上は確認できておらず、約0.9%低い単発値。GPU時間も約1.8%高いため「全体が31%高速化」とはしない。索引領域の余裕・CPUコピー・draw callsの微増とのトレードオフ。以前の地域分割前の194.7MBよりはまだ多く、元の水準を完全回復したとはしない。GPU readbackは両方一致。比較用 `-PackedAuthoredIndices` は地域別格納と分割転送を無効にし、通常プレイは新方式を使う。

証拠：`out/p109_stable_batch_on/`, `out/p109_stable_batch_off/`。調整途中の比較は `out/p109_stable_before/after`, `out/p109_stable_repeat_on/off` と区別する。`out_p109_stable_batch_tests.log` はweb-ui-releaseビルド・40/40成功。単体テストは増設・縮小・撤去・再配置後の全三角形と順序、別地域の位置維持、空き領域を描かないこと、複数回の転送予約とreadback相当の復元を確認する。`out/p109_stable_batch_visual/` は4条件のカリング有無と変更前 `out/p109_ground_after/` に対してnative backbufferが全バイト一致。全カメラ・全品質の網羅試験ではない。`out/p109_stable_edit/` は実地形編集12回・景観再生成2回・GPU readback一致。

| 優先度 | 作業 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件／状態 |
|---|---|---|---|---|---|
| P1 | 索引位置安定化・複数差分転送 | 1–2人日 | 建物更新時のGPU転送を減らす | `engine/graphics/mesh_visibility.h`, `upload_delta.h`, `dx12/dx12_renderer.*` | 実装済み。比較で30.6%減、画素・GPU内容一致。FPS改善とは区別 |
| P1 | 更新・削除・キャッシュ無効化の回帰確認 | 0.5–1人日 | stale geometryや影の残像を防ぐ | `tests/mesh_visibility_tests.cpp`, `tests/upload_delta_tests.cpp`, `tests/asset_preview_tests.cpp` | 40/40、4条件画像一致、実地形編集後readback成功 |
| P1 | Abiko・20万人の継続試験 | 各10分＋分析 | 保存失敗、長いフレーム、メモリ傾向を確認 | `scripts/run_ui_soak.ps1`, `scripts/summarize_ui_soak.py` | 各10分完走・GPU照合・保存再読込成功。結果は下記。1時間試験や最低PC・実GUI配置撤去の代替とはしない |


継続試験の途中解析：Abikoの100ms超は、約60.33／140.34／220.43／300.66／380.57／460.59／540.63秒のゾーニング切替に約303–348msが集中。該当上位フレームは建物転送0・再構築0で、GPU転送削減とは別の経路。`ensure_visible_zoning_grid()` と `zoning_overlay_mesh()` は道路沿いの1mセル生成・除外判定・表示メッシュを扱うため次の計測候補。時刻の一致だけでこの関数を原因と断定せず、CPU区間計測を追加して確認する。約270／390／510秒の残りの長フレームは自動保存時刻と一致し、同期 `save_autosave(capture_city_state())` の処理時間も確認対象。試験操作はraw_frame_deltaの計測前なので、現在のslow_frame CPU/GPU内訳だけではこの時間をすべて説明できない。


#### 継続試験の最終結果（各600秒・最終web-ui-release）

`out/p109_final_abiko_600/`、`out/p109_final_200k_600/`。本体とWeb UIを起動し、10秒ごとのパネル切替・パン／ズーム、80秒単位のx1/x2/x10/x100切替、30秒から120秒間隔の自動保存を実施。両方600秒完走、保存5回ずつ・保存失敗0・WebView ready・GPU readback一致。最新自動保存を別プロセスの `metroplex_shipping_probe inspect-city` で読み込み成功（`out_p109_final_abiko_reload.log`, `out_p109_final_200k_reload.log`）。両都市とも道路／建物の重複0。Abiko元ファイルSHA256は `192EF5A9ADE49DF0968A8CC40411CE133226E0CCB7B0E38346D577FEA394A629` のまま。

| 都市 | 速度 | 平均FPS | p99 ms | 最大ms | 100ms超 | 500ms超 |
|---|---|---:|---:|---:|---:|---:|
| Abiko | x1 | 683.96 | 12.23 | 303.26 | 3 | 0 |
| Abiko | x2 | 658.09 | 12.37 | 304.80 | 2 | 0 |
| Abiko | x10 | 605.72 | 13.38 | 314.85 | 3 | 0 |
| Abiko | x100 | 21.54 | 67.54 | 347.55 | 2 | 0 |
| 20万人 | x1 | 114.38 | 21.31 | 389.13 | 5 | 0 |
| 20万人 | x2 | 99.43 | 19.68 | 398.69 | 2 | 0 |
| 20万人 | x10 | 65.52 | 23.93 | 401.23 | 3 | 0 |
| 20万人 | x100 | 15.42 | 90.38 | 564.60 | 6 | 1 |

速度区間ごとにカメラ・UI・時間帯が異なるため、速度の純粋な性能比較でも先の60秒A/Bとの同条件比較でもない。100倍速の低FPSを通常x1の値として扱わない。20万人で500ms超が1回あり、引っかかりの受入は未達。

Abikoのプロセス群private bytesは初回約916MB→末尾1,007MB（最大1,007MB）、専用GPUメモリ370→389MB（最大400MB）。20万人はprivate bytes 1,559→1,842MB（最大1,845MB）、専用GPUメモリ693→775MB（最大809MB）。ゲーム本体とWebView子プロセスの合計。ゲーム本体のメモリは途中で増減し、VRAMは後半ほぼ横ばいだったが、10分でリーク不在を保証しない。

20万人でも約60.50／140.57／220.64／301.04／380.94／461.03／541.10秒に372–565msが集中し、ゾーニング切替との一致が再現。最大フレームは建物転送0、GPU約13.09ms、simulation約66.61msで、未計測のCPU/UI経路が残る。自動保存に重なる約270／390／510秒には約129–175ms。保存は成功していても同期処理の停止時間を無視しない。

| 優先度 | 次の作業 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件 |
|---|---|---|---|---|---|
| P1 | ゾーニング切替のCPU区間計測と再生成抑制 | 1–2人日 | 周期的な約300–565msの停止を抑える | `engine/app/main.cpp`（`ensure_visible_zoning_grid`, `zoning_overlay_mesh`）, `engine/land_use/zoning_placement.*` | 切替フレームの時間を区間別に説明し、表示セルと建設禁止範囲を維持して同じ試験で再比較 |
| P1 | セーブ状態採取／保存の同期停止を分離計測 | 1–2人日 | 保存に伴う約129–175msの停止を抑える | `engine/app/main.cpp`, `engine/shipping/save_manager.cpp` | 状態整合性と再読込を保ち、採取・serialize・I/Oのどこで停止するか特定し改善 |
| P1 | 最終受入の残件 | 環境準備＋1–2人日 | 性能・安定性を出荷条件で確認 | `docs/PERFORMANCE_BUDGET.md`, 試験スクリプト | 改善後の1時間・最低対象PC・実GUI建設撤去・稼働鉄道路線を含む確認 |

今回依頼の転送改善と各10分の再検証は完了。P1-09全体は上記残件があるため未完了。試験プロセスはすべて終了。建物の増減・削除は単体テストと実地形編集後のGPU検証で確認したが、soakの建設トレイ切替を実GUIでの配置・撤去成功とは数えない。


### 2026-09-07 P1-09：ゾーニング切替の停止を修正

区間計測で原因を分離した。Abikoは空きセル112個の生成・施設除外に約3ms、既存ゾーン26,181個を含む表示生成全体に302.71ms。20万人は道路沿い98,159セルの生成293.50ms、施設除外31.81ms、表示生成全体360.59msだった（`out/p109_zone_profile_abiko/`, `out/p109_zone_profile_200k/`）。両都市の支配的な処理は異なり、GPU転送が原因ではなかった。

修正内容：

- 道路のAABBを32mの空間索引へ格納し、近隣道路だけ既存の厳密な衝突判定へ渡す。巨大な道路などで索引が過大になる場合は従来検索へ戻す。道路端への接触に使っていた1e-6の誤差幅をAABBにも反映し、接触だけのセルを精密判定へ大量に送らない。
- 区画の四隅・向き・自分の軸への射影を一度計算して再利用する。分離軸判定の式と1e-5の重なりしきい値は維持。同じ軸の重複判定だけ省く。施設除外も先にAABBで候補を絞る。
- 地形の非読込領域で繰り返していた生成サンプルをメッシュ生成中だけ再利用する。編集済みの常駐・退避地形は従来どおり参照する。平坦な地形はキャッシュ管理の方が重いため従来の直接計算を使う。
- 大量の表示メッシュは4分割して生成する。各処理が自分のメッシュと地形サンプルキャッシュを持ち、地形を読むだけとし、全処理終了後に入力順で結合する。透明レイヤーの順序、区画サイズ、密度、道路／施設の除外条件を変えない。

web-ui-releaseの40テスト成功（`out_p109_zone_tests_v6.log`）。旧式のSATによる5,000ケース比較、斜め道路・交差点・負座標の従来検索とのセル座標／順序比較、平坦・起伏・河谷地形の常駐／退避編集ページを含む高さのビット一致を確認。`-VerifyZoning` は実都市で従来の全道路検索と全セルを比較し、並列メッシュも直列と全バイト比較する専用検証モード。検証時の二重計算を性能改善値には使わない。

Abikoの330秒試験（`out/p109_zone_final_abiko/`、最終の道路端AABB調整の直前）は4回の表示生成が33.13–34.95ms。100ms超は自動保存時の約30／150／270秒のみで、ゾーニング切替に対応する100ms超は0。保存3回・GPU readback成功。続く最終版 `out/p109_zone_verify_abiko/` で全セル・メッシュ一致を確認。最終版の20万人試験の結果は下記に記録する。


#### 最終比較と残件

最終版の `out/p109_zone_verify_abiko/`, `out/p109_zone_verify_200k/` は、両都市の全セル座標・順序が従来検索と完全一致し、並列メッシュも直列と全バイト一致。GPU readback成功。検証用の二重計算を外した `out/p109_zone_release_200k/` は330秒完走し、保存3回・失敗0・GPU readback一致。20万人の最初の表示生成は125.39ms（旧360.59ms、約65%減）、道路セル生成100.54ms（旧293.50ms）、施設除外4.20ms（旧31.81ms）。100倍速中の表示生成は168.42msで、負荷の高い条件ではまだ時間がかかる。

切替の前1秒〜後3秒におけるフレーム全体の最大値。比較元は前回600秒試験の最初の4切替、比較先は330秒試験。区間内最大なので表示生成以外のsimulation/UI等も含む。

| 都市 | 速度 | 修正前ms | 修正後ms |
|---|---|---:|---:|
| Abiko | x1 | 303.26 | 38.84 |
| Abiko | x2 | 302.55 | 38.38 |
| Abiko | x10 | 303.87 | 65.19 |
| Abiko | x100 | 347.55 | 78.70 |
| 20万人 | x1 | 389.13 | 136.52 |
| 20万人 | x2 | 398.69 | 141.11 |
| 20万人 | x10 | 401.23 | 145.89 |
| 20万人 | x100 | 564.60 | 274.17 |

Abikoの表示生成は約89%減、20万人の通常切替は約65%減。500ms超は今回の両330秒試験で0。Abikoの100ms超は保存時だけになった。一方、20万人は通常切替も100ms超、100倍速時は最大274msが残り、「全都市で引っかかりを完全解消」とはしない。今回の原因特定と同期計算の削減は実装済みだが、P1-09の残る長フレーム受入は未完了。

| 優先度 | 作業 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件／状態 |
|---|---|---|---|---|---|
| P1 | 道路候補索引・矩形判定の再利用・施設AABB除外 | 1–2人日 | 約10万セル生成／除外のCPU時間を減らす | `engine/land_use/zoning_placement.*` | 実装済み。旧SAT5,000ケース・旧全道路検索・実都市の全セル一致 |
| P1 | 地形サンプル再利用・表示メッシュの並列生成 | 1人日 | Abikoの表示生成約303msを約34msへ | `engine/terrain/terrain_heightfield.*`, `engine/app/main.cpp` | 実装済み。高さのbit一致、実都市の直列メッシュとの完全一致 |
| P1 | 大都市の残る同期生成をさらに短縮 | 1–2人日 | 20万人の通常切替136–146ms／x100最大274msを抑える | `engine/land_use/zoning_placement.cpp`, `engine/app/main.cpp` | **後続節で完了**。安全な非同期生成と地域キャッシュを実装し、全セル・表示byte一致を確認 |
| P1 | 同期自動保存の停止時間削減 | 1–2人日 | 保存時の100ms超を減らす | `engine/shipping/save_manager.cpp`, `engine/app/main.cpp` | **後続節で完了**。状態採取以外をframe外へ移し、保存8/8と別プロセス再読込を確認 |

性能途中版 `out/p109_zone_fixed_*`, `out/p109_zone_v4_*`, `out/p109_zone_final_200k/` は調整経過として保管。最終版の性能値には `out/p109_zone_release_200k/` を用いる。元のAbikoセーブは変更していない。メッシュ生成の並列化は最大4処理で、全処理を待って入力順に結合し、途中のデータを描画・配置判定へ渡さない。


### 2026-09-07 P1-09：計画1〜5（非同期化・保存・x100・メモリ）の実施結果

前節で残った20万人都市のゾーニング停止、自動保存停止、高倍率の実効速度、メモリ増加をまとめて処理・計測した。

1. **大都市ゾーニングの非同期化**：道路状態をスナップショット化し、道路沿いセルの厳密生成をバックグラウンドで行う。完成済み領域だけを描画へ渡し、未完成領域での左クリック配置・右クリック撤去は「ゾーニング範囲を準備中です」と表示して受け付けない。古い領域を使って別位置へ誤配置することを防いだ。
2. **地域単位の更新・再利用**：カメラ中心をoverscan付きの地域へ量子化し、微小なパンでは再生成しない。直近8地域を上限付きで保持し、戻った地域は即時再利用する。道路トポロジー／容量版が変わった場合は全地域を無効化するため、道路編集差分だけを局所更新する方式ではない。
3. **自動保存の停止削減**：状態採取だけを描画スレッドで行い、ローテーション・serialize・書込み・再読込検証を専用futureへ移した。手動保存・ロード・終了時は実行中の保存を待ち、別の `SaveManager` で書いた後は一覧キャッシュを無効化する。
4. **x100固定試験**：`--perf-fixed-speed=100` とsoakスクリプトの `-FixedSpeed 100` を追加し、速度巡回の平均値ではなく固定100倍を計測した。
5. **メモリ増加の観測**：ゲーム本体telemetryとWebView子プロセスを含むprocess treeについて、先頭／末尾window平均と後半の線形傾向をsummaryへ出す。これはリーク検出器ではなく、伸び続けている候補を見つけるための指標である。

20万人・1920×1080・Medium・Web UI込みの330秒巡回試験 `out/p109_async_release_200k/` は正常終了。自動保存3/3、失敗0、別プロセスで最新保存を再読込できた。保存状態採取は最大0.683ms、バックグラウンド書込み・再読込は最大121.19ms。従来の同期保存で発生した約129〜175msの描画停止から、I/O時間を描画frame外へ分離した。

ゾーニング切替を含む前1秒〜後3秒の最大frameは34.82／44.52／46.25／102.75ms。前節の同じ20万人都市では136.52／141.11／145.89／274.17msだった。x1/x2/x10の切替は100ms未満になり、全330秒でも100ms超2回、500ms超0。`out/p109_async_exact_200k/` では98,304セルが従来の全道路参照と完全一致し、並列表示メッシュも直列版と全バイト一致した。検証用の同期二重計算は上記性能値に含めない。

固定x100の600秒試験 `out/p109_x100_memory_200k/` は正常終了し、自動保存5/5、失敗0、GPU readback一致、最新保存の別プロセス読込に成功。平均14.44 FPS、p99 85.96ms、最大140.79ms、100ms超37、500ms超0。599.46秒に561,492 tick、実効46.83倍（要求時間に対する達成率46.83%）だった。現状は1 frame最大64 stepと、約52ms/frameのsimulation処理が律速で、x100を額面どおり進められない。上限を単純に増やすと描画frameをさらに長くするため、粗い更新周期・処理分割・並列化の設計が必要である。

同600秒のゲーム本体private bytesは後半傾向 -1.60 MiB/分、working set -1.58 MiB/分、local VRAM 0 MiB/分で横ばい候補。process tree全体ではprivate bytes +4.75 MiB/分、専用GPU +1.58 MiB/分で小幅増加した。ゲーム本体が後半に単調増加しておらずVRAMも安定した一方、10分だけでリーク不在とは判定しない。WebViewキャッシュ等との切り分けと1時間以上の固定シナリオが残る。

| 優先度 | 作業 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件／状態 |
|---|---|---|---|---|---|
| P1 | 大都市ゾーニングの安全な非同期生成 | 1–2人日 | 画面切替の136〜274ms級停止を避ける | `engine/land_use/zoning_placement.*`, `engine/app/main.cpp`, `tests/test_main.cpp` | **完了**。領域完成前の配置を禁止し、全セル・表示byte一致。巡回試験のx1/x2/x10切替100ms未満 |
| P1 | ゾーニング地域キャッシュ | 0.5–1人日 | 小移動と往復で約10万セルを再計算しない | `engine/land_use/zoning_placement.*` | **完了**。同一地域はrevision不変、隣接生成と再訪、8地域上限、無効化を単体試験 |
| P1 | 自動保存のframe外実行 | 1–2人日 | 保存時の100ms級停止を画面から除く | `engine/app/main.cpp`, `engine/shipping/save_manager.*` | **完了**。330秒3回＋600秒5回成功、失敗0、再読込成功、状態採取最大0.975ms |
| P1 | x100の実効速度を額面へ近づける | 設計1日＋実装3–7人日 | 高倍率の待ち時間と操作感を改善 | `engine/app/main.cpp`, `engine/simulation/simulation.cpp`周辺 | **未完了**。固定600秒で実効46.83倍を再現。20万人で実効90倍以上、UI応答と保存整合を保ち500ms超0を完了条件とする |
| P1 | 長時間メモリ安定性の確定 | 1–2人日＋試験時間 | 長時間プレイの肥大・クラッシュを防ぐ | `scripts/run_ui_soak.ps1`, `scripts/summarize_ui_soak.py`, WebView／renderer各キャッシュ | **途中**。10分では本体後半横ばい・process tree小幅増。固定条件1時間以上で後半傾向を再確認し、増加時は所有元を特定する |

計画1〜3は実装・検証完了。4〜5は再現可能な計測と原因の切り分けまで完了したが、x100の額面達成と長時間リーク判定は未達のため、P1-09全体は未完了を維持する。最終 `web-ui-release` は40/40テスト成功。試験プロセスはすべて終了している。


### 2026-09-07 P1-09：計画6・実GUI建設／撤去の長時間受入

`--perf-construction-cycle` と `run_ui_soak.ps1 -ConstructionCycle` を追加した。WebViewへnative controlを直接注入せず、出荷版HTMLにある固定selectorのボタンを実際にクリックする。続く3D操作も通常のマウス移動・左クリックをWin32入力キューへ入れ、既存のpreview・妥当性判定・command queue・費用・mesh更新を通す。

受入の一巡は、生活道路1区間、住宅（中密度）のFill、消防署、各駅停車駅、単線1区間を順に建設する。その後、汎用撤去UIで線路・駅・消防署・ゾーン・道路を撤去し、初期の構造件数へ戻す。Fillは1m単位のdesignationを1,000件以上作るため、GUIで最初の1セルが実際に消えたことを確認した後、テスト所有IDだけを一括清掃する。道路・鉄道・施設はすべてGUIクリックで最後まで撤去する。最後に同じ状態をバックグラウンドautosaveへ渡し、`SaveManager`で再読込してlive runtimeへ復元する。保存前後のauthoritative hashと道路・ゾーン・公共施設・駅・線路の件数が一致しなければ失敗する。

初回実装の実行で、Web bridge readyとReactトレイmountの競合、カードselectorの引用符不良、Fillを1セルずつ撤去して試験時間を消費する問題、別々に採取した状態を比較してautosave hashを誤判定する問題を検出した。準備待ちとトレイ再表示、固定selector修正、GUI撤去確認後の所有セル清掃、同一captured stateの保存へ修正した。いずれも失敗stageとUI selectorの存在・disabled・active featureをログに残す。

1920×1080・Medium・Web UI・x2、同一Windows 11実機（Ryzen 9 3900X／RTX 3080）の結果：

| 規模／時間 | 建設一巡 | Web UI／world click | autosave | hash | 平均FPS | p99 | CPU | GPU | memory末尾判定 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| 50K・60秒 | 成功 | 14／12 | 1/1、失敗0 | 一致 | 246.8 | 13.49ms | 0.76ms | 1.24ms | 短時間のため参考 |
| 200K・60秒 | 成功 | 14／12 | 1/1、失敗0 | 一致 | 222.1 | 18.38ms | 0.93ms | 1.32ms | 短時間のため参考 |
| 50K・300秒 | 成功 | 14／12 | 3/3、失敗0 | 一致 | 117.7 | 15.33ms | 1.01ms | 2.22ms | private／VRAMともプラトー候補 |
| 200K・300秒 | 成功 | 14／12 | 3/3、失敗0 | 一致 | 125.5 | 19.34ms | 1.08ms | 2.25ms | VRAMプラトー、privateは+9.75MiB/分判定 |

証拠は `out/p109_construction_acceptance_50k_short_v7/`、`out/p109_construction_acceptance_200k_short/`、`out/p109_construction_acceptance_50k_300s/`、`out/p109_construction_acceptance_200k_300s/`。各`completed.json`、生frame／telemetry CSV、`summary.json`を保存した。200K・300秒のprivate bytesは255秒付近の一時増加後、270〜295秒は約1.743〜1.746GBでほぼ横ばい。別途、同じ20万人fixtureの既存1時間結果 `out/p109_200k_hour_v2/` を現summarizerで再集計すると後半private +0.124MiB/分、VRAM 0MiB/分でプラトー候補だった。5分の単純回帰だけをリークと断定せず、計画5の最終リーク判定と最低PC確認は残す。

| 優先度 | 作業 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件／状態 |
|---|---|---|---|---|---|
| P1 | 実GUI建設・撤去・保存再読込の自動受入 | 1〜2人日 | 出荷UIとnative実装の接続切れ、配置後のstale mesh、保存欠落を再現可能に検出 | `engine/app/main.cpp`, `engine/platform/windows/webview2_host.*`, `scripts/run_ui_soak.ps1`, `scripts/summarize_ui_soak.py`, `docs/PERFORMANCE_BUDGET.md` | **完了**。50K／200Kで各60秒と300秒を完走。全5種建設、全構造の撤去、保存再読込、hash・件数一致、保存失敗0 |

計画6は完了。これでP1-09の「実GUI配置撤去」残件は解消した。P1-09全体にはx100実効速度、最低対象PC、営業路線を持つ都市の長時間運行、計画5の固定条件最終リーク判定が残る。今回の試験プロセスはすべて終了している。


### 2026-09-07 P0：鉄道路線管理の欠落を完了

列車の長時間動作試験へ進む前の出荷阻害事項として、路線を消せないこと、設計されていた種別シートが実データへ接続されていないこと、運賃を変更しても需要と収入を比較できないことをP0に指定し、まとめて実装した。

| 優先度 | 作業 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件／状態 |
|---|---|---|---|---|---|
| P0 | 路線・種別の削除 | 0.5–1人日 | 誤って作った路線や不要な運行種別を整理でき、都市を作り直さずに済む | `engine/rail/rail_network.*`, `engine/ui/management_ui.*`, `engine/app/main.cpp`, `workplace/legacy/app.js` | **完了**。種別削除と路線削除を実装。最後の1種別は個別削除を拒否。確認文に削除対象と「駅・線路は残る」を表示し、路線削除後も駅・線路・車庫を保持 |
| P0 | 正本データに接続した種別シート | 2–4人日 | 各駅停車・快速・急行の停車駅と運用を一画面で比較し、鉄道運営をゲームとして成立させる | `engine/rail/rail_network.*`, `engine/app/main.cpp`, `workplace/runtime.js`, `workplace/legacy/app.js`, `workplace/styles/legacy.css` | **完了**。同じline IDの種別を列表示し、運行状態、編成数、自動計算した本数・間隔、利用者、全駅の停車／通過を編集。Local/Rapid/Expressの追加、路線名の一括変更、最低2停車駅の検証を実装 |
| P0 | 種別別運賃と需要・会計接続 | 1–2人日 | 値上げによる収入増と需要減のトレードオフを作り、路線運営の判断材料を増やす | `engine/rail/rail_network.*`, `engine/finance/municipal_finance.*`, `engine/app/main.cpp`, `engine/persistence/world_save.cpp`, `tests/core_simulation_tests.cpp` | **完了**。$0.00–$50.00で種別別に設定。一般化費用、乗換時の利用Service合計運賃、輸送人数、通常財政の運賃収入へ反映。安価／高価条件の需要差と、種別別利用者×運賃の収入一致を回帰検査 |

`RailService`へ`line_id`と`fare`を追加し、Rail section v11で保存する。v10以前は既存Serviceごとに独立したline IDと$2.50を補うため、リリース前の既存都市も読める。v11から実際のv3／v2バイト配置を生成してpublic decoderへ通す移行試験、追加種別・名称・運賃・停車パターン・削除のcapture/restore試験を含む。

ブラウザfixtureで、各駅停車と快速の2列、運行状態、編成数、本数、間隔、$2.50／$3.50、利用者、3駅の停車／通過、急行追加、路線削除を確認した。運賃の＋は`setFare(serviceId=1,fare=3)`、中間駅の停車切替は`toggleStop(serviceId=1,stopIndex=1)`、急行追加は`addType(serviceType=Express)`を送った。削除の確認ダイアログ以降はC++の管理APIと単体試験で検証する。

最終検証は必須`web-ui-release`の全ビルド、CTest **40/40**、Web UIの型・構文・Vitest **59/59**が成功。`git diff --check`も対象実装で問題なし。これら3件をP0完了とし、次の鉄道作業は営業路線を持つ実都市での運行・保存・削除を含む長時間受入へ進める。

### 2026-09-08 P1内部完了判定

P1-03〜06、09、11〜16の残件を実装・検証し、P1-01〜16の内部エンジニアリング作業を完了した。過去節の「未完了」「実行中」は各時点の履歴であり、本節と第11章の主表を現在状態とする。

| ID | 最終状態 | 工数目安 | 期待インパクト | 関連ファイル／証拠 | 完了条件と結果 |
|---|---|---:|---|---|---|
| P1-03 | 完了 | 3–5人日 | 空都市の進行断絶を防ぐ | `tools/shipping_probe.cpp`, `tests/`, `out/p103_*` | 3難易度の生活成立・鉄道開業・保存再開と日英locale契約を自動受入 |
| P1-04 | 完了 | 2–3人日 | HUDの判読性を上げる | `workplace/runtime.js`, `workplace/styles/legacy.css`, `out/p104/` | 数値を1セル1値に整理し、極端値を`59×`等へ短縮、正確値はtooltip/detailへ保持。1280×720／1920×1080検査 |
| P1-05 | 完了 | 2–4人日 | Web UIの白画面を復旧可能にする | `engine/platform/windows/webview2_host.*`, `tools/web_ui_probe/main.cpp` | ready handshake、15秒timeout、profile書込確認、失敗理由、native fallback、navigation制限を検査 |
| P1-06 | 完了 | 3–5人日 | UIからの異常指令を遮断する | `engine/ui/web_message_contract.*`, `engine/platform/windows/webview2_host.cpp`, `tests/web_message_contract_tests.cpp` | 64KiB、型、field、範囲、有限値、重複key、Unicode、未知messageを拒否しcanonical JSONだけをdispatch |
| P1-09 | 内部完了 | 6人日超 | 大都市の操作停止と肥大を抑える | `out/p109_*`, `scripts/summarize_ui_soak.py` | 200K x1の最終計測は平均150.06 FPS、p99 24.81ms。実GUI建設・撤去・autosave・再読込は50K/200Kで成功。既存1時間200Kは後半private +0.124MiB/分、VRAM 0MiB/分でplateau候補 |
| P1-11 | 完了 | 3–5人日 | 販売画像と通常プレイを一致させる | `engine/app/main.cpp`, `out/p111_abiko_overview.png`, `out/p111_abiko_rail.png` | `--ui-screenshot-source`で通常saveを読んで撮影。Abiko人口1,408人を1920×1080で取得しfixture素材と区別 |
| P1-12 | 完了 | 2–4人日 | 出荷物を同じ手順で再現する | `VERSION`, `scripts/release_candidate.ps1`, `scripts/package_release.ps1`, `scripts/validate_package.ps1` | VERSION、commit/dirty、WebView2取得hash、artifact hashを記録し、build→test→package→別cwd smokeを一経路化 |
| P1-13 | 完了 | 1–2人日 | 初回・再訪の入口を成立させる | `engine/ui/player_ui.*`, `workplace/final.html`, `workplace/legacy/app.js` | 通常起動はタイトルで待機。Continue状態を保存に連動し、Creditsを制作者・素材・依存・版・noticeへ接続 |
| P1-14 | 完了 | 1–3人日 | 現行saveの復元差分を除く | `engine/persistence/world_save.*`, `engine/rail/rail_vehicle_runtime.cpp` | section fingerprintで差分を診断し、復元直後の正本再計算を除去。live restore round-tripとrail authorityを検査 |
| P1-15 | 完了 | 3–6人日 | 無言のジョブ欠落とGPU障害を診断する | `engine/jobs/job_system.*`, `engine/graphics/dx12/dx12_renderer.*`, `scripts/verify_fatal_diagnostic.py` | ジョブ失敗通知、batch事前検証、GPU timeout/理由、fatal JSONを実装。故意の障害で有効saveを上書きしないことを検査 |
| P1-16 | 完了 | 1–3人日 | ゾーン選択と実効果の誤認を防ぐ | `workplace/ui/src/features/zones/ZonesTray.tsx`, `workplace/localization.js` | 商業・工業を実際の密度として表示し、用途・強度・間口と建物高さの条件を正確に説明 |

内部x100固定試験は、20万人・Web UI込み60秒で平均15.49 FPS、p99 75.18ms、実効49.57倍だった。製品UIで選べる最大速度はx10であり、x100の額面達成はP1発売阻害から外してP2のシミュレーション最適化候補とする。60秒の起動直後にはprivate bytes 696MB→1.28GB、VRAM 216→682MBのwarm-upが見えるが、固定x100の600秒後半はゲーム本体private -1.60MiB/分、VRAM 0、200Kの1時間後半はprivate +0.124MiB/分、VRAM 0だった。長時間の継続増加は観測されていない。

最終内部検証は必須`web-ui-release`、Web UI **61/61**、CTest **44/44**、package hash検査、別cwdのpackaged smokeで構成する。外部環境を使う次の4件はP1実装残件に数えず、発売前のリリース判定とする。

- 最低対象Windows 11 64-bit PCで50K／200Kを各2時間測る。
- 物理150% Windows表示スケールで全主要画面の欠け・重なりを確認する。
- 初見5人中4人が助言なしで最初の住宅成立へ到達する。
- 最終ストア画像と説明を通常saveと照合し、fixture固有の状態を通常体験として誇張しない。

### 2026-09-08 P2-14／15／08／09 完了

長時間運用の安全性、保存時の旧版保護、asset境界、利用者が自力で診断情報へ到達する導線を一組として完了した。第11章のP2主表を現在状態とし、それ以前の未完了表記は作業時点の履歴として読む。

| 優先度 | 作業 | 工数実績 | 期待インパクト | 関連ファイル | 完了条件／結果 |
|---|---|---:|---|---|---|
| P2-14 | ログ容量と世代制限 | 1人日未満 | 長時間プレイによる無制限なディスク消費を防ぎ、直近障害を保持 | `engine/core/log.*`, `tests/test_main.cpp` | active 4 MiB＋3世代。Windows named mutexとthread mutexで出力／rotationを直列化し、再起動、同時thread、書込不可、世代上限を検査。書込失敗はゲームを終了させない |
| P2-15 | atomic置換とtexture境界 | 1人日 | 置換失敗時の設定／world喪失とasset外読込を防止 | `engine/core/atomic_file.*`, `engine/shipping/settings.cpp`, `engine/persistence/world_save.cpp`, `engine/assets/material_runtime.cpp`, `tests/test_main.cpp` | destinationを事前削除しない置換へ統一。失敗時に旧版保持。canonical root内の`../roads`を許可し、絶対、外部、symlink/junction経由を拒否 |
| P2-08 | 現行文書・互換表 | 1人日未満 | 古いversion記述や完了印による再調査を防止 | `README.md`, `docs/TUTORIAL.md`, `docs/SAVE_COMPATIBILITY.md`, `docs/RELEASE_CHECKLIST.md`, `docs/KNOWN_ISSUES.md` | 0.1.0／2026-09-08を基準にworld format 20、session v6、UtilityFacilities v2を含む全22 section、製品UI、既知制約、検証結果を同期 |
| P2-09 | 障害報告・サポート導線 | 1人日 | 販売後の初動とsave復旧を短縮 | `engine/app/main.cpp`, `engine/ui/player_ui.*`, `workplace/final.html`, `workplace/legacy/app.js`, `docs/SUPPORT.md`, packaging scripts | titleのCredits & Supportからversion/commit、log、copy可能な要約、guideへ到達。添付内容、privacy、backup復元、既知問題、GitHub Issuesを案内。診断を自動送信しない |

この時点の検証は必須`web-ui-release`の全ビルド、Web UI型・構文・Vitest **60/60**、CTest **44/44**が成功した。`out/Metroplex`は`SUPPORT.md`と`KNOWN_ISSUES.md`を含む必須34ファイル、texture manifest 45件、全artifact SHA-256を検証してPASSした。その後のP2追加実装は次節を現在状態とする。

### 2026-09-08 P2-04／11／12／13／16 完了

中盤の目標、廃棄物の経営判断、公園・駅前編集、鉄道へ近い任意開始、政策結果ヘルプを一組として実装した。P2-13の初見到達時間だけは、実装の完了条件から分けた外部リリース判定として残す。

| 優先度 | 作業 | 工数実績 | 期待インパクト | 関連ファイル | 完了条件／結果 |
|---|---|---:|---|---|---|
| P2-04 | City以降の都市プログラム | 4–8人日 | 継続プレイに短期目標と恒久報酬を加える | `engine/game/game_session.*`, `engine/app/main.cpp`, `workplace/runtime.js`, `docs/PROGRESSION.md` | サービス・鉄道・渋滞の条件を健全財政で3か月維持。継続月をsession v6へ保存し、建設費・需要・輸出容量の実補正を付与 |
| P2-11 | ごみ処理の比較選択 | 4–8人日 | 初期費用・維持費・容量・周辺影響を選ぶ経営判断 | `engine/app/main.cpp`, `engine/ui/player_ui.*`, `workplace/ui/src/features/build/BuildTray.tsx` | 最終処分場とごみ発電施設を人口連動の発生量、未処理ペナルティ、発電、地価、会計、保存へ接続 |
| P2-12 | 公園・駅前広場 | 4–7人日 | 空地を都市景観と地価戦略へ変える | `engine/graphics/utility_facility_render.cpp`, `engine/persistence/world_save.*`, `workplace/ui/src/features/build/BuildTray.tsx` | 2用途を通常建設・撤去・保存でき、固有外観と範囲効果が実際の地価入力へ反映 |
| P2-13 | 鉄道準備型の開始 | 3–6人日 | 鉄道へ向かう初回の仕込みを短縮 | `engine/app/main.cpp`, `workplace/final.html`, `workplace/legacy/app.js` | タイトルで明示選択し、通常道路・ゾーン・施設・接続・駅前候補のみを生成。隠れた資金・解放・需要補正なし。初見時間は外部判定 |
| P2-16 | 政策結果ヘルプ | 2–4人日 | 財政設定と次回決算の因果を読めるようにする | `engine/app/main.cpp`, `workplace/final.html`, `workplace/runtime.js`, `workplace/styles/legacy.css` | 各設定に任意の説明を置き、設定値・実効値・反映時期・実収支を表示。資金不足から財政へ遷移 |

最終検証は必須`web-ui-release`の全ビルド、Web UI型・構文・Vitest **61/61**、CTest **44/44**、package必須34ファイル・manifest 45件のhash検査、別cwdのpackaged smokeがすべて成功した。P2残件は7件である。

### 2026-09-08 道路プレビュー入力・Abiko読込の回帰修正

| 優先度 | 問題 | 工数目安 | 期待インパクト | 関連ファイル | 完了条件／状態 |
|---|---|---:|---|---|---|
| P0 | 道路の始点確定後にマウス移動がプレビューへ届かない | 0.5人日 | 道路形状を確定前に正しく確認できる | `engine/platform/windows/win32_window.cpp`, `workplace/runtime.js` | WebView入力の注入で親HWNDへ物理captureを移さず、frame内の継続pointermoveをネイティブ座標へ送る。始点後の移動だけで終点プレビューが追従し、WASD再描画を必要としないこと |
| P0 | タイトルからAbikoを選ぶと無反応 | 0.5人日 | 既存都市を失わず再開でき、失敗時も原因を判断できる | `engine/game/game_session_save.cpp`, `engine/app/main.cpp`, `workplace/final.html`, `workplace/legacy/app.js` | v5以前の達成済み目標をv6へ正規化してAbikoを復元。読込中はダイアログを閉じず、失敗理由と診断詳細を同画面へ表示。実Abikoの別process復元で確認 |

修正前の実Abikoはファイル検査には合格したが、live復元で`invalid objective state`を記録した。修正後は元セーブを変更しない隔離プロファイルで同じファイルを起動し、人口都市のゾーン28,024セル・道路75区間を復元してcity soakを終了コード0で完走した。必須`web-ui-release`のCTest **44/44**とWeb UI検査も合格した。

### 2026-09-08 P2-07 保存一覧と保存停止時間を完了

保存一覧は従来、各候補のsessionとworldを一時ディレクトリへ展開し、道路・建物・人口等を全復元して表示用の数項目を作っていた。都市数とsave容量に比例してタイトル画面や保存ダイアログが停止する構造だったため、保存本体ごとに小さな`.meta`サイドカーを持つ方式へ変更した。

| 優先度 | 作業 | 工数実績 | 期待インパクト | 関連ファイル | 完了条件／結果 |
|---|---|---:|---|---|---|
| P2 | 一覧専用metadata | 1–2人日 | 都市数×world復元を除き、一覧の待ち時間と一時メモリを削減 | `engine/shipping/save_manager.*` | city ID・表示名・日付・人口・tick・道路／建物数を保存成功時に生成。save本体のsize・高精度更新tokenとmetadata checksumを照合し、原子的に置換 |
| P2 | 旧save移行と破損回復 | 0.5人日 | 既存都市を捨てず、cache破損をロード不能にしない | `engine/shipping/save_manager.cpp`, `docs/SAVE_COMPATIBILITY.md` | metadata欠落・不一致・破損時は該当saveだけを全復元し、書込可能なら再生成。primary失敗時の`.bak`にも同じ処理。metadataは削除可能なcacheとしてsave format versionから分離 |
| P2 | autosave世代とframe分離 | 0.5人日 | 回復世代の表示を正しく保ち、操作中の保存停止を増やさない | `engine/app/main.cpp`, `engine/shipping/save_manager.cpp` | autosave 0→1→2のコピー時に有効なsummaryを新しいfile signatureへ再結合。状態snapshotだけをframe内で採取し、rotation・serialize・I/O・読戻し検証は既存のbackground futureを維持 |
| P2 | 50都市回帰・計測 | 0.5人日 | 都市が増えても旧実装へ戻らないことを自動検知 | `tests/test_main.cpp` | 新規process相当の50都市一覧でmetadata hit 50、world full復元0、56.88ms。全metadata欠落時はfull復元・再生成各50件で315.58ms、次回はhit 50へ移行。1件破損時だけfull復元1・再生成1。autosave 0/1のmetadata追従も検査 |

計測はWindows 11の`web-ui-release` Release buildで、同一テスト状態から作成した50都市を新しい`SaveManager`で初回列挙した値である。実都市のworld容量に依存する処理を0件にしたことを主判定とし、56.88msと旧save移行315.58msはこのPC・このファイルシステム・小規模テストworldでの参考値とする。実都市の旧saveは容量に応じて初回移行が長くなるため、最初の一回が同じ時間になるとは扱わない。

最終検証は必須`web-ui-release`の全ビルドとCTest **44/44**が成功した。既存のsave container v1、session v1〜6、world v14〜20の互換範囲は変更していない。

### 2026-09-08 入力状態の可視化・パフォーマンス表示を完了

マウスとキーボードの操作結果を画面上で確認できるようにし、入力最適化後に残っていたpointer cancelの回帰も修正した。この時点ではカメラのQ/E水平回転、R/F上下回転、右ドラッグorbitを維持していた（右ドラッグは翌日のユーザー指定により地面平行移動へ変更。後述）。公共施設・インフラ施設・駅・車庫の配置中はRで90度回転し、建設ステータスへ現在角度と「R / 中ドラッグ」を表示する。Web UIの回転ボタンは有効な配置対象だけを回し、そのframeでpreview meshを更新する。

| 優先度 | 作業 | 工数実績 | 期待インパクト | 関連ファイル | 完了条件／結果 |
|---|---|---:|---|---|---|
| P1 | カメラ／建物回転の操作確認 | 0.5人日 | 入力が効いているかを推測せず、配置方向を確定前に確認できる | `engine/app/main.cpp`, `workplace/legacy/app.js`, `workplace/runtime.js`, `docs/PLAYER_INTERACTION.md` | Rの90度回転、回転ボタンの即時preview更新、配置角度表示を実装。駅・車庫以外の鉄道建設時は回転ボタンを隠す |
| P1 | キーボード速度の選択表示 | 0.25人日 | 数字キーとボタン表示の食い違いをなくす | `workplace/final.html`, `workplace/runtime.js`, `workplace/styles/legacy.css` | native snapshotを正本として0／1／2／10倍ボタンの押下状態と`aria-pressed`を同期。4〜9キーの20〜100倍は高速ボタンを選択表示 |
| P1 | 任意のパフォーマンスHUD | 0.5人日 | 重さをFPS、CPU、GPU、simulationへ切り分け、再現報告を具体化する | `engine/shipping/settings.*`, `engine/app/main.cpp`, `workplace/final.html`, `workplace/runtime.js`, `workplace/styles/legacy.css` | Settingsで永続ON/OFF。Saveの左へFPSを表示し、横幅に余裕があればCPU/GPU/SIM msも表示。tooltipへcamera yaw/pitch、配置角度、draw callを保持。45 FPS未満は警告色 |
| P0 | pointer cancel時の回転・パン固着 | 0.25人日 | WebView外へカーソルが抜けた後の誤操作と入力不能を防ぐ | `engine/platform/windows/win32_window.*`, `engine/ui/web_message_contract.cpp`, `workplace/runtime.js` | cancelした実buttonをnativeへ渡し、left/right/middleを別々に解除。右cancelを右クリックへ変換せず、次の右ドラッグ開始時に古いdeltaを消去。message契約回帰を追加 |

実Abikoを1920×1080・Medium・カメラ移動・60 FPS上限で30秒測った結果は、修正前平均58.98 FPS／p95 17.19ms／p99 17.26ms、修正後平均59.00 FPS／p95 17.19ms／p99 17.32msで、HUD追加による継続的な性能低下は観測されなかった。上限なしの同都市は平均734.95 FPS、p95 2.03ms、p99 5.88msだった。起動直後のmesh構築や撮影時には一時的な低下があるため、HUDの瞬間値と30秒計測を区別する。

高速化で壊れた機能の横断確認として、Web UIの道路・ゾーン・消防署・駅・線路を実ボタンとworld clickで建設し、同じUIで撤去、autosave、再読込まで通した。50K fixtureの90秒試験は14 UI click／12 world click、全5建設、全撤去、保存1/1、保存前後hash一致で完走し、平均57.91 FPS、p99 19.41msだった。実Abikoへ同じ固定建設座標を適用すると`BuildingOccupied`で正しく拒否されたため、道路入力の故障とは判定しない。失敗ログには今後、previewのvalid・reason・距離・勾配も記録する。

最終完了条件は必須`web-ui-release`の全ビルド、CTest **44/44**、Web UI型・構文・Vitest **61/61**、`git diff --check`、package hash検査、別cwd packaged smokeの成功とする。

### 2026-09-08 32 FPS・クリック前座標・Space再開の回帰修正

| 優先度 | 問題 | 工数実績 | 期待インパクト | 関連ファイル | 完了条件／結果 |
|---|---|---:|---|---|---|
| P0 | 60 FPS設定でも通常プレイが約32 FPS | 0.5人日 | 入力遅延とカメラ移動の引っ掛かりを半減し、GPU余力を実フレームへ使う | `engine/app/main.cpp`, `docs/PERFORMANCE_BUDGET.md` | 通常プレイをWindows高精度waitable timerのdeadline待機へ統一。Abiko・1920×1080・Medium・VSync OFF・通常60 FPS設定の起動途中captureで56 FPSを確認。既存30秒受入の持続59 FPSを基準とする |
| P0 | WebViewを一度クリックするまでworld座標が更新されない | 0.5人日 | 道路・線路・施設のプレビューをクリック前から追従させ、誤配置を防ぐ | `engine/app/main.cpp`, `engine/platform/windows/win32_window.*`, `workplace/runtime.js` | ボタン操作中でないhover座標をWindowsから毎frame同期。ドラッグ中はWebViewのpointer経路だけを使い、カメラ／配置回転deltaを二重加算しない |
| P0 | Spaceで停止後、押したままのkey repeatにより再生へ戻る | 0.25人日 | ポーズを信頼できる操作に戻し、意図しない都市進行を防ぐ | `engine/platform/windows/win32_window.cpp`, `workplace/runtime.js` | Web側でrepeat keydownを送らず、native注入もdown状態からrepeat bitを復元。同じ押下のSpaceを一度だけ処理し、keyup後の次押下でのみ再開 |

必須`web-ui-release`の全ビルドとCTest **44/44**、Web UI型・構文・Vitest **61/61**が成功した。通常frame limiterを通るAbiko UI captureは`out/latest_input_framepace/fps-hud.png`に保存した。元のAbiko saveは隔離profileから読み、変更していない。package検査と別cwd smokeを最終工程で実行する。

### 2026-09-08 Abikoの移動・ズーム・道路プレビュー・x100性能を修正

実際のAbikoセーブで、通常移動、遠景ズーム、道路予定線の更新、100倍速を別々に計測した。15 FPSを人口1,400人の当然の限界とは扱わず、影cacheの無効化、道路網の全コピー、1描画frame内の中間parcel表示生成、utility全域計算の過剰頻度を修正した。

| 優先度 | 問題／作業 | 工数実績 | 期待インパクト | 関連ファイル | 完了条件／結果 |
|---|---|---:|---|---|---|
| P0 | カメラ移動・ズームで影を毎frame再描画 | 0.5人日 | 都市を眺める基本操作の15〜30 FPS低下を除く | `engine/graphics/dx12/dx12_renderer.cpp` | 影投影を画面を覆う段階幅・中心grid・時刻bucketへ安定化。Abiko x1は影1,872 frame再利用／16 frame描画。遠景pan/zoomは平均58.62 FPS、p95 17.19 ms |
| P1 | ホイールズームの段差 | 0.25人日 | 拡大縮小の視認性と操作感を改善 | `engine/app/main.cpp`, `docs/PLAYER_INTERACTION.md` | wheel量を対数空間の減衰速度として積分し、要求倍率を保ったまま短時間で補間。連続入力は速度へ加算 |
| P0 | 道路予定線の移動ごとに道路網全体をコピー | 0.5人日 | 道路数に比例する入力遅延と一時allocationを除く | `engine/transport/road_editing.*`, `engine/transport/road_preview.*`, `tests/test_main.cpp` | mutable previewは既存transactionをrollbackし、`copied_source_bytes=0`。preview前後のstate hash・topology version一致を自動検査 |
| P0 | Spaceがx100→STOP→x1になる | 0.25人日 | 高速確認と停止を予測可能にする | `engine/app/main.cpp`, `docs/PLAYER_INTERACTION.md` | 非停止速度を共通の再開値へ保存し、Space再開時にx1へ固定しない。UI・数字キーで選んだ1〜100倍を復元 |
| P0 | x100で中間表示とservice mapを固定tickごとに再生成 | 0.75人日 | 高速進行中もUI応答と額面速度を両立 | `engine/app/main.cpp`, `engine/water/water_utility.h`, `engine/power/power_utility.h` | parcel表示は描画frame末に1回、utilityはシミュレーション1秒単位へ集約し、建設時は即時更新。Abiko固定x100は平均53.28 FPS、実効99.77倍 |

同じAbiko・1920×1080・Mediumの固定x100 30秒は、変更途中の18.18 FPS／実効58.19倍から最終53.28 FPS／実効99.77倍へ改善した。最終値はp95 23.25 ms、p99 27.63 ms、1% low 28.70 FPSであり、常時60 FPSとは判定しない。x1上限なしは平均804.58 FPS、p95 1.92 ms、p99 5.92 ms。通常60 FPS上限の遠景pan/zoomは平均58.62 FPSだった。元のAbiko saveは隔離コピーを使用し変更していない。

### 2026-09-08 クロスプラットフォームModel Workbench 初版

WindowsとmacOSの両方で、AIへ低ポリモデルを作らせ、同じAsset Commands原稿を機械検査し、OBJで確認できる制作環境を`tools-external/model-workbench`へ追加した。本体のモデル形式を複製せずAsset Commands v1を正本とし、Windowsでは必須`web-ui-release`の`metroplex_asset_cli`へ同じ原稿を渡す。

| 優先度 | 作業 | 工数実績 | 期待インパクト | 関連ファイル | 完了条件／結果 |
|---|---|---:|---|---|---|
| P2 | ポータブル制作・検査CLI | 1人日 | Macでの移動時間にもモデル候補を量産し、Windows統合時の手戻りを減らす | `tools-external/model-workbench/workbench.py`, `schemas/asset-commands.schema.json` | Python標準ライブラリだけでnew／validate／preview／pipeline／catalog／doctor／selftestを提供。重複key、未知field、危険path、texture、material参照、lot逸脱、複雑度を検査 |
| P2 | AI制作契約と日本向けテンプレート | 0.5人日 | AIごとの形状・向き・命名・性能品質のばらつきを抑える | `tools-external/model-workbench/AGENTS.md`, `prompts/create-model.md`, `styles/japanese-urban-models.md`, `templates/` | +Z道路正面、Y=0接地、日本的な用途別cue、既存texture、provenance、object/material/triangle目標を明文化。戸建て・低層office starterを同梱 |
| P2 | 依存なしプレビューとネイティブ橋渡し | 0.5人日 | DCC未導入のMacでも形状を確認し、Windowsで製品renderer契約を確定する | `tools-external/model-workbench/viewer/index.html`, `bootstrap.ps1`, `bootstrap.sh`, `model-workbench.bat`, `model-workbench.sh` | OBJ/MTL出力をブラウザでorbit/zoom可能。Windows native pipelineで`.massetproj`のapply／validateと`.mplxasset` publishまで成功 |

自己テスト6件、`git diff --check`、低層officeテンプレートのportable検査、OBJ/MTL生成、既存Windows CLIによるapply／validate／buildが成功した。ポータブルOBJはDX12のtexture array、alpha mask、shader、grounding、LODを再現しないため、ゲーム採用の最終判定はWindows native pipelineと製品内表示で行う。

### 2026-09-08 瓦屋根の二階建て民家を正式導入

Model Workbenchで制作した「瓦屋根の二階建て民家」を、最初のshipped published growableとして通常ゲームへ追加した。Asset Commands JSONを制作上の正本に保ち、そこから生成した編集用`.massetproj`とimmutable `.mplxasset` revision 6を同梱する。起動時は43件のprocedural builtinへ同梱published catalogを追加し、その後にユーザーの`%LOCALAPPDATA%/Metroplex/assets/published`を重ねる。ユーザー側に同一ID・同一revisionがあれば、その内容が最終的に優先される。

| 優先度 | 作業 | 工数実績 | 期待インパクト | 関連ファイル | 完了条件／結果 |
|---|---|---:|---|---|---|
| P1 | 日本住宅assetの製品品質調整 | 1人日未満 | 低密度住宅地へ日本固有の輪郭と生活感を加える | `tools-external/model-workbench/commands/japanese-kawara-house.commands.json`, `assets_source/projects/buildings/japanese-kawara-house.massetproj` | residential／low／level 1／Japan、10×11 m、+Z道路正面、Y=0接地。32 objects、68 instances、6 materials、836 triangles、高さ7.54 m。濃灰瓦、白モルタル、木玄関、南面ベランダ、雨樋、室外機、塀、郵便受けを通常距離で識別 |
| P1 | 同梱catalogと通常発生 | 0.5人日 | Asset Builder成果を特殊fixtureでなく通常の区画成長へ接続 | `CMakeLists.txt`, `engine/app/main.cpp`, `assets_source/published/` | runtimeの`assets/published`をstageし、builtins後に登録。低密度の最大間口を10 m、通常parcel有効奥行を11 mへ合わせ、10×11 m site・scale 1.0で正本selectionが成立。既存43件は用途やlotが重なるため削除せず保持 |
| P1 | 昼夜・屋根・LODの受入 | 0.5人日 | 製品rendererでの向き、接地、瓦面、texture、夜間状態を固定 | `tests/asset_preview_tests.cpp`, `build/kawara-gallery-accepted/` | portableとnative apply／validate／buildはerror 0／warning 0。DX12 detail pageを1920×1050の12:00／00:00で取得し、暗色瓦面と住戸単位の暖色窓点灯を確認。通常距離はauthored mesh、遠距離は既存district overviewへ移るため個別assetだけの高負荷LODを追加しない |
| P0 | catalog撮影初回tickの初期化 | 0.25人日 | 製品内の昼夜受入を再現可能にし、同じ入口を使う診断のaccess violationを防ぐ | `engine/app/main.cpp` | New Game／Loadを経由しないcapture modeでもwater／sewage／powerのchunk service配列を最初のsimulation tick前に実体化。既存23建物fallback galleryと44 growable昼夜captureが終了コード0 |

三角柱で作る妻壁は、capsをPlaster、屋根下へ回るside facesをRoofに分けた。これにより明色の下地面が瓦を覆って見える問題を除き、切妻全体を濃灰瓦として読める。Glassは`window01_dark`／`window01_light`の既存pairを使い、0.45 m反復・emission 1.0を住宅scheduleへ渡すため、昼は暗いガラス、深夜は全点灯でなく室単位の散在点灯になる。専用texture、外部ライブラリ、別asset loaderは追加していない。

受入画像で見つかった住宅上の灰色boxとoffice上の大型parapetはasset本体ではなく、gallery bodyとlot dressingに異なるvariation seedを渡していたため高さが分離した自動装飾だった。両者のseedを統一し、generic rooftop equipmentを平屋根だけへ限定、巨大な囲い型variantを廃止した。通常simulationのseed契約は元から一致しており、今回の修正は同じ不変条件をQA galleryにも適用する。

拡大画像で屋根が「くの字」でなくX字に見えた原因は、妻壁用三角柱の断面が横向きで瓦面へ食い込んでいた初期rotationだった。縦向き断面へ修正し、屋根板厚を0.12 mへ抑え、棟を八角柱に変更した。瓦textureは単に高解像度化せず、既存`kawara`の反復を2.0 mから0.75 mへ、material tintを明るいneutral greyへ調整し、製品cameraのmipmap後にも瓦列が残るようにした。

最終検証は必須`web-ui-release`の全ビルド、Web UI型・構文・Vitest、CTest **44/44**、`git diff --check`が成功した。portable previewはHTML／OBJ／MTLを生成して形状・材質・texture参照を検査し、最終的な表示判定は同じrevisionを読む製品DX12 rendererの昼夜captureで行った。

### 2026-09-08 P1: 既存狭小低密度住宅6種

`3d_models.md` のP1（#1〜3、#37〜39）を実装。Mapleは切妻平屋、Cedarは板金寄棟平屋、Canalは二戸長屋、Machiyaは木格子・連続庇の町家風住宅、Compactは瓦寄棟・浅いバルコニー、Narrowは板金片流れの現代狭小住宅。基準日本瓦住宅を複製せず、既存ID・敷地・住宅／低密度／level 1の6件を置換し、themeをjapanとした。他の37 builtinとpublished日本瓦住宅は未変更。

関連ファイルは `engine/assets/growable_buildings.cpp`、`assets_source/models/houses/` の6屋根OBJ、`engine/graphics/growable_building_mesh.cpp`、`tests/asset_preview_tests.cpp`、`engine/app/main.cpp`、`scripts/capture_building_visuals.bat`。既存AssetDocument＋OBJ読込経路を使用し、別published登録や新規ローダーは追加していない。窓枠・窓台・召合せ、玄関取手、庇、雨樋、郵便受け、室外機格子、砂利等を追加。既存汎用テクスチャ8材質、604〜1,120 triangles。詳しい個別集計と敷地は `3d_models.md` のP1実装結果を参照。

必須web-ui-releaseビルドとWeb UI配置検査、CTest 44/44成功。native validate、予算、接地Y=0、敷地内頂点、開口・設備を回帰検査。DX12の6種正面／背面×昼／夜を確認し、屋根下地のちらつき、寄棟UVの向き、汎用雨樋の重複浮遊を修正した。最終画像は `build/narrow-houses-accepted-uv/`（page 10〜15正面、16〜21背面）。窓は既存の散在点灯方式を継承。

制約: 4種は32 objectsのsoft target超過。瓦凹凸はカラー画像のみ。OBJ寸法は建物定義と同期が必要で、既存仕様により材質slot 0を屋根に固定。設備抑止はオブジェクト名判定。新しい専用LODは追加していない。平坦galleryでの近景確認であり、全傾斜・全seed・道路全回転・LOD遷移・自然成長での全6種出現の網羅検証は未実施。

### 2026-09-08 日本瓦住宅の近景ディテール（revision 7）

「近くでもローポリだが寂しくない」という追加要望に対応。正本`tools-external/model-workbench/commands/japanese-kawara-house.commands.json`とbriefを更新し、native CLIで`assets_source/projects/buildings/japanese-kawara-house.massetproj`および`assets_source/published/e4f509c6-3733ab74-52db258b-dee7669c-7.mplxasset`を生成した。旧同梱revision 6は削除し、Git履歴で復元可能。登録はresidential／low／level 1／Japan、敷地10×11 m、+Z道路正面、Y=0のまま。既存procedural 43件を維持し、正式published catalog経由の1件のみを更新した。

`shaders/basic.hlsl`では瓦・木・コンクリート等のテクスチャが平均色へ完全に平滑化されていた。既存汎用建築素材について近景で模様を残し、遠景では画面微分による平滑化を維持するよう変更。新規画像生成は不要。モデルは明色サッシ、窓台、水切り、取手、妻壁換気口、室外機格子、砂利帯、舗装目地を追加し、40 objects／109 instances／8 materials／1,328 trianglesとした。瓦反復1.0 m、Glass反復1.15 m。瓦の凹凸感はカラー画像表現であり、normal mapや瓦一枚ごとのgeometryは未追加。

`engine/graphics/growable_building_mesh.cpp`は既に玄関を持つ住宅への自動玄関と段差の追加を抑止し、庭に浮いていた青い板を除去。現状はオブジェクト名の`entrance door`／`Entrance door`判定であり、明示semantic field化は今後の設計課題。`tests/asset_preview_tests.cpp`でrevision、予算、材質、通常選択、接地・敷地、夜間材質、庭端の重複玄関不在を回帰検査する。

`engine/app/main.cpp`と`scripts/capture_building_visuals.bat`へ単体近景page 09を追加。`build/kawara-near-detail/`のDX12昼夜画像で瓦列、壁、サッシ、砂利、室外機格子、窓の散在点灯を目視確認し、page 08の通常距離およびpage 07の既存モデルも確認した。遠景の既存district overview LOD方式は変更しない。portable validate／previewはerror 0・object目安32超過のwarning 1、native apply／validate／buildは成功。HTML／OBJ／MTLも再生成した（HTMLは従来どおり仮色の形状ビューアで、製品テクスチャの最終検証はDX12画像）。

最終検証: `build.bat build`成功、`build.bat test`で必須web-ui-release再ビルド・Web UI配置検査・CTest **44/44成功**、`python3 tools-external/model-workbench/workbench.py selftest` **6/6成功**、`git diff --check`成功。32 objectsのsoft target超過以外にportable警告なし。今回の近景改善に伴う追加の専用LOD／新規texture／外部依存はなし。

### 2026-09-08 P1: 小規模商業・オフィスと中高層の共通ディテール

対象は #9〜11・23〜25の6種、#4〜8・12〜15・26〜36・40〜43の中高層24種、優先確認の#22 Automated Plant、計31種。既存ID・登録順・用途・密度・レベル・敷地・+Z正面を維持しthemeをjapanへ。前回改善した住宅6種とpublished日本瓦住宅は未変更。既存builtin生成経路のみを更新し、重複登録・新規テクスチャ・ローダーは追加していない。

`engine/assets/urban_building_details.h` に窓枠・ガラス・召合せ、住宅バルコニー、一階入口・柱・案内板、屋上支持台・設備ルーバー・笠木を共通化。`engine/assets/growable_buildings.cpp` の旧窓生成を置換し、黒い巨大面を非発光壁と独立開口へ変更。小店舗に商品箱、カフェのメニュー・ベンチ、アーケード支持柱、事務所に木フィン・石調門型・日除けを追加。Plantの発光外壁は非発光折板へ変更し、高窓と管理室窓だけに発光を割り当てた。

`engine/graphics/growable_building_mesh.cpp` はモデル側に入口・屋上設備がある場合の旧汎用部品二重追加を抑止。crownと設備を実際の支持部へ整列。`tests/asset_preview_tests.cpp` で31種native validate・材質・非発光大壁面・屋上支持・予算を回帰検査し、`tests/core_simulation_tests.cpp` で再開発と32 seedの重複追加不在を検査。全種8材質、小規模6種456〜840 triangles、中高層984〜8,364、Plant388（preview mesh）。

必須 `build.bat test` はweb-ui-releaseビルド・Web UI配置検査・CTest **44/44成功**。`engine/app/main.cpp` と `scripts/capture_building_visuals.bat` のgalleryを83 detail pagesへ拡張。最終 `build/urban-p1-final/` のpage 22〜52正面／53〜83背面、各12:00／00:00の124画像をDX12実レンダリングで確認。壁全体の発光、屋上の浮遊、旧汎用入口の重複を解消した。個別の集計と設計は `3d_models.md` 最新P1節を参照。

制約: 多くが32 objects soft target超過。専用LODは未追加、全斜面・道路回転・全seed・LOD遷移・自然成長での全31種出現は網羅未確認。夜間目視は00:00のみ。看板に可読な日本語店名はなく、normal map・専用内装も未追加。重なる棟の内部窓geometry削除と、オブジェクト名による設備所有判定のsemantic field化は今後の課題。

## 2026-09-08: P2 工業・公共・utility改善と残経路の視覚監査

工業 #16〜21の既存登録・敷地・形態を保持し、`engine/assets/urban_building_details.h` と `growable_buildings.cpp` で折板、搬入シャッター溝、高窓、裏口、換気設備を追加。公共4種は `engine/graphics/civic_facility_render.cpp` で軽量サッシを共通化し、日本の警察車両・施設の警光灯を赤色へ変更。既存の日本瓦住宅や前回P1を複製しない。

utilityの正本は引き続き `engine/graphics/utility_facility_render.cpp`。11件の編集用projectはruntime未採用と確認し、`assets_source/projects/utilities/README.md` に対応・採用方針を明記。同名5件も別原稿であり、今回publishや新規ローダーを増やしていない。Landfillは土法面／閉鎖草地／砂礫作業面・転圧列・排水を分離し、ガス管接地、搬入口開口、道路を横切る配管、管理小屋の開口重複を修正。共通box UVを奥行きに対応させ、`shaders/basic.hlsl` で土・草地の近景模様を保持。焼却場の搬入面は非発光シャッター、公園に水飲み、広場に樹冠・灯具下面を追加。

必須 `build.bat test` によるweb-ui-releaseビルド・Web UI配置検査・CTest **44/44成功**。工業6件native validateと2,000 preview triangles上限、公共4件・utility7件の既存予算を通過。utility project11件もnative validateで全件ok。回帰追加は `tests/asset_preview_tests.cpp` と `tests/utility_facility_render_tests.cpp`。

`engine/app/main.cpp` と `scripts/capture_model_quality.ps1` に単体／正背面／時刻の診断指定を追加。工業6、公共4、runtime utility7、project11、fallback23、駅3の54対象について12／18／00時×2方向の324画像と駅舎詳細12画像、計336画像を `build/model-quality-p2-final/` に保存。駅は鉄道用uploaderを通して材質semanticを保持し、Asset uploader経由の初回画像を除外した。画像は生成物、スクリプトはGit管理。

最新評価は `3d_models.md` のP2節。LandfillはC→B、公園・広場・通常駅は未判定→B。fallback23件とdefault組立駅presetは未判定→Cとして不足を明確化し、品質合格扱いにはしない。fallbackの一面に偏る開口、projectの簡略箱・境界、通常駅の近景案内は残課題。LOD専用形状、normal map、可読な日本語案内、全斜面／全回転／移動中LOD／自然成長の網羅確認は未追加。広場の灯具は地面を照らす新規光源ではなく、任意の駅との自動接続も未実装。

## 2026-09-08: 集合住宅の造形と街路反復の修正

ユーザーの連続配置画像を受け、前回の「各棟の情報量を増やす」だけの方針を修正。中高密度住宅8件（#4〜8、31〜32、41）の段状・双塔・crown・丸階段室を直方体主体へ整理し、前面は階ごとに連続するバルコニー、側面は小窓と余白へ変更。既存ID、登録区分、敷地、全高は維持し、別モデル登録は増やしていない。各36 objects、8材質、972〜5,700 preview triangles。

変更は `engine/assets/growable_buildings.cpp` と `urban_building_details.h`。サッシを濃い灰色、外壁を左官・微細タイル、窓反射率0.48へ変更。`shaders/basic.hlsl` で高反射windowの昼の空色寄与を増やし、黒潰れを抑える。夜間の発光には加算しない。`engine/graphics/growable_building_mesh.cpp` の住宅paletteは棟seedごとの4色へ変更（戸建ての共通色調にも適用）。既存の高さvariationと敷地適合によるモデル選択は維持。

`growable_building_mesh.cpp/.h` にruntime変形・色・外構を使った12棟反復の診断fixtureを追加。`engine/app/main.cpp`、`scripts/capture_model_quality.ps1` の apartment／apartment-street は8モデルの単体・二列配置を昼夜・反対方向から撮影。`build/apartment-calm-final/` の64画像と50k playable city住宅街画像を確認。カタログindexは3,4,5,6,7,30,31,40。初回の後半3件の撮影指定誤りを訂正して撮り直した。反復fixtureに道路ネットワークはなく、実都市画像を別に確認している。

必須 `build.bat test` のweb-ui-release全targetビルド、Web UI検査、CTest44/44成功。`tests/asset_preview_tests.cpp` に連続腰壁・端壁・材質と不要な段状形態の不在を追加し、従来の段状／双塔件数期待値を新方針に合わせた。`3d_models.md` 最新節に詳細を記録。

制約: 同じモデルの連続を禁止する選択処理、配置・道路・敷地サイズの変更、専用LOD、住戸仕切り・生活小物は今回追加していない。反復fixtureの外周は一部画角端へかかるため単体も併用。商業・officeの複雑な形状は本変更の対象外。全斜面・全seed・LOD遷移の目視保証はしない。

## 2026-09-08 工業全件の浮遊・材質・側背面修正

直前の工業監査に対する「全部治す」を実施。対象はgrowable工業7件（#16〜18 低密度L1、#19〜20 中密度L2、#21〜22 高密度L3）と工業系fallback5件（ID20〜23、33）。登録ID・敷地寸法・選択区分は維持し、utilityや他用途へ変更を広げていない。

`engine/assets/growable_buildings.cpp` と `urban_building_details.h` で、タンクの側壁突出／煙突との交差、管理室による搬入口の隠れ、強すぎるシャッター縞、黒い上部加工棟を修正。庇柱、小管理窓、人用入口、換気・雨樋、倉庫のドック緩衝材を既存AssetDocumentへ追加。折板とコンクリート系の汎用材質を使い、日本の実用的な工場・倉庫へ寄せた。全件8材質、22〜33 objects、796〜1,216 preview triangles。

`engine/graphics/growable_building_mesh.cpp` は工業側の設備所有を認識し、最高屋根高×敷地全幅の汎用設備追加を止める。Foundryの浮遊パネル、Freightの屋根外箱、倉庫の抽象的な屋上枠を排除し、上部棟内の基壇付き排気設備へ統一。ground dressing・parcel-lifeは既存経路を維持し、別runtimeカタログや同モデルの二重実装は増やしていない。

`engine/graphics/fallback_building_mesh.cpp` はNear/Mediumへ側面高窓、背面サービス扉・換気を追加。TwinBlockの空隙を守り、屋根妻のWindow誤指定もWallへ訂正して三角面の夜間発光を解消。Farは既存簡略形状を維持。

必須 `build.bat test` でweb-ui-release全target、Web UI配置検査、CTest44/44成功。`tests/asset_preview_tests.cpp` は全7件native validation・支持範囲・接触・予算、`tests/core_simulation_tests.cpp` は全7件×32seedの実binding描画と余計な屋上props不在、`tests/fallback_building_mesh_tests.cpp` は側背面・妻面・3段階LOD予算を検査。

`engine/app/main.cpp` と `scripts/capture_model_quality.ps1` のindustrial撮影を7件へ拡張しindustrial-streetを追加。`build/industrial-fixed-final/` へ単体28、12棟反復28、fallback20の計76画像と50k実都市工業ビュー昼夜2画像を生成して確認した。詳細な対象別結果・再現コマンドは `3d_models.md` 最新節。静止画で浮遊・交差・大壁面発光は見られない。

残る制約: 可読な社名・ドック番号、normal map、growable専用LOD、全傾斜・自然成長全件・移動中LOD遷移の網羅検証は未追加。fallbackは近接でgrowableより簡略。設備所有は従来設計に合わせたname判定でありsemantic field化していない。診断用反復配置だけで自然な街並みの多様性を保証せず、元の共通屋根3系統と棟seedによる変動を維持する。

## 2026-09-08 日本の街並み6項目をruntimeへ統合

「全部入れとけ」に対応し、日本語看板、道路の電柱・電線、公園の遊び場、線路フェンス、一方通行1車線の狭路、滑らかな鉄道高度変更を追加した。既存の建物・utility・道路・鉄道の採用経路を使い、publishedとproceduralへの同一モデル重複や既存セーブへの勝手な敷設は行わない。

文字: `assets_source/textures/buildings/textures.manifest` の末尾ID46〜53へ汎用PNG8枚を追加。`scripts/generate_japanese_signs.ps1` がYu Gothicで日本語を組版し、PNGだけを配布する。`engine/assets/urban_building_details.h` は商業#9〜11、オフィス#23〜25、工業#16〜22の既存AssetDocumentへ正面表示を割り当てる。用途・密度・レベル・敷地は変更なし。`engine/graphics/japanese_signs.h` を既存の `population_city_fixture.cpp`（月極）、`parcel_life_dressing.cpp`（駐輪場）、`utility_facility_render.cpp`（公園・駅前・Landfill）が利用。支柱・背板は各既存モデルが所有する。`asset_preview.cpp` と `shaders/basic.hlsl` で看板のUV反転、繰返し、LODでの文字消失を修正し、道路propフラグをAsset材質と誤認しないよう分離した。

公園: 既存PocketPark 18×18 mへ土の遊び場、砂場、鉄棒、園名を追加し、中央の舗装通路、ベンチ、水飲み、植栽を保持。StationPlaza 24×16 mは入口表示のみ追加。既存の外構33系統や側溝・ミラー・自販機等は再実装しない。駐輪場の背板・文字面の分だけparcel-life上限を27 props / 1,766 vertices / 8,358 indicesへ増加し、予算内の全配置を維持した。

道路: `corridor_registry.h/.cpp` のbuiltin末尾へJapaneseOneLaneを追加（既存ID維持）。幅4.2 m、3.0 mのForward車道＋両側0.6 m路側帯、20 km/h、両側接道・区画対応。`corridor_save.h` と `main.cpp` は未使用builtinも選択・bindingできるよう既存registryへフォールバック。`RoadsTray.tsx` の道路→生活道路→「一方通行・生活路」から既存roadBuilder選択経路を使う。`road_render.cpp` は生活道路30 m・集散道路38 m間隔の電柱候補、同じ側の腕金、連続する支持柱間の弛んだ3本線を追加。線のalpha=0で影だけ見える不具合も修正。

鉄道: `rail_vertical_alignment.h` が両端水平のcubic smoothstepを約4 m刻みにサンプリング。`RailTrackPlacementRequest` に任意の始終点高度を追加し、`rail_network.cpp` で実高度の勾配・地形・水面検査、上下線の誤接続防止、地上と高架の物理port接続・途中edge分岐を扱う。従来のatomic建設・保存形式を維持し、node高度として復元する。`TransportTray.tsx` とbridge protocol、`main.cpp` に「終点高さ」±1 m（地表から0〜30 m）を追加。始点を選んでから高さを調整し、既存線・駅へスナップした終点ではその実高さを優先する。プレビュー／preflight／建設は同じ高度列。`rail_render.cpp/.h` は傾斜する桁と約20 m基準の疎な橋脚を描く。地上線フェンスは並行線の外周だけに置き、駅と道路交差部は開口。道路topology変更時にもrail meshを更新する。

最終検証: 必須 `build.bat test` によるweb-ui-release全target、配置済みWeb UI検査、CTest44/44成功。`workplace/ui` で `npm.cmd run check` のTypeScript／JS構文検査、Vitest61/61成功。`tests/test_main.cpp` は狭路builtin、両側接道、保存復元、1方向1車線20 km/hのrouting、電線不透明性を検査。`asset_station_train_tests.cpp` は200 m/6 m縦曲線、勾配拒否、rollback、上下線分離、地上／高架駅間経路、地上線途中からの接続を検査。既存Asset・utility・parcel-lifeテストも通過。

`scripts/capture_model_quality.ps1` にbusiness/streetscapeを追加。`capture_japan_streetscape.ps1` と `contact_model_quality.ps1` で `build/japan-streetscape-final/` にモデル前後昼夜76、近接6、50k実都市の住宅／鉄道昼夜4、合計86 BMPとcontact PNGを生成。正面文字、夜間表示、支持と接地、電線の実体、柵の交差開口、連続した傾斜桁を実レンダリングで確認した。詳細・再現方法は `3d_models.md` 最新節。撮影生成物はコミットしない。

制約: 任意文字入力ではなく8種の定型表示。電線はNear・同一道路の連続柱間だけで、交差点の配線網や電力simulationに対応するものではない。フェンス開口は道路クラスに基づく保守的な幅でcustom実幅未参照。鉄道高度は地上／高架0〜30 mのみで地下縦曲線は未対応、保存はnode列（元区間の分割上限256、preview上限4,096点）。全地形・自然成長・移動中LOD・手動UIジェスチャーの網羅検証はしていない。既存公園の生成頻度や街区構成は維持する。

## 2026-09-09 集合住宅ベランダの生活感

写真の小さすぎる正面窓と空のベランダを改善。対象#4〜8・31〜32・41の8種、既存 `engine/assets/urban_building_details.h` に共通部品として実装した。窓の数・全高・敷地・密度・レベル・人口容量は維持し、掃き出し窓だけ最大幅2.5 m・高さ2.1 mへ拡大。連続ベランダの穏やかな形状を保持したまま、物干し金具・竿・布2枚、足付き室外機、鉢植えを疎らに配置する。3階ごとに同種を反復し、一群は空白、型ごとに開始階と配置側を変える。幅広い複数開口のベランダに限り戸境スクリーン、一部の型にはパラボラ1個と支持金具を追加。

陶器・葉・布の無発光材質3種を追加して住宅11材質。新規テクスチャや別published/runtime実装は不要。植栽は7分割円柱の簡略形状。室外機の足・鉢は床へ、布は竿へ接触する配置。既存の建物回転・描画・夜間経路を使用。

必須 `build.bat test` のweb-ui-release全target、配置済みWeb UI検査、CTest44/44成功。`tests/asset_preview_tests.cpp` へ小物存在・無発光・疎な配置間隔・正面開口寸法を追記し、既存validation・予算検査も維持。8種単体の前後昼夜32画像、3種12棟反復の前後昼夜12画像、2種の近接昼夜4画像を `build/balcony-life-final/` に保存。対象別の詳細は `3d_models.md` 最新節。

制約: 洗濯物は静止し天候・時間で出し入れしない。型別の固定配置なので同型個体は同じ小物配置。専用小物LOD、居住者simulation、低密度戸建て・fallbackへの変更は今回含まない。

## 2026-09-09 カーソル遅延・診断セーブ増殖・ロード一覧操作

実ユーザーデータ `AppData/Local/Metroplex/saves/cities` を読取り調査し、都市ディレクトリ1,120件中1,117件がランダムな32桁IDだった。sidecar metadataでは「Metroplex・人口1,000」が998件、「Metroplex・人口0」が98件。建物・街並み等の診断撮影processも通常ゲームと同じ即時autosave判定へ入り、processごとに新しいcity IDを保存していたことが主因。既存の通常保存1件＋autosave 3世代という同一都市内のrotation仕様は維持する。

`engine/app/main.cpp` は、通常の対話型プレイだけにproduct autosaveを許可し、play-city fixture、各種visual/UI capture、benchmark、smoke testでは保存しない。隔離した `LOCALAPPDATA` で人口1,000のresidential実レンダリングcaptureを実行し、終了コード0・BMP生成成功・都市ディレクトリ生成0件を確認した。既にある1,120件は、本物の都市を誤削除しないため自動削除していない。

カーソルは `workplace/legacy/app.js` の見た目を `left/top` のraw event更新からCSS `translate3d` のrequestAnimationFrame更新へ変更し、tooltip計測とtool状態参照も1画面更新につき最大1回にした。`workplace/runtime.js` からnativeへ送るworld pointer moveも同様に1画面更新へcoalesceし、down/up/cancel直前だけ保留座標をflushして入力順を保つ。さらに、従来100 msごとに全save catalogを値copy・JSON化していたsnapshotを、タイトル／pause系画面でcatalog revisionが変わった時だけ送る方式へ変更。`SaveManager::catalog()` はcacheのconst参照を返し、保存・外部background autosave完了時のrevision更新を追加した。

ロード画面は都市名・人口・年月の検索、通常保存／autosaveのfilter、更新日時・人口・都市名のsortを追加。該当件数を表示し、巨大な既存libraryでもDOMを一度に作らないよう160件ずつ段階表示する。日本語／英語の表示と小画面2列layoutを用意し、catalog deltaが省略された通常のgameplay snapshotでは既存一覧を消さない。関連ファイルは `engine/shipping/save_manager.h/.cpp`、`engine/app/main.cpp`、`workplace/final.html`、`workplace/legacy/app.js`、`workplace/runtime.js`、`workplace/styles/legacy.css`、`workplace/localization.js`、`scripts/verify_web_ui.py`、`tests/test_main.cpp`、`workplace/ui/src/bridge/saveLibraryUxContracts.test.ts`。

検証は必須 `build.bat test` のweb-ui-release全target、配置済みWeb UI検査、CTest **44/44成功**。`npm.cmd run check` はTypeScript／JS構文検査とVitest **64/64成功**。save managerでは保存によるrevision変更とcache参照の安定性を回帰検査した。実レンダリングcaptureでも既存の都市描画を確認した。

制約: CSS描画のcustom cursorをOS hardware cursorへ置換したわけではなく、WebView2とnative間の1-frame分の追従遅延は残り得る。実セーブ1,120件の整理・削除は未実施。検索は都市名・人口・年月で、保存IDや道路／建物数の高度な条件式には未対応。load listは仮想スクロールではなく160件単位の段階表示である。

## 2026-09-09 セーブ管理の製品品質化

既存の強みである、検証後atomic置換、読戻し検証、primary破損時のbackup復旧、都市IDごとの通常保存1件＋autosave 3世代、background autosave、ロード失敗時に現在都市を変更しない処理を維持した。その上で、ロード一覧の各通常保存／autosaveに「削除」を追加した。削除前は都市名・保存種別を明記する専用alert dialogを表示し、不可逆操作であることを通知する。Escape／キャンセル時は元のボタンへfocusを戻す。nativeはUIからファイルパスを受け取らず、現在のcatalogに実在するIDだけを解決し、本体、backup、metadata、既知のstaging companionを削除する。symlink都市ディレクトリはcatalogと削除の対象外。background writer完了を待ってから削除し、成功後はcatalog revisionと「続ける」の有無を即時更新する。

手動保存のWeb表示を、クリック直後に成功したように見せる仮表示からauthoritativeな状態へ変更。「保存しています…」の後、nativeの成功／失敗とdiagnosticをpause menuへ返す。画面右上の保存とpause menuの保存は同じ処理を通る。

オートセーブ間隔は設定画面で **無効／1／2／5／10／15／30／60分** を順に選択可能。従来設定値との互換性を保ち、0秒を明示的な無効値としてsettings.iniへatomic保存する。無効時は `SaveManager::autosave_due()` が常にfalseとなり、手動保存・既存autosave・backupには影響しない。

テスト中に、都市ファイルへ結合する一時sessionのbackup（`*.components.session.bak`）が成功後も残る旧不具合を検出した。`engine/shipping/city_save.cpp` は成功・各失敗経路で既知のsession/world staging一式を清掃し、削除処理も過去のcompanionを対象に含める。実ユーザーデータの読取り調査ではcity save 1,166ファイルに対し旧companion 1,130ファイルを確認したが、本物の都市に対する一括破壊を避けるため既存分を自動削除していない。今後の保存では増えず、該当セーブをUI削除すると同時に除去される。

関連ファイルは `engine/shipping/save_manager.h/.cpp`、`engine/shipping/city_save.cpp`、`engine/shipping/settings.cpp`、`engine/app/main.cpp`、`workplace/final.html`、`workplace/legacy/app.js`、`workplace/styles/legacy.css`、`workplace/localization.js`、`tests/test_main.cpp`、`workplace/ui/src/bridge/saveLibraryUxContracts.test.ts`。必須 `build.bat test` はweb-ui-release全target、配置済みWeb UI検査、CTest **44/44成功**。`npm.cmd run check` はTypeScript／JS構文検査とVitest **66/66成功**。unit testは通常保存とbackupを実ファイル生成して削除し、metadata・都市ディレクトリ消去、二重削除の安全な失敗、staging残骸不在、autosave無効化と設定再読込を検証した。

制約: Steam Cloud等のcloud同期、複数端末conflict UI、削除後のごみ箱復元、同一都市の任意名manual slot複数作成は未実装。現在のゲーム設計どおり、都市ごとに通常保存1件と3 autosave世代を持つ。削除は確認後に完全削除される。

## 2026-09-09 設定からの全セーブデータリセット

設定画面に「リセット」を追加し、専用画面の「セーブデータをすべて削除」から全都市を削除できるようにした。誤操作対策はブラウザ標準confirmではなくゲーム内alert dialogで3段階とし、(1) 通常保存・オートセーブ・バックアップを含む全都市が対象、(2) 復元不能だが言語・画面・音量・オートセーブ間隔等の設定は残る、(3) 現在都市を閉じてタイトルへ戻る、を順に明示する。各段階でキャンセルとEscapeが使え、最終段階だけがnativeへ削除要求を送る。実行中は戻る操作と再実行を無効化し、nativeの成功／失敗を同じ画面へ返す。

`engine/shipping/save_manager.h/.cpp` に全削除APIを追加。再帰削除前に保存先が `user_data_root/saves` そのものか検証し、save rootがsymlink・通常ファイル・空path・別階層なら拒否する。都市libraryは破損してcatalogへ出ないディレクトリも含めて削除し、旧manual／quick／autosaveのprimary、backup、metadata、tmp、session/world companionも清掃する一方、`settings.ini` と他のユーザーデータは対象外。処理は空の状態でも成功するため再実行可能で、途中I/O失敗時にもcatalog cacheを無効化する。

`engine/app/main.cpp` は削除前にbackground autosave writerの完了を待ち、成功時に現在都市を閉じ、simulationを停止してタイトル画面へ移し、「続ける」を無効化する。これにより削除直後に開いていた都市のautosaveが復活しない。関連UIは `workplace/final.html`、`workplace/legacy/app.js`、`workplace/styles/legacy.css`、`workplace/localization.js`、回帰検査は `tests/test_main.cpp` と `workplace/ui/src/bridge/saveLibraryUxContracts.test.ts`。

検証は隔離した一時user-dataだけを使用し、複数都市、破損した未登録ディレクトリ、旧固定slot、backup companionの削除、settings保持、catalog空化、二度目の安全な成功、不正な広域pathの拒否を検査する。実ユーザーの既存セーブにはテスト・実装作業中に触れておらず、自動削除もしていない。最終検証は必須 `build.bat test` のweb-ui-release全target、Web UI配置検査、CTest **44/44成功**、TypeScript／JS構文検査とVitest **67/67成功**、`git diff --check`成功。

制約: 完全削除はごみ箱を経由せず復元不能。Steam Cloud等の同期先データは対象外で、同期クライアント側の再ダウンロード制御も未実装。確認3段階はローカルWebViewのゲームUIであり、OSアカウントの再認証やPIN入力は要求しない。

### 2026-09-09 全削除メッセージ拒否の修正

実機で3段階確認後に「すべてのデータを削除しています…」から進まない問題を調査。`AppData/Local/Metroplex/saves` は都市ディレクトリ1,120件、都市関連ファイル4,585件、旧manual／quick／autosave一式が残っており、削除は開始されていなかった。ログの `Web UI rejected message` から、`engine/ui/web_message_contract.cpp` の許可schemaへ `deleteAllSaves` と直前実装の `deleteSave` を追加していなかったことを特定した。

引数なしの `deleteAllSaves` と文字列ID必須の `deleteSave` だけを許可し、余計なfield付き全削除、IDなし個別削除は拒否する回帰検査を `tests/web_message_contract_tests.cpp` とWeb UI契約テストへ追加。調査・検証中に実ユーザーのセーブは変更していない。

## 2026-09-09 右ドラッグ移動と配置中ボタンドラッグ

ユーザー指定に合わせ、右ドラッグをカメラのyaw/pitch回転から地面平行移動へ変更した。移動量は現在yawのright/forward基底とcamera height、設定のpan倍率を使うため、WASD・従来中ドラッグと同じ方向・感度体系になる。短い右クリックは従来どおり取消で、実移動を伴う右ドラッグは取消へ化けない。カメラ回転はQ/E、R/F、Z/Xを維持する。

同時に、WebViewの `PointerEvent.button` がpointer-move時に押下中でも `-1` になる仕様を見落としていた問題を修正。`workplace/runtime.js` はpointer-downでcaptureしたbutton（右=2、中=1）をmove packetへ載せ、未押下hoverだけ0を送る。従来はvalidation範囲0〜2に反してmoveが拒否されていたため、右ドラッグも中ドラッグもnativeへdeltaが届かなかった。中ボタンドラッグは、公共施設・utility・駅・車庫の配置中にpointer位置を地面上で更新しながら横移動量でpreviewを連続回転する既存処理へ正しく到達する。配置中でなければ従来の地面平行移動も残す。

関連ファイルは `workplace/runtime.js`、`engine/platform/windows/win32_window.*`（既存注入経路）、`engine/app/main.cpp`、`engine/ui/tutorial.cpp`、`workplace/localization.js`、各操作文書、`tests/test_main.cpp`、`tests/web_message_contract_tests.cpp`、Web UI契約テスト。回帰検査は右／中ボタン注入delta、move message、active button保持、右ドラッグpan接続、配置3系統の連続回転接続を対象とする。

## 2026-09-09 Asset Builder版メガソーラーの通常プレイ採用

未採用だった `assets_source/projects/utilities/mega_solar.massetproj` を正本として、建設メニューの「供給施設 > メガソーラー」へ登録した。敷地64 × 52 m、建設費12,000、維持費2、定格発電300。道路正面はprojectの+Z方向を施設配置の正面へ合わせ、通常のutility敷地基礎・地形extrema接地・回転・配置可否判定を使用する。建設後は電力generator nodeと電線coverageへ接続され、選択情報、保存・復元、電力チュートリアルにも参加する。既存enum値を変えないよう `MegaSolar` は `UtilityFacilityKind` とsave kindの末尾へ追加した。

起動時に同projectをAsset Builder preview compilerで一度だけlocal-space meshへコンパイルし、配置previewと確定施設meshの両方が同じ不変meshを変換して使う。proceduralなパネル形状や別published copyは追加していない。既存runtimeが任意published assetをutility種別へ自動bindingする経路はまだ無いため、現在のAsset Builder設計に沿う最小統合としてpackaged `.massetproj` を必須assetとして読み込む。関連ファイルは `engine/app/main.cpp`、`engine/graphics/utility_facility_render.*`、`engine/ui/player_ui.*`、`engine/persistence/world_save.*`、`engine/ui/web_message_contract.cpp`、`workplace/ui/src/features/build/BuildTray.tsx`、`workplace/runtime.js`、各回帰テスト、Asset Builder／3Dモデル文書。

portable validationはerror 0、warning 1（141 instancesが住宅向け目安128を超過）。native `metroplex_asset_cli validate/inspect/build` は18 objects、141 instances、6 materials、5,544 vertices、2,292 trianglesで成功し、`.mplxasset` の生成も確認した。施設専用上限を6,000 verticesとして他施設の4,000上限は緩めていない。必須 `build.bat test` はweb-ui-release全target、Web UI配置検査、CTest **44/44成功**。`npm.cmd run check` はTypeScript／JS検査とVitest **69/69成功**。DX12の `utility-solar` 診断captureを追加し、通常描画と同じmeshで敷地寸法、道路側の向き、接地、パネル列、架台、柵、保守通路、変電設備、6材質を確認した。

制約: 専用LOD meshはなく既存描画距離制御を使用する。`Variable` generator分類で保存するが、現行電力solverは日照・天候による出力曲線を持たず定格300固定。141 instancesは汎用目安を13超えるが、施設専用vertex／triangle予算内。夜間は既存material/light経路を使用し、パネル自体を発光させる専用演出や施設固有の夜間灯は追加していない。任意の外部published utilityをIDだけで採用する汎用registry化は今後の課題。

## 2026-09-09 風力発電機・大型風力発電機の通常プレイ採用

建設メニューの「供給施設」に通常風力と大型風力を追加した。通常風力は既存の `assets_source/projects/utilities/wind_turbine.massetproj` を改善して正本とし、敷地24 × 70 m、建設費8,000、維持費4、定格発電160、最高部43.5 m。大型風力は既存モデルが無かったため `large_wind_turbine.massetproj` を新規作成し、敷地72 × 70 m、建設費24,000、維持費9、定格発電600、最高部124 mとした。後者は三段塔体、40 m級三枚翼、ナセルと冷却部、変圧器・開閉器、クレーン作業床を持ち、通常型の単純な拡大ではない。両方とも製品utility captureで道路が来るprojectの-Z側へ保守路を接続した。大型型の広い敷地は全面コンクリートにせず草地基礎と作業床に分けた。

生成の正本は `tools/generate_utility_asset_projects.py`、再生可能な編集履歴は `examples/asset_builder/utilities/{wind_turbine,large_wind_turbine}.commands.json`、製品入力は `assets_source/projects/utilities/{wind_turbine,large_wind_turbine}.massetproj`。起動時に各projectをAsset Builder preview compilerで一度だけlocal-space meshへコンパイルし、配置preview、確定後の施設、品質captureで同じmeshを共有する。procedural側へ同形状を複製せず、別のpublished copyも追加していない。既存enumの保存互換性を保つため両kindは `UtilityFacilityKind` とsave kindの末尾へ追加した。配置後は可変電源node、電線coverage、選択情報、保存・復元、電力チュートリアルへ接続される。

portable validationは両方ともerror 0／warning 0。通常風力は7 materials、18 objects、21 instances、1,388 vertices、584 triangles、外形X 22.936 m・Y 43.5 m・Z 39 m。大型風力は7 materials、22 objects、28 instances、2,104 vertices、878 triangles、外形X 69.981 m・Y 124 m・Z 41.75 m。native `metroplex_asset_cli apply/validate/inspect/build` と `.mplxasset` publishも両モデルで成功した。接地は通常utilityのterrain extrema契約、回転4方向、previewと確定meshのtopology一致、道路側保守路、寸法、部品名、頂点予算を回帰検査へ追加した。夜間は共通の赤色emissive航空障害灯材質だけを発光させ、塔体・翼・地面が自己発光しない構成にした。

関連ファイルは `engine/app/main.cpp`、`engine/graphics/utility_facility_render.*`、`engine/ui/player_ui.*`、`engine/persistence/world_save.*`、`engine/ui/web_message_contract.cpp`、`workplace/ui/src/features/build/BuildTray.tsx`、`workplace/runtime.js`、`tests/asset_preview_tests.cpp`、`tests/utility_facility_render_tests.cpp`、`tests/test_main.cpp`、`tests/web_message_contract_tests.cpp`、Asset Builder／3Dモデル文書。診断モードは `utility-wind` と `utility-wind-large` で、昼夜とも製品のDX12描画経路を使う。最終検証は必須 `build.bat test` のweb-ui-release全target、Web UI配置検査、CTest **44/44成功**、`workplace/ui` のTypeScript／JS構文検査とVitest **69/69成功**。昼夜4 captureで道路正面、接地、翼全体のフレーミング、赤色灯以外の誤発光がないことを目視確認した。

制約: 翼の回転animationと風向によるyawは未実装。保存上は `PowerGeneratorType::Variable` だが、現行電力solverは風速・天候の出力曲線を持たず定格出力固定。専用LOD meshはなく既存の施設描画距離制御を使う。任意の外部published utilityをasset IDだけで登録する汎用registryはまだ無く、今回は既存の必須packaged project読込みへ明示的に2種を追加した。

## 2026-09-09 Terrain Generator V4 河岸段丘の新規ワールド採用

Terrain V4A/B1で実装した意味ベースの `TerrainBlueprint` を、製品の「新しい都市」から作成できる最初のplayable経路へ接続した。新規ゲームとtutorialは **河岸段丘（日本） / River Terrace V4** を推奨選択として開き、矢印で従来のFlat／Rolling／Ridge／Coastalへ戻せる。汎用 `TerrainConfig` のdefaultはV3のままとし、既存fixture、旧save、診断captureの生成結果を無条件に変更していない。V4はseedとgenerator versionを既存terrain saveへ保存し、Blueprint本体とsampling indexはload時に決定論的再生成する。

Blueprintの検証済み開始平地をruntime world原点へ平行移動し、既存の原点基準simulation chunk、zoning、utility、道路、セーブ座標と二重座標系を作らず統合した。開始cameraは段丘面を中心にしながら隣接する川・段丘崖を認識できる高さへ引く。鉄道準備型の道路・住宅zone・utilityも従来どおり同じ原点周辺へ置かれる。

V4のstanding waterは旧 `water_level=0` 判定を使わず、Blueprintのchannel membershipと下流へ単調に低下する河川水位を正本とする。`WaterGeographySnapshot`、詳細water mesh fallback、metro overview、植生除外、terrain buildability診断が同じsemantic APIを使う。terrain edit後の実地表が水面より0.25 m超高ければ乾地になるため、編集authorityも維持する。新規ゲーム画面の水位は「自動（河川勾配）」と表示し、誤った一括上下操作を無効化した。

関連ファイルは `engine/terrain/terrain_heightfield.*`、`engine/terrain/water_geography.*`、`engine/graphics/terrain_render.cpp`、`engine/graphics/metro_view.cpp`、`engine/graphics/terrain_vegetation.cpp`、`engine/terrain/terrain_diagnostics.cpp`、`engine/app/main.cpp`、`workplace/legacy/app.js`、`tests/terrain_blueprint_tests.cpp`、`tests/test_main.cpp`、`docs/TERRAIN_BLUEPRINT_V4.md`。`web-ui-release`の新規ゲーム画面は `build/terrain-v4-new-world-ui.png`、DX12の5 zoom帯は `build/terrain-v4-new-world-capture-final/` に保存した。captureのgeometry correctnessは成功し、terrain hole 0、invalid page 0、NaN 0。固定performance gateはV3基準を超えてexit 4となったため、V4性能基準の確定は残る。world saveの全section round-tripでもV4 generator version、RiverValley fixture、seedからの開始平地再生成を確認した。最終検証は必須 `web-ui-release`全target、CTest **45/45成功**、Web UI TypeScript／JS／Vitest **69/69成功**、packaged Web UI検査（semantic icon 73件）成功。

制約: 意味設計済み範囲は中央16,384 mの1 macro regionで、隣接regionをkey付きportal contractから生成するV4B2は未実装。97×97のCity／Metropolitan overviewは40～80 mの実幅河川を過少sampleするため、無理にkm幅へ拡大せずV4Dのspline/ribbon水面LODへ残した。land-cover別材質・植生はV4E、道路・線路の地形に沿った費用／勾配統合とseed visual previewはV4Fの対象。現段階は新規都市を開始・保存・復元して中央河岸段丘を遊べる最初の縦sliceであり、広域景観の完成版ではない。

## 2026-09-09 Terrain V4B2境界addressing準備と描画sampling高速化

隣接macroを別seedで無条件生成すると川・谷・稜線が境界で切れるため、先に共有境界のidentityを固定した。`engine/terrain/terrain_blueprint.h/.cpp` に整数 `TerrainMacroCoord` と縦横別 `TerrainMacroBoundaryKey` を追加。中央 `(0,0)` は既存world原点を中心とする16,384 m正方形で、負座標もfloor規則で一意に所属する。東辺と東隣の西辺、南辺と南隣の北辺は同じline/segment keyとなり、境界seedは所有regionではなくworld seedとこのcanonical keyから導出する。region seedはworld seedとmacro座標から別途導出する。`terrain_blueprint_tests` で正負の所属境界、隣接辺identity、境界seed一致、region seed相違を検証した。

同時に、V4のspline／landform正本samplingをLODごとに大量再計算していた箇所へ、primary macro専用の不変32 m height latticeを追加した。局所高低差0.5 m以下の滑らかなcellだけを補間し、それ以上の川岸・段丘崖・ridge shoulderは正本へfallbackする。編集済みpage、canonical inspection API、水・land-cover semanticは従来のauthorityを維持する。release probeはpage seam 0、canonical inspection差0に加え、生成pageと正本の最大差0.55 m以下をhard gateとする。seed 1000は33×33 page **0.361 ms/枚**（前回1.11〜1.19 ms）、生成page最大差0.504 mでhard pass。製品DX12の5 zoom帯再計測 `build/terrain-v4-cache-benchmark-final/` はterrain cache最大が **132.63 msから39.39 ms**へ低下し、terrain hole 0、invalid page 0、NaN 0だった。

固定performance gate自体はまだ失敗。District transitionのframe最大110.06 msに対し同segmentのterrain cache最大は0.004 ms、rail mesh build最大は89.99 msだったため、残る大frameはTerrain V4 samplerとは分けて追跡する。今回の境界addressingは3×3 neighbor生成の前提までで、隣接regionの山・谷・川・ridge生成はまだ接続していない。意味設計済み範囲も中央16,384 mのままであり、3×3完成とは扱わない。

## 2026-09-09 Terrain V4B2 3×3 authored atlas完成

河岸段丘プリセットを中央1 macroから半径1の **3×3 macro atlas（49,152 m四方）**へ拡張した。正本は引き続きseedから決定論的に生成する `TerrainBlueprint` で、保存形式にはBlueprintを複製せずgenerator version、fixture、seed、編集済みpageだけを保持する。中央regionの既存river／ridge／terrace control pointとsaltはradius 0版と同一で、New World開始地点を再抽選しない。全体はmountain mass 12、連続ridge 2、main valley 1、tributary valley 12、main river 1、両岸2段のterraceで構成する。

macro境界ではmain river splineと縦横grid lineの交点を厳密に求める。隣接ownerは同一のcanonical boundary key、seed、feature ID、位置、水位、幅を持ち、edgeとinlet／outletだけが反転する。内部境界の全pair、負座標addressing、隣接terrain pageの高さ完全一致を単体テストで検査した。3×3外は最後のriver endpointを無限延長せずauthored semanticを終了し、境界高さから決定論的なrolling reliefへ連続blendする。将来のV4B3はouter contractから追加ringをstreamする。

City／Metropolitanの97×97 overviewにはmain riverの専用water ribbonを追加した。実幅を基準としつつ画面可読幅はCity 90 m、Metropolitan 160 mを下限とする。粗いterrain triangleの補間面より上へ解決して埋没を防ぎ、segmentを小さくoverlapして曲線継ぎ目を閉じる。詳細zoomの既存water pathとは重複実装せず、City以上だけで使用する。

検証: `build/terrain-v4-complete-atlas-final/` の16 seed全てhard pass。24,576 m half-extent／128² sampleで8%以下の乾地84.1〜87.3%、relief 285.8〜370.8 m。`terrain_blueprint_heightfield` seed 1000はpage seam 0、canonical inspection差0、生成page最大差0.5043 m、0.772 ms/pageでhard pass。最終DX12 capture `build/terrain-v4-complete-capture-release/` は5 zoom帯、14計測segment、terrain hole 0、invalid page 0、NaN 0、rail runtime検証成功、renderer correctness成功、resource plateau成功。固定performance gateだけはDistrict切替のrail mesh build最大約179 msにより失敗しており、Terrain V4完成判定とは分離する（同captureのterrain cache最大は約5.7 ms）。benchmarkはworld構築中の同期処理でClose帯を飛ばさないよう、最初の有効地表frameからcamera timelineを開始する。必須 `web-ui-release` 全target build成功、CTest **45/45成功**。

関連ファイル: `engine/terrain/terrain_blueprint.*`、`engine/terrain/terrain_heightfield.*`、`engine/graphics/metro_view.*`、`engine/app/main.cpp`、`tests/terrain_blueprint_tests.cpp`、`tests/test_main.cpp`、`docs/TERRAIN_BLUEPRINT_V4.md`。残る制約は、3×3外のauthored ring streaming、tributaryの遠景ribbon、河岸専用geometry／water animation、land-cover別material、道路・鉄道造成費とseed visual previewである。

## 2026-09-09 Terrain V4E 土地被覆材質・生態植生

`TerrainBlueprintSample` が既に持っていた水分量、地形区分、土地被覆を `TerrainHeightfield::sample_authored_surface` の正式なruntime semanticへ接続した。resident terrain pageとCity／Metropolitan overviewは同じ値を参照する。GPU vertex形式や別texture maskは増やさず、既存8-bit terrain visualのうち乾地では不要だったwater proximity 3 bitへ、湿地、開放地、草地、河畔林、森林、疎林、岩地を符号化した。値7をlegacy neutralとして予約したため、V1〜V3 terrainと既存fixtureの表示は従来の材質応答を維持する。

`shaders/terrain.hlsl` は土地被覆を既存の草、土、岩、岸、共通texture／noise／lightingへ混合する。最初のDX12撮影で整数分類が97×97 overview上に大きな多角形帯を作ることを確認したため、最終版では頂点間の分類値を連続補間し、河川沿いの湿潤帯、明るい段丘平地、暗い段丘崖・支谷林、山地・露岩へ滑らかに遷移させた。並行renderer、保存payload、procedural duplicateは追加していない。

`engine/graphics/terrain_vegetation.*` は34 m格子の一律22%抽選を廃止し、同じ土地被覆と水分から決定論的なcluster密度を決める。森林・河畔林は密集し、疎林は間隔を空け、段丘草地・氾濫原は都市用の空地を残し、湿地・水面・岩地は強く抑制する。河畔、山林、疎林で樹冠色も変える。道路離隔、急斜面除外、水面除外、presentation-only meshの既存所有権は維持し、biome rejectionとforest/open clusterをmetricsへ追加した。

関連ファイルは `engine/terrain/terrain_heightfield.*`、`engine/terrain/terrain_material.*`、`engine/graphics/terrain_render.cpp`、`engine/graphics/metro_view.cpp`、`engine/graphics/terrain_vegetation.*`、`shaders/terrain.hlsl`、`tests/test_main.cpp`、`tests/terrain_blueprint_tests.cpp`、`docs/TERRAIN_BLUEPRINT_V4.md`。roadless材質確認は `build/terrain-v4-land-cover-capture-final/`、通常製品経路の最終DX12検証は `build/terrain-v4-land-cover-product-final/`。後者は5 zoom帯、14 segment、terrain hole 0、invalid page 0、NaN 0、renderer correctness成功、resource plateau成功、terrain cache最大6.1341 ms。固定performance gateだけはCity transition最大185.738 ms、District rail mesh build最大153.00 msで失敗しており、V4Eの材質処理とは分けて残す。必須 `web-ui-release` 全targetとshader compile成功、CTest **45/45成功**。

残る制約: 3×3外のauthored ring streaming、tributaryの遠景water ribbon、河岸専用geometry／water animation、道路・鉄道の造成費・勾配統合、New Worldのseed visual previewは未実装。遠景植生は個別樹木ではなく土地被覆材質で表現し、個別tree clusterは既存の道路周辺2.4 km上限に従う。季節、積雪、樹種別mesh、林業simulationは本段階の対象外。

## 2026-09-09 Terrain V4D2 支流hydrology・連続water LOD

3×3 Blueprintが持つ12本の支谷へ、装飾線ではない正式な水路semanticを追加した。各支谷の上流38%は乾いた樹林性の谷として残し、38〜56%で水幅を滑らかに立ち上げ、下流で本流へ合流する。実水幅は谷幅の10%を6〜18 mへ制限し、水面は支谷縦断面より2.9 m低く、河床は水面より1.15 m低い。同じsampling結果から `water`、River landform、Water land-cover、moisture、岸までの符号付き距離、水面標高を返すため、`WaterGeographySnapshot`、詳細water mesh、建築可否、植生除外が一致する。saveへ河川shapeを複製せず、seedから再生成する `TerrainBlueprint` を引き続き正本とする。

`TerrainHeightfield::authored_waterways()` は本流と支流を一つのruntime viewとして公開する。City／Metropolitanの97×97 overviewでは、従来の独立quad列を共有頂点の連続triangle stripへ置き換え、clipped splineをそれぞれ最大120 m／220 m間隔で再sampleした。本流の画面可読幅は90 m／160 mを維持し、支流はCityだけ24 m下限、Metropolitanでは実幅を使う。遠景深度で水面が粗いterrain補間面へ埋没しないようoverviewだけ48 m／96 mのclearanceを持たせ、詳細waterの物理標高は変更しない。これにより本流の破線状欠けを解消し、支流を最遠景で過大な放射線にしない。

近景水面の別rendererは追加していない。支流は既存のriver water pass（`traffic == 23`）へ入り、`shaders/basic.hlsl` に既存の時間駆動ripples、流向normal、reflection、turbidity、昼夜lightingをそのまま使う。関連ファイルは `engine/terrain/terrain_blueprint.cpp`、`engine/terrain/terrain_heightfield.*`、`engine/graphics/metro_view.*`、`tests/terrain_blueprint_tests.cpp`、`tests/test_main.cpp`、`docs/TERRAIN_BLUEPRINT_V4.md`。

目視検証は道路なしの `build/terrain-v4-waterways-depth-acceptance/` と通常製品構成の `build/terrain-v4-waterways-product-final/`。後者は5 zoom screenshot、14計測segment、renderer correctness成功、resource plateau成功、terrain hole 0、invalid page 0、NaN 0、terrain cache最大6.342 ms。固定performance gateだけはDistrict zoom transitionのp99 173.80 ms／最大189.089 msで失敗しており、河川geometryとは別の既知性能課題として残す。必須 `web-ui-release` 全target・shader packaging成功、CTest **45/45成功**。

残る制約: 3×3外のauthored ring streaming、雨水による局所flowとterrain edit後の水路再接続、護岸・堤防・水門などの専用geometry、道路・鉄道の造成費／勾配統合、New Worldのseed visual previewは未実装。水流simulationや洪水simulationは今回のstanding-water統合には含めない。

## 2026-09-09 Terrain V4F 建設地形契約・New World seed preview

道路・線路の造成経路を再調査した結果、V4専用の重複実装は不要だった。道路previewは既に `engine/transport/road_preview.cpp` から `engine/terrain/road_construction.*` を呼び、active `TerrainHeightfield` の実標高で平均／最大勾配、切土、盛土、surface／earthwork／橋候補／トンネル候補／介入必須を判定し、上限超過を建設前に拒否する。線路も `RailNetwork::validate_track` が同じheightfieldと `WaterGeographySnapshot` を使い、始終点の実標高、最大勾配、地形clearance、水面横断、自動bridge modeをpreviewと確定建設で共有する。V4は通常のversioned heightfieldとしてこの経路へ入るため、別のprocedural造成やsave payloadは追加していない。

不足していた新規都市のseed比較として `engine/terrain/terrain_world_preview.*` を追加した。96×54セルに8種の土地被覆と8段の標高を1文字で符号化し、V4は保存正本と同じ `TerrainBlueprint`、旧presetは既存overview heightを参照する。細い物理河川はpreview上だけ最低1セル幅の地図記号にし、実terrain／water判定／建設／saveは変更しない。検証済み開始地点、建設しやすい土地率、急傾斜率、高低差を表示し、64-bit seedはJavaScriptの整数丸めを避けるdecimal文字列で渡す。fixture、generator version、seed、水位が同じ間はnative側cacheを再利用し、再生成またはpreset変更時だけ更新する。

Web UIは地形地図と全設定を左右2列に整理し、1920×1080の製品WebViewで作成ボタンまでスクロールなしに表示した。関連ファイルは `engine/terrain/terrain_world_preview.*`、`engine/app/main.cpp`、`workplace/final.html`、`workplace/legacy/app.js`、`workplace/styles/legacy.css`、`workplace/localization.js`、`tests/terrain_blueprint_tests.cpp`、`scripts/verify_web_ui.py`、`docs/TERRAIN_BLUEPRINT_V4.md`。目視証拠は `build/terrain-v4-new-world-preview-final.png`。同一seed再現、別seed差分、開始点・川の可視性、legacy preset、比率合計、不正寸法拒否を回帰検査へ追加した。

最終検証は必須 `web-ui-release` 全target build、CTest **45/45成功**、TypeScript／JavaScript構文検査とVitest **69/69成功**、packaged Web UI検査（semantic icon 73件）成功。残る地形課題は3×3外のauthored ring、雨水flow／terrain edit後の水路再接続、護岸・堤防・水門、LakesideBasin／CoastalDelta／SnowyMountainBasin等の追加presetである。既存道路の橋・トンネルは候補判定と構造profileを持つが、より詳細な土工simulationや施工演出は今後の別段階とする。

## 2026-09-09 Terrain V4 Mountain Basin playable preset

河岸段丘V4と同じ意味地形・水系・土地被覆・植生・造成・保存経路を使う第2の正式presetとして `MountainBasin` を追加した。Perlin振幅を一律に増やす方式ではない。中央の本流、12支流、氾濫原、両岸段丘、安全な開始敷地は維持し、谷の法線方向5.6〜6.45 kmに主山塊、外周にridgeを配置する。山頂は650〜1,050 m、ridgeは330〜550 mで、プレイヤーが都市を作る盆地床を侵食せず、City／Metropolitan遠景に山地の囲みを作る。既存heightfield／water／rendererを再利用し、二重procedural実装は追加していない。

New Worldは6地形を循環でき、`山間盆地（日本） / Mountain Basin V4` の正確な64-bit seed地図、開始地点、建設適地、急傾斜、高低差を作成前に表示する。CLIの `--terrain=mountain-basin` と16-seed benchmark presetも追加した。`TerrainConfig` 末尾の `blueprint_preset` をterrain section version 3へ保存し、旧version 1／2は `RiverTerrace` として復元する。V4以外とMountainBasinの不正な組合せは拒否する。

16 seed・49,152 m全幅の診断は全seed hard pass、建設可能乾地60.72〜64.87%、relief 903.53〜1,057.62 m。実DX12製品経路は5 zoom帯・14 segmentを撮影し、terrain hole 0、invalid page 0、NaN 0、renderer correctness成功、resource plateau成功。固定V3 performance gateのみterrain cache transition最大65.662 ms／frame最大66.545 msで失敗したため、正しさとは分離した既知性能課題として残す。証拠は `build/terrain-v4-mountain-basin-atlas/`、`build/terrain-v4-mountain-basin-new-world-final.png`、`build/terrain-v4-mountain-basin-product/`。

関連ファイル: `engine/terrain/terrain_blueprint.*`、`engine/terrain/terrain_heightfield.*`、`engine/terrain/terrain_world_preview.cpp`、`engine/persistence/world_save.cpp`、`engine/app/main.cpp`、`tools/benchmark/terrain_blueprint_report.cpp`、`workplace/legacy/app.js`、`tests/terrain_blueprint_tests.cpp`、`tests/test_main.cpp`、`scripts/verify_web_ui.py`、`docs/TERRAIN_BLUEPRINT_V4.md`。残る制約は3×3外のauthored ring、盆地中央湖、海岸／デルタ／島、積雪／季節、外縁blendの遠景品質、固定performance gate超過である。

## 2026-09-09 Terrain V4 Lakeside Basin playable preset

河岸段丘・山間盆地と同一の `TerrainBlueprint`／`TerrainHeightfield`／water／land-cover／construction／save経路を使う第3の正式presetとして `LakesideBasin` を追加した。New Worldでは7番目の選択肢 **湖沼盆地（日本） / Lakeside Basin V4** としてseed地図を確認して開始でき、CLIは `--terrain=lakeside-basin`、terrain benchmarkは `--preset lakeside-basin` を受け付ける。別の地形rendererや重複procedural modelは追加していない。

湖は本流に属するsemantic `TerrainLake` で、seedから中心、向き、長半径2.65〜3.20 km、短半径1.05〜1.35 km、最大水深9〜16 m、岸辺帯140〜230 m、水面標高を決定論的に生成する。本流縦断面は流入点から流出点まで湖面高に保ち、流出後に下流勾配を再開する。`TerrainWaterKind::Lake` と `TerrainLandform::Lake` がresident page、`WaterGeographySnapshot`、水面材質、植生除外、建設判定、previewへ一貫して渡る。City／Metropolitanは64／48三角形の向き付き湖面discを使い、その下の97×97粗格子による矩形水判定を抑制したため、遠景の湖岸は巨大な四角形にならない。terrain save section v3はpreset tagを保存し、湖geometry自体はseedから再生成するround-trip testを追加した。

16 seed・49,152 m全幅の診断 `build/terrain-v4-lakeside-basin-atlas-final/` は全seed hard pass。建設可能乾地59.06〜62.90%、水面1.81〜2.22%、relief 907.85〜1,059.93 mで、全開始地点が8%以下の経路で外へ到達できた。New World表示は `build/terrain-v4-lakeside-basin-new-world.png`、製品DX12の最終captureは `build/terrain-v4-lakeside-basin-product-final4/`、湖岸とmap LODの専用目視は `build/terrain-v4-lakeside-basin-showcase-final3/`。専用目視でCity／Metropolitan湖面discの巻き順が裏向きだったことを発見し、上向き面へ修正して回帰testを追加した。製品captureは5 zoom帯・14 segment、terrain hole 0、invalid page 0、NaN 0、renderer correctness成功、resource plateau成功、performance gate成功。最大frame 25.88 ms、District切替8.79 ms、terrain cache最大13.57 ms。遠景線路は同じauthoritative alignmentを64 m間隔でsampleし、sub-pixelになる枕木・柵・架線設備・駅付属物を省くFar LODへ整理したことで、従来のDistrict線路build 162 ms級を4.19 ms以下へ下げた。

関連ファイル: `engine/terrain/terrain_blueprint.*`、`engine/terrain/terrain_heightfield.*`、`engine/terrain/water_geography.cpp`、`engine/graphics/terrain_render.cpp`、`engine/graphics/metro_view.*`、`engine/graphics/rail_render.*`、`engine/persistence/world_save.cpp`、`engine/app/main.cpp`、`tools/benchmark/main.cpp`、`tools/benchmark/terrain_blueprint_report.cpp`、`workplace/legacy/app.js`、`tests/terrain_blueprint_tests.cpp`、`tests/test_main.cpp`、`scripts/verify_web_ui.py`、`docs/TERRAIN_BLUEPRINT_V4.md`。

残る制約: authored範囲は3×3 macroまでで、海岸・デルタ・島・積雪preset、雨水flowとterrain edit後の水路再接続は未実装。近距離では地形の意味は見えるが、建設に伴う切土・盛土の露出面、法面、擁壁、側溝・排水、造成境界の専用geometryはまだ不足し、「大地を切り開いて建てた」痕跡はCities／Minecraftほど強くない。これは小物propsではなく、既存road／rail construction evaluationの標高差を描画へ渡す次のV4D3造成表現として実装する。

## 2026-09-09 Terrain V4D3 道路の近景造成表現

「道路や建物を地面へ置いた」だけに見えていた近景へ、最初の造成痕跡を実装した。既存の正本は `RoadElevationProfile`、`InfrastructureAlignment`、`build_infrastructure_earthwork_plan` と `TerrainBrush::Slope` のままで、別のprocedural造成やsave payloadは追加していない。Near／Mediumの道路page meshが完成路盤と6 m造成遷移外の実地形を比較し、surface spanへ切土・盛土の露出面を生成する。高低差1.2 m以上かつ路肩が造成高へ接続済みなら目地付きコンクリート擁壁、Nearの切土側には日本の沿道で一般的な細い排水側溝を追加する。橋・トンネルは既存deck／pier／portal／liningを優先し重複させない。

土色は既存road texture arrayの汎用dirt sliceとseed noiseを混ぜ、擁壁は縦横目地、側溝は0.6 m間隔の継ぎ目をshaderで表現する。ジオメトリはNear最大320断面、Medium最大160断面、Farは完全に0で、道路page cacheの更新・破棄・LODに従う。描画前後のterrain state hash不変、頂点有限、index範囲、Near／Medium／Far差、paged metrics集約を `tests/test_main.cpp` で検査した。`scripts/run_visual_regression.ps1` には固定 `road-earthwork` sceneを加え、今後の標準撮影対象を7から8 sceneへ増やした。

製品DX12証跡 `build/road-earthwork-visual-final4/` は5 zoom帯の実画像を保存し、terrain hole 0、invalid page 0、NaN 0、renderer correctness成功、resource plateau成功。造成診断は切土1、盛土1、擁壁2、側溝1で、Close画像では舗装・歩道の外へ土色法面、擁壁線、側溝が連続し、Blockでは造成帯全体、Farでは追加geometryを省略できている。固定performance gateのみBlock／District transitionの単発約40.6 msで失敗したが、同区間p99は2.2 ms未満、terrain cache最大0.50 msで、造成meshの持続的負荷や資源増殖ではない。

最終検証は必須 `web-ui-release` 全targetとshader packaging成功、CTest **45/45成功**、TypeScript／JavaScript検査とVitest **69/69成功**、packaged Web UI検査（semantic icon 73件）成功。

関連ファイル: `engine/graphics/road_render.*`、`shaders/basic.hlsl`、`engine/app/main.cpp`、`tests/test_main.cpp`、`scripts/run_visual_regression.ps1`、`docs/TERRAIN_BLUEPRINT_V4.md`。残る制約は、宅地造成面の独立擁壁、法面の石・植生遷移、暗渠／集水桝、ガードレール端部、線路の切土・盛土表現である。建物は現状の斜面対応foundationを維持し、未実装部分を別procedural建物へ重複させない。

# Metroplex — Road to $9.99 Value

監査日: 2026-09-27。対象は HEAD `1dab54feda46e95441293a51589dad544e034b49` に既存の未コミット変更・未追跡アセットを加えた作業ツリー。**これは実装済み宣言ではなく、次の実装エージェントが実行するマスタープランである。**

1. **現在地:** 都市経済、建設、保存、統計、実運行する鉄道まで揃った、商品になり得る開発版。現時点では $9.99 での発売を推奨しない。機能の多さに対し、通常プレイの成功導線、数値の一貫性、景観の完成度、購入者環境での実証が不足している。完成率の数字は付けない。
2. **最大の弱点:** 「何を変えれば、どの地区に、どんな結果が出るか」を一続きに読みにくいこと。配線の不整合と画面の分散があり、都市の見た目も反復する建物と一様な空地に負けている。
3. **最大の強み:** **集約型の広域都市経済を操作し、実際に運行する鉄道で自分の街を眺められること。** 日本的な街並み、駅・列車・放送、用途別経済、月次履歴、広域表示を、同じ都市の体験としてつなげられる。
4. **発売前に絶対やること:** 現行テストの失敗とDemo・出荷・政策効果の不整合を修復する。通常New Gameで5分・30分・2時間・翌日再開を通す。デフォルト画面で景観と操作を成立させる。五規模の性能・保存復帰と実Steam起動を測り、実証できた範囲を販売する。
5. **やらなくてよいこと:** 個別市民/全自動車エージェント化、バス・空港・港・通信・地域外交の一斉追加、レンダラー全置換、全UIのReact化、全イベント実装、建物やニュースの数だけを増やすこと。既存のカメラ、統計、診断、チュートリアル、保存復旧を再利用する。

## この計画の使い方

- 以下の **T01→T58が実行順**。P0/P1の混在は依存関係と検証の順序を表す。独立した作業は並行可能。最後の発売ゲートを先に「完了」にしない。
- 内訳は **P0:22件 / P1:28件 / P2:6件 / P3:2件**。全て未着手の実行項目であり、今回の監査で完了した確認は末尾の証拠台帳に分けた。
- **P0:** $9.99で販売する前に必須。**P1:** 商品価値を大きく上げ、販売前に可能な限り実施。**P2:** Polish。発売延期の単独理由にしない。**P3:** Post-launch。1.0の条件に持ち込まない。
- Impact = Critical / High / Medium / Low。Effort = XS（局所変更）、S（小さな1系統）、M（複数箇所を接続）、L（横断調整/実プレイ検証）、XL（独立機能級）。納期見積もりではない。Riskは変更による回帰リスク。
- 根拠を **[実測]**（今回実行）、**[画面]**（今回目視/操作）、**[コード]**（実装/実ファイル）、**[判断]**（商品設計上の提案）、**[未検証]** に区別する。コードから分かった欠陥を実機再現済みと書かない。
- 各項目は、変更前の再現→最小変更→Acceptance Criteria→証拠保存で閉じる。数値目標は本計画の**提案する発売基準**であり、既達成値ではない。根拠付きで仕様を縮小して閉じる選択も可能。
- 必須構成は **`web-ui-release`**。正式入口は `build.bat build` / `build.bat test`。Pythonは **`python3`**。変更中のファイルをreset/cleanしない。保存実験は隔離profileとコピーした都市だけで行う。
- 文書作成、unit test合格、人口fixtureの表示だけでは商品テストを完了にしない。目視・聴感・初見ユーザー・最低PC・Steam配信を必要とする項目は、その証拠が揃うまで未完了。
- Dependenciesは着手/完了に必要な契約。本文で参照するP1は改善手段であり、P0の合格条件を既存実装や小さな修正で満たせるなら省略できる。P0からP1全体を暗黙に必須化しない。省略時は代替手段と同じ合格証拠を記録する。
- 下記の短縮名`main.cpp`は`engine/app/main.cpp`。同名がある場合は末尾の実装索引を起点にsymbol検索する。行番号は監査時点の位置で、変更後はsymbolを優先する。

## 実行計画

### T01 — 現行の3テスト失敗を、仕様と互換性を保って解消する

- **Priority:** P0 / **Impact:** Critical / **Effort:** S / **Risk:** Medium / **Area:** Tests, Assets, Persistence / **Dependencies:** なし
- **問題・見え方:** [実測] 全117件中3件失敗。総合テストの看板寸法6件/建物v3読み取り1件に加え、asset previewとWebUI F2回帰が失敗。出荷の回帰基準を信用できない。ただし、現物の破損や既存都市の破損が証明されたわけではない。
- **変更・対象:** `tests/test_main.cpp:581`の全看板1024×256前提を、`scripts/generate_facility_campaigns.ps1`と実assetの明示寸法契約に合わせる。`:10919`のv5出力を削ってv3とするfixtureは、本物のv3バイト列に置換する。`engine/persistence/building_save.cpp`の余剰データ拒否は維持する。asset previewの旧PSO名を要求する文字列検査は現行の専用opaque PSOと描画順の契約へ更新。`tools/web_ui_probe/main.cpp`は製品同様DX12初期化後にWebViewを開始し、ready待ちのmessage pumpを確保する。
- **Acceptance Criteria:** campaign ID104–109の意図した寸法を検査できる。真のv3保存が読め、壊れた/余剰データは拒否。全CTestが現行ビルドで通り、失敗を消すだけのassert削除はない。
- **検証:** `build.bat test`、UIの`npm run check`。旧保存corpusと新規roundtripを残す。6枚はsource/staged hashが一致し、寸法が生成scriptと一致することを今回確認済み。追加2件の詳細は証拠台帳を参照し、WebUI ready timeoutは再現条件を切り分け、単に待機時間を延ばして終えない。

### T02 — Full/Demo/Steamの配布識別を実バイナリと一致させる

- **Priority:** P0 / **Impact:** Critical / **Effort:** S / **Risk:** Low / **Area:** Packaging / **Dependencies:** T01
- **問題・見え方:** [コード] `package_release.ps1 -Demo`はラベルを変えるだけで`METROPLEX_DEMO_BUILD`を検査しない。購入者に体験版を渡す、体験版に通常版を入れる事故が可能。
- **変更・対象:** `scripts/package_release.ps1:28`、`validate_package.ps1`、`release_candidate.ps1`、`write_build_identity.cmake`、`CMakeLists.txt`。edition/Steam flagをbuild identityに埋め、要求edition・cache・実EXEの三者を照合する。
- **Acceptance Criteria:** Full→Demo、Demo→Full、Steam-required→SDK OFFの不一致は梱包前に失敗。正しい組合せだけmanifestに記録。別build-dirでもRelease+WebUIを必須とする。
- **検証:** Full/Demo各1本と逆指定ケースを作成。配布EXEのidentityと終了画面を確認する。

### T03 — clean checkoutから購入者に渡せるアセット一式を固定する

- **Priority:** P0 / **Impact:** Critical / **Effort:** S / **Risk:** Medium / **Area:** Assets, Startup / **Dependencies:** T02
- **問題・見え方:** [コード] `main.cpp:2325`は`japan_national.mjp`と`japan_full.mjp`を起動必須とするが、`validate_package.ps1:59`はnationalだけ。fullは監査開始時untracked。開発PCだけ起動できる危険がある。
- **変更・対象:** 起動依存のmanifestをCMake staging/validatorと共有する。`assets_source/geodata/`、`.gitattributes`、`CMakeLists.txt`、package scriptsを調べ、必要な新assetをGit/LFSまたは再現可能な生成手順に収録する。
- **Acceptance Criteria:** clean checkout+LFS→build→package→リポジトリ外の作業directory/空profileからWebUI付きタイトルに到達。必須asset欠落はvalidatorがファイル名付きで拒否する。
- **検証:** 隔離した出荷候補で実施。現在のdirty treeを勝手に確定・破棄しない。`japan_full.mjp`だけ欠けた検証用packageを用意し、起動前に検出する。

### T04 — Demoの「実時間1時間」を速度に依存しない時計にする

- **Priority:** P0 / **Impact:** Critical / **Effort:** M / **Risk:** Medium / **Area:** Demo, Clock, Save / **Dependencies:** T02
- **問題・見え方:** [コード] `workplace/legacy/app.js:322`は実時間1時間と説明。`main.cpp:11698`と`game_session.cpp:448`は72,000 simulation ticksで終了するため、実効x10を維持すれば約6分、実効x100を維持すれば約36秒に縮む。
- **変更・対象:** `engine/game/game_session.*`、session save、`main.cpp`、残時間UI。都市tickとは別の有効プレイ実時間を保存する。pause/menu/loadingの算入方針を明文化し表示と揃える。
- **Acceptance Criteria:** 同じ有効実時間ならx1/x10/x100の残時間が一致。保存/再開で時間が巻き戻らず、加速しただけで最初の5分を失わない。
- **検証:** 差し替え時計で境界を試験し、Demo実機で速度3種・pause・load・終了画面を確認する。

### T05 — Demo終了を保存可能な製品版への導線にする

- **Priority:** P0 / **Impact:** Critical / **Effort:** M / **Risk:** Medium / **Area:** Demo, Steam, Migration / **Dependencies:** T03,T04
- **問題・見え方:** [コード] `main.cpp:12342`の`DemoContinueToFull`は同一バイナリ内でStandard/無期限へ書き換えて保存・再開する。「製品版で続ける」と実際の移行が一致しない。
- **変更・対象:** `workplace/final.html:1167`、native command、city save、Steam起動連携。Demoは続行用saveと成果を提示し、製品ページ/購入済みFull起動へ接続する。Standard化はFull側の読込で行う。
- **Acceptance Criteria:** Demo終了後にDemo自身が無制限化しない。Fullで人口・施設・財政・路線・進行を引き継げる。ストアが開かない場合も都市を保持し再試行できる。
- **検証:** Full/Demoの配布物で未購入/購入済み/オフライン/移行中断を確認。独自DRMの新設は不要。

### T06 — 通常プレイの物理キーからdebug都市変更を隔離する

- **Priority:** P0 / **Impact:** Critical / **Effort:** S / **Risk:** Medium / **Area:** Input, Economy, Achievements / **Dependencies:** T01
- **問題・見え方:** [コード] `main.cpp:20478–20527`にIの無償発電、Shift+Iの発火、Kのdebug下水処理が通常update内に残る。誤操作で経済や都市が変わり得る。実キー到達は最初に再現確認する。
- **変更・対象:** 診断起動フラグかつ実績非適格の専用入力登録へ移す。二重`consume_key`を整理し、通常キー一覧と照合。P/Vは先行consumeがあるため同じ欠陥と断定しない。
- **Acceptance Criteria:** StandardのI/K/Shift+Iで無償施設・火災・無断支出が発生しない。診断captureは明示フラグで利用できる。
- **検証:** world/text field/menu/pauseそれぞれのキー入力前後で施設数・財政・火災状態を比較する。

### T07 — 供給・進行・警告が同じ住民の実サービスを評価する

- **Priority:** P0 / **Impact:** High / **Effort:** M / **Risk:** Medium / **Area:** Utilities, Civic, Progression / **Dependencies:** T01
- **問題・見え方:** [コード] `main.cpp:23083`の進行utilityは上下水の全chunk平均で電力なし。公共は`:23120`の到達範囲中心で能力不足を拾わない。[画面] 人口0・未建設公共でもHUDが100%を表示する。
- **変更・対象:** power/water/sewageと公共の需要・供給・人口重みを共通snapshotへまとめる。`engine/civic/civic_services.h`のcoverageとdeliveryは分離を維持。HUD/目標/イベント/Advisorへ同じ定義を配る。「需要なし」「未解禁」「供給済み」を区別する。
- **Acceptance Criteria:** 全停電で健全扱いにならず、能力不足医院でサービス達成しない。無人chunk追加で居住地区の評価が変わらない。0/0を100%成功として示さない。
- **検証:** 電力のみ遮断、孤立地区、医療予算減、空白chunk追加、人口0の5ケースを製品snapshot経路で検証する。

### T08 — 用途別の税・地価を該当する区画へ渡す

- **Priority:** P0 / **Impact:** High / **Effort:** M / **Risk:** Medium / **Area:** Economy, Finance, Zoning / **Dependencies:** T01
- **問題・見え方:** [コード] `main.cpp:23022–23031`は住宅の税負担/地価指標を一般inputへ渡し、`parcel_building.cpp:520,694`はOffice以外に共用する。商業・工業税の直接開発効果が住宅税と混線する。経済経由の間接効果まで無いとは言わない。
- **変更・対象:** `ParcelDevelopmentInput`を用途別にし、pressure・permit・存続・inspectionの説明を同じ用途で評価。Mixedの比率ルールを固定する。`engine/building/parcel_building.*`、`engine/ui/inspection.cpp`、mainの入力組立。
- **Acceptance Criteria:** 他条件固定で商業税変更は商業の直接評価だけを変える。工業/Office/Mixedも定義通り。用途別地価overlayと拒否理由が一致する。
- **検証:** 制御した5用途の差分試験と、通常都市の変更前後3都市月を比較。save/load互換も確認する。

### T09 — イベントが表示する維持費効果を実際の月次会計と一致させる

- **Priority:** P1 / **Impact:** High / **Effort:** S / **Risk:** Medium / **Area:** Events, Finance / **Dependencies:** T07
- **問題・見え方:** [コード] `game_session.cpp:340–350`の維持費+5～15%はUIに出るが、mainのmodifier消費は建設費と経済に限られ、維持費に反映されない。数値を読んで対処しても結果が伴わない。
- **変更・対象:** `experience_snapshot.h`、finance入力、`effective_modifiers`を接続し、対象費目・月途中・終了時を定義する。不要な効果ならmodifierと表示を双方削除する方を選ぶ。
- **Acceptance Criteria:** 同じ都市/月の有無差が表示率と一致し、終了で戻り、load後に二重適用しない。
- **検証:** 3イベント×開始/継続/終了/途中loadのledger差分。difficulty倍率への累積乗算を防ぐ。

### T10 — 鉄道の時間当たり収支と都市月の財政を照合可能にする

- **Priority:** P1 / **Impact:** High / **Effort:** S / **Risk:** Medium / **Area:** Rail, Finance / **Dependencies:** T09
- **問題・見え方:** [コード] `main.cpp:23075`のfare/operating per hourが`municipal_finance.cpp:466,484`では月次額へ入る。意図した代表時換算か実時間換算か読めず、路線黒字と都市会計を比較しにくい。
- **変更・対象:** 一つの変換・単位ヘルパーをrail、財政、graphで共有し、増発月の按分を決める。現実の720時間を機械的に掛けない。
- **Acceptance Criteria:** 路線画面から月次の鉄道収支を再現でき、月途中の変更・休止の扱いが説明される。
- **検証:** 税0、1系統の定常月/途中増発/休止/loadでcashflowと予測を照合する。

### T11 — 最初の都市で道路・住宅・入居まで案内を途切れさせない

- **Priority:** P0 / **Impact:** Critical / **Effort:** M / **Risk:** Medium / **Area:** Menu, New Game, Onboarding / **Dependencies:** T06,T07
- **問題・見え方:** [画面] 通常New Gameはガイド選択がなく、空地で「まず道路を建設」の短文から始まる。独立Tutorial入口は存在するが、困った都市から学び直すと別都市になる。[判断] 初回で独自の面白さに到達する助けが必要。
- **変更・対象:** `workplace/final.html`、`legacy/app.js`、`engine/ui/tutorial.cpp`、`game_session.cpp`。New Gameで既存ガイド付き/なしを選び、道路→住宅→供給→工事→入居の次の1手だけ提示。進行中の都市には非破壊のヘルプ再表示を用意する。
- **Acceptance Criteria:** 初見でガイド付き開始が見つかる。先行建設しても詰まらず、人口増の条件を説明できる。2回目は簡単にガイドを省略。新都市を作る操作は明示する。
- **検証:** T47の5分テスト。外部供給600を既存機能として教え、最初に不要な大型発電所を買わせない。

### T12 — チュートリアルを「画面を見た」から「実際に成功した」へ寄せる

- **Priority:** P0 / **Impact:** High / **Effort:** M / **Risk:** Low / **Area:** Tutorial, Utilities, Rail / **Dependencies:** T07,T11
- **問題・見え方:** [コード] `game_session.cpp:473`は外部供給存在+view閲覧でインフラ確認を進め、`:564–574`の鉄道終盤は線路/駅/車庫/系統の数が中心。インフラ確認ステップ単体が接続不良でも完了し得る。Residentsには実入居条件があり、孤立だけで全Tutorialを完了できるという意味ではない。
- **変更・対象:** 既存カードを増やさず、最初の住宅の実供給、active service、実発着を成功条件へ使う。住宅中心の現コースでは乗客数を必須完了条件にしない。完了後の次目標で別駅勢圏に雇用/商業を作り、利用者を獲得する因果を教える。最初の運行成功からその列車の前面展望へ接続する。
- **Acceptance Criteria:** 孤立区画/休止系統だけで成功扱いにしない。正常な順不同建設・取り壊し・loadから復帰できる。操作閲覧だけを目的に4財政タブを巡回させない。
- **検証:** 既存tutorial/progression testsと実UIで、孤立・先行建設・skip・load・初発車を確認する。

### T13 — 建設の最小操作と失敗からの修正を明瞭にする

- **Priority:** P0 / **Impact:** High / **Effort:** M / **Risk:** Medium / **Area:** Road, Rail, Zoning, Placement / **Dependencies:** T11
- **問題・見え方:** [画面] 道路には費用・不可理由・確定後の残高変化がある。一方、初期トレイは高さ/端点/snap/制約無視まで密集し、始点クリック直後に短区間エラーが出る。遠い初期カメラでは建設道路が細い線になる。
- **変更・対象:** `RoadsTray.tsx`、`TransportTray.tsx`、`ZonesTray.tsx`、`PlacementHint.tsx`、`road_construction_preview.cpp`、`placement_solver.cpp`。基本設定を1列にし高度設定を折り畳む。始点待ち/終点待ち/無効を区別し、有効確定の位置と結果を短く強調する。
- **Acceptance Criteria:** 道路・線路・zone・utility・civicそれぞれ、選択→preview→費用→確定/理由→修正が分かる。cancel/no-opに成功演出なし。連続建設でも設定を毎回やり直さない。
- **検証:** 資金不足、地形勾配、交差、駅長、孤立接続の5失敗を手順書なしで直せるか観察。feedback開始≤100ms、可視確定≤250msを計測目標にする。

### T14 — HUDの密度・文字・クリック対象を一貫して拡大する

- **Priority:** P1 / **Impact:** High / **Effort:** M / **Risk:** Low / **Area:** HUD, Accessibility / **Dependencies:** T13
- **問題・見え方:** [コード] `legacy.css:4197–4202`でAccessibleも40pxに上書き。label/tickerは7～8pxの規則。[画面] 小窓では上statusと建設トレイで地面の操作領域が狭い。
- **変更・対象:** `workplace/styles/legacy.css`、UI tokens、HUD。密度を単一tokensから計算し文字・target・tooltipへ適用。狭い画面では低頻度操作をまとめ、人口・資金・停止・不足を優先する。
- **Acceptance Criteria:** Accessibleの文字とtargetが標準より実測で大きい。対応最小解像度/150%DPIで主要操作が重ならない。横スクロールの続きを視認でき、色だけで状態を伝えない。
- **検証:** 1280×720/1920×1080、100/150%DPI、日本語/英語でcomputed style・画面・入力位置を確認する。

### T15 — 路線を選び直さず、開業・増発・運賃・乗車まで進める

- **Priority:** P1 / **Impact:** High / **Effort:** M / **Risk:** Medium / **Area:** Rail Services, UX / **Dependencies:** T10,T12,T13
- **問題・見え方:** [コード] `TransportTray.tsx:278`は指標/Start/Suspend、運賃・編成・停車駅は`legacy/app.js:1212–1550`の別画面。ひとつの判断が分断される。
- **変更・対象:** 選択路線IDとnative stateを共有する一つの運行詳細へ統合。建設側から対象の運賃/編成/停車駅/前面展望へ直行し、重複overviewを除く。
- **Acceptance Criteria:** 同じ路線の増発→頻度/待ち時間/費用→列車を見るまで再選択不要。開業不可は線路・車庫・駅長・車両などの具体箇所へ移動できる。
- **検証:** 接続なし/車庫なし/ホーム短い/車両不足/運休/共有駅の6ケース。切断や撤去後も両入口で状態が一致する。

### T16 — 統計と財政を操作の前後を読む道具にする

- **Priority:** P1 / **Impact:** High / **Effort:** M / **Risk:** Medium / **Area:** Statistics, Finance, Feedback / **Dependencies:** T07,T08,T10
- **問題・見え方:** [コード] 31統計カテゴリと財政6タブ、月次履歴はあるが、今の課題や自分が変えた時点を探す負担が大きい。
- **変更・対象:** `final.html:390–785`、`data_visualization.h`、`HistoryStore`、policy/news履歴。成長/住宅雇用/供給/交通/財政を入口にし、詳細系列は残す。税・増発・主要建設の時点を既存履歴に保存し、2ヶ月前後比較へ接続する。
- **Acceptance Criteria:** 税なら決定値/実効値/需要/税収、増発なら待ち時間/未充足/収支を同一時軸で見られる。期間・単位・現在値と履歴を区別し、相関を唯一の原因と断定しない。
- **検証:** 月途中/同月複数操作/loadで注釈保持。初見が自分の介入を3回説明できることをT47で確認する。

### T17 — Advisor・通知・Feedを課題単位にまとめる

- **Priority:** P1 / **Impact:** High / **Effort:** M / **Risk:** Medium / **Area:** Advisor, Notifications, City Feed / **Dependencies:** T07,T16
- **問題・見え方:** 原因/推奨行動/facts/cooldownは既にある。[画面] 日本語都市で英語警告が混じる。[判断] 同じ供給問題が複数入口に出ると、記事数だけが増える。
- **変更・対象:** `advisor_news.*`、`notification_center.*`、`city_news_desk.cpp`、`workplace/runtime.js`。共通issue keyで危機の入口を1つにし、対象地区・tab・metric・操作まで直接遷移。まだ需要がない/解禁されない公共を緊急不足にしない。
- **Acceptance Criteria:** 1問題のcritical音/toastは1回、解決で閉じる。課題から原因値・場所・対処へ1クリック。事実記事と風刺は見分けられ、言語が混じらない。
- **検証:** 不足→解決→再不足、速度10倍、未解禁、locale変更、15分継続で重複と誤警報を記録する。

### T18 — 非表示UIのfocusと設定・保存操作の結果を明示する

- **Priority:** P0 / **Impact:** High / **Effort:** M / **Risk:** Low / **Area:** Input, Settings, Pause, Save UI / **Dependencies:** T13
- **問題・見え方:** [画面] タイトル時のUIAに背後のHUD・load・CSV等が露出。[コード] modalはclass/opacity中心でfocus trap/inertが見当たらない。不可視focusによる操作は未再現。設定は即時反映と永続保存が別で分かりにくい。
- **変更・対象:** `legacy/app.js`のmodal/load lifecycle、`runtime.js` input ownership、CSS。前面focus保持/return、背景inert、閉じた要素のTab除外、Esc階層を共通化。設定の未保存・適用・保存失敗とmanual save完了を表示する。
- **Acceptance Criteria:** Tab/Shift-Tabが前面内を循環し、文字入力が都市へ漏れない。Escは1段戻る。設定と都市の保存完了/失敗が判別でき、再起動後一致する。
- **検証:** 全modalをmouseなしで開閉。rename/検索中WASD、load前確認、設定変更→戻る→再起動、保存失敗。既存inputOwnership試験を再利用する。

### T19 — Sandboxを購入者がGUIから開始できるようにする

- **Priority:** P1 / **Impact:** High / **Effort:** M / **Risk:** Medium / **Area:** New Game, Sandbox / **Dependencies:** T05,T06,T11
- **問題・見え方:** [コード/画面] 既存Sandboxは全解禁・失敗無効だが、通常New Gameから選べないとUI自身が説明。自由建設を望む人がCLI fixtureへ依存する。
- **変更・対象:** `game_session.cpp:97`の既存規則をNew Game mode選択へ接続。資金制約の有無、実績非適格、save種別を明示。通常Standardへ勝手に変換しない。
- **Acceptance Criteria:** 空のSandboxをGUIだけで開始、建設、save/loadできる。Demo範囲と実績資格を崩さない。提供しない判断なら選べない説明と販売訴求を双方削る。
- **検証:** Standard/Sandbox×難易度、save/reload、実績非適格、mode表示を確認する。

### T20 — デフォルトNew Gameの地形・水面・初期カメラを商品画面にする

- **Priority:** P0 / **Impact:** High / **Effort:** M / **Risk:** Medium / **Area:** Terrain, Water, Camera, First Impression / **Dependencies:** T03,T11
- **問題・見え方:** [画面] 既定Japan縮尺地形の開始画面は一様な緑地と、右端に強い青の角張った水面。都市を作りたい場所の手掛かりが乏しい。美術用RiverTerrace撮影だけではこの入口を保証できない。
- **変更・対象:** `japan_playable_dem.*`、`terrain_world_preview.*`、`terrain_render.cpp`、`metro_view.cpp:907`、`shaders/terrain.hlsl`、mainの新都市camera。Japan通常生成のwater/material経路を追い、LOD/初期読込を区別して原因を直す。街を始める平地・岸・接続が同時に読めるcameraへ合わせる。
- **Acceptance Criteria:** 通常New Gameの既定地点で孤立した純青面/表示欠落/読込待ちの永久残留なし。水際・建設可能な地面・最初の道路を判別できる。seed/地形変更でも開始地点が適切。
- **検証:** Japan縮尺/実寸、RiverTerrace、MountainBasin、LakesideBasinを通常GUIから開始し、0/5/30秒、移動/zoom後をUIあり/なしで保存。fixture専用修正にしない。

### T21 — 空地を用途の分かる敷地へ変え、駅前の密度を作る

- **Priority:** P1 / **Impact:** High / **Effort:** L / **Risk:** Medium / **Area:** Urban Ground, District Identity / **Dependencies:** T20
- **問題・見え方:** [画面] 200Kのstreet/heroとも建物の間に均一な緑の面が広く、駅・中高層・住宅の区別より模型の台座に見える。駐車場や小物は存在するが、面として街をつなげていない。
- **変更・対象:** `parcel_ground_plan.h`、`parcel_life_dressing.cpp:871`、`growable_building_mesh.cpp`、`population_city_fixture.cpp`。既存の敷地境界/舗装/砂利/前庭/工場yardを用途と道路前面へ結び付ける。建物入口→歩道、駅→駅前広場→商業を連続させる。緑地を全部コンクリートにするのではなく、庭・公園・未開発地を識別する。
- **Acceptance Criteria:** 同じ3地区を俯瞰して住宅/工業/駅前を色overlayなしで判別。高密度中心の敷地がほぼ一様な芝生に見えない。敷地の重なり・道路/線路侵入なし。通常育成都市にも適用される。
- **検証:** 200K基準3枚とStandard育成saveを同cameraで比較。道路/parcel衝突試験、遠近LOD、夜、最小GPU負荷を確認する。

### T22 — 建物の反復をカタログ追加より選び方・配置・輪郭で減らす

- **Priority:** P1 / **Impact:** High / **Effort:** M / **Risk:** Medium / **Area:** Buildings, Variety / **Dependencies:** T21
- **問題・見え方:** [コード] growableは58 seed、色・形の派生もある。[画面] 200Kでは同じ段状/細長い建物と屋上形がまとまって繰り返される。58件あることは58種類に見える保証ではない。
- **変更・対象:** `engine/assets/growable_buildings.cpp:39`、`urban_architectural_expression.h`、`metropolitan_buildings.h`、parcelの選択hash。用途/密度の適格条件を保ち、近隣の同形連続を抑える決定論選択、角地/間口/高さの変化を既存assetで作る。
- **Acceptance Criteria:** 代表街区の隣接3棟が同輪郭・同色で連続する割合を変更前より低減。seed/saveで見た目が安定し、商業・住宅・Officeのシルエットが識別できる。数値上の床面積を見た目のために増やさない。
- **検証:** low/medium/high×主要用途のcontact sheetと街区全景。素材追加は不足する組合せが確認された場合に限定する。

### T23 — 近景の材質と看板を同じ美術基準へ揃える

- **Priority:** P1 / **Impact:** High / **Effort:** M / **Risk:** Low / **Area:** Textures, Facades, Props / **Dependencies:** T01,T22
- **問題・見え方:** [画面] 窓・壁・道路にはtextureがあるが、無窓側壁、均一な屋根、草の面と細かい小物の精細さが不揃い。小物を増やすだけでは完成感が上がらない。
- **変更・対象:** `assets_source/textures/buildings/textures.manifest`、`materials/buildings.manifest`、`shaders/building.hlsl`、`product_building_details.h`、`japanese_signs.h`、greengrocer/retro_cafe等。壁/窓/屋根/看板のtexel密度・粗さ・色域を見本街区で合わせ、裏壁・入口・屋上設備を建物用途に沿わせる。
- **Acceptance Criteria:** 近景でtextureの引伸ばしや貼り付けた写真の違和感が主役にならない。看板は適切な場所/向き/縮小時の可読性を持ち、室外機・柵・駐車場が浮かない。全assetを再生成しない。
- **検証:** street/rooftopの同条件比較と、通常shader/Cinematic、昼夜、minification。manifestと実サイズ/利用素材の検査を通す。

### T24 — 道路・交差点・歩道の接続を見た目でも連続させる

- **Priority:** P1 / **Impact:** High / **Effort:** M / **Risk:** Medium / **Area:** Roads, Junctions, Sidewalks / **Dependencies:** T13,T21
- **問題・見え方:** [画面] 直線道路と側溝・電柱は成立しているが、広い緑面・急な終端・均一格子で模型感が強い。曲線/斜交/傾斜/upgradeでの連続性は今回全パターン未検証。
- **変更・対象:** `road_render.*`、`junction_render.cpp`、`corridor_render.cpp`、`road_editing.*`、`shaders/basic.hlsl`。T字/四差路/斜交/曲線/坂/橋接続の小さな固定街区を作り、車道・縁石・歩道・横断歩道・側溝・電柱の責務境界を修復する。
- **Acceptance Criteria:** 歩道が接合部で途切れず、二重面/段差/点滅/電線の道路貫通なし。道路幅変更で旧装飾が残らない。装飾は車線数・道路種別を読みやすくする。
- **検証:** 固定6パターンをstreetと俯瞰、昼夜、undo/loadで撮る。既存road visibility/geometry試験を再利用する。

### T25 — 駅と線路を街の目的地として仕上げる

- **Priority:** P1 / **Impact:** High / **Effort:** M / **Risk:** Medium / **Area:** Rail, Stations, Trains / **Dependencies:** T15,T21
- **問題・見え方:** [コード] 架線、柵、駅材質、乗客、行先表示、車輪接地、駅内設備まである。[画面] 200K俯瞰では駅が広い空地の中の小物に見え、都市の中心として弱い。存在しない鉄道assetを新設する計画にはしない。
- **変更・対象:** `rail_render.*`、`rail_network.*`、`station_builder.*`、`train_builder.*`、`rail_vertical_slice.*`。駅入口/広場/歩道/商業の位置関係を整え、列車・ホーム・架線・踏切・高架の接地と幅を固定cameraで検査する。
- **Acceptance Criteria:** UIなしでも駅入口と乗降位置が分かり、列車の進行方向・停車・発車が読める。線路と車輪の浮き/潜り、架線柱の建物侵入なし。前面展望で街の変化を遮らない。
- **検証:** 近景/ホーム/前面展望/高架/夜の5視点。低速・高速・駅停車の動画、車両runtime/駅geometry回帰を確認する。

### T26 — 車と歩行者を集約交通の意味に合わせて生かす

- **Priority:** P1 / **Impact:** High / **Effort:** M / **Risk:** Medium / **Area:** City Life, Animation, Traffic / **Dependencies:** T21,T24,T25
- **問題・見え方:** [画面] 車と歩行者は存在し、無人都市ではない。[コード] 道路アクターは可視化で、個体輸送の権威ではない。store captureには通常と異なる最低actor数を与える分岐もある。
- **変更・対象:** `road_activity.*`、`async_road_activity.*`、`parcel_life_dressing.*`、`rail_station_passenger_visual_count`、`main.cpp:23728`。需要/時間帯/土地用途に沿った既存サンプルを出し、歩行位相・横断・角での折返し・衝突・出現消失を動画で直す。人数だけ増やさない。
- **Acceptance Criteria:** 需要0の工業地に大群を出さず、繁忙駅には需要に対応した活動。通常プレイと宣材で活動量が恣意的に違わない。車サンプルをクリックして個別市民経路があるように誤解させない。
- **検証:** 3地区各60秒、停止/再開/加速、camera往復。見た目の渋滞と情報viewの混雑が矛盾する場面を記録して修正する。

### T27 — 地形・河川・植生・遠景をひとつの地理として見せる

- **Priority:** P1 / **Impact:** High / **Effort:** L / **Risk:** Medium / **Area:** Terrain, Water, Vegetation, Horizon / **Dependencies:** T20,T21
- **問題・見え方:** [コード] blueprint、水際clipping、岩/草/植生、overviewは既にある。[判断] 地面がnoise、樹木が同じ点、遠景が空白に見えれば広域の売りが消える。全地形の現在の美術合格は未検証。
- **変更・対象:** `terrain_blueprint.*`、`terrain_material.*`、`water_geography.*`、`terrain_vegetation.cpp`、`forest_lod.h`、`metro_view.*`。川沿い/平地/斜面/森の大きな色と形を整理し、植生の密度・樹高・まとまりを地形条件で変える。遠景を隠す霞の増量で解決しない。
- **Acceptance Criteria:** 近景の岸・川が遠景と同じ形、陸水の穴/重なりなし。森・岩・平地を読め、道路/住宅を樹木が覆わない。CLOSE→地域→戻りで地理が別物にならない。
- **検証:** 既存`capture_terrain_quality.ps1`のshore/forest-cliff/mountain/new-worldにJapanを加えた通常表示の比較とT37の動画。debug材質画像は原因調査だけに用いる。

### T28 — Shadow/SSAO/TAA/Bloomを「安定して読める絵」の基準で調整する

- **Priority:** P1 / **Impact:** High / **Effort:** M / **Risk:** Medium / **Area:** Rendering, Lighting / **Dependencies:** T23,T24,T27
- **問題・見え方:** [コード] 現行は2048²×3 shadow cascades、半解像度SSAO、quality2 TAA、multiscale bloomとtone mappingあり。古いdocの「カスケード無し」は誤り。[画面] 電線や窓の細線・硬い陰影は目立つが、動的ちらつきは静止画で断定できない。
- **変更・対象:** `dx12_renderer.*`、`sun_shadow.hlsli`、`post_process.hlsl`、`building.hlsl`、`display_transfer.h`。固定パン動画で線のちらつき/ghost/輪郭halo/黒潰れを分類し、支配的な現象だけfilter・bias・history reset・exposureを直す。
- **Acceptance Criteria:** 道路標示・架線・窓の輪郭を動かして読め、camera切替/loadで前画面の残像なし。SSAOが薄い電線を太い汚れにしない。Bloomで材質の区別を失わない。
- **検証:** Low/Medium/High/Cinematic、昼/夕/夜、静止/パン/zoom、UIあり/なしの同scene比較。色空間testとGPU時間を同時確認する。

### T29 — 夜と雨で街の構造を保ち、生活の違いを見せる

- **Priority:** P1 / **Impact:** High / **Effort:** M / **Risk:** Medium / **Area:** Night, Windows, Weather, Atmosphere / **Dependencies:** T25,T28
- **問題・見え方:** [コード] 用途別窓スケジュール、街灯、clear/rainの濡れ/霞はある。[画面] 200K18.25時は全体が暗く、駅と商業の主役が弱い。これだけで深夜全域が不良とは断定しない。
- **変更・対象:** `shaders/building.hlsl:345`、`basic.hlsl`、`atmosphere.h`、`post_process.hlsl`、`weather_visual.h`。昼夜で照らす面/光源/窓の分布を揃え、駅・繁華街・住宅の点灯率と色を分ける。雨は反射/暗化/空だけでなく音T32と整合させる。
- **Acceptance Criteria:** 18/21/0時でも道路/駅/住宅を辨別でき、昼同様に操作可能。全窓一斉点灯や過剰な白飛びなし。雨は晴れと分かれ、情報overlayの可読性を維持する。
- **検証:** 同じ街角の4時刻×晴雨、窓スケジュール、カメラ遠近、録音付き比較。Cinematic専用の合格にしない。

### T30 — 通常カメラからそのまま売れる写真と前面展望へつなぐ

- **Priority:** P1 / **Impact:** High / **Effort:** M / **Risk:** Low / **Area:** Camera, Photo, Presentation / **Dependencies:** T20,T25,T28
- **問題・見え方:** [コード] `product_camera.h`に4構図、photo/DOFとrail cabはある。[画面] 既定の遠い俯瞰で最初の道路が細く、menuの`bg.jpg`は実際の都市より精細に見える。CLI構図を知らない人の体験が弱い。
- **変更・対象:** `product_camera.*`、`metro_view.*`、`photo_effects.h`、`workplace`のcamera UIと背景。選択駅/建物/列車をsubjectに構図を適用し、元cameraへ戻せる。実ビルドで撮った代表都市をタイトル背景候補にする。
- **Acceptance Criteria:** 座標入力なしで街角/駅/低い広角/地域俯瞰/前面展望に到達。UI非表示と復帰が容易で、photo設定が通常操作へ漏れない。メニューとゲームの品質期待が一致する。
- **検証:** 通常saveから5構図をGUI撮影。F2/写真/編集/保存/復帰、DOF境界と速度切替を既存試験と目視で確認する。

### T31 — Musicと環境音の二重再生をやめ、聴く役割を分ける

- **Priority:** P1 / **Impact:** High / **Effort:** M / **Risk:** Low / **Area:** Music, Audio Settings / **Dependencies:** T18
- **問題・見え方:** [コード/asset] `audio_system.cpp:394–405`のMusic6状態は全て環境録音。住宅/大都会/工業はambientにも登録され、別busで同じ音を鳴らし得る。「BGM」スライダーの意味が曖昧。
- **変更・対象:** `AudioDirector`、clip登録、audio settings。環境録音をambientへ集約。音楽を入れるなら少数の長尺曲と休符/crossfadeで十分。音楽なしを選ぶなら機能名と状態を正直に整理する。
- **Acceptance Criteria:** music0/ambient1と逆の操作が意味通り。同一環境loopの二重化なし。30分で短loopの継ぎ目click/頻繁な曲切替がない。
- **検証:** menu→空都市→成長→stress→危機を実出力録音し試聴。素材権利/出典をmanifestへ残す。今回、音質自体は未試聴。

### T32 — 環境音を画面内の場所・高度・天候に合わせる

- **Priority:** P1 / **Impact:** High / **Effort:** M / **Risk:** Medium / **Area:** Ambience, Weather / **Dependencies:** T27,T29,T31
- **問題・見え方:** [コード] `main.cpp:28114`は全市人口/25K、industrial=開発圧力、waterfront=地形種、rail=系統数/8でmix。工場や海を見ているかと無関係。天候素材の在庫はあるがmix入力に天候がない。
- **変更・対象:** `AmbientMix`、`XAudio2Backend::set_ambient_mix`、既存地物query。カメラ周辺の用途/道路/駅/岸距離を低頻度sampleし、高度と数秒の平滑化でgain調整。晴雨に必要な素材だけ配線する。
- **Acceptance Criteria:** 駅・海・工業地から離れると該当音が下がり、空都市で都会音が鳴らない。俯瞰で近距離音が大きすぎず、晴雨が分かる。
- **検証:** 人口を固定して都心→住宅→工場→海→駅→高度上昇の同routeを録音。切替click/音切れ/計算負荷を確認する。

### T33 — 建設・撤去・zone・達成を耳でも区別できるようにする

- **Priority:** P1 / **Impact:** High / **Effort:** M / **Risk:** Low / **Area:** Interaction Audio / **Dependencies:** T13,T31
- **問題・見え方:** [コード/asset] road/rail/civic/utilityは同じ0.24秒construction.wav。zone commitはOtherで無音。Milestoneはwarning.wavと共通。成功・警告・達成の意味が混ざる。
- **変更・対象:** `AudioEventType`、`audio_system.cpp:361`、`main.cpp:11120`、`generate_project_sfx.py`。3～4種の材質/規模families、各少数variation、zone短音、達成専用cueへ整理し、権威commitだけで発火する。
- **Acceptance Criteria:** 警告と達成を聴き分けられる。20回連続建設でも耳障りな積み上がりなし。dragは1確定1回、cancel/失敗/no-opで成功音なし。
- **検証:** 実UIの建設5種、撤去、undo、資金不足、連打、pause/10倍を録音。semantic event数の試験を併用する。

### T34 — 鉄道の既存音を15分の乗車体験として仕上げる

- **Priority:** P1 / **Impact:** High / **Effort:** M / **Risk:** Low / **Area:** Rail Audio, Cab / **Dependencies:** T15,T25,T32
- **問題・見え方:** [コード] 7層モーター、橋梁/Doppler、9メロディ、VOICEVOX、最大8emitterがある。量は十分だが、重なり/反復/聴感は未検証。メロディはstation XOR trainで変わり駅固有にならない。
- **変更・対象:** `train_motor_audio.cpp`、`train_announcements.h`、`xaudio2_backend.cpp:868`。cab/駅/遠景のmix基準、放送duck、複数列車優先度を決める。駅メロディを駅固有にするか現仕様を選び、意図を固定する。
- **Acceptance Criteria:** 加速/惰行/減速/橋/停車が区別でき、15分で爆音・音切れ・意味不明な放送重複なし。pause/早送りでloopが残らない。
- **検証:** 2面駅・3列車・踏切・橋・cabで録音/試聴。mute、音量別bus、出力device再接続も確認。素材追加を合格の代用にしない。

### T35 — 五規模の通常プレイ性能を同一条件で測り、支援範囲を決める

- **Priority:** P0 / **Impact:** Critical / **Effort:** L / **Risk:** Low / **Area:** Performance, Hardware, Scale / **Dependencies:** T01,T03
- **問題・見え方:** 停止地形の60FPSやcore benchmarkは、都市を動かすFPS/速度/資源の証明にならない。今回の短時間診断も最低PC・長時間の保証には使えない。
- **変更・対象:** 既存`run_ui_soak.ps1`、`summarize_ui_soak.py`、`run_render_benchmark.ps1`を共通matrixへ接続。50K/200K/1M/10M/**Hachiyo80M**、EXE/shader/asset/save hash、CPU/GPU/driver、RAM/VRAM、解像度/quality、UI、要求/実効倍率を保存する。
- **Acceptance Criteria:** 各規模でcold起動、x1/x10/x100、2分pan/zoom、建設+undo、保存/復帰、30分継続が揃う。最低PCと推奨PC各3run。提案基準は最低1080p Lowで中央値≥30FPS・p99≤50ms、推奨1080p Mediumで中央値≥59FPS（60FPS cap時）・p99≤33.3ms、x1実効≥0.95。未達は対象規模/画質/最低specを明確に制限する。
- **検証:** raw framesから別途集計、100ms超のframeを操作別に説明。最低PCでは50K/200Kを各2時間動かし、crash/GPU reset/保存失敗0、最後の別process復帰を追加ゲートにする。計測runとscene readback撮影を分ける。`--play-city=80000000`はHachiyoと同じ地理ではない。

### T36 — 観測された停止を直し、実効速度を通常HUDで伝える

- **Priority:** P1 / **Impact:** High / **Effort:** L / **Risk:** Medium / **Area:** Frame Pacing, Simulation, HUD / **Dependencies:** T35
- **問題・見え方:** [コード] tick batchは8ms/優先20msでyieldするが、単一処理は超過可能。実効倍率はperformance overlayに埋もれる。要求x100を保証と受け取ると、都市が重い理由が分からない。
- **変更・対象:** `main.cpp`のFramePhases/slow_frame、`performance_statistics.h`、speed UI。p99上位と100ms超を建設/月次/route publish/snapshotへ紐付け、実測で支配的な上位2経路だけ段階化/再利用する。速度tooltipに要求と実効、必要なら処理中を示す。
- **Acceptance Criteria:** 同一条件3runでp99と長停止数が減り、sim結果/実効速度/メモリを悪化させない。遅延表示は一過性で点滅せず、pause/loadで古い値をreset。通常x1の画面は簡潔。
- **検証:** T35の操作routeとdeterminism試験。観測前の全面async化や大規模リファクタリングは行わない。

### T37 — LOD/streamingの長距離移動と戻りで景観・資源を維持する

- **Priority:** P0 / **Impact:** High / **Effort:** M / **Risk:** Medium / **Area:** LOD, Streaming, RAM, VRAM / **Dependencies:** T20,T35
- **問題・見え方:** 近景の静止画が良くても、移動時の穴・別形状への切替・周期停止があれば広域を眺める楽しさを失う。現時点で全routeの合格は未検証。
- **変更・対象:** `terrain_render.h`、`metro_view.*`、`prewarm_budget.h`、async vegetation/road/building、DX12 upload。既存の旧表示保持・段階uploadを使い、5band→戻り、Hachiyo中心間、長距離cabの固定routeで欠落と資源増加を切り分ける。
- **Acceptance Criteria:** 穴/旧world漏れ/永久pendingなし。10往復の終点資源はwarmup後±5%程度に戻り単調増加しない。DXGI予算内で移行完了し、p99はT35契約内。
- **検証:** 動画、raw frames、process-tree RAM/専有GPU使用量を同routeで収録。低VRAM/alt-tab復帰も含める。許容値を変える場合は変更理由を記録する。

### T38 — 大都市の大きさを人口表示を読まずに体感できるようにする

- **Priority:** P1 / **Impact:** High / **Effort:** M / **Risk:** Low / **Area:** Scale, Overview, Rail, Statistics / **Dependencies:** T30,T35,T37
- **問題・見え方:** [コード] 80M Hachiyoは8中心と大きな格子を持つが、数値80M指定は通常10Mと同じ格子。人口ラベルだけでは広域の価値が伝わらず、圧縮された表現を実寸と誤認し得る。
- **変更・対象:** `hachiyo_city_centers`、`population_city_fixture.*`、`metro_view.*`、overview/駅focus/統計。タイトルの「サンプル都市」から1M/10M/Hachiyoを開き、実績非適格の探索都市として複製保存→改善できる入口を既存libraryへ接続する。生成済み都市であることと推奨specを示す。中心・駅・地区名、scale bar、区間距離、実人口/雇用/利用を同じ地点に対応させ、中心→郊外→工業→別中心へ往復可能にする。
- **Acceptance Criteria:** CLI/debug座標なしでサンプル都市へ入り、別中心へ移動/復帰・複製保存できる。1M/10M/80Mのラベルを隠した3分動画を初見5人中4人が広がり順に識別。景観用人口を権威値に混ぜない。入口を実装しない場合、そのpresetを通常製品のストア根拠にしない。
- **検証:** 同都市の無編集移動動画とT35性能。fixture由来、集約/縮尺表現、通常育成の到達実績を区別する。

### T39 — 大都市で保存し、別プロセスから同じ都市へ戻れることを保証する

- **Priority:** P0 / **Impact:** Critical / **Effort:** M / **Risk:** Medium / **Area:** Save/Load, Memory, Recovery / **Dependencies:** T01,T03,T35
- **問題・見え方:** async writeだけではmain-thread snapshot停止、2GiB追加load budget、都市切替時RAMを保証しない。2時間の成果を失うことは最も大きな商品欠陥になる。
- **変更・対象:** `capture_city_state`、`begin_background_autosave`、`engine/shipping/save_manager.cpp`、`city_save.cpp`、`load_memory_budget.h`。五規模の操作済み都市を別processで復帰し、snapshot停止が観測された時だけ段階化/重複copy削減を実装する。
- **Acceptance Criteria:** 販売対象規模の人口/財政/道路/zone/路線/編成/日時/資格が復元一致。disk-full/破損primary/中断で検証済みbackup保持。autosave capture p99≤16msを目標に測定し、超過の原因と対策を記録する。
- **検証:** コピーsaveでfault injection、最低PCで20回都市切替、Standard育成save最低1件。正常saveを通すため安全budgetを無検証に外さない。

### T40 — milestonesと目標を、次の判断と正しい報酬へ整理する

- **Priority:** P1 / **Impact:** High / **Effort:** M / **Risk:** Medium / **Area:** Progression, Goals / **Dependencies:** T07,T16
- **問題・見え方:** [コード] Town5000到達後に人口5000目標が解禁され重複する。MaintainBudgetは赤字でも現金/stress条件で達成可能。全持続目標に「恒久報酬」と通知するがこの目標にmodifierはない。Town後は新tool解禁がない。
- **変更・対象:** `game_session.cpp:63,148,185,234,694`、`main.cpp:23219`。重複人口目標を削除/次の制約へ変更し、財政目標は安定残高か継続黒字か名称と条件を揃える。通知に目標固有の実報酬を使う。
- **Acceptance Criteria:** Town直後に無操作で重複達成しない。無報酬に恒久効果を約束しない。旧達成saveは維持し、新規目標へ無断巻戻ししない。
- **検証:** Town境界、現金潤沢な赤字、未払あり、既達成loadと通常30分courseで次の目標を説明できるか確認する。

### T41 — 最初の30分の3つの介入を既存バランスで成立させる

- **Priority:** P1 / **Impact:** High / **Effort:** L / **Risk:** Medium / **Area:** Core Loop, Balance / **Dependencies:** T08,T12,T16,T40
- **問題・見え方:** 初期資金500k、外部供給600、工事20/40/75秒相当、解禁・鉄道費が別定数。現物は揃うが、初見が意味のある順で制約に遭遇することは未証明。
- **変更・対象:** `game_session.cpp`、`road_distribution.h`、`parcel_building.h`、mainの費用/成長接続。住宅→雇用用地→供給余力低下→公共/鉄道の選択という実プレイを計測し、詰まった閾値/費用だけを調整する。
- **Acceptance Criteria:** 30分で少なくとも3回、自分の介入と変化を説明できる。正しい介入に1～3都市月内の観測可能な効果がある。無説明の待ち時間や最適解1本の強制を避ける。
- **検証:** 同seedの変更前後でtime-to-first-building/resident/job/service/train、財政と供給を記録。fixture/資金注入なし。新資源・新施設を追加しない。

### T42 — 2時間目を既存都市の選択式改善課題で支える

- **Priority:** P1 / **Impact:** High / **Effort:** M / **Risk:** Medium / **Area:** Midgame, Planning / **Dependencies:** T15,T16,T40,T41
- **問題・見え方:** [判断] 建設catalogを解禁した後に人口を待つだけでは再訪理由が弱い。City/RegionalCenter/Metropolisの数値達成だけでは異なる遊び方が見えない。
- **変更・対象:** 既存objectives/Advisor/factsを「駅前雇用」「第二住宅地区の供給」「増発vs快速」「税調整と財政維持」の実在targetへ結び付け、1計画をpinする。達成済み都市に架空の危機を作らない。
- **Acceptance Criteria:** 30分時点で別解のある2計画、2時間時点で継続/次に試す計画が1つ以上ある。費用・前後指標・対象をsaveで保持。新たな行政systemは不要。
- **検証:** 良好/交通詰まり/赤字/rail未建設の4saveで提案の妥当性を確認し、T48でユーザーが選んだ理由を記録する。

### T43 — 失敗の猶予中に、実際の操作で立て直せるようにする

- **Priority:** P1 / **Impact:** High / **Effort:** M / **Risk:** Medium / **Area:** Failure, Debt, Recovery / **Dependencies:** T10,T17,T39,T41
- **問題・見え方:** [コード] insolvency/debt/populationの警告・猶予・critical pauseはある。何を止めれば戻せるか、x100で読めるか、回復操作が間に合うかは未検証。
- **変更・対象:** `game_session.cpp:366–412`、finance ledger、市債/予算UI。原因、残り都市月、固定費上位、借入余力、具体的対処先を1枚にまとめる。強制借入と手動市債を区別し、terminal時は復旧saveへの導線を示す。
- **Acceptance Criteria:** 3危機とも原因→対象→操作→回復を追える。pause解除直後の再pauseループなし。満期元本/利払いを月次から見失わず、回復不能を偽の助言で隠さない。
- **検証:** 危機saveから通常UIで回復。x1/x100、警告中load、借換/償還/削減を確認する。

### T44 — 翌日の再開を、前回の計画から始める

- **Priority:** P1 / **Impact:** High / **Effort:** M / **Risk:** Low / **Area:** Return, Save, Advisor / **Dependencies:** T16,T17,T39,T42
- **問題・見え方:** 都市と月次履歴は保存できるが、Feed archiveはこのプレイの記録が中心。翌日「何をしようとしていたか」を取り戻す助けが弱い。
- **変更・対象:** load completion、save/session metadata、計画pinとpolicy履歴。前回の計画/主要建設/反映待ち政策/現在の最大3課題を折畳める再開メモへまとめ、対象地区/路線へ移動する。
- **Acceptance Criteria:** 再開30～60秒で次の行動が分かる。古い問題を現在値として示さず、ニュースを大量再投稿しない。外部時間の経過で勝手に都市を進めない。
- **検証:** T48の24時間後再開。finance/rail編集中save、政策反映待ち、問題解決済みのケースを含める。

### T45 — SteamライブラリのPlayから製品機能まで確認する

- **Priority:** P0 / **Impact:** Critical / **Effort:** M / **Risk:** Low / **Area:** Steam, Distribution / **Dependencies:** T02,T03,T05,T06
- **問題・見え方:** [コード] SDKは今回ONだが通常起動はstandalone、`--steam`で初期化。`release_candidate.ps1`のsmokeはSteam起動引数/実績schema/アカウントを確認しない。
- **変更・対象:** `cmake/MetroplexSteam.cmake`、main起動、`steam_runtime.cpp`、`achievement_sync.h`、`achievement_catalog.h`、Steamworks launch設定。現opt-inを維持するなら設定を外部発売ゲートへ記録する。
- **Acceptance Criteria:** ライブラリPlay→Standard→最初の対象実績がSteamへ同期。offline→再接続/再起動/account switchで誤同期なし。Demo/Sandbox/fixtureは非適格。公開実績API名とcatalog10件が一致。
- **検証:** 配信テストbranchの実アカウントで日時/buildを記録。今回監査ではログイン・アップロード・公開は実施していない。Cloud/Workshop新設を前提にしない。

### T46 — 公開ストアの約束を、遊べる経路と対応言語に合わせる

- **Priority:** P0 / **Impact:** Critical / **Effort:** M / **Risk:** Low / **Area:** Store, Localization, Scope / **Dependencies:** T35,T45
- **問題・見え方:** [外部確認] ストアは29 UI言語、広域相互作用、地区比較、AssetBuilder、local/expressを訴求する。現行UIは日本語/英語中心で、今回も英語警告混在を観察。全29言語の完成は未確認。未到達の機能を購入理由にすると期待を外す。
- **変更・対象:** `workplace/localization.js`、native strings、settings locale、`docs/04_RELEASE.md`、公開ストア最終稿。機能/言語ごとにGUI経路・save・画像・翻訳coverageを紐付ける。実証できない言語/機能の約束は公開範囲から外すか完成させる。1950開始の暦を年代別asset変化と混同しない。
- **Acceptance Criteria:** 掲載言語でmenu→建設→鉄道→危機→save/load→Demo終了を欠落なしで操作可能。全訴求に通常プレイか明示した探索presetの根拠がある。最低CPU/GPU/OSと都市規模を実測で記載する。
- **検証:** ストアとbuildの差分表、掲載全locale smoke、主要locale実操作。公開操作は最終稿と証拠を揃えた後のリリース工程で行う。[公開ページ](https://store.steampowered.com/app/5143900/)（2026-09-27確認）。

### T47 — First 5 Minutes / First 30 Minutes / Interactionを無誘導で通す

- **Priority:** P0 / **Impact:** Critical / **Effort:** L / **Risk:** Low / **Area:** Product Acceptance / **Dependencies:** T07,T08,T11,T12,T13,T18,T20
- **問題・見え方:** unit testの成功や完成都市からの操作だけでは、購入者が何をするか分かることを証明できない。今回の手動確認は短い操作監査で、初見ユーザーテストではない。
- **変更・対象:** `run_standard_new_game_acceptance.py`、`run_ui_soak.ps1 -ExperienceAcceptance`、既存tutorialを使い、実UIコマンドの再現courseと人の録画を同じ条件で保存。詰まりの原因だけをT11–T17/T41へ戻して修正する。
- **Acceptance Criteria:** 初見5人中4人が5分で道路・住宅・最初の入居を作り、次の条件を説明。30分で3介入と結果を説明。道路/rail/zone/utility/civicの各操作で選択/不可理由/成功が分かり、背面誤建設なし。
- **検証:** Standard・初期資金・無注入、代表3地形、ガイド有無、日英、対応最小解像度。wall-clockのtime-to-first-*、迷い、誤操作、saveを記録。T41等のP1手段が未実装でも、同じ完成条件を他の小変更で満たせばよい。

### T48 — Two Hour / Returnを、正常成長した同じ都市で通す

- **Priority:** P0 / **Impact:** Critical / **Effort:** L / **Risk:** Low / **Area:** Retention, Content, Persistence / **Dependencies:** T39,T47
- **問題・見え方:** 今回2時間連続プレイと翌日の人間再開は実施していない。経済の厚さ、実績、80M fixtureから継続意欲を推定して完了にできない。
- **変更・対象:** T47の都市を継続し、鉄道を開業、1つの不足を別解で改善、保存して翌日戻る観察を行う。T40–T44を改善手段に使い、機能数追加で時間を埋めない。
- **Acceptance Criteria:** 5人中4人が2時間時点で次に試す具体的計画を自分の言葉で述べる。保存/別process復帰成功100%。翌日4人以上が60秒で前回の意図へ戻る。未解決課題が単なる作業量ではなく選択を含む。
- **検証:** 操作録画、都市save、課題選択と中断理由を保存。人口目標だけで採点せず、飽き/混乱/性能停止/保存問題を分ける。

### T49 — 実ゲームの5枚だけで購入価値が伝わる状態を作る

- **Priority:** P0 / **Impact:** High / **Effort:** M / **Risk:** Low / **Area:** Store Test, Screenshot Test / **Dependencies:** T20,T46,T47
- **問題・見え方:** [画面/判断] 今回の200K画像は一様な空地と反復が目立ち、角度違いで5枚に増やすだけでは弱い。個別assetの完成やmenu背景だけでは街を育てる価値を伝えられない。
- **変更・対象:** `capture_store_lead.ps1`、`capture_city_200k.ps1`、`product_camera.*`、通常save。①駅前の街角、②走る列車と沿線、③都心→郊外の地域、④判断結果を示すUI付き都市、⑤同じ都市の夜景、を役割の異なる5枚にする。配置/材質/撮影を改善し、ゲーム外の街やskyで補わない。
- **Acceptance Criteria:** 画像のみを10秒見た対象層5人中4人が都市建設+広域/鉄道の価値を説明し、3人以上が提示価格$9.99で購入候補と答える。これは小規模の定性ゲートで販売予測ではない。UIあり/なし双方でdebug表示・文字切れ・地形穴なし。
- **検証:** 同じ出荷build/saveから再生成可能なmanifestと画像を保存。sourceがfixtureなら明記し、通常プレイで使えない演出専用人口を混ぜない。[Steam画像指針](https://partner.steamgames.com/doc/store/assets/standard)に照合する。

### T50 — 新規PC・初回起動・復帰を最終出荷ゲートにする

- **Priority:** P0 / **Impact:** Critical / **Effort:** M / **Risk:** Low / **Area:** Startup, Platform, Release / **Dependencies:** T01,T03,T18,T35,T37,T39,T45,T46,T47,T48,T49
- **問題・見え方:** [実測] WebUI F2 probeはready timeoutで失敗したが、製品と異なる初期化順による待機予算消費が主因候補。通常手動起動は成功しており、製品起動不能の証拠ではない。一方、開発PCの既存runtime/キャッシュだけでは購入者の初回を保証できない。
- **変更・対象:** `webview2_host.*`、startup loading、ready handshake、package/RC script、`SUPPORT.md`。Evergreen WebView2の検出と配布時の導入経路を定める。runtime不在でonlineなら導入→再起動、offlineなら不足と導入手順を明示→導入後の再起動を検証する。空profile/通常offline/実150%DPI/Alt-Tab/最小化/復帰を確認。1回のreadyだけを権威とし、機能の少ないfallbackを通常HUDの成功扱いにしない。
- **Acceptance Criteria:** 対応最低PCでruntime導入済み/導入後の初回→5分建設→保存→再開を通過し、T35の50K/200K各2時間も合格。runtime不在offlineでは説明付きで終了/再試行できる。白画面/クリックずれ/永久loadingなし。キャンセルで壊れたsaveを作らない。全P0を証拠付きで閉じ、未完P1の商品上の影響をリリース判断に記載する。
- **検証:** リポジトリが見えない出荷package、新Windows profile、最低/推奨PC。Steamのbuild/store整合も確認する。[Steam審査項目](https://partner.steamgames.com/doc/store/review_process)は外部基準であり、面白さの代替ではない。

### T51 — ビルド・保存形式・診断・supportの表記を現行へ同期する

- **Priority:** P2 / **Impact:** Medium / **Effort:** S / **Risk:** Low / **Area:** Documentation, Diagnostics, Build / **Dependencies:** T01,T02,T35,T39
- **問題・見え方:** [コード/doc] worldは24、BuildingSaveは5だがREADME/SUPPORTや技術表に23/4が残る。shadow記述も古い。build presetは2targetだけ、build.batは全targetで入口に差がある。
- **変更・対象:** `docs/00_PROJECT.md`～`04_RELEASE.md`、`SUPPORT.md`、`CMakePresets.json`、`scripts/build.py`、build identity。version/editionを生成またはlintし、正式WebUI build/fast test/GPU test/人間外部ゲートを区別。診断copyに都市規模・実効速度・保存成否を載せる。
- **Acceptance Criteria:** supportとsourceが一致、stale EXEでPASSを出さない。1回の問い合わせでbuild/spec/scaleが分かる。古い完成ログを現行契約に戻さない。
- **検証:** 正式入口でidentity更新、文書の定数照合、診断copy。総合testは進行ログ/適切なtimeoutを付けるが、テスト分割自体を発売前の大工事にしない。

### T52 — 既存5イベントの回復とインフラ改善を気持ちよく伝える

- **Priority:** P2 / **Impact:** Medium / **Effort:** M / **Risk:** Low / **Area:** Events, Feedback / **Dependencies:** T07,T09,T17,T33
- **問題・見え方:** 原因解消30秒、6ヶ月cooldown等はあるが、回復後に何が良くなったかを見せる余地がある。インフラも建物を置いたことより、供給が届いたことが成果。
- **変更・対象:** event card、notification、coverage solveの前後差。上水不足120→0等を一度だけ短く表示し、pause時の予測と実測を分ける。5イベントの原因実値/効果/終了比較を同じ形式へ揃える。
- **Acceptance Criteria:** 断線した容量増設に供給改善の偽演出なし。回復記事は1回、同じ未解決問題で積み上がらない。
- **検証:** 接続/容量/無効位置/paused建設、event開始/回復/cooldown/load。イベントenumの全実装はしない。

### T53 — 重複UIと内部用語を通常の操作経路から整理する

- **Priority:** P2 / **Impact:** Medium / **Effort:** S / **Risk:** Low / **Area:** UI Architecture, Polish / **Dependencies:** T15,T16,T18
- **問題・見え方:** native/legacy/Reactにpresentationが分散。phase/revisionやCinematicのRT/PT/FG説明は初見の判断を助けない。WebView自体が欠陥という意味ではない。
- **変更・対象:** `workplace/final.html`、`runtime.js`、`legacy/app.js`、feature registry。重複運行overviewを共通化し、作成者向け/高度設定の入口を分ける。通常UIの内部語を効果の説明に置換する。
- **Acceptance Criteria:** 初回menu・建設・設定に内部フェーズ語なし。高度な分析/制作には意図して到達可能。C++権威の価格/可否をJSで再計算しない。
- **検証:** 日英画面棚卸し、bridge contract、既存UI120テスト相当の回帰。全面フレームワーク移行を行わない。

### T54 — 1.0保存corpusを固定して次版への信頼を守る

- **Priority:** P2 / **Impact:** Medium / **Effort:** M / **Risk:** Medium / **Area:** Save Compatibility / **Dependencies:** T39,T50
- **問題・見え方:** 開発中の地形/section version変更と、発売後の都市保存の約束は異なる。合成fixtureだけでは歴史的byte形式の互換を逃す。
- **変更・対象:** `world_save.*`、`building_save.*`、`game_session_save.*`、SaveManager。小/中/大、Standard、Demo→Full、鉄道付きの1.0 golden savesをhash付きで凍結し、次版のnew-process loadへ使う。
- **Acceptance Criteria:** 全1.0 corpusを復元。非対応は理由とbackup場所をlibraryで示し、原本を上書きしない。開発途中の全歴史版migrationを新たに必須化しない。
- **検証:** 次build、破損/過大/非対応保存、migration中断と原本hashを確認する。

### T55 — 配布物から確実な重複・開発用sidecarだけを取り除く

- **Priority:** P2 / **Impact:** Low / **Effort:** S / **Risk:** Low / **Area:** Package Size / **Dependencies:** T03,T34
- **問題・見え方:** 今回主要payloadは約479MBで、1GB超の証拠はない。無差別なcopy_directoryは今後不要物を増やし得るが、圧縮が現在の最優先ではない。
- **変更・対象:** CMake staging、`package_release.ps1`、release manifest。runtime依存に基づき未参照の重複・開発sidecarを分類。VOICEVOXやtextureを容量だけを理由に削って価値を落とさない。
- **Acceptance Criteria:** 全同梱物に利用/同梱理由があり、installed bytesを記録。必要な出典・license・保存済みasset・放送を維持する。
- **検証:** package smoke、代表save、rail放送、hash照合。1GB超と決めつけた架空の削減目標を置かない。

### T56 — AssetBuilderを通常プレイを邪魔しない制作入口にする

- **Priority:** P2 / **Impact:** Medium / **Effort:** M / **Risk:** Medium / **Area:** Creation Tools, Content / **Dependencies:** T01,T23,T53
- **問題・見え方:** [コード/ストア] builder、OBJ import、公開catalog、AI command batchはある。制作機能の幅を最初の都市の学習に混ぜると運営ツール感が増す。一方で、ストアが簡単な建物編集を約束している。
- **変更・対象:** `engine/assets/asset_builder.*`、`asset_command.*`、`published_asset_catalog.*`、`workplace/legacy/asset-builder.js`。既存建物を複製→屋根/色変更→保存→都市配置の最短courseを制作入口へまとめる。
- **Acceptance Criteria:** 10分で自作variantを配置/再読込でき、標準assetを壊さない。OBJ以外の未実装import形式を利用可能に見せない。普通の建設から制作UIが不意に開かない。
- **検証:** 空profile、破損asset、改訂/置換、都市save/reload、T01プレビュー回帰。Workshop実装は不要。

### T57 — 年代別の街並みは発売後の独立拡張にする

- **Priority:** P3 / **Impact:** Medium / **Effort:** XL / **Risk:** High / **Area:** Era, Visual Content / **Dependencies:** T48,T50,T54
- **問題・見え方:** 1950開始の暦はあるが、建築/車両の年代変化が実装済みとは確認できない。全時代assetを発売条件にすると既存loopの完成を遅らせる。
- **変更・対象:** 需要が確認できたらgrowable metadataへ年代を追加し、既存assetを再利用して更新履歴を設計。`growable_buildings.cpp`、chronology、建物保存を調べる。1.0では暦の意味をT46で正確に説明する。
- **Acceptance Criteria:** 着手時は同じ街角の1950/1980/現代に識別可能な違いがあり、古い建物をload時に勝手に置換しない。
- **検証:** 3年代の固定cameraとsave互換。新しい経済階層を同時追加しない。

### T58 — 未接続の地域・貨物・交通systemは利用理由が立ってから製品化する

- **Priority:** P3 / **Impact:** Low / **Effort:** XL / **Risk:** High / **Area:** Scope, Regional Simulation / **Dependencies:** T48,T50
- **問題・見え方:** `RegionalSystem`、`LogisticsSystem`、`MultimodalTransportSystem`等はcoreにあっても製品tickではない。型が存在するだけで接続すると保存・説明・性能・balanceが増える。
- **変更・対象:** `engine/regional/`、`engine/freight/`、`engine/transport/multimodal_transport.*`、main tick。1.0は未接続機能を販売訴求から外し、互換用コードは保つ。発売後、既存rail/財政の具体的な判断を増やす1課題に限ってdesign→小都市→製品化を検討する。
- **Acceptance Criteria:** 1.0の通常UIに押しても意味のない地域機能なし。拡張は操作→都市変化→次の判断のE2Eを1本示し、T35性能とT54互換を維持する。
- **検証:** featureごとのGUI到達/保存/性能。バス・港・空港・通信をまとめて追加する計画へ膨らませない。

## 監査証拠と評価の範囲

### 実行した確認

以下のパスはリポジトリrootからの相対パス。`out/`とbuild成果物はローカル証拠であり、Gitへの収録は別途行う。将来の実装では、この文書の数値と新しいビルドの数値を混ぜない。

| 確認 | 今回の結果 | 証拠 |
|---|---|---|
| 必須構成build | `build.bat build`成功。Release+WebUI staging検査成功、semantic icons 74、参照26 | `out/product-value-audit-build.log` |
| UI静的検査/テスト | `workplace/ui`で`npm run check`成功、25 files / 120 tests合格 | `out/product-value-audit-ui-check.log` |
| 製品全CTest | `ctest --test-dir build/web-ui-release -C Release --output-on-failure`、117件中114合格/3失敗、1127.23秒 | `out/product-value-audit-ctest.log`、`build/web-ui-release/Testing/Temporary/LastTest.log` |
| 通常UI操作 | 空profileでタイトル→既定New Game→道路選択/始点/終点→建設→保存→終了を確認 | `out/product-value-audit/manual-profile/Metroplex/logs/metroplex.log`と当日の操作観察 |
| 200K画面 | street昼、hero昼、hero夕の3枚を新規生成・目視。saveも生成/検査 | `out/product-value-audit/city200k/capture-manifest.json`、`out/product-value-audit-capture.log` |
| 昼夜/100K画面 | 今回CTestのnight、Tamagawa100K street/rooftops、5時刻captureが成功。代表画面を目視 | `build/web-ui-release/night_capture_test/`、`tamagawa100k_test/`、`tamagawa100k/time-of-day/final/` |
| 五規模診断 | 全5runがexit0。1080p Medium、WebUIあり、x1、移動camera、60cap、warmup120frames、各30秒 | `out/product-value-audit/scale-matrix.json`、`scale-*/result.txt`とframe CSV |
| コード/asset確認 | game loopから実際の消費経路まで追跡。shader・音声・PNG寸法・staged hashも照合 | 下記索引と各T項目のsymbol/行番号 |
| ストア確認 | 2026-09-27時点の公開Steamページと公式掲載/審査指針 | T46/T49/T50のリンク |

計測EXEは`build/web-ui-release/bin/metroplex.exe`、SHA-256 **`6B39BBBD958EE5107D63B2C453A416AE745B64C562CE536275452D4E3D98D0B0`**。commitは冒頭の値、dirty=true。今回のcacheはSteam SDK ON、Demo OFF。これはclean checkout再現性やSteam配信の合格を意味しない。監査で既存のゲームソースは修正していない。

**実施していないこと:** 初見の人間による5分/30分/2時間テスト、翌日の再訪、最低PC、五規模各3run、全規模の保存/別process再開、長時間VRAM/メモリ追跡、実音出力の試聴、Steamアカウントでの起動/実績、29言語通し確認。これらを「合格」「音が良い」「80Mでも軽い」と推定しない。

### 3件のテスト失敗をどう読むか

1. **`metroplex_tests`**: 看板寸法6assertと建物v3互換fixture1assertが失敗。campaign ID104/108は2048×512、105/106/107は512×2048、109は768×1024で、生成script・source PNG・staged PNGが一致している。全て1024×256という旧テスト期待が不適切。v3試験は現v5 encoder出力からparcel tailだけを除去し、v5のfires vector count（空でも8byte）を残すため、厳密なv3 readerが余剰byteで拒否する。本物のv3互換をgolden bytesで試す必要は残る。製品saveが壊れたとの証拠ではない。
2. **`metroplex_asset_preview_tests`**: `tests/asset_preview_tests.cpp:2514`の文字列期待は旧`SetPipelineState(pipeline_state_.Get())`。現rendererは`:6708`で`authored_opaque_pipeline_state_`を使用し、`:914–920`では通常opaque設定からPSだけを差し替えている。期待値が古く、描画破損とは判断できない。このCHECKでearly returnするため、残りの検査を修復後に通す必要がある。
3. **`metroplex_web_ui_f2_hud_regression`**: probeは`tools/web_ui_probe/main.cpp:78`でWebViewの15秒ready時計を開始し、`:95`で重いDX12初期化、`:108`までmessage pumpに戻らない。今回DX12に約14.24秒を使い、HTML load後のhandshake猶予は約0.76秒。製品本体は`main.cpp:2963`のrenderer→`:2983`のWebUI順で、手動起動も成功した。最初の2errorは期待するnegative test。F2を押す前の失敗なので、F2動作そのものの回帰は未確定。

いずれもテストを削除する理由にはならない。出荷前の回帰基準を仕様に再接続してから、全体を再実行する。

### 五規模の今回の実測

PC: Windows 11 Pro、Ryzen 9 3900X（12C/24T）、RTX 3080、driver `32.0.16.2002`、OS可視RAM約31.9GiB。画質`graphics=1`はMedium。50K〜10Mは`--flat-terrain`、Hachiyoは固有地形であり、地形/構図まで同一ではない。各runは順番に実行し、CTests終了後に開始した。

| 人口fixture | 平均FPS | 1% Low FPS | frame p95 / p99 ms | 描画CPU / GPU ms | sim ms | 実効x1比 | 本体WS / Private最大GiB |
|---|---:|---:|---:|---:|---:|---:|---:|
| 50K | 58.99 | 57.29 | 17.19 / 17.27 | 1.39 / 12.04 | 0.119 | 1.000 | 1.18 / 1.96 |
| 200K | 58.28 | 41.94 | 18.13 / 22.95 | 4.61 / 15.68 | 0.277 | 1.001 | 1.93 / 3.07 |
| 1M | 58.98 | 50.61 | 17.19 / 17.33 | 1.57 / 8.07 | 0.365 | 1.000 | 2.24 / 3.75 |
| 10M | 58.66 | 35.69 | 17.20 / 18.38 | 3.04 / 7.37 | 0.348 | 1.000 | 4.12 / 6.51 |
| Hachiyo80M | 42.92 | 22.54 | 31.91 / 38.85 | 7.94 / 19.57 | 0.833 | 1.000 | 8.91 / 13.63 |

- FPSは`frames/wall_seconds`、1% Lowは最遅1% frameの平均時間の逆数。p99の単純な逆数とは異なる。cap込みなので58～59FPSをGPUの限界と解釈しない。
- 5runともframe CSVからp99/1% Lowを独立に再計算し、出力値との一致を確認。計測区間内に100ms超frameはなかったが、各30秒に限る。`perf_require_ready_scene=0`なので、warmup120framesで全streamingが完了した保証もなく、安定状態だけのbenchmarkとは呼ばない。
- CPU欄はrendererの`cpu_submission_ms`。CPU全体使用率でも全main-thread時間でもない。simは別の平均診断値で、単一tickの最大時間を隠し得る。CPU/GPU/simは並行処理があり、単純合算しない。
- WS/Privateは1秒間隔で観測した**本体だけ**の最大値。Privateは私有コミット量、WSは実在ページ集合。WebView2子process、他process、専有GPUメモリを含まない。これらを総RAM/VRAMとして掲載しない。**VRAM実使用量は今回未計測。**
- Hachiyoの平均GPU約19.57msのうちshadow約10.72ms、terrain/roads約6.56ms。短いこのrouteでは描画側の比重が大きい。simulationの単純な人口O(N)化を最初に疑う根拠にはならない。T36はp99/長停止の個別frameを追って優先順位を決める。
- 1Mが200Kより軽いのは、人口と可視地形・camera・shadow cache・geometryが比例しないため。人口順の負荷比較として結論を出さない。10Mは平均が良くても1% Low35.69であり、平均だけを販売根拠にしない。
- Hachiyo本体WS8.91GiBという観測は、現在の設定の80Mを8GB RAM機で保証できない強い理由。一般的な小都市の最低RAMまで、この1結果だけで引き上げない。
- process起動から終了まで約45/48/50/58/77秒だったが、warmup/30秒計測/終了を含む。**都市のload時間ではない。** cold start、都市load、first interactive、保存時間は別途T35/T39で計測する。
- 全runで要求x1にほぼ追従した。x10/x100、月次処理を多数回またぐ継続、自然成長80M、建設中camera移動、保存保証を証明しない。`--perf-fixed-ui`はパネル切替を止める条件で、画面の操作負荷も未測定。

診断の再実行は`out/product-value-audit/run-audit-matrix.ps1`。将来残す正式runnerはT35で`scripts/`へ整理する。`result.txt.ui.png`はWebUI layerのみであり、黒/透明部分を3D描画欠落と誤認しない。render readbackを入れた撮影のfpsを上表へ混ぜない。

| 呼称 | 現fixtureの格子 / sim chunks | block spacing32mでの名目広がり | 売り文句上の注意 |
|---|---|---|---|
| 50K | 24×24 / 4 | 0.768×0.768km | 小都市の密度/交通サンプル。実5万人の建物を個別再現した意味ではない |
| 200K | 32×32 / 9 | 1.024×1.024km | 近景/鉄道/街角の比較用に有効 |
| 1M | 40×40 / 16 | 1.28×1.28km | 人口と景観の縮尺を区別する |
| 10M | 64×64 / 64 | 2.048×2.048km | 大人口の経済と可視都市範囲は同義ではない |
| Hachiyo80M | 240×192 / 192、8中心 | 7.68×6.144km | 固有の広域fixture。数値`80000000`指定の64×64分岐と区別 |

これは格子の名目寸法であり、terrain全体の寸法や自然成長の到達実績ではない。根拠は`engine/app/population_city_fixture.cpp:925–989`と`PopulationCityConfig`。巨大さの商品化はT38、対応specはT35、翌日の再開はT39で別に閉じる。

### 画面の評価

基準画像は次の3枚。特別なactor最低数を使うcapture fixtureなので、通常Standardで自然に成長した都市と同一条件とは扱わない。

- [200K 街角・昼](out/product-value-audit/city200k/city200k-street-day-13.50.png)
- [200K 俯瞰・昼](out/product-value-audit/city200k/city200k-hero-day-13.50.png)
- [200K 俯瞰・夕](out/product-value-audit/city200k/city200k-hero-evening-18.25.png)

**良い点:** 外壁texture、窓枠、ベランダ、屋根形状、屋上設備、看板、室外機、電柱/電線、側溝、縁石、車、歩行者が現物として見える。駅・ホーム・列車も成立している。Tamagawa100Kでは駅周辺の中高層と奥の低層の密度差が読め、夜は点灯/消灯の混在と暖色窓を確認できる。「無地の箱だけ」「都市に人がいない」「窓照明がない」は誤診。

**商品画像として弱い点:** 広い矩形芝生の中に建物・駅・公園が離れて置かれ、玄関までの動線、庭、駐車、舗装の連続が弱い。段状中高層のまとまりと直交格子が反復する。細かい小物に対し裸の側壁/均一な屋上/地面の情報量差が大きい。駅が都市の中心より広い空地の小物に見える。広角では都市外側の一様緑地が目立つ。近景の電線は太い黒線、樹木は暗い塊として主役を遮る。夜間の照明は存在するが、地面と外壁が均等に読めすぎて、駅前・街灯の光だまりによる奥行きが弱い。最初にT21の敷地接続、T22の選択/配置、T25の駅前を直す。

影・SSAO・TAA・Bloom・tone mappingの有無と、その結果が商品として良いことは別。静止画ではちらつき、ghost、車/歩行の不自然さ、LOD poppingを断定できないため、T26/T28/T37は動画基準を持つ。今回の夜CTest合格は明度やsky分離等の画像条件の合格であり、「欲しくなる夜景」の合格ではない。

通常GUIの短い確認では、タイトルの`bg.jpg`が実ゲームよりはるかに密な大都市を見せ、文言も「METROPOLITAN PLANNING AND OPERATIONS SYSTEM」「SYSTEM READY」と道具寄り。New GameではJapan縮尺地形・Standard・空都市が既定で、Tutorialは別入口だった。開始画面は平らな緑面が大きく、端の強い青の水面が目立った。道路は2点確定で支出と外部接続表示が変わり、基本操作は動作した。一方で始点直後の短区間error、細い遠景道路、広いzone trayが画面理解を妨げた。

この操作は約4分の監査で初入居には到達していない。初見プレイヤーの失敗率ではなく、T11/T13/T20の仮説を立てる観察として使う。zoneがクリックで確定しなかった原因は操作位置も含め未確定なので、製品不具合とは断言しない。titleのUIA treeに背後HUD等が出た点も、keyboard誤操作の再現済みとは扱わない。

## 全領域の実装カバレッジ

### ゲームループと意思決定

| 対象 | 現在の実装と判断 | 対応 |
|---|---|---|
| New Game→道路→zone→入居 | 初期資金500k、道路からの外部供給600、入居条件/開発段階あり。建設時間は400/800/1500 ticks（20Hzで20/40/75秒）。動く仕組みはあるが、初見が順序と待つ理由を理解する導線が弱い | T11–T13,T20,T41,T47 |
| 電力・上下水 | 現製品は`road_distribution`経路。coreの`UtilitySystem`の型だけを製品稼働と数えない。供給元/道路接続/容量の選択は意味があるが、progressionとHUDの評価が統一されていない | T07,T12,T17 |
| 公共サービス | coverage/delivery/能力/予算のモデルがある。単に円内に施設を置く成功表示から、実際に住民へ届いた量へ接続する必要 | T07,T13,T16 |
| 財政・税・市債 | 予算、用途別課税、発行/償還/借換/満期、履歴あり。政策実効値は月ごと50%接近するため、即時効果を期待させるUIでは因果を見失う。直接開発への用途税input混線は修正対象 | T08,T10,T16,T41,T43 |
| 地価・住宅・雇用・産業 | 住宅/Office・労働/生産/市場/需要等の経済は製品tickへ接続。魅力はあるが、統計を並べるだけでは増税/用途変更/供給拡張の次の判断にならない | T08,T16,T17,T41,T42 |
| 交通・貨物 | 集約OD/経路/混雑の評価と、見せる道路actorを分離。車一台の追跡を市民agentの移動と誤認させない。未接続Logistics/Multimodalを既存の個別輸送として訴求しない | T26,T36,T46,T58 |
| 鉄道・駅・運行 | 建設、車庫、系統、編成、停車/発車、ホーム乗客、local/expressやcab等、独自価値の核。新旧UIの入口分散、収支時間単位、初運行導線が弱点 | T10,T12,T15,T25,T30,T34 |
| 都市成長・milestones | 人口段階と解禁、持続目標はある。Townで主なtoolが揃い、その後の重複目標/報酬文言では継続する判断が薄い | T40–T42 |
| イベント・失敗 | 実際に選出するイベントは5種。災害の列挙全てが製品で発生するわけではない。維持費modifier不一致あり。危機の警告/猶予/critical pauseは存在するが、回復手順の実プレイ保証が必要 | T09,T43,T52 |
| Advisor / City Feed | 事実抽出・優先度・通知経路がある。原因→対象へ移動→対処→回復確認への接続を優先し、ニュース量を増やさない | T17,T42,T44,T52 |
| 統計・overlay | 統計31カテゴリ、財政6tab、用途/供給等のview、CSVがある。数字を比べる力は売りだが、変更履歴と効果待ちが別れている | T07,T16,T53 |
| Sandbox | 内部modeは解禁/失敗無効などを持つが、通常New Gameでは選択不可と説明される。将来実装を増やさず既存modeの入口を整えるか訴求を外す | T19,T46 |
| Demo / Tutorial | Demo時間は説明とclockが不一致、Full続行が同binary内無制限化。Tutorialは3course/FirstCity12stepsがあり、全面新設不要。接続/運行の成功条件と次の課題を調整 | T04,T05,T11,T12 |

### ビジュアルと動き

| 対象 | 現在の実装/不足 | 対応 |
|---|---|---|
| 建物/variation/texture | growable58 seedと形/色派生。`.mtx`7ファイルを全建物数と数えない。用途/隣接/輪郭の選び方と材質統一が先 | T21–T23 |
| 看板/室外機/電柱/柵/駐車場/props | 多数実装済み。parcel dressing34families（古い文書は33）。浮き・接地・用途・敷地のまとまりを検査。小物量の一律増加は不要 | T21,T23,T24 |
| 道路/交差点/歩道 | 車線/標示/縁石/側溝/電線あり。直線だけでなく幅変更・斜交・曲線・坂で連続するかを受入れ基準へ | T13,T24 |
| 線路/架線/駅/車両 | 造形・材質・車輪接地・ホーム・表示・人がある。駅と街をつなぐ入口/広場、cab視点からの沿線変化を重視 | T25,T30,T34 |
| 自動車/歩行者/animation | 動的な表示actorあり。通常/撮影の設定差、局所需要との一致、折返し/出現/歩行の見た目を動画で確認 | T26 |
| 空地/工業/郊外/中心街 | 現有assetで差を作れるが、共通の緑地面と反復格子が用途を弱める。工場yard、郊外の庭、駅前舗装と密度を接続 | T21,T22,T25 |
| 地形/川/水/植生/遠景 | 地形blueprint、水際clipping、forest LOD等あり。平坦fixtureの見栄えだけでは既定Japanを保証しない | T20,T27,T37 |
| Sky/Atmosphere/Weather | 空/雲・volumetric表現、晴雨、濡れ/霞の経路がある。天候の品揃え拡張より地理/昼夜/音との一致を検証 | T27–T29,T32 |
| Shadow/SSAO/TAA | 実装は2048²の3 cascades（Lowは2）、半解像度SSAO、quality2のTAA。`docs/02_TECHNICAL.md`の単一shadow/カスケードなしは古い | T28,T36,T51 |
| Bloom/Tone mapping/Color grading | HDRからpost、multiscale bloom、tone map、photo grade/DOFあり。白飛び/halo/過暗、通常とphotoの設定漏れを判断 | T28–T30 |
| Night/Window lighting | 用途別スケジュールと点灯/消灯差は視認できる。全窓追加点灯ではなく、駅前/住宅/商業の光の分布と深さを整える | T29 |
| LOD/Streaming/Camera | band、overview、prewarm、async/段階upload、photo/cabあり。往復の穴/停止/資源増を検証し、普通のGUIから使える構図を作る | T30,T35–T38 |
| Construction feedback | preview/費用/理由/工事状態あり。最初の1点でerrorを出す等の状態表現を整理し、音と権威commitを同期 | T12,T13,T33 |

### UI画面と音

| 対象 | 商品としての問題/生かすもの | 対応 |
|---|---|---|
| Main Menu / New Game | 実ゲームとの期待差、system用語、標準都市から切れたtutorial、未選択Sandbox | T11,T19,T20,T30,T53 |
| HUD | 日時/資金/人口/速度が集約される一方、0需要100%、小文字/密集、要求と実効速度の差が読みにくい。40px等のCSS上書きまで含める | T07,T14,T36 |
| 建設menu/Road/Rail/Zone/Utility/Civic | 選択/費用/理由の基盤あり。高度設定密集、背後viewport、large tray、tab間の繰返しを操作courseで評価 | T12–T15,T18 |
| Finance/Statistics/Rail Services | 分析資産は豊富。railは建設overviewとlegacy運行設定が分散。前後比較・対象focusを一つの判断へつなぐ | T10,T15,T16 |
| 通知/Advisor/Feed | 警告の数より、意味・優先度・対象・対処後の解消が重要。危機のpauseと行動を連続させる | T17,T43,T52 |
| Settings/Save/Load/Pause | 別modal・入力所有者・Esc・DPI/戻るが横断課題。保存とbackup復旧は既存実装を利用。通常saveは手動確認成功 | T18,T39,T50,T54 |
| Demo Ending/Tutorial | 終了後の製品移行、再開/skip/先行建設の状態復帰、閲覧だけの成功を修正 | T04,T05,T11,T12 |
| UI/Build/Demolition/Road/Rail SE | 素材とイベント経路はある。共通constructionの反復、zoneの無音、warningとmilestone共用を意味別に整理。撤去/undo/cancelも実音で検証 | T33 |
| Station/Train | 7motorlayers、9発車メロディ、VOICEVOX放送、Doppler/橋梁等の資産は強い。駅/列車競合と反復、cab/遠景mixは未試聴 | T34 |
| Environment/City ambience/Weather | 画面近傍でなく全市値中心のmix。天候素材の存在だけでは雨の音は成立しない | T32 |
| Notification/Music | 達成/警告の音を分ける。Music6状態が環境録音でambientと重複するため、音楽か環境音か役割を整理 | T31,T33 |

audio inventoryはSFX11、rail17、ambient25の計53WAV、約69.83MiBを確認。これとVOICEVOX等の別payloadを混同しない。素材形式や配線が分かることと、触って気持ちいい/15分聴いて快適なことは別なので、音の最終評価は録音と試聴を要する。

## Metroplexの独自価値を何に絞るか

| 分類 | 現在あるもの | 方針 |
|---|---|---|
| **売りになる** | 集約型の人口・住宅・雇用・産業・財政を操作できる経済、実運行する鉄道、駅/車両/放送/前面展望、日本的な街角 | 「広域の都市を政策と鉄道で変え、その街を眺める」を中心にする。T07–T17で因果、T21–T34で眺める報酬をつなぐ |
| **存在するが伝わらない** | 用途別経済、月次履歴/CSV、政策の遅効性、Hachiyoの8中心、camera/photo、保存復旧、運行設定 | 機能を増やす前にGUI入口・同地点へのfocus・前後比較・サンプル都市の複製を整える |
| **存在するだけでは面白さにならない** | Town後の人口目標の重複、財政画面を巡回する課題、人口80Mのラベル、意味の薄い大量通知、単に時計が1950から進むこと | 実際の選択→結果→次の計画に置換。年代assetが変わるという約束はしない |
| **削除・統合してよい** | 通常UIのphase/revision等の内部用語、重複するrail overview、Musicに登録した環境音の重複、無効果modifier、誤った恒久報酬文言、通常操作のdebug変更 | 機能総数ではなく理解と信頼を増やす。T06/T09/T15/T31/T40/T53 |
| **発売後へ置く** | 未接続地域/貨物/マルチ交通system、全面年代変化、全市民/全車個別agent、新交通機関をまとめた追加 | T57/T58。価格を正当化するための機能の山にしない |

「廉価版Cities: Skylines」を基準に全機能を追わない。一方、都市ゲーム経験者が期待する建設の確定/取消、用途色、供給不足の原因、保存の信頼は共通の入口として満たす。巨大人口の数字と軽さだけを唯一の売りにすると、縮尺や最低PCの限界がそのまま商品の弱点になる。

## 8つの商品テストの判定台帳

今回、8項目の最終合格は宣言しない。以下は不足を閉じる具体的な判定先である。

| 商品テスト | 今回分かったこと | 発売前の判定と担当 |
|---|---|---|
| Steam Store Test | 個別asset/鉄道の魅力はあるが、都市全体の敷地/反復と売りの分散が弱い | T49: 役割の異なる5枚、対象5人中4人が価値を説明、3人が$9.99購入候補。定性判断として記録 |
| First 5 Minutes | 通常起動/道路確定は成功。初入居までの初見達成は未検証 | T47: 5人中4人が5分で道路/住宅/入居、次の条件を説明。迷いと誤操作を記録 |
| First 30 Minutes | 介入材料はあるが、配線とフィードバックに不整合 | T47: 3回の介入と変化を説明。政策/供給/雇用の反映待ちも読める |
| Two Hour Test | 経済と鉄道は厚いが、Town後の重複目標では継続価値を証明しない | T48: 同じ通常都市で2時間、次の具体的計画を4人が選ぶ |
| Spectacle Test | 1M/10M/Hachiyoを実際に動かした。サイズの体感は人口表示なしで未検証 | T38: GUI移動の無編集3分動画を5人中4人が規模順に識別。T46で未実証の訴求を制限 |
| Interaction Test | 道路2点確定は動く。設定密集/始点error/zone panelの観察あり | T13/T47: 5建設種の成功/失敗/取消/修正を無誘導で通す。T33で耳の反応も確認 |
| Screenshot Test | texture/props/窓照明はある。一様芝生・反復・駅前の弱さが商品感を落とす | T49: UIあり/なし両方、出荷buildから再生成、通常プレイとの演出差なし |
| Return Test | 通常小都市の保存成功。大規模新process復帰と人の翌日再訪は未検証 | T39/T48: 保存復帰100%、翌日4人が60秒で前回の意図へ戻る |

合格基準の5人/4人等は、小規模に明瞭な欠陥を見つけるための提案であり、統計的な市場予測ではない。面白くないと答えた理由が同じ箇所に集中すれば、その原因へ戻す。チェック項目が埋まっただけで発売判断をしない。

## 次の実装エージェントが参照する索引

| 系統 | 起点ファイル/場所 |
|---|---|
| 全体/製品tick | `CMakeLists.txt`、`engine/app/main.cpp`、`engine/app/population_city_fixture.cpp`。rootの`game/`は予約領域で、製品実装の根拠にしない |
| progression/clock/events/tutorial | `engine/game/game_session.cpp`、`game_session_save.cpp`、`engine/ui/tutorial.cpp`、`engine/ui/inspection.cpp` |
| 都市経済/住居/財政 | `engine/economy/`、`engine/land_use/residential_housing.cpp`、`engine/finance/municipal_finance.cpp`、`engine/building/parcel_building.cpp` |
| 供給/公共 | `engine/utilities/road_distribution.cpp`、`engine/civic/civic_services.cpp`、mainのinput/snapshot組立 |
| 道路/鉄道/動く表示 | `engine/transport/road_network.cpp`、`engine/corridor/road_builder.cpp`、`engine/rail/rail_network.cpp`、`engine/graphics/road_activity.*`、`engine/graphics/rail_render.*` |
| asset/敷地/建物 | `engine/assets/growable_buildings.cpp`、`urban_architectural_expression.h`、`engine/graphics/parcel_ground_plan.h`、`assets_source/` |
| renderer/地形/空 | `engine/graphics/dx12/dx12_renderer.cpp`、`engine/graphics/metro_view.cpp`、`engine/terrain/terrain_blueprint.cpp`、`water_geography.cpp`、`shaders/` |
| UI | `workplace/final.html`、`workplace/runtime.js`、`workplace/legacy/app.js`、`workplace/localization.js`、`workplace/ui/src/`、`engine/platform/windows/webview2_host.cpp` |
| 音 | `engine/audio/audio_system.cpp`、`train_motor_audio.cpp`、`train_announcements.h`、`engine/platform/windows/xaudio2_backend.cpp`、`assets_source/audio/`、`assets_source/voicevox/` |
| save | `engine/shipping/city_save.cpp`、`save_manager.cpp`、`engine/persistence/world_save.*`、`building_save.*`、`load_memory_budget.h` |
| 配布/Steam | `scripts/package_release.ps1`、`validate_package.ps1`、`release_candidate.ps1`、`cmake/MetroplexSteam.cmake`、`engine/shipping/` |
| 検証/性能 | `tests/`、`scripts/run_ui_soak.ps1`、`summarize_ui_soak.py`、`run_render_benchmark.ps1`、`engine/app/performance_statistics.h` |
| 仕様/公開契約 | `docs/00_PROJECT.md`〜`docs/04_RELEASE.md`、`SUPPORT.md`。実装と違えばT51で訂正し、文書の「完了」を証拠にしない |

実装開始時はT番号を作業の単位にし、完了記録へ **変更前再現・変更箇所・Acceptance Criteria結果・build identity・テスト/画像/saveの場所・残る制限**を残す。内容の異なるTを「UI改善」等の大きな1件へ潰さない。逆に、同じ原因を複数Tで別実装してはならない。最初の作業はT01で回帰基準を直すこと、その後はT02–T08の出荷と意味の整合を優先する。

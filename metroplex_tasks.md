# METROPLEX DEVELOPMENT TASKS

Codex向け開発タスク。マーケティング作業、Steamworks入力、動画制作等は含めない。

- 最終更新: 2026-08-26
- 引継ぎ基準commit: `0d204aa`
- 作業branch: `codex/asset-builder-phase1`
- 必須ビルド: `web-ui-release`
- 新規会話の入口: `DEVELOPMENT_HANDOFF.md` → `verify_head.bat quick`
- 現在の最優先目標: **現HEADの再現可能な検証を維持し、P0残件を一つずつ閉じる**

## Status rule

- `[x]`: 現HEADで、記載した範囲の実装と受入確認が完了
- `[~]`: 基盤またはvertical sliceは実装済みだが、そのPhaseの完了条件には未到達
- `[ ]`: 未実装、または最終E2E・目視・再計測待ち

実装の存在と製品としての完成を混同しない。自動試験だけ通った機能は、必要な実UI E2Eが終わるまで完了扱いにしない。

### GUI / visual test policy

長時間のComputer Use操作を通常の回帰試験にしない。製品UIの受入は、再現可能なsemantic command、固定simulation tick、機械判定できるtext artifact、少数のGPU screenshotを組み合わせる。

1. **Logic gate:** unit test / CTestでzoning、parcel、utility、building lifecycle、calendar換算を検証する。必須presetは`web-ui-release`。
2. **Scenario gate:** `metroplex.exe`へ固定seedの短いgameplay scenarioを与え、マウス操作やwall-clock待機なしでcommand列と指定tickを実行する。各scenarioは終了時に非zero exitで失敗を返す。
3. **Text artifact:** scenarioごとにJSONを出力し、tick、calendar、時刻、zone cell、parcel、building use / lifecycle / asset revision、utility service、development rejection reason、通知、UI snapshot、scene hashを記録する。正常系だけでなく「なぜ建たないか」をtextで判定可能にする。
4. **Screenshot artifact:** 状態遷移の境界だけを固定cameraで撮る。Growableは`zoned`、`under_construction`、`active`の3枚、時間は`realtime`と`cheetah`の2枚を基本とし、毎frameや長時間動画は要求しない。DX12 sceneはnon-UI hash、WebView文字はJSON/DOM snapshotを正とし、画像の完全一致だけへ依存しない。
5. **Human visual check:** 生成済み画像は`view_image`で直接確認する。Computer Useは通常起動、実クリック経路、focus/input、WebView合成を確認する節目の最終E2Eに限定し、1ケース5分以内、同じ確認の反復は禁止する。
6. **Acceptance bundle:** `summary.json`、短いpass/fail text、代表PNG/BMP、実行command、build/test結果を一つの出力directoryへ残す。失敗時はスクリーンショットを見る前にrejection reasonとstate差分を読めるようにする。

---

# CURRENT STATUS

## P0 / Release blockers

| 項目 | 現状 | 次の完了条件 |
|---|---|---|
| Asset Builder Phase 1 | Project schema v5、`.massetproj`、Box / Plane / Cylinder、複数Object、XYZ、Array、6面Material、Alpha Mask / Cutout、建物Texture sampling、Validation、immutable Build、AI向けtransactional JSON Command CLIを実装。`iron_fence` / `iron_plate`を使うutility 11種の編集可能Project、Growable metadata、30棟の組み込み建物、道路沿いゾーンから密度別4–18m間口parcel形成、建設中・完成、スターター電力 / 上水 / 下水まで製品経路へ接続 | 固定cameraの`zoned` / `under_construction` / `active` 3 screenshot artifactを自動出力し、実UIの短い最終E2Eを行う。その後Gizmo、Material CRUD、Day / Night、Station Component / Prop、`.masset`統一を閉じる |
| Rail vertical slice | 駅Topology、番線port、曲線・複線、路線draft、停車番線、車庫、列車runtime、Rail Save v4まで実装済み。現HEADの実UIではAsset生成、2駅配置、駅番線の認識、平行2線のvisualまで確認。正確なTopology接続はunit test済み | 現HEADで「2停車点→路線確定→車庫→列車生成→走行・停車→QuickSave→再起動Continue」を最初から最後まで通す |
| 時間スケール | **未解決**。1xでも約4.8秒でゲーム内1年進む一方、昼夜時計は現実1秒でゲーム120秒しか進まず、カレンダーと時刻が不一致。20 Hz simulation tick、8 ticks/month、列車runtimeの物理時間も同じtickへ混在 | wall clock、表示時刻、経済calendar、車両物理を分離。固定tick testで換算を検証し、実時間1倍からSC4 Cheetah相当までを短いGUI captureで確認 |
| Autosave | `8ab02a0`でevent historyを最新256件へ制限し、失敗時の毎tick再試行・ログ連打を修正。自動試験済み | 現HEADで60分soakとQuickSave/Continueを実施し、保存失敗・ログstormがないことを確認 |
| 60 fps | `e71265a`時点のactive-rail fixtureはnon-capture max 15.7340 ms、16.67 ms超過0、全gate pass。`a3bc221`時点の3-runもmax 12.8751 / 14.0232 / 12.9003 msでpass | 最新2commit後の現HEADでstrict 3-run。単一fixtureの合格を全ゲーム状況の絶対保証とは呼ばない |
| Screenshot quality | Renderer基盤は大きく進んだが、Steam掲載画像としての総合目視合格、撮影専用都市、5枚の最終構図は未完 | Lighting、Material、Terrain、Road、UI、Cameraを同一sceneで調整し、最低5枚を採用判定 |
- 8/24まではScreenshot P0をDemo P0より優先する。Rail E2E、time scale、60-minute soakはScreenshot撮影を阻害する場合のみ先行し、それ以外は撮影後へ延期する。

## 今回までに完了したこと

### Asset / Station / Train

- [x] Asset documentのstable UUID、immutable revision、Save / Load / Publish、published catalog永続化
- [x] Project schema v5、`.massetproj` Save / Load、旧version 2 / 3 / 4 / published revision読込互換
- [x] Box / Plane / Cylinder、複数Object、選択 / 複製 / 削除、XYZ数値編集、1D / 2D / 3D Array
- [x] Boxの側面 / 屋根 / 底面Material、Base Color、Reflection、Roughness、Emission、建物TextureのPreview sampling
- [x] Missing Texture、不正寸法、Material index、Array上限をBuild前に拒否し、Object / Instance / Vertex / Triangle / Material数を表示
- [x] AI向け`metroplex_asset_cli`。versioned JSON batchからNew / Patch / Validate / Buildでき、未知field・重複key・不正参照をatomicに拒否
- [~] OBJ preview/import、Texture参照、size、ground offset、orientation、metadata。OBJはProject root fieldの互換経路で、Imported Mesh Object化は未完
- [x] Asset Builderのform同期を修正し、`New Asset → Save → Publish → Generate Station`を実UIで確認
- [x] data-drivenな2面2線地上駅presetと、配置駅ごとのimmutable Asset revision binding
- [x] 駅ごとの実Rail topology: 2 tracks、4 station ports、2 platform stop nodes
- [x] 駅Assetの二重描画、向き、寸法不一致、同期OBJ読込を修正し、事前primeとfailure-safe fallbackを実装
- [x] E233系0番台相当の架空10両6M4T preset、固定tick走行core、停車・折返し、動的train overlay
- [x] 列車Asset revisionをRail Save v4へ保存し、v1-v3 migrationとcity load後の列車再構築を実装
- [~] 基本primitive生成、複数primitive編集、Array、公開後world配置は実装。Viewport選択 / axis gizmoと撮影用建物量産の受入は未完
- [ ] GLB / glTF / FBXの実runtime importer。現状はpath/metadata contractのみで、実描画はOBJ中心
- [ ] 自由構成Station Builder、高架・地下・複層・多数ホーム・コンコース・出入口
- [ ] 一般的なTrain Builder UI、複数編成管理、信号・進路予約・ダイヤ

### Railway construction / service

- [~] 線路らしいrail / sleeper / ballast描画、直線・自動曲線・manual curve preview、右クリック取消 — 実装済み、現HEADの曲線・斜め接続UI再受入待ち
- [~] 駅portを優先する磁気snap、斜め接続、paired double-track approach、atomic build / rollback — code/unit済み、現HEADの最終route E2E待ち
- [~] 色付きplatform stop、線路に沿うroute overlay、複数停車点を持つtransactional line draft — code/unit済み、現HEADの2停車点Confirm待ち
- [~] platform stop selectionの永続化と、選択番線を使う列車runtime — code/unit済み、実UI再確認待ち
- [~] 物理接続済みdepot、service/train binding、active train fixture benchmark — fixture合格、実UI再確認待ち
- [ ] 最終実UI E2E。`78ac6d2`後のroute confirm、train生成・走行、Save/再起動復元は未確認

### Terrain / Tunnel / Performance

- [x] Tunnel cutoutを道路state/edit generationでcacheし、terrain streamingごとの全道路再構築を除去
- [x] Terrain LODを旧layout保持のstaging build + atomic swapへ変更
- [x] Road LOD / overview prewarm、allocation pacing、512 MiB cap、capture計測分離
- [x] Close viewのterrain height sample memo、moving trainをstatic rail meshからdynamic overlayへ分離
- [x] fixed simulation phase計測を追加し、同期fiscal log I/O spikeを除去
- [x] unchanged utility solveのdeterministic cadence再利用
- [x] authored建物meshをroad / zoning / facility / rail / cursor previewから分離。年齢・入居率等を除外したvisual revisionと16段階の建設進捗で、pointer移動・通常simulation tickごとの街全体mesh再生成 / CPU copy / GPU uploadを除去
- [ ] 地上/地下view切替、Tunnel入口、Terrain干渉、編集後再生成の現HEAD実UI総合回帰
- [ ] 最新HEAD strict 3-run、60分soak、大都市・大量列車fixture

### Save / UI truthfulness

- [x] Station / Train builder artifactのstrict transactional persistence、deterministic bytes、bounded input
- [x] Rail section migration、platform stops、station Asset binding、generated train Asset revisionを保存
- [x] Web UIの楽観的Save/Load成功toastを除去し、native結果を唯一の通知に変更
- [x] 下部需要バーと上部12状態をnative snapshotへ接続し、固定の飾り数値を除去
- [x] 統計の人口 / 年齢3区分 / 就業 / 混雑 / 鉄道旅客 / 資金 / 収支 / 都市総生産 / 用途別地価指数をbounded historyへ接続。シミュレーション値のない気温は統計候補から除外
- [x] 統計へ住宅 / 商業 / 工業 / オフィス別のゾーン合計・予定parcel・完成物件、および用途別の求人・雇用済み系列を追加。C / I / Oは完成建物容量と実雇用へ接続し、未実装の住宅内就業は0として明示
- [x] 統計へ失業率、労働力 / 就業者 / 失業者 / 求人総数 / 空き求人、住宅容量 / 入居戸数 / 空室率、R / C / I / O需要、歳入 / 歳出を追加し、native bounded historyと複数系列切替へ接続。正確な年月を保つ12/36/60/120か月・全履歴表示、符号付き自動scale、hover値、クリック固定の比較基準、全表示系列の絶対・相対差分、最新値カード、履歴なし表示まで実装。単一自治体の現仕様では範囲を「全市」と明示し、架空の地区選択は置かない
- [x] Chronology section v4で年齢3区分・都市総生産・用途別地価指数、税率4用途と消防 / 警察 / 医療 / 教育予算の決定値・実効値に加え、消防 / 警察サービス・健康・人的資本・治安成果を追記。v1/v2/v3のmetric番号を維持し、旧履歴では新系列を未収録として扱って偽の0系列を描かない
- [x] 住民コホートの労働力と完成建物の雇用済み枠を単一の都市雇用配分へ統合し、`就業者 > 労働人口`と固定的な失業率収束を解消。通勤需要も同じ住民就業者を使用する
- [x] 住宅容量 / 入居戸数 / 空室率を完成Parcel容量と実世帯数へ統一し、建物表示の入居率も実住宅・求人市場の空室率へ追従させる
- [x] 固定420トリップの道路割当を除去し、人口・職場・貨物から生成したODを渋滞、道路表示、アクセシビリティ、都市イベントへ接続する
- [x] 商業 / 工業 / オフィスの土地利用容量と課税基礎を完成Parcel建物の求人容量へ同期し、旧Building Developmentとの二重建設進行を停止する
- [x] ゾーニング統計の合計 / 予定 / 完成をすべてparcel単位へ統一し、需要詳細のインフラ不足・ゾーン不足をlive値へ接続する
- [x] 「需要」を実態に合わせて「開発圧力」へ改称し、選択用途別の現在の保留理由・圧力 / 建設基準 / 空室率を表示。住宅へ商業・工業・オフィスの空き床ペナルティが混入する不具合を修正し、用途別空室率と保留理由を履歴グラフへ追加
- [~] GameSessionイベントの需要 / 輸出 / 失業補正をAggregate Economyへ適用し、同種イベントへ96 tickの再通知cooldownを追加。工事費 / 維持費補正と難易度倍率の全面接続は残る
- [x] 統計の表示期間を12か月 / 3年 / 5年 / 10年 / 全履歴から切替可能にし、native snapshotの直近12件固定切捨てを除去。負の財政値を0線付きの適正な縦軸範囲へ表示
- [x] 財政の実収支・内訳・準備金・債務・財政ストレスを表示し、住宅 / 商業 / 工業 / オフィス税率を`SetTaxRateCommand`へ接続。消防 / 警察 / 医療 / 教育予算も`SetFundingCommand`へ接続し、全政策を月次50%の決定値 / 実効値へ分離。税収・サービス費・施設能力、履歴グラフの変更注釈、Advisorの原因診断、保存 / 読込へ接続
- [x] 都市経営betaとして用途別の実効税負担をAggregate Economyの住宅コホート・商業 / 工業 / オフィス企業へ接続。消防 / 警察の供給実績から永続的な治安成果を蓄積し、健康・人的資本とともに生産性、住宅、移住、開発、地価へ反映。政策成果5系列、数値付きAdvisor、60か月の無策 / 高税率 / 予算削減 / サービス投資シナリオを追加
- [x] City Feed / Advisor / Tutorial / ポーズメニュー / Asset Builderを共通ローカライズ層へ接続し、日本語既定のままSettingsから英語へ即時切替・保存可能にする。翻訳済み表示文字列をzone / facility / terrain / rail command判定へ使わないsemantic source復元も追加
- [x] 通常プレイのポーズメニューをWebViewへ一本化。Esc / 右上設定 / 背景クリック / 再開をnative snapshotの`pauseMenuOpen`で同期し、設定・終了確認が旧native modalを二重起動しないよう分離。WebView2 unavailable時のみnative PauseMenuへfallback
- [~] Settingsは表示言語のみ接続済み。公共サービス4部門の予算は接続済みだが、道路 / 上下水道などの個別維持費、債券操作、Load、MOD管理、その他設定は未接続。UIは準備中表示または操作無効化済み
- [x] GameSession event history overflowとAutosave failure stormを修正
- [ ] 最終実UIでQuickSave → 終了 → Continueを再検証

### Validation record

- [x] 2026-09-01 200Kを50Kの数値差し替えから独立した地域都市profileへ更新。32x32 block / 9 chunk、中心駅CBD・東西副都心・交通沿線中密度・外縁低層を持つ1,822棟、1,386道路、13高層、366空地、20万人住宅容量 / 13.6万人雇用容量を生成し、物理契約違反を全て0に固定。完成建物の都市全体住宅容量で移住受入を制限し、600-frame warmup後も人口200,000を維持。通常performance captureを本来のheadless経路へ戻し、必須`web-ui-release` build、専用fixture test、200K verifier（396.771 fps、1% low 64.484 fps、CPU 0.932 ms、GPU 1.590 ms）に成功。`out/store_capture/suite_v257_200k_regional_city`へ決定論的1920x1080 City / Overviewを採用し、Heroの反復SHA-256一致を確認
- [x] 2026-09-01 都市経営betaとして用途別税負担、実効公共予算、治安 / 健康 / 人的資本成果を企業・住宅・移住・開発・地価へ接続し、政策成果5系列、数値付きAdvisor、Chronology v4 / Economy v3 / Land Value v3 / Outcomes v2保存、決定論的60か月比較シナリオを追加。`verify_head.bat quick`で必須`web-ui-release`全target build、配布Web UI verifier、全CTest 22 / 22、決定論的50K probe（人口50,354、1,085物件、219空地、34,000求人、656道路、166.418 fps）成功
- [x] 2026-09-01 都市経営alphaとして用途別税率と公共サービス4部門予算を決定値 / 実効値へ分離し、月次50%の遅延効果、税収 / 支出 / 施設能力、Advisor原因診断、政策履歴 / 注釈、Municipal Finance v3 / Chronology v3保存へ接続。`verify_head.bat quick`で`web-ui-release`全target build、Web UI verifier、全CTest 22 / 22、決定論的50K probe（人口50,353、1,085物件、34,000求人、656道路、174.831 fps）成功。配布ステージの実ブラウザで政策グラフ8系列と公共サービス予算4スライダーを確認
- [x] 2026-08-26 正規Windows入口`build.bat`、現HEAD検証`verify_head.bat`、機械可読summary、運用引継ぎ`DEVELOPMENT_HANDOFF.md`を追加。検証が検出した労働参加率急変後のLOD経済不変条件を修正し、回帰testを追加。`web-ui-release`全target build、Web UI verifier、全CTest 20 / 20、通常プレイ可能な50,000人fixture probe（人口50,248、1,024物件、34,000求人、2,112道路、62.8 fps）を確認
- [x] 2026-08-21現HEADの`web-ui-release`全target build成功
- [x] 全CTest 20 / 20成功。`asset-builder` labelは3 / 3成功（JSON Command CLI testを追加）
- [x] `metroplex_asset_station_train_tests`のlambda戻り値compile回帰を修正
- [x] DX12 smoke、WebView inline script構文検査、実WebViewのNew → Array 5 → Preview → Save → Build成功
- [x] `8ab02a0` / `78ac6d2`の独立read-only reviewでP0/P1指摘なし
- [x] 2026-08-22 UI truthfulness更新後の`web-ui-release` build、Web UI semantic verifier、DX12 smoke成功
- [x] 2026-08-23 初回住宅bootstrap、人口0 civic通知抑制、ゾーニング拒否理由表示後の`web-ui-release` build、全CTest 20 / 20、Web UI script構文検査成功
- [x] 2026-08-23 人口・雇用・住宅・交通の権威データ統合後に`web-ui-release` build、全CTest 20 / 20成功。50,000人 / 1,024物件benchmarkはsteady 564 fps（1% low 80.9 fps）、一斉建設456 fps（1% low 49.8 fps）
- [x] 2026-08-23 開発圧力診断・用途別空室率・保留理由履歴追加後に`web-ui-release` build、全CTest 20 / 20、Web UI verifier成功。50,000人benchmarkはsteady 558 fps（1% low 82.8 fps）、一斉建設520 fps（1% low 59.0 fps）
- [x] 2026-08-24 密度別parcel間口（低8m / 中12m / 高・特化18m）、高密度8棟の幅広podium / wing構成、旧セーブの占有区画保護とfootprint再fit後に`web-ui-release`全target build、全CTest 20 / 20、Web UI verifier、固定45度の昼夜建物capture成功。50,000人benchmarkはsteady 544 fps（1% low 72.3 fps）、一斉建設466 fps（1% low 57.1 fps）。一斉建設のstrict 60 fps lowは未達のためperformance 3-run課題は継続
- [x] 2026-08-24 代表車両 / 歩行者、軽量FXAA、建物寸法・色差、用途別敷地小物、入口 / 道路灯の夜間局所照明、permit cohortによる着工分散後に`web-ui-release`全target build、全CTest 20 / 20、Web UI verifier、固定45度の昼夜12枚capture成功。50,000人benchmarkはsteady 542.9 fps（1% low 82.2 fps）、同期建設負荷484.9 fps（1% low 56.8 fps）
- [x] 2026-08-24 代表車両の逆方向車線符号、同一平面の車体重複を修正し、道路灯の照射場を車体 / 歩行者へ接続。建物variation seedを全面hashし、4段階の高さと4種の屋上輪郭を追加。`web-ui-release`全target build、全CTest 20 / 20、固定45度の昼夜12枚capture成功。50,000人benchmarkはsteady 502.7 fps（1% low 78.2 fps）、同期建設負荷438.4 fps（1% low 54.3 fps）。同期建設のstrict 60 fps lowは未達のためperformance 3-run課題は継続
- [x] 2026-08-24 国土地理院の標高タイルをoffline national LODへ変換し、北海道から沖縄までを収める日本全国夜景showcaseを実装。個別建物を描かず都市圏・幹線回廊の決定的な集約光へ置換し、UI-free 1920 x 1080 PNGを`web-ui-release`の実rendererで自動生成。East Asia guard band、実標高・法線による森林 / 平野 / 高地色と山岳hillshade、海岸浅瀬を追加し、航空写真調の地形と境界のない構図へ改善。実航空写真 / 実土地被覆ではないことを明記。DEM再生成SHA-256 `62AF7FA3...D202F46`、2回のDX12 capture SHA-256 `0023AE24...FC599`一致、全target build、全CTest 20 / 20を確認
- [x] 2026-08-25 日本語 / 英語UI切替、locale保存、動的UI再翻訳、semantic command非依存化後の`web-ui-release`全target build、Web UI verifier、全CTest 20 / 20、localization runtime往復検査成功
- [x] 5万人 / 1,024物件fixtureを通常WebView UIで遊べる`--play-city=50000`と`scripts/play_city_50000.bat`を追加。R/C/I/O=70/10/10/10、約34,000求人、初期utility / civic / freight余力、$5M資金を持たせ、既存performance fixtureの固定条件とは分離
- [ ] 現HEADのperformance 3-runと60分soak

主な直近commit:

| Commit | 内容 |
|---|---|
| `78ac6d2` | 駅port snapをauthoritative化し、見た目だけのnear-miss接続を防止 |
| `8ab02a0` | Session historyをbounded化し、失敗Autosaveへbackoffを追加 |
| `e71265a` | 生成列車をcity load後もimmutable Asset revisionから復元 |
| `a3bc221` / `6a634f8` | 駅Asset decoratorをrender前にprimeし、安全な描画へ変更 |
| `91e6d86` / `9c8f4a7` | fixed tickの同期log spike除去とsimulation phase計測 |
| `56d385c` | 動く列車をstatic rail meshから小型dynamic overlayへ分離 |
| `2cdc5d5` / `2629364` / `5ebf20a` | Terrain LODを段階生成し、1 refreshの仕事量を制限 |
| `5d904df` / `efa0c41` | 番線別stopの保存とruntime運行 |
| `4e03dee` / `5402cbe` | paired station port topologyと複線接続 |
| `3e080d7` | Asset Builder formとnative payloadの同期修正 |

---

# Phase 1 — Screenshot Build（Deadline: 8/24）

## 1. Asset Builder — screenshot-ready

Screenshot用Assetを短時間で反復制作できる状態を目標とする。現在は「単一OBJを数値調整し、Save / Publish / Previewして駅・列車presetへ渡す」vertical sliceまで到達している。長期製品仕様とPhase 1の境界は `Instruction.md` 0章を正とする。

### Branch / integration policy

- base: `codex/metroplex-builders-vertical-slice` (`d7c4626`)
- work: `codex/asset-builder-phase1`
- 既存vertical slice branchは比較・rollback用に固定し、Phase 1実装を直接積まない
- Rail、Terrain、performance等の無関係な修正を同じcommitへ混ぜない
- commitは `test baseline → project schema → primitives/array → material → compiler/preview → UI/E2E` の単位に分ける
- `web-ui-release` buildと関連testがgreenでないcommitをPhase 1完了候補にしない
- merge前に未追跡素材の出所、ライセンス、配置先を確認し、必要なAssetだけを明示的に追加する

### P0-0 — Baselineをgreenに戻す

- [x] `metroplex_asset_station_train_tests`のcompile errorを修正する
- [x] Asset Builder関連testを`asset-builder` CTest labelで一括実行できるようにする
- [x] 現HEADの`web-ui-release` build成功、全CTest 20 / 20成功（2026-08-22、8.90秒）

### P0-1 — 編集ProjectとRuntime Assetを分離する

- [x] stable UUID、immutable revision、transactional serialization、published catalog
- [~] `.massetproj`を編集Projectとするschema v5を実装。Runtimeは既存互換の`.mplxasset`のため、最終`.masset`命名への移行は未完
- [x] `New / Save / Save As / Load`をProjectに実装し、起動時にdraft directoryをAsset Browserへ復元する
- [x] document version 2 / 3と`.mplxasset` published revisionの読込互換test
- [x] UIと`metroplex_asset_cli`が共通`validate` / `save_document` / `PublishedAssetCatalog::publish` / `encode_runtime`を使用するCompiler Interfaceを確立

### P0-2 — 都市Assetを組み立てる最小Geometry authoring

- [x] Box / Plane / CylinderをObjectとして生成する
- [x] 1 Projectに複数Objectを保持し、一覧選択、複製、削除できるようにする
- [x] ObjectごとのPosition / Rotation / DimensionsをXYZ数値編集できるようにする
- [ ] Viewportで選択とaxis-constrained Moveを実装する。完全なRotate / Scale gizmoはPhase 1後へ送る
- [x] XYZ Arrayをinstanceとして保持し、count / spacingを再編集できるようにする
- [~] OBJ import / previewは実装済み。Imported Mesh ObjectとしてProjectへ統合する

### P0-3 — 撮影に使えるMaterial

- [~] Reflection / Roughness / Emissionのdataと限定Preview反映は実装済み
- [~] Facade / Roof / Foundationの3 MaterialとBox 6面割当を実装。任意Materialの作成 / 複製 / 削除は未完
- [x] Base Color、Reflection、Roughness、EmissionをProject / Runtimeへ保持しPreviewへ反映
- [x] Texture参照をPreviewとBuild後Runtime documentで共有し、Building texture arrayからsamplingする
- [x] Schema v5へAlpha Mask / cutoff / double-sidedを追加し、`iron_fence`をdepth-writing CutoutとしてPreview / Runtimeへ保持する
- [~] Missing Textureと不正Material値をValidation ERRORとしてBuild拒否。WARNING分類は未完

### P0-4 — Validation / Build / Preview

- [~] Runtime内OBJ Preview、Publish、revision解決は実装済み
- [~] Asset Type、Triangles、Vertices、Materials、InstancesをProject / UIへ追加。明示的なsource dependency一覧は未完
- [~] ERRORがある場合にBuildを拒否する。WARNINGとの表示分離は未完
- [~] immutable Runtime revisionをBuildして同じRuntime rendererへ再読込するE2Eを実装。出力拡張子は互換`.mplxasset`のまま
- [ ] Day / Night Previewを切り替え、Emissionを確認できるようにする
- [~] Asset BrowserへProjectのName / TypeとBuilt revisionを表示。modified timeは未完

### P0-5 — Phase 1 acceptance

- [~] 実UIでBoxのY Array count 5をPreviewし、1 Object / 5 Instances / 120 Vertices / 60 TrianglesをSave・Build済み。階間spacingを含む撮影用完成形の目視は未完
- [ ] Box / Plane / CylinderからStation ComponentとPropを各1件作成する
- [ ] OBJを1件Importし、MaterialとTextureがPreviewへ反映されることを確認する
- [~] Save / Loadのschema roundtrip testと起動時Project列挙は通過。実UIの終了→再起動→Load目視は未完
- [~] Validation → immutable Runtime Build → Runtime Previewを実UIで通過し、意図的なERROR拒否はunit testで確認。拡張子`.masset`移行は未完
- [ ] Building / Station Component / Propを同一Preview SceneでDay / Night確認する
- [x] `web-ui-release` build、Asset Builder test 2 / 2、全CTest 19 / 19がgreen。実UIでNew → Array 5 → Preview → Save → Buildを約3分で確認

**Phase 1完了条件:** 上記P0-0〜P0-5がすべて`[x]`であり、外部DCCなしでBuilding / Station Component / Propを作成・再編集・Buildできること。

### Phase 1後へ送るもの

- `MetroplexAssetBuilder.exe`としての独立hosting
- GLB / glTF / FBXの実Runtime importer
- Face Material Paint、Texture Paint、Vertex / Edge / Face編集
- 完全な3軸Move / Rotate / Scale gizmoと任意parenting
- Attachment Point、Collision、LOD、Thumbnail自動生成
- 任意AssetのWorld Save永続配置
- 自由構成Station Builderと一般Train Builder UI

### Phase 1直後 — authored BuildingをGrowableへ接続する

Asset Builderの完成品を、住宅 / 商業 / 工業 / オフィスの自動建設へ使用する最初の縦切り。Phase 1のauthoring受入とは分離し、まず単一区画内の建て替えを完成させる。小建物をmeshとして合成・引き伸ばすのではなく、同じ敷地に適合する上位Assetへ交換する。

- [x] Schema v4 Building metadataへ用途、low / medium / high、建物level、完全lot footprint、道路正面、許容scale範囲を追加。収容力や税収はsimulationを正とする
- [x] Built-inとuser-published `(UUID, revision)`を列挙し、parcel寸法、用途、密度、level、theme、deterministic seedから候補を選ぶ`GrowableBuildingCatalog`を実装
- [x] `Vacant → UnderConstruction → Active`で選択Assetを表示し、建設中は進捗に応じて伸びる共通proxyを表示
- [x] level upはbuilding identityとparcelを維持したまま上位Assetへ建て替え、許容scale外のAssetを拒否
- [x] `.mplxbuild` v2の独立binding表へ選択済みAsset revisionとscaleを保存し、v1をbindingなしでmigration
- [x] authored Assetが不足・破損している場合は既存procedural buildingへfallbackし、都市成長を停止させない
- [x] 住宅8 / 商業7 / 工業7 / オフィス8の計30棟でlow / medium / highを各2件以上cover。更地、建設、同一ID level up、save/load、全30 preview compile、DX12 smokeを自動確認（全CTest 20 / 20）

#### Player-facing Growable bridge

New Gameとプレイヤーの道路・ゾーン操作へ接続したvertical slice。固定tickのlogic/text gateは合格済み。画像artifactと短い実UI E2Eが残るため、visual受入完了とはまだ扱わない。

- [x] New Game reset後にparcel formation stateを再初期化し、空のまま固定しない
- [x] 道路作成・削除、Undo / Redo、ゾーン作成・消去から再形成し、実際の道路正面へ4–8m間口 × 10m奥行のparcelを形成する
- [x] 道路segmentごとにgrid位相を再始動せず、正規化した道路方向と共有1m latticeへcell中心を投影してsegment境界のずれを除去する
- [~] zone用途、道路接続、minimum lot、utility policy、実terrain slope / water exclusionをparcelへ投影し、人工的な`chunk_index % BuildingUseCount`用途割当を製品経路から除去。zone密度上限のparcel投影は残る
- [x] Standard開始時に全chunkへ接続したスターター電力、上水源・浄水、下水処理を各1基用意し、通常UIだけで最初の住宅が成立する
- [x] 表示terrain外側のparcelを捨てず最寄りaggregate chunkへ割り当て、明示zoneは都市全体で最大の別用途需要ではなく自身の用途を評価する。人口・建物とも0の場合は、道路と電力・上下水を必須のまま需要・最低地価を越えて最初の住宅1棟だけを着工し、以後は通常判定へ戻す
- [x] ゾーニング時の道路沿い候補gridをcursor周辺限定から全道路cacheへ変更し、標準奥行を10m、上限を12mにする
- [x] プレイヤーのzone paintをcell単位の単一値にし、別用途・別密度の再塗装は積層ではなく置換、同一塗装の連打は冪等にする。再塗装時は旧版の完全一致layerも1件へ畳み込む
- [x] 石油発電所、給水塔、下水処理場を管線toolから分離し、道路接続・衝突・資金を判定する半透明のbundled Asset配置previewと実utility capacityへ接続する。Phase 1では配置nodeを最寄りaggregate service nodeへ自動接続する
- [x] 石炭 / 石油 / 原子力 / メガソーラー / 風車 / 給水塔 / 揚水ポンプ / 下水ポンプ / 下水処理 / 埋立地 / 焼却場の11 ProjectをAI Commandから再生成可能にする
- [x] City Feedの固定demo記事を除去し、建設結果、Advisor診断、News Feedを重要度filter、badge、詳細記事、toastへ接続する。live toastも対応記事を開き、人口も床面積も0の都市ではutility capacity incidentを発生させない
- [x] 写真由来の不透明utility材は最粗mipの平均色で描画し、カメラ移動時の側面micro-grainを抑制する。窓とalpha mask fenceは必要なdetailを維持する
- [x] 集約道路flowから決定論的かつ上限付きの車・トラック・歩行者を描画する。個別AIやsave entityは作らず、交通量0では表示しない
- [x] 建物ごとに小幅な高さ・色差を与え、用途別の基礎、入口、植栽、搬入口、工事資材を同一authored meshへ追加して画一的な更地感を抑える
- [x] 大規模な一括ゾーニングは1更新あたり2–8件、4 permit cohortへ決定論的に分散し、初回住宅bootstrapを妨げず建設開始の一斉波を抑える
- [x] World Save v17へparcel/building lifecycle、同一building identity、選択Asset revisionを格納し、v14–16は道路・zoneから再構築する互換経路を維持する
- [x] 完成した商業 / 工業 / オフィス建物の用途別収容力を実求人枠としてAggregate Economyへ渡し、都市全体の労働力を住宅chunk外の職場にも配分する。建設中・廃墟・解体済みは求人に含めず、就業履歴は充足済み求人から生成する
- [x] 1人単位の外部転入を累積人口構成へ丸め、転入者が全員非就労年齢になる問題を修正。旧セーブの特徴的なall-senior aggregateは読み込み時に補正し、人口→労働力→C / I / O雇用を接続する
- [x] development countsとrejection reasonをWeb UI snapshotへ、固定scenario結果をJSON textとして公開する。ゾーニングUIに直近の主拒否理由とzone / 接道 / parcel / 建設中の実数を日本語表示し、人口0では住民向け公共サービス不足を緊急通知しない
- [~] `road → residential zone → under construction → active authored building`を固定tickで実行するlogic/text testは合格。固定cameraの3 screenshot自動出力は未実装

**この縦切りでは実装しない:** 隣接する既存parcelの買収・統合、居住者補償、複雑な不整形敷地、建物mesh同士の結合。

### Growable接続後 — SC4型Parcel Assembly

需要、地価、用途、道路接続、再開発hysteresisを満たす隣接parcelを一つの`DevelopmentSite`として扱い、既存建物を解体して大型Assetへ建て替える。将来の統合に備え、Asset選択APIは単一`parcel_id`ではなく敷地geometryを入力にし、buildingとparcelの所有関係をselectorへ埋め込まない。

- [ ] 複数parcel参照、統合footprint、道路正面、世代を持つ`DevelopmentSite`を追加する
- [ ] 同一用途の隣接parcelを決定論的に探索し、保護建物、道路非接続、急斜面、統合cost超過を拒否する
- [ ] `Active → RedevelopmentCandidate → acquisition / demolition → UnderConstruction → Active`を実装する
- [ ] 統合・分割後もparcel / buildingのstale referenceが復活しないgeneration規則とsave migrationを追加する
- [ ] 小規模住宅群から中層・大型住宅へ統合再開発するE2E fixtureを追加する

## 2. Rendering / Visual Improvement

実装の有無とSteam掲載品質を分けて追跡する。技術基盤は存在するが、最後は同一sceneで総合目視判定する。

- [x] Directional shadow + PCF基盤
- [x] Half-resolution SSAO基盤
- [x] Anti-Aliasing — tone-map前の軽量FXAAを実装
- [~] Bloom — tone-map内の限定的なhighlight bloomのみ。本格的な多段blurは未実装
- [x] HDR / ACES Tonemapping基盤
- [x] Exposure基盤
- [~] Reflection — 廉価specular基盤から品質を引き上げる
- [~] Emission — 建物窓、商業 / オフィス入口、道路灯の局所照明は接続。station/trainを含む夜景の統一は未完
- [x] Atmospheric / Distance Fog基盤
- [x] Day / Night Lighting基盤
- [~] Material表現改善
- [~] Terrain品質改善 — fixed fixtureとstreaming correctnessは合格、撮影scene目視は未完
- [~] Road / Terrain Z-fighting — fixed scene修正済み、全scene確認待ち
- [~] 道路表面・マーキング改善
- [~] 遠景LOD — staging/benchmark済み、Screenshot City目視待ち
- [ ] 色調・コントラストの全scene統一
- [ ] **Lighting + Shadow + AO + Material + Tonemappingの総合Steam品質合格**

## 3. GUI Visual Overhaul

WebViewのアイコンHUD、bottom bar、tooltip、font fallback、panel hierarchyは既にある。一方、Asset Builder等には開発UI感が残り、Steam掲載品質の受入は未完。

- [~] 開発ツール的な外観を除去
- [x] 3D viewportを優先した基本layout
- [~] 常時表示テキストを削減
- [x] アイコン中心navigation基盤
- [~] Hover / Tooltipで詳細情報表示
- [x] Typography / Font fallback基盤
- [x] Icon style基盤
- [x] Panel spacing / hierarchy基盤
- [x] Bottom bar / City statusの基本整理
- [~] UI scale / readability確認
- [ ] **UI表示状態でSteam Screenshot品質に合格**

## 4. Railway — Screenshot scope + bounded playable slice

旧方針は「VISUAL ONLY」だったが、ユーザーの「遊べるようになるまで」の指示により、駅→線路→路線→車庫→列車→Save/Loadの限定vertical sliceを前倒しした。既存sliceは捨てずにP0を閉じる。一方、乗客・運賃・ダイヤ・信号等へは8/24まで拡張しない。

- [x] Track / ballast / sleeper / rail visual
- [ ] Overhead wire / pole等の最終visual
- [x] 2面2線platform visual
- [~] Station visual — 固定2面2線presetは実装済み、撮影品質調整待ち
- [x] 単純直方体10両編成visual
- [~] Trainを線路上へ配置・移動 — runtimeとbenchmarkは合格、最終実UI E2E待ち
- [ ] Curve上で各車両が自然に追従 — 現在は編成全体が単一pose/heading
- [~] 地上 / 高架線の都市景観 — mode基盤あり、最終景観確認待ち
- [ ] 最終playable E2EとSave/Continue確認

### Demo Phaseへ送るもの

- Passenger demand、boarding / alighting、fare
- Local / Rapid / Expressの製品UI、timetable、headway
- Signal、path reservation、overtaking / passing
- 大規模fleet管理、cargo rail、Train AIの高度化

## 5. Screenshot Camera

- [~] Free camera相当のorbit / pan / zoom / pitch
- [ ] FOV調整
- [x] Camera高度・角度のsanitization
- [ ] UI Hide
- [ ] Player向けScreenshot mode
- [~] 遠景描画確認 — fixed benchmarkのみ
- [~] 最大zoom-out時の品質確認 — fixed benchmarkのみ
- [ ] 高解像度撮影確認

Benchmark用BMP captureは存在するが、Player向けScreenshot modeの代替とはみなさない。

## 6. Screenshot City

撮影専用Saveを作成する。

- [ ] 大都市圏俯瞰
- [ ] 高密度都心
- [ ] 中密度市街地
- [ ] 郊外住宅地
- [ ] 幹線道路
- [ ] 立体交差
- [ ] 鉄道幹線
- [ ] 駅周辺
- [ ] 都市・道路・鉄道が一体化した景観
- [ ] 最低5種類のSteam Screenshotを撮影・採用判定

---

# Phase 2 — Demo

Core City Simulationには既存vertical sliceがあるが、以下はDemo品質、長時間安定性、UXまで含む完了条件とする。

## Core City Simulation

- [~] Road construction — 基盤実装済み、Demo受入待ち
- [~] Zoning / Residential / Commercial / Industrial / Office
- [~] Building growth
- [~] Population / Employment / Demand
- [~] Economy / City finance — 時間scaleとbalance待ち
- [~] Traffic assignment / Congestion / Commute
- [~] Standard of Living
- [~] Save / Load — versioned基盤と自動試験あり、長時間実UI E2E待ち

## Railway Simulation

- [x] Track network vertical slice
- [x] 2面2線Station placement vertical slice
- [~] Train Builder — 10両preset/document/runtimeは実装済み、一般UI未完
- [~] Route creation — transactional multi-stop draft実装済み、最終実UI E2E待ち
- [~] Train movement — deterministic coreとbenchmarkは合格、最終実UI E2E待ち
- [~] Passenger demand / Capacity / Travel time / Commute integration — aggregate基盤のみ
- [ ] Boarding / Alighting
- [ ] Fare
- [~] Local / Rapid / Express — enum/pattern基盤のみ
- [ ] Timetable / headway
- [ ] Overtaking / Passing / signal reservation
- [x] Station dwell core
- [~] Rail-road mode choice — aggregate基盤のみ

## Demo UX

- [~] Tutorial基盤
- [~] Tooltips
- [x] Construction feedback基盤
- [x] Heatmap基盤
- [~] Transit information / line management
- [~] Pause / simulation speed — UIは存在、時間scale修正待ち
- [x] Graphics settings基盤
- [x] Audio settings基盤
- [~] Save / Load UI — native結果通知済み、最終E2E待ち

## Demo Stability

- [ ] 60-minute continuous play test
- [~] Save / Load determinism — automated testあり、Rail実UI E2E未完
- [~] Crash fixes
- [~] Memory leak / resource plateau check
- [~] DX12 validation — smoke testあり
- [~] Large-city performance test
- [~] Release-build performance profiling — fixtureあり、現HEAD再測定待ち

---

# Phase 3 — v1.0

- [ ] Station Builder完成
- [ ] Train Builder完成
- [ ] Asset Builder完成
- [ ] Terrain Editor完成
- [ ] Tunnel / Underground完成
- [ ] Public Transport完成
- [ ] Road / Traffic simulation完成
- [ ] Economy完成
- [ ] Population / SoL完成
- [ ] District / Administration完成
- [ ] Ordinance完成
- [ ] Modding完成
- [ ] Steam Workshop ※v1.0対象なら
- [ ] Steam Cloud
- [ ] Localization
- [ ] Accessibility
- [ ] Tutorial完成
- [ ] Performance optimization
- [ ] Release build stabilization

---

# CURRENT EXECUTION ORDER

1. **Asset Builder P0-0** — compile回帰を修正し、`web-ui-release`と全CTestをgreenにする
2. **Asset Builder P0-1** — `.massetproj`、再起動後Load、共有Compiler Interface、`.masset`を確立する
3. **Asset Builder P0-2** — Box / Plane / Cylinder、複数Object、Transform、Duplicate / Arrayを実装する
4. **Asset Builder P0-3** — Object単位Materialと実Texture samplingを完成する
5. **Asset Builder P0-4 / P0-5** — Validation、Build、Day / Night Preview、3 Assetの実UI受入を閉じる
6. **Rendering / Visual Improvement**
7. **GUI Visual Overhaul**
8. **Screenshot Camera / UI Hide / high-resolution capture**
9. **Screenshot Cityを作成し、最低5枚を採用**
10. **8/24 Screenshot Build完成**
11. **Rail final E2E、時間scale、strict 3-run、60-minute soak**
12. **Demo Core / Railway Simulationの未実装部分とDemo Stability**
13. **v1.0 Feature Completion / Release Candidate**

## Critical Rule

8/24までは新しいsimulation scopeを増やさない。Asset Builderは本章P0-0〜P0-5だけを実装し、Phase 1後へ送った項目へ拡張しない。Rail vertical slice、時間scale、soakはScreenshot撮影を直接阻害するregressionだけを先行修正する。

Passenger、運賃、ダイヤ、信号、追越、貨物、巨大駅等の新規拡張はScreenshot Build後へ送る。完成度の低い巨大機能より、実際にゲーム内で通る小さなvertical sliceと撮影品質を優先する。

# METROPLEX DEVELOPMENT TASKS

Codex向け開発タスク。マーケティング作業、Steamworks入力、動画制作等は含めない。

- 最終更新: 2026-08-21
- 基準: `HEAD 78ac6d2`
- 必須ビルド: `web-ui-release`
- 現在の最優先目標: **8/24のSteam Store Screenshot撮影**

## Status rule

- `[x]`: 現HEADで、記載した範囲の実装と受入確認が完了
- `[~]`: 基盤またはvertical sliceは実装済みだが、そのPhaseの完了条件には未到達
- `[ ]`: 未実装、または最終E2E・目視・再計測待ち

実装の存在と製品としての完成を混同しない。自動試験だけ通った機能は、必要な実UI E2Eが終わるまで完了扱いにしない。

---

# CURRENT STATUS

## P0 / Release blockers

| 項目 | 現状 | 次の完了条件 |
|---|---|---|
| Rail vertical slice | 駅Topology、番線port、曲線・複線、路線draft、停車番線、車庫、列車runtime、Rail Save v4まで実装済み。現HEADの実UIではAsset生成、2駅配置、駅番線の認識、平行2線のvisualまで確認。正確なTopology接続はunit test済み | 現HEADで「2停車点→路線確定→車庫→列車生成→走行・停車→QuickSave→再起動Continue」を最初から最後まで通す |
| 時間スケール | **未解決**。1xでも約4.8秒でゲーム内1年進む。20 Hzのsimulation tickと8 ticks/month、および列車runtimeの0.25秒/tickが実時間と不整合 | カレンダー・経済cadence・列車物理時間を分離し、1x/2x/4xを実UIで確認 |
| Autosave | `8ab02a0`でevent historyを最新256件へ制限し、失敗時の毎tick再試行・ログ連打を修正。自動試験済み | 現HEADで60分soakとQuickSave/Continueを実施し、保存失敗・ログstormがないことを確認 |
| 60 fps | `e71265a`時点のactive-rail fixtureはnon-capture max 15.7340 ms、16.67 ms超過0、全gate pass。`a3bc221`時点の3-runもmax 12.8751 / 14.0232 / 12.9003 msでpass | 最新2commit後の現HEADでstrict 3-run。単一fixtureの合格を全ゲーム状況の絶対保証とは呼ばない |
| Screenshot quality | Renderer基盤は大きく進んだが、Steam掲載画像としての総合目視合格、撮影専用都市、5枚の最終構図は未完 | Lighting、Material、Terrain、Road、UI、Cameraを同一sceneで調整し、最低5枚を採用判定 |

## 今回までに完了したこと

### Asset / Station / Train

- [x] Asset documentのstable UUID、immutable revision、Save / Load / Publish、published catalog永続化
- [~] OBJ preview/import、1 Material slot、Texture参照、Reflectivity、Roughness、Emission、size、ground offset、orientation、metadata
- [x] Asset Builderのform同期を修正し、`New Asset → Save → Publish → Generate Station`を実UIで確認
- [x] data-drivenな2面2線地上駅presetと、配置駅ごとのimmutable Asset revision binding
- [x] 駅ごとの実Rail topology: 2 tracks、4 station ports、2 platform stop nodes
- [x] 駅Assetの二重描画、向き、寸法不一致、同期OBJ読込を修正し、事前primeとfailure-safe fallbackを実装
- [x] E233系0番台相当の架空10両6M4T preset、固定tick走行core、停車・折返し、動的train overlay
- [x] 列車Asset revisionをRail Save v4へ保存し、v1-v3 migrationとcity load後の列車再構築を実装
- [ ] 基本primitive生成、複数primitive編集、汎用3D gizmo、任意建物のworld配置、建物量産workflow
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
- [ ] 地上/地下view切替、Tunnel入口、Terrain干渉、編集後再生成の現HEAD実UI総合回帰
- [ ] 最新HEAD strict 3-run、60分soak、大都市・大量列車fixture

### Save / UI truthfulness

- [x] Station / Train builder artifactのstrict transactional persistence、deterministic bytes、bounded input
- [x] Rail section migration、platform stops、station Asset binding、generated train Asset revisionを保存
- [x] Web UIの楽観的Save/Load成功toastを除去し、native結果を唯一の通知に変更
- [x] GameSession event history overflowとAutosave failure stormを修正
- [ ] 最終実UIでQuickSave → 終了 → Continueを再検証

### Validation record

- [x] `web-ui-release` build成功
- [x] CTest **19/19** 成功
- [x] UI icon asset verifyを含むCTest成功
- [x] `8ab02a0` / `78ac6d2`の独立read-only reviewでP0/P1指摘なし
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

Screenshot用Assetを短時間で量産できる状態を目標とする。現在は「単一OBJを調整・保存・Publishし、駅/列車presetへ利用する」vertical sliceまで到達。

- [ ] 基本primitiveの生成・配置・変形
- [ ] 複数primitiveから1 Assetを構成
- [~] Material指定 — 現在は1 slot中心
- [~] Texture指定・編集 — 参照とmetadata保存は実装済み、画像編集と汎用OBJ texture samplingは未完
- [~] Reflection / Roughness等のMaterial parameter — parameterと廉価specular基盤あり
- [~] Emission — parameterと限定runtime反映あり
- [x] Asset保存 / Load / immutable Publish
- [~] RuntimeへのAsset配置 — 駅decoratorと列車preset dependencyは実装済み、任意建物のWorld Save配置は未完
- [ ] 建物を量産できるworkflow
- [~] 建物・駅・鉄道車両・都市小物の共通authoring — 共通document/revision基盤と駅・列車sliceまで実装

**Phase 1完了条件:** 完全な3D DCCではなく、撮影に必要な建物・駅・列車を十分な速度で用意できること。

## 2. Rendering / Visual Improvement

実装の有無とSteam掲載品質を分けて追跡する。技術基盤は存在するが、最後は同一sceneで総合目視判定する。

- [x] Directional shadow + PCF基盤
- [x] Half-resolution SSAO基盤
- [ ] Anti-Aliasing
- [ ] Bloom
- [x] HDR / ACES Tonemapping基盤
- [x] Exposure基盤
- [~] Reflection — 廉価specular基盤から品質を引き上げる
- [~] Emission — station/train/buildingを含む夜景の統一が未完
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

1. **Rail final E2Eを閉じる** — 2 stop、Confirm、depot、train、走行、QuickSave、再起動Continue
2. **時間scaleを修正する** — calendar/economy cadenceとtrain physicsを分離
3. **現HEADでstrict 3-run + 60-minute soak** — Autosave、Save/Load、resource plateauを含む
4. **Asset Builderをscreenshot-readyにする** — 建物量産の最短workflow
5. **Rendering / Visual Improvement**
6. **GUI Visual Overhaul**
7. **Screenshot Camera / UI Hide / high-resolution capture**
8. **Screenshot Cityを作成し、最低5枚を採用**
9. **8/24 Screenshot Build完成**
10. **Demo Core / Railway Simulationの未実装部分**
11. **Demo Stability**
12. **v1.0 Feature Completion / Release Candidate**

## Critical Rule

8/24までは新しいsimulation scopeを増やさない。ただし、すでに前倒し実装したRail vertical sliceのE2E閉鎖、データ消失、crash、Save互換、重大なperformance regression、時間scale異常の修正は例外として行う。

Passenger、運賃、ダイヤ、信号、追越、貨物、巨大駅等の新規拡張はScreenshot Build後へ送る。完成度の低い巨大機能より、実際にゲーム内で通る小さなvertical sliceと撮影品質を優先する。

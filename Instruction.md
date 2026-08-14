# Instruction — Interactive Tutorial System

Metroplex の既存 `GameSession` / `PlayerCommand` / UI / Notification / Advisor / Simulation API を利用して、**実際のゲーム操作によって進行する製品版 Tutorial System** を完成させる。

チュートリアルは単なる説明文のスライドショーではない。

```text
説明
→ プレイヤーが対象操作を行う
→ authoritative command が成功
→ 必要なら simulation 結果を確認
→ step completion
→ 次の説明
```

という interactive tutorial とする。

既存の simulation authority、determinism、save/load continuation、command validation を壊してはならない。

---

# 1. 目的

初めて Metroplex をプレイするユーザーが、外部マニュアルを読まずに最低限以下を理解できること。

1. Camera
2. Road
3. Zoning
4. Electricity
5. Water
6. Sewage
7. Simulation
8. Inspection
9. Data Views
10. Finance
11. Civic Services
12. Rail

Tutorial終了時には、

* カメラを操作できる
* 道路を建設できる
* ゾーニングできる
* 電力・水道・下水を供給できる
* simulation speedを操作できる
* 建物やインフラをInspectできる
* Data Viewから問題を調べられる
* Finance画面を理解できる
* Civic facilityを建設できる
* 鉄道の基本的な建設・運行ができる

状態を目標とする。

---

# 2. 基本原則

## 2.1 Tutorialはsimulation authorityではない

Tutorialはゲーム世界を直接変更してはならない。

禁止:

```text
tutorial → roadを直接追加
tutorial → cashを直接変更
tutorial → zoning stateを直接変更
tutorial → utilityを直接接続
tutorial → rail serviceを直接生成
```

すべて通常の `PlayerCommand` / simulation API を通す。

Tutorialは観測・誘導・進捗管理のみ担当する。

---

## 2.2 UIクリックではなく成功したゲーム操作を優先する

可能な限り、

```text
button clicked
```

ではなく、

```text
PlayerCommand accepted
→ authoritative state changed
```

を completion condition とする。

例:

道路ツールを選択しただけでは Road step を完了しない。

```text
BuildRoadCommand
→ CommandResultCode::Success
```

を確認して完了する。

失敗した建設、キャンセル、previewだけでは進めない。

---

# 3. Tutorial state

既存 `GameSession` の tutorial state を拡張または整理する。

最低限:

```cpp
enum class TutorialStep {
    Camera,
    Road,
    Zoning,
    Electricity,
    Water,
    Sewage,
    Simulation,
    Inspection,
    DataViews,
    Finance,
    Civic,
    Rail,
    Complete
};
```

必要に応じて各大step内部にsubstepを持たせてよい。

例:

```cpp
struct TutorialProgress {
    TutorialStep step;
    uint32_t substep;

    bool active;
    bool completed;
    bool skipped;

    Tick started_tick;
    Tick completed_tick;
};
```

既存型がある場合は不要な重複型を追加せず、既存設計へ統合する。

---

# 4. record_action

既存 `record_action()` の思想を維持する。

Tutorial対象となる意味のある操作を明示的な action として記録する。

例:

```cpp
enum class TutorialAction {
    CameraPan,
    CameraZoom,
    CameraRotate,

    RoadBuilt,
    ZoneApplied,

    ElectricityBuilt,
    WaterBuilt,
    SewageBuilt,

    SimulationStarted,
    SimulationSpeedChanged,

    EntityInspected,
    DataViewOpened,
    FinanceOpened,

    CivicFacilityBuilt,

    RailTrackBuilt,
    RailStationBuilt,
    RailDepotBuilt,
    RailServiceCreated
};
```

必要なら既存 command/event から変換する adapter を設ける。

frame inputをsimulationへ直接混ぜない。

---

# 5. Step 1 — Camera

目的:

プレイヤーが基本カメラ操作を理解する。

最低限確認:

```text
Pan
Zoom
```

可能なら:

```text
Rotate / Orbit
```

を追加。

WASD、中ドラッグ、ホイール等の具体的な入力方法は現在のinput/settings実装から取得し、ハードコードされた嘘の説明を出さない。

Camera操作はsimulation authorityではないため、Tutorial presentation layerから安全に観測してよい。

完了条件例:

```text
pan detected
AND
zoom detected
```

---

# 6. Step 2 — Road

プレイヤーに道路を建設させる。

誘導:

```text
Roads を開く
→ Local Street を選択
→ 始点を指定
→ 終点を指定
```

完了条件:

```text
successful road construction
```

道路preview、始点クリックだけでは完了しない。

建設費不足などでcommandがrejectされた場合は進行しない。

必要ならAdvisor/notificationとは別のTutorial hintとして理由を表示する。

---

# 7. Step 3 — Zoning

住宅 zoning を基本操作として教える。

誘導:

```text
Zoning
→ Residential
→ 道路沿いに範囲指定
```

完了条件:

```text
successful residential zoning command
```

重要:

**zoning ≠ development**

であることをTutorial文章でも明確にする。

ゾーンを塗った瞬間に建物が建つとは説明しない。

需要、道路、utility等の条件によって開発されることを短く説明する。

---

# 8. Step 4 — Electricity

電力供給を教える。

単に発電施設を置くだけで完了させるか、実際のservice状態まで要求するかは既存PowerNetworkの操作体系を調査して決定する。

可能なら二段階:

```text
1. power infrastructure construction success
2. target developed/zoned area becomes electrically reachable/served
```

ただしsimulation進行が必要な場合はプレイヤーを永久に待たせない。

供給成立を待つ場合は、

```text
Waiting for electricity...
```

などの明確な状態を持つ。

coverage と capacity を混同しない。

---

# 9. Step 5 — Water

Water Network の基本建設を教える。

既存UIに従って、

* source
* pipe/link
* connection

等の必要操作を誘導する。

完了条件は既存水道モデルに合わせる。

可能なら、

```text
construction success
→ reachable water supply > 0
```

を確認。

供給容量不足と未接続を区別する。

---

# 10. Step 6 — Sewage

Sewage Networkを教える。

水道と下水を別システムとして理解させる。

可能なら、

```text
generated sewage
→ network reachable
→ treated sewage > 0
```

まで確認する。

既存モデルの

```text
generated = water_delivered * return_fraction
generated = treated + unhandled
```

という契約を変更しない。

---

# 11. Step 7 — Simulation

Pause / 1× / 2× / 4× のsimulation speedを教える。

最低完了条件:

```text
Paused → running
```

または既にrunningなら、

```text
simulation speed changed
```

を確認。

Tutorialのためにsimulation clockを独自実装しない。

既存 `SetSimulationSpeedCommand` を使用する。

短い説明として、

```text
Pause
1×
2×
4×
```

の存在を表示する。

---

# 12. Step 8 — Inspection

プレイヤーにworld entityをInspectさせる。

対象は現在存在するものから選択可能。

例:

```text
Building
Parcel
Road
Utility
```

完了条件:

```text
valid entity selected
→ Inspect read model opened
```

空の地面をクリックしただけでは完了しない。

Inspectの `problem / cause / action` が存在する場合は、

「問題があるものを調べると原因を確認できる」

ことを短く紹介する。

---

# 13. Step 9 — Data Views

最低1つData Viewを開かせる。

推奨:

```text
Electricity
Water
Traffic
Land Value
```

のいずれか。

完了条件:

```text
DataView activated successfully
```

可能なら現在発生している問題に関連したData Viewをsuggestする。

ただしTutorial progressionをsimulationの偶発的な問題発生に依存させない。

---

# 14. Step 10 — Finance

Finance画面を開かせる。

最低限表示する概念:

```text
Revenue
Operating Expenses
Cash
Reserves
Debt
```

税率変更をTutorial必須操作にする必要はない。

初回Tutorialでは、

```text
Finance screen opened
```

で完了してよい。

既存の財政状態を変更しない。

Advisor / NewsがFinance NavigationTargetを持つ場合、その導線との整合性も確認する。

---

# 15. Step 11 — Civic Services

最低1件のCivic Facilityを建設させる。

候補:

```text
Fire
Police
Healthcare
Education
```

現在unlockされている施設を使用する。

完了条件:

```text
successful Civic facility construction
```

説明では必ず、

```text
coverage ≠ capacity
```

をプレイヤー向けの自然な文章で伝える。

例:

「施設が地域に届いていても、利用者が多すぎれば十分なサービスを提供できません。」

---

# 16. Step 12 — Rail

RailはTutorial最大のstepなのでsubstep化する。

最低限:

```text
RailTrack
Station
Depot
Service
```

を扱う。

推奨順序:

```text
Build Track
→ Build Station(s)
→ Build Depot
→ Create Service
→ Service becomes valid
```

既存RailNetworkの制約をそのまま使用する。

Surface trackの勾配制限、接続不成立、Depot未接続等をTutorial側で回避するためにsimulation ruleを緩和してはいけない。

commandがrejectされた場合は理由を表示し、再試行可能にする。

Local / Rapid / Express / Freight の全種類をTutorialで教える必要はない。

初回Tutorialでは基本service一種類でよい。

Service creation成功を最終完了条件とする。

視覚列車の出現はsimulation authorityではないためTutorial completionの必須条件にしない。

---

# 17. Tutorial completion

Rail完了後:

```text
TutorialStep::Complete
```

へ移行。

Completion messageを表示する。

Tutorial完了後も通常ゲームはそのまま継続する。

専用Tutorial mapを強制終了したりworldを破棄しない。

---

# 18. Skip

プレイヤーはTutorial全体をskip可能。

確認UIを用意してよい。

Skip後:

```text
active = false
skipped = true
```

とする。

SandboxではTutorialを強制しない。

Standard / Demoでの初回表示ポリシーは既存GameSession設計と整合させる。

個別stepのskipを実装する場合は、Tutorial progressionだけ進め、simulation worldを偽造して条件を満たしてはならない。

例:

Electricity stepをskipしても電力施設を勝手に建てない。

---

# 19. Contextual hints

プレイヤーが一定時間stepを完了できない場合、段階的なhintを出せる設計にする。

例:

```text
Road step

Hint 1:
Select Roads from the construction menu.

Hint 2:
Choose Local Street.

Hint 3:
Click once for the start point and again for the end point.
```

ただし実時間ではなく、可能ならUI側のelapsed timeを使用する。

Hint timerはsimulation state hashに影響させない。

Tutorialはゲームを勝手に操作しない。

---

# 20. Tutorial presentation model

simulation/game stateとGUI描画を分離する。

最低限:

```cpp
struct TutorialSnapshot {
    TutorialStep step;
    uint32_t substep;

    std::string_view title;
    std::string_view instruction;
    std::string_view hint;

    float progress;

    bool can_skip;
    bool waiting_for_simulation;
};
```

文字列ownershipは既存UI architectureに合わせる。

UIはsnapshotを描画するだけ。

UI frameからTutorial authoritative progressionを直接変更しない。

---

# 21. Highlight / Navigation

将来の最終GUIから、

```text
Road buttonをhighlight
Zoning buttonをhighlight
Finance buttonをhighlight
対象Data Viewをhighlight
```

できるようにpresentation dataを用意する。

例:

```cpp
TutorialHighlightTarget
```

候補:

```text
None
RoadMenu
ZoningMenu
ElectricityTool
WaterTool
SewageTool
SimulationControls
InspectTool
DataViewButton
FinanceButton
CivicMenu
RailMenu
```

ただし現段階でGUIを大規模に作り直さない。

**Tutorial backendとUI契約を完成させることを優先する。**

最終的なCS2/SC4型GUIへの視覚統合は別フェーズで行う。

---

# 22. Advisor / Notificationとの関係

TutorialとAdvisorを混同しない。

```text
Tutorial
= 操作方法を教える

Advisor
= 都市の状態と問題を説明する

Notification
= 緊急・短時間の情報を伝える
```

Tutorial中でもAdvisor / News / Notificationは原則通常動作可能。

ただしTutorial popupがcritical notificationを完全に隠さないよう、UI側で共存可能なデータ構造にする。

Tutorial用メッセージを `AdvisorIssue` として偽装しない。

---

# 23. Save / Load

Tutorial progressは `GameSession` の権威状態として保存する。

最低限保存:

```text
active
current step
substep
completed
skipped
必要なstep progress flags
```

ロード後に正確に続行する。

例:

```text
Road completed
Zoning completed
Electricity途中
→ Save
→ Load
→ Electricity途中から再開
```

既に完了した操作を再要求しない。

---

# 24. Determinism

Tutorial追加によってsimulation結果を変えない。

同一:

```text
seed
commands
simulation ticks
```

なら、Tutorial UIを開いているかどうかでsimulation state hashが変化してはならない。

例外はTutorialを通じてプレイヤー自身が通常のPlayerCommandを実行した場合のみ。

Camera movement、hover、highlight、hint timer、popup表示時間はstate hashに入れない。

---

# 25. Failure handling

Tutorial操作が失敗した場合、

```text
CommandResultCode
```

を尊重する。

例:

```text
InsufficientFunds
InvalidPlacement
NoConnection
Locked
InvalidSlope
```

等。

Tutorial progressionは進めない。

可能なら既存のhuman-readable failure reasonを利用する。

同じvalidationロジックをTutorial側にコピーしない。

---

# 26. Unlockとの関係

Tutorialが要求する機能がlockedで進行不能になる状態を禁止する。

Standard/Demoの初期unlockおよびmilestone設計を調査する。

必要ならTutorial progressionとunlock sequenceを整合させる。

ただしTutorialだからといって全unlockするのではなく、既存GameSessionのunlock philosophyを維持する。

Railが後期unlockの場合は、

* Tutorial rail stepの実行タイミングを後ろへ延期する
* Rail unlock後にTutorial continuationを提示する
* Tutorial用scenarioで利用可能にする

のいずれが既存設計と最も整合するかを判断し、文書化する。

**通常ゲームのprogressionを破壊してRailを無条件unlockする実装は避ける。**

---

# 27. Tutorial text

Tutorial文章は簡潔にする。

原則:

```text
Title
1～3文の説明
具体的な操作
```

長文マニュアルにしない。

各stepについて最低限:

```text
title
instruction
hint 1
hint 2
```

を用意する。

文章はデータとして一箇所にまとめ、UIコードへ散在させない。

将来localization可能な構造にする。

現段階では英語のみでもよい。

---

# 28. Tests

最低限以下を自動テストする。

## Progression

```text
Camera action → Camera complete
successful Road command → Road complete
failed Road command → unchanged
successful zoning → Zoning complete
Electricity action → Electricity progression
Water action → Water progression
Sewage action → Sewage progression
simulation speed action → Simulation complete
valid inspect → Inspection complete
DataView open → DataViews complete
Finance open → Finance complete
Civic build success → Civic complete
Rail requirements → Rail complete
Rail complete → Tutorial Complete
```

---

## Invalid actions

```text
road preview only → no progress
road cancelled → no progress
rejected construction → no progress
wrong zoning type → no progress
empty-world inspect → no progress
unrelated UI click → no progress
```

---

## Duplicate actions

同一actionを複数回送ってもstepが飛ばない。

例:

```text
RoadBuilt
RoadBuilt
RoadBuilt
```

でRoad → Electricityまで勝手に進まない。

---

## Save / Load

```text
Tutorial halfway
→ save
→ load
→ same Tutorial progress
```

を確認。

---

## Skip

```text
skip
→ inactive
→ simulation world unchanged
```

を確認。

---

## Determinism regression

```text
same seed
same PlayerCommands
same ticks
Tutorial enabled/disabled
→ same authoritative simulation state
```

Tutorial presentation stateがsimulation hashを汚染しないこと。

---

# 29. Manual GUI smoke test

自動テストだけで完了扱いにしない。

Debug buildを実際に起動し、

```text
New Game
→ Tutorial
→ Camera
→ Road
→ Zoning
→ Electricity
→ Water
→ Sewage
→ Simulation
→ Inspection
→ Data View
→ Finance
→ Civic
→ Rail
```

を可能な範囲で実操作する。

確認:

* instructionが読める
* 操作前に勝手に進まない
* 成功すると進む
* 失敗しても壊れない
* Esc/cancelが機能する
* popupが入力を不当に奪わない
* Advisor/Notificationと致命的に競合しない
* Save/Load後も続く
* Complete後に通常プレイ可能

GUIは現段階では仮UIで構わない。

**TutorialのためにGUI全面改修を開始しない。**

---

# 30. Documentation

以下を追加する。

```text
docs/TUTORIAL.md
```

最低限記載:

* ownership
* progression model
* TutorialAction
* command/result integration
* completion conditions
* save/load
* determinism
* skip behavior
* unlock interaction
* presentation/UI boundary
* test strategy

`ABSTRACT_SYSTEM.md` のTutorial記述も実装と一致するよう更新する。

---

# 31. Scope外

今回やらない:

* CS2/SC4型GUIへの全面刷新
* Tutorial専用の豪華なanimation
* voice acting
* 動画Tutorial
* AI生成Tutorial文章
* runtime LLM
* 強制的なcamera cinematic
* Tutorial専用simulation rules
* Tutorial専用の偽都市状態
* Terrain / Water / Renderer改修
* Advisor / Newsの再設計

これらを理由にscopeを拡大しない。

---

# 32. 完了条件

以下のpipelineが成立すること。

```text
Tutorial instruction
        ↓
Player input
        ↓
PlayerCommand / valid UI action
        ↓
normal validation
        ↓
successful authoritative action
        ↓
TutorialAction
        ↓
completion condition
        ↓
next Tutorial step
```

そして、

```text
Save
↓
Load
↓
same Tutorial position
↓
continue normally
```

が成立すること。

さらに、

```text
Tutorial enabled
Tutorial disabled
```

の違いだけでauthoritative simulation結果が変わらないこと。

Debug / Release clean build、既存CTest、新規Tutorial tests、save/load、determinism regressionをすべて通す。

最後に実際のDX12 buildでTutorial progressionをGUI smoke testする。

**既存 `GameSession` / `PlayerCommand` / simulation API を最大限再利用し、Tutorialを第二のゲームロジックとして実装しないこと。**

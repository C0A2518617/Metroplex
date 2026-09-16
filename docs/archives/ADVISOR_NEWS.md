# Advisor / News

## Architecture

Advisor と News は simulation authority ではなく、確定済みのシミュレーション状態を説明する presentation system である。どちらも simulation subsystem を変更せず、結果を state hash、需要、経路選択、財政、開発判定へ戻さない。

```text
Simulation diagnostics
        |
        v
AdvisorIssue (IssueKey, problem, causes, action, target)
        |                         |
        v                         v
NotificationSignal          AdvisorMessage
short and urgent            detailed and actionable

Meaningful state transition
        |
        v
NewsItem (headline, summary, expiry)
```

`AdvisorSystem::snapshot()` と `NewsFeed::snapshot()` が UI 向け read model である。UI は snapshot を読むだけで、render frame から simulation を変更しない。

## Issue pipeline

`AdvisorInputs` は utility service/reliability、road V/C、accessibility、commuting burden、rail overload/frequency/unmet demand、employment、sector strength、freight、vacancy、development constraints、civic coverage/capacity、finance を集約する。`diagnose_advisor_issues()` は入力だけから決定論的な `AdvisorIssue` を生成する。

各 issue は次を持つ。

- stable `IssueKey`
- category と severity
- problem
- 最大3件の、観測値から説明できる cause
- recommended action
- UI が解釈する navigation target
- optional related entity
- presentation-only badness score

`AdvisorSystem` が issue list を詳しい `AdvisorMessage` に変換し、その active message snapshot を `notification_signals()` が短い Notification に変換する。旧来の Notification 独自診断は持たないため、Notification と Advisor が同じ問題を別々に検出せず、解決猶予も共有する。

## Categories and issue coverage

Advisor category は City Planning、Finance、Transportation、Utilities、Civic Services、Economy、Rail / Logistics。

検出対象は utility shortage/reliability/disconnection、road overload/accessibility/commuting、rail overload/frequency/unmet demand/disconnection、unemployment/labor shortage/sector weakness/logistics/vacancy、用途別 development block/zoning/infrastructure/freight constraint、civic coverage と capacity、operating deficit/reserve/debt/debt service/fiscal distress である。

Civic coverage と capacity は別 issue key である。coverage が不足している場合に capacity issue と誤表示しない。Industrial development block は infrastructure と freight の両方が観測される場合、優先度の高い原因を最大3件まで表示する。

## Severity and trend

Severity は `Info`, `Notice`, `Warning`, `Critical`。閾値の超過幅や service ratio の不足幅で選ぶ。

Trend は `Improving`, `Stable`, `Worsening`, `Unknown`。同じ issue の normalized badness score に指数平滑 (`75% previous + 25% current`) を適用し、平滑値の差が 0.015 を超えた場合だけ improving/worsening とする。初回は Unknown。同一 tick の揺れや raw one-frame change を simulation state へフィードバックしない。

## Deduplication and lifecycle

Advisor は `IssueKey` ごとに1件の active message を持つ。同じ問題が続く場合、id と `created_tick` を維持し、severity、本文、trend、`updated_tick` だけを更新する。1回だけ入力から消えた issue は一時ノイズとして active のまま保持し、2回連続で欠落した時点で解決する。解決後は cooldown 中の即時再発を抑制し、cooldown 後の再発は新しい message id を持つ新 episode になる。

NotificationCenter は同じ `IssueKey` と navigation destination で短い通知を重複排除する。既存の acknowledge、resolve、cooldown、bounded history は維持される。

## Navigation targets

Advisor は UI を直接操作しない。`AdvisorNavigationTarget` に次の意図と既存の `NotificationTarget` data を格納する。

- OpenFinance / OpenStatistics / OpenServices / OpenRail
- OpenDataView
- FocusChunk / FocusRoadSegment / FocusStation
- FocusCivicFacility / FocusMunicipality

UI が screen、data view、chunk、selection を解釈して移動する。実体が特定できない場合、架空の道路名や地区名は生成せず aggregate data view を開く。

## Text generation and determinism

runtime LLM と外部 API は使用しない。headline と body は template-based で、severity ごとの factual な定型文から決定論的に選ぶ。皮肉や楽観的な言い換えで問題を隠さず、cause と recommended action を本文へ残す。frame RNG、unordered container の iteration order、locale-dependent formatter を選択に使わない。数値は既存診断値だけを表示し、名前がない entity を創作しない。

## News triggers

News は状態そのものではなく、意味のある threshold crossing または edge を記事にする。

- population / employment / rail ridership milestone
- completed GameSession milestone
- industrial / commercial boom
- major development wave
- road congestion emergence and resolution
- new rail service
- utility crisis and restoration
- fiscal distress and recovery
- broad recession and recovery
- high vacancy
- GameSession event start and end

Milestone は one-shot key set で一度だけ発行する。危機、回復、event は latch または active event map の edge で発行する。入力が同じまま tick だけ進んでも history は増えない。history は bounded で、`expires_tick` を過ぎた記事は active `NewsSnapshot` から外れる。event name cache は現在 active な event だけを所有し、終了済み event の増加に応じて残留しない。

Advisor は action-oriented な problem/cause/action、News は city narrative の headline/summary とし、同じ状態を扱っても目的を混同しない。

Web UI の City Feed badge は active issue 総数ではなく、この UI session で新しく届いた Warning/Critical の未読数だけを示す。初回 snapshot は baseline として既読扱いにし、feed を開くと未読を消す。画面を遮る toast は新規 Critical のみに限定し、自動的に閉じる。継続中の問題は Advisor/Feed には残るため、未読表示を消しても診断情報は失われない。

## Save / load policy

Advisor active messages と News history は presentation cache として save file に保存しない。authoritative simulation state と continuation contract は変更しない。

New Game と Load では AdvisorSystem、NotificationCenter、NewsFeed をクリアする。次の simulation/read-model update で Advisor は現在の diagnostics から再構築される。News の最初の update は現在値を baseline として記事を発行せず、load 前に達成済みの milestone や開始済み event を再掲しない。その後に観測された threshold/edge から新しい history を開始する。この方針により UI history は session-local だが、save/load 後の authoritative state hash とシミュレーション結果は従来どおり一致する。

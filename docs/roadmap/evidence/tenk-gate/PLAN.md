# 道路・ゾーンのみの人口1万受入ゲート案

2026-10-31整理: 以下は初回の準備計画として保持する。当時の「未実行」「未実装interface」は現在の進捗ではない。実行後の受入条件・出生台帳との整合・120か月の結果は [G01の最新統合結果](../release-plan/G01.md#最新統合結果)、次の作業は [成長調査バッチ](../release-plan/next-growth-batch.md) を参照する。

準備のみ。まだ実行していない。P03監査受入1/42から新たな機能完了へ進めたとは扱わない。

既存 `standard_acceptance_normal_create` は下位統合smokeとして再利用する。同probeは空Standard・標準建築期間・有機移住を確認するが、公共電力/水道/下水3施設・25,000容量を設置し、人口>0＋Settlementで成長を止めて鉄道を追加する。道路/ゾーンのみ人口1万の証拠にはならない。`--play-city`もSandboxなので対象外。

主試験は固定seed `0x54454E4B4E4F524D`、Standard/Normalの空New Gameから開始する。現在の税率・難易度・移住・施工時間・初期資金を保ち、有料道路と合法ゾーン以外のプレイヤー操作を禁止する。民間サービス・家計自給・企業投資は通常tickから発生させる。既存probeを単に1万まで延長せず、通常ゲームの家計/サービス/資源/借入/民間設備を含む同一orchestrationを使う専用scenario/replayが必要。

候補レイアウトは64m pitchの8×8道路block、住宅3blockに商業1block。工業/officeは自然unlock後の合法入力だけを使う。生成地形の可用域・接続・総敷地容量・費用を調べて座標と拡張規則を測定前に固定する。空室不足時の追加sector等もmanifestに先に記録し、結果を見てseed/率/容量を調整しない。

暫定の工学的予算は成長120か月（288,000tick）、初回1万後は操作なし12か月の各月末人口≥1万維持。月は製品定数2,400tick。これは原仕様に書かれた年数ではないため実行前にownerが固定する。未到達は期限内未到達と記録し、不可能や仕様完了とは断定しない。月ごとのcheckpointで一括長時間実行を避ける。

観測は入力/支払ledger、人口/家計/移住blocked、完成住戸と人換算capacity、R/C/I/O施工と雇用、所得/支出/自給、民間サービス供給と未充足、企業最終採算と実際の出退場、設備投資/材料/労働/準備期間、市債/未払いを月次JSONLへ記録する。全invariant・有限値・資金台帳・容量整合を検査する。初回1万と維持末に新規workspaceセーブを作り、別process復元後の同入力tickhashを照合する。原セーブへ書き込まない。

人口/資金/需要/供給の注入、forced unlock/develop、公共施設の追加、税率/難易度/施工加速は主試験を無効にする。通常規則の自動借入・informal/self-provisionは観測対象。赤字救済や移住outflow停止で合格を作らない。違法入力・invariant/台帳不整合・load後の決定性不一致はFAIL、凍結予算内未到達はNOT_REACHED、維持中月末1万未満はHOLD_FAILとして最初の原因tickを残す。

既存実行候補（未実行、CPU所有後にworkspace出力のみ）:

```powershell
& 'C:/Users/sanak/Documents/Codex/2026-10-20/task-2/current-build/bin/metroplex_shipping_probe.exe' create-standard-acceptance 'C:/Users/sanak/Documents/Codex/2026-10-20/task-2/tenk-gate/planned-run/baseline-standard-normal.mplxsave' normal
& 'C:/Users/sanak/Documents/Codex/2026-10-20/task-2/current-build/bin/metroplex_shipping_probe.exe' validate-standard-acceptance 'C:/Users/sanak/Documents/Codex/2026-10-20/task-2/tenk-gate/planned-run/baseline-standard-normal.mplxsave' normal
```

これは1万gateのコマンドではない。提案interface `create-roads-zones-10k <new-save> normal <frozen-manifest>` は未実装であり、実行可能とは扱わない。関連growth/economy/private utility/resource/finance/save/statisticsの既存suiteを対照に使い、native10k後に通常WebView操作を別評価する。

未確定: New Gameのmap/初期service/external接続の実契約、充分な合法敷地と雇用、公共設備なしbootstrapの成立、通常tick再利用経路、観測可能な企業退出/家計困窮、時間予算、physical入力。詳細な原要求行・hash・コマンド配列・失敗条件は `TENK-GATE.json`。未完了条件を合格へ置き換えない。

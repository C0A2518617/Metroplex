# Hachiyo 性能・終了処理の検証（2026-11-13）

**結論:** 改善・測定・検証の20サイクルを実施したが、全件成功ではなく、**出荷受入は未完了**。Low最終A/Bは約3.23倍に改善。Midの厳密なdetail準備完了、昼・近景・夜の画質確認、有効な完成sceneの10分試験、安定60 FPS、全CTestの合格は満たしていない。

## 条件と測定の区別

- Ryzen 9 3900X / RTX 3080 / RAM約32GB、`web-ui-release`、内部解像度100%。他のPCの性能保証ではない。
- Hachiyoの約8,000万人は地域人口の表現。建物fixtureは12,854棟であり、8,000万人を個別actorとして完全シミュレーションした計測ではない。
- 短い通常計測は12,854 resident / 0 authoredの準備途中を含む。厳密な準備完了後は0 resident / 12,854 authoredになった。**両者のFPSを混ぜない。** 適応品質tierも併記し、建物数一致だけで完成画質の同一性を主張しない。
- タイミング用の実行に撮影を混ぜず、CPU計測・ビルド・ゲーム実行は直列化した。Codexの分担は隔離候補と読取レビューに限定した。

## 採用した変更

- ガラス描画のscratch再利用、単一走査での保守的な早期除外、128-rangeブロック、有限深度の十分条件による一括除外。危険な数値・同値キー等では元の入力へ戻す。
- 従来の厳密な比較順を維持する増分ソート。方向・投影・メッシュ・tile構成・メモリー条件が不適合なら通常ソート。保持と一時確保の上限を維持した。
- actor選択boundsの弱い所有者識別と公開用cell/ID割当の再利用。消えたactorを保持せず、人口急減時は過大なactive vectorも縮小する。確保失敗時の無条件なbyte上限は保証しない。
- 道路actor生成内の統計参照・優先度の再利用と、弱いsnapshot識別を使う有界なdriveway投影cache。道路・幅・高さ・所有者変更の意味を維持する。
- 所有済みUI snapshotのmove受渡しと、使い終えるstreamのrvalue抽出。JSON/deltaの検証・commit・再試行条件は残す。
- 終了時に任意のlandscape prewarmとphysical boundsへ協調停止を伝播。実失敗と観測した中断を区別し、実失敗を優先する。detachや強制終了による成功扱いはしない。

間接描画は**既定OFF**。提出CPUは約1.4ms減る一方、glass GPUは約0.26ms増え、全体FPSの反復結果が一貫しなかった。追加のmaterial memoizationも未採用。準備途中の約0.027msだけを根拠に全場面で不要とは言えず、厳密なauthored経路では約0.833msを観測した。

## 実測

| 条件 | 変更前 | 候補 | 制限 |
| --- | ---: | ---: | --- |
| Low・1280×720・移動、最終ABBA各30秒の中央値 | 10.14 FPS | 32.73 FPS | 約3.23倍、準備完了を要求しない |
| Mid・1920×1080・移動、30秒×各2回の中央値 | 9.17 FPS | 29.14 FPS | 準備完了を要求しない。候補tier2、元版tier2/3 |
| Low・1280×720・厳密なscene/detail準備完了後、30秒 | 未計測 | 12.63 FPS | tier2、1% low 4.68 FPS、p99 162ms |
| Mid1080p・近景80m・静止、20秒 | 未計測 | 90.83 FPS | 準備途中、最大80ms。安定60 FPSの合格ではない |
| Mid1080p・遠景1800m・静止、20秒 | 未計測 | 8.54 FPS | 準備途中、主にtier3 |
| Mid1080p・22時・移動、20秒 | 未計測 | 31.11 FPS | 準備途中、最大680ms |
| 小規模fixture・建設script、45秒 | 230.24 FPS | 418.50 FPS | Low720p、各1回、最大42→31ms |
| 同fixture・地形編集script、45秒 | 227.92 FPS | 439.46 FPS | 最大175→170msで停止は残る |

1080p候補2回と最終Low候補2回はいずれも自然終了。元版は計測完了後に強制終了しており、性能データと終了安定性を分ける。Low最終のdraw CPU中央値は72.91→17.90ms、p99は132.35→54.33ms、1% lowは7.10→15.33 FPS。1080p候補には最大682〜693msの停止と1% low 5.14〜5.64 FPSが残る。最初の1080p試行は実寸1920×1050だったため無効とし、表から除外した。native寸法の要求時だけ既存borderlessを使い、実寸一致の検証は維持した。最終実行物の別1080pスモークも27.25 FPS・自然終了だが、最大722msだった。

厳密なscene準備完了は要求したdetail 23/23・worker idleを確認し、プロセス全体で約503秒。初回body生成約184秒とcommit約211秒、後続body生成約128秒とcommit約215秒を観測した。準備完了できることと起動が快適であることは別である。全379フレームでtile構成によるソートcache fallbackが発生した。

遠景では約83.6万range、glass sort 58.6ms、submit 22.4ms、draw CPU 95.8ms。64MiB cacheの保守的な半分の受入枠を超え、全フレーム通常ソートとなった。制限を緩めたり内容を省いたりしてFPSを改善したとは扱っていない。

同一条件のCPU単体計測では2,000 actor公開がbounds/reuseともOFFの0.543msから両方ONの0.089ms、道路のwarm投影分離部分が0.608→0.486ms。これらは合成fixtureの部品時間であり、足し算してゲームFPSの改善率にしない。

## 保存・回帰

- 製品上で道路・ゾーン・消防署・駅・線路の設置、撤去、道路Undo/Redoと資金不変、非同期保存、読込、復元した構造数を検証した。parameter checks 8、保存要求2・成功2・失敗0。保存されたauthoritative hashと読込hashはともに`14046219612155009113`、自然終了0。
- 旧テスト操作のラベル・icon・Smart zoning・折り畳み・status disclosureを現UIへ合わせ、自動panによる配置camera上書きを外した。ゲームの建設可否・数値・保存照合は緩めていない。既存のゾーンcleanup fallbackは残るため、全1,908指定を個別GUI操作で撤去した証明ではない。
- 上記は隔離したfixtureの明示的な保存検証。通常製品のautosave schedulingは別であり、fixture/perfで保存要求0でもautosave受入成功とはしない。
- 全CTestは**232/233**。未変更の`tests/asset_preview_tests.cpp:2938`が、未変更の`shaders/basic.hlsl`の呼出文字列を期待して失敗する。shaderやassertionを変更して合格にしていない。
- その後のテスト操作修正を含む製品再ビルド、fast 109/109、DX12 authored smoke 1/1、UI型/syntaxと310/310、benchmark Python 6/6を確認。非有限/負の解像度倍率・建物数12ケースも拒否した。

## 最終の画像・連続計測で残った失敗

- 遠景は厳密なdetail 26/26と実寸1920×1080 PNG、自然終了を確認し、画像を読んだ。市街・道路・河川と周辺の区画は見えるが、native scene PNGにはWebView文字を伴わないGlass背景形状が残る。最終合成HUDや全視点のbefore/after画質同等性の証明にはならない。
- 昼・近景・夜は、停止中600秒に加え、**進行中でも各900秒timeout**。Midのtrees/actors/roads/overviewはtrueになるが、要求したoptional building detailの条件が残る。worker・ready/wanted・body-ready・pending proof/upload等のどれがfalseかはログに不足し、原因未確定。pause解除で直ったとは言えない。
- 最初の600.04秒計測は保存5/5・失敗0とpool join/automatic scope/明示teardown完了を記録したが、residentのフレーム平均3181.572とauthoredの終了時12854を混ぜるscope不一致で建物数検証が拒否した。**そのFPSは採用しない。** 内容の完全性を証明できたことにもならない。
- そのraw診断ではactor公開9,056回・tick 11,846の測定中増加、サンプル最大working set約10.57GiB・private約16.36GiB・local VRAM約5.48GiB。後半の傾きはそれぞれ約+17.8/-33.9/-68.5MiB/分だった。viewと準備状態が変わる1回の観測であり、漏れなしや長期安定の保証ではない。
- 厳密なscene/detail準備完了を要求し、準備込みの上限を1500秒へ延ばした再試験も、**600秒の本計測へ入る前にtimeout**。検証条件を緩めず失敗として残した。timeout時のharness終了は自然終了の成功例に含めない。

## 再現と証跡

`out/hachiyo-20cycles-20261113/`の`cycle01.json`〜`cycle20.json`とrefinement、各runの`command.json`・`manifest.json`・`perf.txt`・frames/telemetry CSVが一次証跡。初期dirty差分と原本を保存し、`session-only.patch`で今回の差分を分離する。元実行物SHA-256は`a47e455307dfcd99025124c183c8fcbcd5f7e945ab204421edbf92cd1bf4c625`、最終候補は`18aac79247eed38c276cb0e7cebcdc43262dc2992c825391fc5e80a22b650901`。最終候補はLow A/B・別1080p・保存/履歴・遠景PNG・失敗した厳密再試験で同一。shader mapと初期の無関係なdirty原本の保全は`final-manifest.json`で照合する。測定完了時点ではコミット・push・mergeを行っていない。

### Gitへの切り分け

- 保存済みパッチのCRLFをLFへ正規化し、renderer headerの既存変更を含む文脈だけを調整して、今回の製品ソース差分を分離した。元からの変更を再合成すると現在の追跡済みファイルと一致することを、独立したindexで検証した。既存変更は作業ツリーに残す。
- `scripts/metroplex_benchmark.py`と`tests/metroplex_benchmark_tests.py`は開始時から未追跡だったため、元の実装を勝手にコミットしない。今回の修正だけを[追加パッチ](hachiyo-benchmark-followup-2026-11-13.patch)に保存した。原本への適用で現在の内容を復元できることを検証済み。既に修正済みのローカルファイルには再適用しない。
- 追加パッチの適用元SHA-256は、scriptが`fcebc53f105c8d7f2f40bd341b5d48b75d3960bd4c1fb7a97cc26a325c8ef3f2`、testが`83ff34a455de5cc23862bf6068205fb8bd73c09481051ffeb89305aec8965ac3`。元のbenchmark実装を別途取り込んだ後、`git apply --check docs/records/hachiyo-benchmark-followup-2026-11-13.patch`で確認してから適用する。
- 上記の性能・製品受入結果は、元からの変更も含む測定時の作業ツリーに対するもの。今回だけの差分からなるコミット単体の性能再計測ではない。切り分けの検証結果はローカルの`out/hachiyo-20cycles-20261113/commit-split/`に保存する。

診断スイッチ（起動前の環境変数）:

- 既定ONを戻す: `METROPLEX_EXPERIMENTAL_GLASS_COLLECTION=0`、`...GLASS_BLOCKS=0`、`...GLASS_BULK_VALIDATION=0`、`...GLASS_SORT_CACHE=0`、`METROPLEX_EXPERIMENTAL_ACTOR_PICK_BOUNDS=0`、`...ACTOR_PICK_REUSE=0`。`...`は直前と同じ`METROPLEX_EXPERIMENTAL_`接頭辞。
- 間接描画を試す場合のみ`METROPLEX_EXPERIMENTAL_GLASS_INDIRECT=1`。
- `METROPLEX_DIAGNOSTIC_SHUTDOWN=1`で停止stage/poolを出力する。協調停止そのものはこの診断フラグに依存しない。単一preview生成・sort・I/O・OS待機を途中で必ず止めるdeadlineは保証しない。

残課題と次の作業は[現状と課題](../06_現状と課題.md)に集約する。

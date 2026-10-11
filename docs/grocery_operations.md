# 青葉青果 revision 3：営業時間と閉店の姿

対象は ID8 Corner Grocery / Commercial / Low / level 1。基準はローカルrevision 2の `0cfeab61a550a909959163a38120aaae5bd0289c`、ブランチは `codex/systems-visibility-review`。既存の全165revisionを保持し、新しいrevision 3だけに営業状態を追加する。新素材は追加せず、revision 2の実体画像2枚を再利用する。

## 設計と境界

|状態|時刻|店先・入口|照明|
|---|---|---|---|
|営業中|08:00以上20:00未満|商品・台を陳列、シャッター上昇|店舗・商品・入口・看板を照らす|
|閉店作業中|20:00以上20:30未満|手前の移動台を片付け、作業動線と頭上空間を保つ|販売灯・看板・右天井灯を消し、左天井灯と奥の作業灯を減光|
|閉店後|20:30以上、翌08:00未満|商品・移動台を撤去、シャッターを閉鎖|看板消灯、控えめな防犯灯|

これは作者が店舗種類ごとに定める再利用可能な営業時間設定で、プレイヤーによる各配置店舗の営業時間編集UIではない。商業経済・雇用・供給・来客処理は変更しない。営業時間は実店舗の観測値ではなく制作上の設定。新しい参照写真や画像生成は使用しない。

役割7は販売・看板用回路（営業中のみ点灯）、役割5は作業用回路（作業中は50%）、役割6は防犯用回路（閉店後のみ点灯）とする。器具の形状自体は消さず、発光と実際の器具位置に基づく局所照明を切り替える。

状態はゲーム時刻から導出し、保存した形状・配色seedとは独立する。旧revision 1/2は元の常時陳列と灯具の扱いを保持する。非同期生成やLOD切替のタイミングで別状態を焼き込まず、同じ時刻を使う描画段階で判定する。

## 検査で見つけた修正

- 最初の4状態の実画素レビューで、夜の印刷看板が白く飛んでいた。看板面の自己発光を止め、支持付き看板灯による外照式へ変更して再撮影した。
- 看板灯の腕と灯具の上面が重なっていたため、灯具・レンズを5mm下げ、支持を保ったまま面重複を解消した。
- 日付をまたぐ営業終了直前のfloat値が、大きな時刻差の計算で終了時刻へ丸められた。営業時間を循環する区間で直接比較し、境界直前・一致・直後の検査を維持した。
- Compactの薄い収納箱の側板が一面へ削減され、上に積んだ箱を支える縁の上面が消えていた。Nearでは成功しCompactだけ失敗した実三角形の支持検査に基づき、revision 3の該当側板だけ体積を保持する。
- 新しい営業状態の座標タグを持つガラスが、CPU側の透過描画分類から外れていた。厳密なretailタグと材質条件を追加し、旧タグの分類を保持した。
- 背面の最終画像で店内灯が外へ漏れて見えた。製品灯具は壁内だったが、CPU確認用の円形光源が壁を貫通していた。灯具の幅・奥行きに合う矩形近似へ直し、同条件の画像を再撮影した。この修正はCPU確認用で、native照明の実行確認ではない。
- 共有営業時間ヘッダーをWindows shaderビルドの依存ファイルへ追加し、設定だけを変更しても色・影の両方が再コンパイルされるようにした。

## 検証記録

新規2targetの検査は成功。production本体はNear 10,016 / Compact 3,124 / Far 7,364頂点、303objects・34materials。revision 2本体は8,552 / 2,680 / 5,900頂点で、新しい収納・シャッター・灯具による増分も含めて計測した。

1日1,441時点の同じproduction meshを使った検査では、状態境界は3回、時刻ループ内のメッシュ構築は0回、前後のメッシュ属性は一致した。CPUでの検査用三角形フィルター時間はゲームの描画時間ではない。実際のbuilder呼出し2回と共有時刻ヘルパー100万更新の時間は検査ログへ記録するが、GPU性能改善とは扱わない。

既存の時刻constantは毎フレーム更新され、役割ごとの表示と点灯はshaderで判定する。静的な影キャッシュには同じ正規化済み時刻から計算した状態署名を加える。現行実装は八百屋がない都市でも最大3回/日の追加無効化があり、メッシュ再生成や全頂点走査は追加しない。未使用の深夜営業サンプル設定は影署名へ含めない。

最終変更後の正式構成 `web-ui-release` は関連5件すべて成功。集約は **192件中175成功・既存16失敗・1未実行、新規失敗0**。同条件の基準190件中173成功から追加2件が成功した。既存17件の失敗／未実行理由全文も、作業パスと時刻だけを正規化して一致した。旧版の検査ではrevision 2を明示し、有効な現行配置を準備してから旧bindingを保存復元する。検査用データの準備順序を直し、旧版の形状・支持・LODの条件は弱めていない。

全165保存revisionのdocumentとNear mesh hashは同一、追加はID8 revision 3だけ。ビルドから検査終了までソース変更はない。[集約結果](visual-reviews/grocery-operations-2026-10-11/final-summary.json)、[既存版比較](visual-reviews/grocery-operations-2026-10-11/catalog-comparison.json)、[理由全文比較](visual-reviews/grocery-operations-2026-10-11/failure-reason-comparison.json)、[検証条件](visual-reviews/grocery-operations-2026-10-11/final-provenance.json)を参照。

CPU撮影補助光源とCompact出力の選択を修正した後にも、関連5件と集約192件を再実行し、同じ175成功・既存16失敗・1未実行を確認した。C++・header・CMakeの変更はなく、再検査中のソースhashも一致した。[撮影修正後の結果](visual-reviews/grocery-operations-2026-10-11/post-renderer-summary.json)と[最終ソース比較](visual-reviews/grocery-operations-2026-10-11/post-renderer-source-stability.json)を残す。

全targetビルドでは、基準と同じくWindows.h依存の `metroplex` と `metroplex_render_benchmark` が失敗する。素材・UIアイコン等の取得／生成条件も基準と同じ。既存の大量頂点破損、都市全体のGPU性能、masterの合格を解決したとは扱わない。

最終20画像（現行16・旧revision 2の比較4）を32samples・1000×1000で再撮影し、実画素を確認して保存した。現行はNear・Farの4状態、背面の営業中／閉店後、Compactの閉店作業中／閉店後を含む。撮影時のsource・mesh・texture hashと、状態間・旧版間の同一カメラを検査した。[4状態一覧](visual-reviews/grocery-operations-2026-10-11/grocery-operations-overview.jpg)と[実画素レビュー](visual-reviews/grocery-operations-2026-10-11/cpu-review.md)を参照。

一覧画像のLibrary保存成功：`libfile_11d3c1b74e6c8191af5b6e106ac0b874`、version `1`。画像以外はアップロードしていない。

## 公開の制約

基準revision 2から使用する画像2枚はローカルに実体があるが、前回のLFS verifyは403、空キャッシュ取得は404であった。今回その制約を回避せず、未登録素材のpointerだけをpushしない。現在確認したリモート先端は `ac9ac2296ab6dce1d03a357c7541947256c2411c`。確認画像のみLibraryへ保存し、コード・素材ZIPはアップロードしない。

Linuxのproductionメッシュ出力とBlender Cycles CPU撮影はWindows/DX12本番検証ではない。Windows.h依存target、native shader実行、GPU時間と都市全体性能は別の未検証事項として記録する。

## 看板灯の追加調整

最終一覧のレビューを受け、看板の左右上部に集中する照明だけを弱めた。
`shaders/retail_operations.h` の共有係数 `RETAIL_SIGN_WASH_INTENSITY_SCALE=0.25`
をnative shaderの看板照射へ掛け、CPUアダプターも同じ定義を読む。
CPU近似の看板灯は左右各7Wから各1.75Wへ下げる。画像の露出や後処理で
補正せず、商品灯・作業灯・防犯灯、形状、時間仕様、経済処理は変更しない。
この係数は両経路の相対強度を揃えるもので、CPUとDX12の測光一致を証明しない。
変更後も関連5件成功、集約192件中175成功・既存16失敗・1未実行。全166revisionのhashは変更前と一致した。検査中のHLSL・共有header・CPUスクリプトも固定されていた。詳細は [追加検証](visual-reviews/grocery-operations-2026-10-11/sign-wash-summary.json)、[照明整合](visual-reviews/grocery-operations-2026-10-11/sign-wash-consistency-check.json)を参照。

追加調整後の20画像を同じカメラで再撮影し、実画素を確認した。共有header・HLSL・CPUアダプターのテスト時hashは、全20画像および現行ソースと一致する（[同一性記録](visual-reviews/grocery-operations-2026-10-11/sign-wash-capture-test-identity.json)）。Libraryは同じIDのversion 1へ更新済み。追加commitはローカルのみとし、既知の素材LFS制約によるpush保留を継続する。

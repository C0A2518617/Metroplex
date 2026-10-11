# 青葉青果 revision 5：販促の強弱と奥の売場

基準は `cebc60ec970ffe1934c9ab2d3a01540714c6fe58`、ID8 / Commercial / Low / 4.5×6m。新revisionで販促と陳列を更新し、旧revision 1〜4、床・壁の使用跡、看板照明の減光、営業時間を保つ。野菜の既存ローポリ形状を高密度化しない。

## 参照と判断

元写真は IMG_3509.jpeg（`libfile_f22c4e619c7081918502d3525f217ca6`）、IMG_3507.jpeg（`libfile_fe25c3860a288191963635e18cb4cd62`）、IMG_3508.jpeg（`libfile_96ec4d8b613c8191be851745afe84d0a`）。制作環境への公式転送が失敗したため、制作担当は元写真を実見していない。ユーザーが承認した代替手順に従い、親側で実見した特徴を文章で受け取り制作する。完成画像と元写真の照合は親側で行う。元写真はゲーム素材として流用・再配布しない。

受け取った観測は、黄色地に赤見出しと大きな黒価格の札、透明袋の果物、複数色の容器と不揃いな積み高、入口横の縦長販促旗、写真パネル、奥まで続く照明・値札・箱、白地に大きな黒文字の看板である。実寸・見えない奥の間取り・営業時間は写真から確定できない。

青葉青果では大札2〜3枚、袋詰め一角、色付き容器、のぼり1本に絞る。既存の生成済み商品・価格画像を再利用し、新規bitmapは追加しない。特定店舗名、筆文字、庇を丸写しせず、元の青葉青果の看板と小規模な敷地に合わせる。

## 商業施設で再利用する制作方針

同じ札・台を均等に増やさず、遠くから読む販促、商品を説明する値札、奥へ誘導する陳列に役割を分ける。包装や容器と高さで変化を作り、細かい野菜ポリゴンを増やさない。可搬物は台・床に接続し、営業中・片付け・閉店後の置き場まで決める。通路と店員の作業域は販促物より先に確保する。奥行きは暗い写真一面で済ませず、手前・中間・奥の支持された売場と開口の関係で表現する。

## 検証と制約

同じカメラの全体斜め上・最大ズーム・夜営業・閉店後をproductionメッシュからCPU撮影する。Linux CPU確認とWindows/DX12本番実行は区別する。最終ソースと検査・撮影のhashを照合し、旧167revisionの文書・メッシュ、営業状態、支持・動線、LOD、配色、保存復元、課金rollbackを確認する。頂点・材質増分を記録し、GPU負荷は実測なしに改善を主張しない。

既知の素材LFS verify403／取得404を回避せず、欠損pointerをpushしない。通常pushの条件が変わらなければローカルcommitで保留する。Libraryへは確認画像のみ保存し、コード・素材ZIPを作成しない。

## 実画素からの修正

初版の同一カメラ全景・正面昼を32samplesで撮影した。黄色札と色付き容器、旗、奥の棚は見えたが、追加の袋詰め台が手前の商品台に隠れていた。そこで別置きの台を撤去し、既存の手前のみかん2組を薄い低ポリ透明袋で包む配置へ変更した。既存のみかん形状と商品写真は変えず、袋と結び口は店先の台と同じOpenOnlyで片付ける。旗の幅も少し広げ、用途の写真・店名・緑の帯を読みやすくした。常設棚は閉店後にも残し、棚の商品だけを撤収する。

袋の透明材質はID8 revision5の正確なUUID・provenanceでのみ既存の透明描画分類へ接続した。ほかの建物や旧版の材質判定は変えない。新しい描画パスやbitmapは追加せず、既存透明パスの対象三角形が増える。実機での透明overdraw・GPU時間は未計測である。

修正版の正面昼・最大ズームを再確認した。透明袋は最大ズームで確認でき、正面では大札の後ろに一部隠れる。包装を巨大化して見せることは避け、この見え方を記録する。制作担当の確認は実装したCPU画像の品質確認であり、元写真との一致を確認したものではない。

## 形状予算

本体は303→328objects、36→44materials。Nearは10,016→10,952頂点（+936）、Compactは3,124→3,780（+656）、Detailは6,892→7,172（+280）、Farは7,364→8,300（+936）。Near三角形は4,532→4,928（+396）、Farは3,620→4,016（+396）。増分は25objectsと販促・包装の材質8区分で、既存商品を高密度化したものではない。前景袋2枚と結び口2個は各6segmentの低ポリ形状とし、元の果物を包む。ゲーム画像の追加と解像度増加は0。

旧revision4の同条件32sample再撮影は、保存済み変更前画像とdecoded RGBA画素が完全一致した。実際のCompact/Farメッシュを使う確認でも、営業状態と3面のwearを検証した（[撮影処理の検証](visual-reviews/grocery-merchandising-2026-10-11/adapter-checks.json)）。

## 最終検査結果

正式構成 `web-ui-release` の最終関連8件は全成功。集約195件は178成功・既存16失敗・1未実行、新規失敗0。既存17件の失敗／未実行理由全文は、作業パスと時刻だけを正規化した基準と一致した。旧167revisionのdocumentとNear mesh hashはすべて一致し、追加はID8 revision5のみ。全targetビルドは従来のWindows.h依存2targetが失敗、CTest終了値は8のまま。検査中のソース変化は0、既知の検査用archive書き込みは復元した。

[集約結果](visual-reviews/grocery-merchandising-2026-10-11/final-summary.json)、[旧版照合](visual-reviews/grocery-merchandising-2026-10-11/catalog-comparison.json)、[形状増分](visual-reviews/grocery-merchandising-2026-10-11/production-mesh-comparison.json)、[検査条件](visual-reviews/grocery-merchandising-2026-10-11/REGRESSION_COMPARISON.md)に記録した。Windows/DX12実行、都市全体のGPU性能、既存の大量頂点破損、master合格を解決したとは扱わない。

リモートの通常読み取りで `codex/systems-visibility-review` の先端は `ac9ac2296ab6dce1d03a357c7541947256c2411c` のまま。素材の既知LFS障害を再試行・迂回せず、今回もローカルcommitまでとする。

最終ソースで9枚を32samplesで撮影し、実画素を確認した。主要5組は変更前とカメラ・照明・商品画像を揃え、補助4枚は片付け中Near、Compact昼、Far昼／閉店後。全9枚の撮影ソースhashは最終検査と現行ソースに一致した（[同一性記録](visual-reviews/grocery-merchandising-2026-10-11/capture-test-identity.json)）。[比較一覧](visual-reviews/grocery-merchandising-2026-10-11/grocery-merchandising-comparison.jpg)と[LOD・営業状態](visual-reviews/grocery-merchandising-2026-10-11/grocery-merchandising-lod-state-contact.jpg)を参照。元写真との親側照合は引渡し後の工程として残る。

Library保存確認済み：比較一覧 `libfile_9023b07f881c8191800915cefe43478a` 版0、LOD・状態一覧 `libfile_5ff0ad3951e081918ec14c5b15cd019e` 版0。画像のみ保存した。確認JPEGの個別Git属性例外のみ追加し、ゲーム素材のLFS設定は変更していない。

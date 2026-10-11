# Medium offices — CPU review evidence

基準: `4d7dcd1c46076f5cee00d5b0482fba063879777a`。作業: `codex/systems-visibility-review`。
このフォルダはproductionの実メッシュをLinux Blender 4.3.2 / Cycles CPUで撮影した証拠。
Windows/DX12実機画像や都市GPU性能の証拠ではない。生成AIで実装済みの画像を作っていない。

## 再現と対応関係

`tools/medium_office_review.cpp` がproductionの保存binding・seed・完成敷地から書き出し、
`scripts/review_medium_offices.py` が本番テクスチャとUVで撮影する。
生成方法と検査の詳細は [制作記録](../../medium_office_rebuilds.md) を参照。

- 現行171枚: 9棟×（昼7方向＋同一カメラ夜7方向＋Compact/Far＋3配色）。
- 旧版27枚: 9棟×正面・斜め・背面。旧/新の各組でカメラと投影を共通化。
- 1000×1000px、最大32sample、adaptive sampling最小4/threshold .03、seed44、denoiseなし。
- `render-evidence*.json`: カメラ、投影、LOD、seed、解決配色、入力mesh SHA256、撮影条件。
- `archive-manifest.json`: 元PNGと保存JPEGのSHA256、mesh SHA256、production source SHA256。
- `texture-evidence.json`: 使用したテクスチャ実体とCPU変換画像のSHA256。
- `office-*-metrics.txt`: 本体＋建築外構のobject/頂点数・配色・原寸敷地。
- `validation.log`: 保存、原寸配置、回転、地形支持、通路/階段、非同期・建設中・LODの専用検査。

画像保管はJPEG quality94で、画面内へ建物を追加したり歪めたりしていない。
Near/Compactは共有小物付きの完成敷地、Farは小物を省略する既存production契約。
配色比較は本体＋建築外構で、共有小物なし。旧版は旧保存敷地の本体＋建築外構。
棟ごとに旧/新両方が入るカメラへ合わせているため、一覧の9棟は互いに同じ縮尺ではない。

## 実画素レビュー

初回の斜め9枚は `first-pass-office-*-three-quarter.jpg`。
本体＋建築外構のproduction preview、低sample、共有小物なしであり、最終品質・配置の証拠には数えない。
初回manifestと画像条件も別ファイルに保存した。

検出・修正した問題: 床/壁の同面黒線、26の交互階段と屋根接続、パラペット下の浮き、窓に重なる盤と案内板、
42の過剰な汚れ反復、51/52の長すぎる窓、透明材の意味名、52の設備交差・全幅斜板による頭上阻害、
C群の壁設備の支持と屋根角の接続。最終LODレビューでは54Farで大きな受水槽が消える差も発見した。
修正前Farは `pre-fix-office-54-far.jpg` と別manifestに保存。70庇柱の4cm不足も延長し、
実三角形による接触検査と負例を追加。
26の俯瞰で接続床と踊場の同面重複を検出（`pre-fix-office-26-roof.jpg`）。全A群の笠木隅の4cm重複も
突合せへ修正し、27にはテラス側方笠木を追加した。歩行面の接触/非重複と笠木全組の重複負例を検査へ追加。
27のテラス床と下階壁の同面重複、側方パラペットの接合も修正し、配列・Y軸90度回転を展開する接合検査と負例を追加した。
各問題の最終形状へ再出力・再撮影した。

個別所見: [A群](../../medium-office-a-2026-10-11.md) / [B群](../../medium-office-b-2026-10-11.md) /
[C群](../../medium-office-c-2026-10-11.md)。主担当も全9棟の実画素と、統合した一覧を確認した。

## テスト・保存互換

`baseline-summary.json`: 185件中168成功・16失敗・1未実行。
`final-summary.json`: 186件中169成功・同じ16既存失敗・1未実行。新規失敗0。
全target buildはWindows専用2targetがWindows.h不在で失敗、Linux対象の生成は成功。
集約の終了code8と未実行を隠していない。関連6試験も最終ソースで全成功。

`catalog-comparison.json`: 全145既存保存revisionがdocument/Near mesh hashとも不変、追加は9rev2のみ。
低密度22/23/24/57のrev1/rev2を含む。試験が書き出した対象外住宅archive13件は事前内容へ復元・hash確認。
初回4新規fixture失敗と修正の過程は `initial-*` と `test-comparison.json` に残す。

## 残る制約

CPU材質は近似。夜は発光値を暖色の定常発光に置き換え、nativeの部屋別点灯・時刻マスク・反射・影は再現しない。
看板は実UVのままで、画像編集による文字/向きの修正をしていない。
Aの窓は不透明な窓テクスチャ、B/Cは透明窓・床・天井、C一部ロビーは受付形状まで。
全館家具や館内歩行経路、機能するエレベーター/避難シミュレーションは制作していない。
Windows/DX12表示、実時間LOD遷移、都市全体GPU性能、既存の大量頂点破損、master合格は未検証。

## 確認画像への入口

[9棟の一覧](medium-offices-overview.jpg) / [Library保存結果](library-delivery.json)。

|ID|昼夜・LOD・3配色（各19枚）|旧版（各3枚）|
|---:|---|---|
|25|[現行画像一覧](office-25-comparison-contact.jpg)|[旧版画像一覧](office-25-before-contact.jpg)|
|26|[現行画像一覧](office-26-comparison-contact.jpg)|[旧版画像一覧](office-26-before-contact.jpg)|
|27|[現行画像一覧](office-27-comparison-contact.jpg)|[旧版画像一覧](office-27-before-contact.jpg)|
|42|[現行画像一覧](office-42-comparison-contact.jpg)|[旧版画像一覧](office-42-before-contact.jpg)|
|51|[現行画像一覧](office-51-comparison-contact.jpg)|[旧版画像一覧](office-51-before-contact.jpg)|
|52|[現行画像一覧](office-52-comparison-contact.jpg)|[旧版画像一覧](office-52-before-contact.jpg)|
|54|[現行画像一覧](office-54-comparison-contact.jpg)|[旧版画像一覧](office-54-before-contact.jpg)|
|70|[現行画像一覧](office-70-comparison-contact.jpg)|[旧版画像一覧](office-70-before-contact.jpg)|
|71|[現行画像一覧](office-71-comparison-contact.jpg)|[旧版画像一覧](office-71-before-contact.jpg)|

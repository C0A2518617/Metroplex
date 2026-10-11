# 青葉青果：商業施設の制作見本

対象は ID8 `Corner Grocery`、Commercial / Low / level 1。基準は `ac9ac2296ab6dce1d03a357c7541947256c2411c`、ブランチは `codex/systems-visibility-review`。
以前の専用制作 `greengrocer.h`（青葉青果v5、公開revision 1）を保存し、新規revision 2を制作する。他の商業28棟は対象外。

## 目的と表現の分担

4.5×6mの小さな日本の青果店を、通常街路と近景の両方で用途が読める見本にする。
店先の台・箱・庇・枠・値札と主要設備は立体。箱ごとの傾いた不透明画像面で商品密度を出し、
少数の原寸商品を手前に重ねて輪郭と奥行きを補う。店内の写真面は奥壁の局所に置き、入口や通路を塞がない。
これは浅い画像表現と立体什器の組合せであり、画像の中の棚・小道具を歩ける3D室内として扱わない。

資料は[旧制作記録](../references/production_guides/GREENGROCER_AGENT_PROMPT.md)と、今回の変更前productionメッシュの3視点。
新しい実店舗写真は使用していない。寸法・年代感・見えない部分はゲーム用の設計仮定で、実測や法規適合を主張しない。
[教科書](make_building.md)、[実装](make_building_implementation.md)、[事例](make_building_cases.md)、[記録テンプレート](make_building_templates.md)に商業へ再利用する工程を追記する。

## 画像素材

|素材|生成元・画像|用途|区画・UV|
|---|---|---|---|
|`grocery_produce_atlas_v01`|OpenAI ImageGen 2026-10-11、1536×1024|不透明な箱ごとの青果密度|3列×2行。上段：小松菜・人参・キャベツ、下段：トマト・ミカン・ジャガイモ|
|`grocery_interior_daynight_v01`|OpenAI ImageGen 2026-10-11、1254×1254|店内の局所的な奥壁|2列×2行。上段昼／下段夜、左：棚、右：作業壁|

生成プロンプト全文は同名 `.prompt.txt`。元画像を直接確認し、生成した実ファイルをマテリアルへ登録した。
どちらも不透明で、商品画像にalphaの重ね描きや昼夜の発光は使わない。画像は実店舗の撮影資料ではない。
商品区画は各辺3%内側へUVを収める。nativeではmip上限2を使う。正方形の元画像を横長の箱へ引き伸ばさず、22枚の支持された正方形パッチへ分ける。店内も3%の余白を持ち、浅い面のため工業用の視差処理を使わない。
昼夜画像は同構図を生成した近似で、画像内の小物は完全に同一ではない。nativeの時間補間と照明はCPU撮影で再現したとしない。
既存texture sliceを移動せず144/145を追加し、新しい厳密な材質名とsliceの組だけに対応を限定する。

## 見直す箇所と検査

変更前の側壁の黒帯・窓上の空き・棟と軒の接合を、壁の分割・見込み・屋根端の寸法から修正する。
巨大だった商品は、例えばトマト約7cm、ミカン約6.5cmへ見直す。写真の見え方も立体の大きさと合わせて実画素で確認する。
正面の客動線、側方から裏口へ回る搬入、会計台まわり、設備の支持と接続を分けて検査する。
画像面の支持、台脚の接地、庇の頭上、窓・戸の実開口はテクスチャの印象だけで合格にしない。

[検査の範囲](visual-reviews/grocery-2026-10-11/validation-scope.md)に、自然選択、直接建築と課金rollback、
ゴースト、回転、保存、同期・非同期、建設中、配色とLODの契約を記録する。
LODでは商品密度を示す画像を保持し、Near専用の少数の立体商品を省く。材質の意味別配色は建築部分だけに作用させる。

## 検証・公開記録

実メッシュの最終22画像を[新旧一覧](visual-reviews/grocery-2026-10-11/grocery-overview.jpg)、[全視点](visual-reviews/grocery-2026-10-11/grocery-8-comparison-contact.jpg)、[旧版](visual-reviews/grocery-2026-10-11/grocery-8-before-contact.jpg)に保存した。
[実画素レビューと修正・限界](visual-reviews/grocery-2026-10-11/cpu-review.md)、[撮影manifest](visual-reviews/grocery-2026-10-11/archive-manifest.json)が根拠。棟端の黒い重複、商品画像の横伸び、Compact内壁と清掃具支持、入口の画角を修正して再撮影した。
本体はNear 8,552 / Compact 2,680 / Far 5,900頂点、配置後は8,708 / 2,804 / 5,908頂点。旧本体Nearは17,904頂点。

最終の正式構成 `web-ui-release` は、関連3件成功。集約は **190件中173成功・既存16失敗・1未実行、新規失敗0**。
同条件の基準187件中170成功・16失敗・1未実行に対し、追加3件が成功した。既存17件の失敗／未実行理由も、パスと時刻だけを正規化して全文一致する。
既存164revisionのdocument・Near mesh hashはすべて同一で、追加はID8 revision 2だけ。
[最終結果](visual-reviews/grocery-2026-10-11/final-summary.json)、[既存版比較](visual-reviews/grocery-2026-10-11/catalog-comparison.json)、[失敗理由比較](visual-reviews/grocery-2026-10-11/failure-reason-comparison.json)、[検査前提の修正記録](visual-reviews/grocery-2026-10-11/REGRESSION_COMPARISON.md)を参照。
全targetビルドには従来どおり `Windows.h` がないため `metroplex` と `metroplex_render_benchmark` の失敗が残る。
道路素材・UIアイコン等の未取得／未生成条件は基準と同じ。既存16失敗を合格へ置き換えたり、閾値を緩めたりしていない。

新素材の実ファイルはローカルで使用できるが、LFS batchとデータ転送のHTTP 200後、登録verifyが403 Forbiddenで失敗する。空キャッシュからの取得は2枚とも404。
[対象OID・容量・取得結果](visual-reviews/grocery-2026-10-11/lfs-delivery-status.json)を参照。ユーザー指示に従い別経路・認証変更で回避せず、ゲーム素材のLFS設定を維持し、未登録ポインタだけをpushしない。
revision 2のローカルcommitは `0cfeab61a550a909959163a38120aaae5bd0289c`。リモートは基準SHAのまま。コード・素材の受け渡しZIPはLibraryへ保存されていない。確認画像だけを保存し、一覧画像は `libfile_a1deaf0371c4819199c5de2d63c808e2` version 0、昼夜比較は `libfile_42dfa141ece08191ab2a077af8e7c643` version 0。今回も画像以外のアップロードやLFS制約の回避は行わない。
Linux/Cycles CPUとWindows/DX12本番は区別する。GPU時間・街区全体の性能は未計測で、頂点数の減少をGPU高速化と断定しない。

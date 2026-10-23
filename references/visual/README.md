# Visual references

人間が目標として選んだPNG / JPEG / WebPを置く。ファイル名・出典・対象の用途をこのREADMEに追記する。現在の作業用スクリーンショットを自動的にreferenceへ昇格させない。

生成キャプチャ・修正前画像・レビュー結果は `out/visual_review/` に保存する。

## 保存した参照資料

- [モデルカタログ](model_catalog/README.md)：旧docsから選んだ建物・施設・道路・鉄道の一覧画像。撮影時点の参考であり、現行ビルドの品質判定には使わない。
- [レビューツールの固定入力](review_inputs/README.md)：比較用ハッシュと固定カメラ。生成結果とは分けて保管する。

使用例: `dev.bat visual chkreference -i out/visual_review/current.png -r references/visual/target.png`

`ekimae-gemini/user-target.png`: 2026-10-13にユーザーが添付したGemini生成の五条ビル。カタログ45の外観改善の固定目標。
`ekimae-gemini/original.png`: 同時に添付された元建物の画像。変換入力と修正前比較に使用。

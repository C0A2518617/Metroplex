# 不合格88モデル 作り直しレビュー資料

このディレクトリは、ユーザー監査で不合格となった88モデルについて、モデル改修直後の `build06` で撮影した比較レビュー資料です。2026-09-20時点で並行して進行した20万人都市向けの壁・屋根・道路テクスチャ変更より前の撮影を含むため、**現在の最終ビルド全体を表す画像ではありません**。

## 原本と判定の扱い

- 判定原本: `../kansa_result.csv`
- SHA-256: `9ED60A2E000CC4E0E30E21458E52838345C857010DA96399E57D8AA1EE29BA3E`
- 対象: 88件
- CSVの判定欄と備考欄は変更していません。
- この資料は比較撮影であり、合格判定を代筆・付与するものではありません。最終判断はユーザーのレビュー結果を正とします。

## 閲覧方法

`index.html` をブラウザで開くと、各対象について次の3画像を切り替えて確認できます。

- `before/`: 元の監査画像
- `after/`: 改修直後 `build06` のA側画像
- `reverse/`: 同じ改修モデルのB側画像

A側とB側は同じモデルを反対方向から撮影しています。モデルごとに正面方向が異なるため、片側だけでなく両方を確認してください。画像は固定昼間・俯瞰のレビュー用であり、都市内の実距離、時間帯、LOD、周囲の建物や地形を含む最終見え方の代替ではありません。

## 完全性の確認

`out/kansa-rebuild-20260920/source-selection.json` を基準に機械照合し、以下を確認しました。

- `source-selection.json`: 88件、モデル名は88件すべて一意
- `before/`: 対応PNG 88件、欠落0、余分0
- `after/`: 対応PNG 88件、欠落0、余分0
- `reverse/`: 対応PNG 88件、欠落0、余分0
- `index.html`: `source-selection.json` と同じ88モデル名と元備考を保持し、各モデルから `before` / `after` / `reverse` のPNG URLを生成
- `capture-final-a.log`: `COMPLETE models=88 review CSV untouched`
- `capture-final-b.log`: `COMPLETE models=88 review CSV untouched`

## ビルドとテスト記録

- `build06.log`: `[Metroplex] web-ui-release build passed.`
- `tests-all01.log`: 全92テスト中90件成功、`metroplex_asset_preview_tests` と `metroplex_color_space_tests` の2件失敗
- 色分類修正後の `tests-focused02.log`: `metroplex_color_space_tests` は成功。対象11件中10件成功、`metroplex_asset_preview_tests` のみ失敗
- その後の最新単独実行では `metroplex_asset_preview_tests` 成功と報告済み。ただし、その記録はこのディレクトリ内の上記一括ログとは別です。
- 20万人都市変更を含む最終の全テストと再撮影は、このREADME作成時点では親タスクで実行中です。

## スコープ上の注意

この88件比較は「不合格モデルの形状・構成改修直後」を確認する資料です。その後に追加された20万人都市向けのファサード、舗装、瓦、陸屋根などの素材変更は、これらの画像へ反映されていない場合があります。最終製品状態を確認する際は、最新ビルドの都市実機キャプチャを別途参照してください。

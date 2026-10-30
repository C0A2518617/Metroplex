# レビューツールの固定入力

比較ツールと記録済みの画像レビューが参照する固定入力を選んで保存する。

| 入力 | 利用先 |
| --- | --- |
| `daily-shops-2026-10-12/baseline-document-hashes.txt` | 日常店舗・中高密度商業の比較ツール |
| `medium-commercial-batch4-2026-10-12/baseline-current-hashes.txt` | 中高密度商業の比較ツール |
| `gojo-polish-2026-10-14/cameras.json` | `tools/scripts/capture_building.py` |
| `minamo-polish-2026-10-14/cameras.json` | `tools/scripts/capture_building.py` |
| [performance-quality-20261031/](performance-quality-20261031/README.md) | 10月31日のFPS・画質レビューの6画像、集計と識別情報 |

基準値は歴史的な比較入力で、現在のアセットと一致するとは限らない。比較を通すために更新しない。新規の画像・計測・manifestは`out/`へ出力し、固定の比較入力として採用した画像と集計だけを日付付きでここへ保存する。全ログ・個人のセーブは含めない。

# レビューツールの固定入力

旧docsの画像レビューから、現在のツールが読む基準データだけを選んで保存した。

| 入力 | 利用先 |
| --- | --- |
| `daily-shops-2026-10-12/baseline-document-hashes.txt` | 日常店舗・中高密度商業の比較ツール |
| `medium-commercial-batch4-2026-10-12/baseline-current-hashes.txt` | 中高密度商業の比較ツール |
| `gojo-polish-2026-10-14/cameras.json` | `tools/scripts/capture_building.py` |
| `minamo-polish-2026-10-14/cameras.json` | `tools/scripts/capture_building.py` |

基準値は歴史的な比較入力で、現在のアセットと一致するとは限らない。比較を通すために更新しない。新規の画像・計測・manifestは`out/`へ出力する。

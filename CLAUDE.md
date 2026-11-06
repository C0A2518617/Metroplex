# Metroplex

作業手順は [docs/developer_playbook.md](docs/developer_playbook.md)、現在の優先課題は [docs/06_現状と課題.md](docs/06_現状と課題.md) を読む。

- 編集中の確認は `build.bat test-fast` / `build.bat test-related <パターン>`。`build.bat test` は区切りで1回。
- 見た目の確認は `dev.bat props` / `dev.bat sheet` で複数枚を1枚に連結してから読む。
- 見た目を固定するテスト（1px差、メッシュhash、個別prop）を追加しない。
- 構成は `web-ui-release`、Pythonは `python3`、画像は PNG / JPEG / WebP。
- 撮影物・ログは `out/` に置き、コミットしない。
- `workplace/` のUIを変えたら、実機で確認する（`ui-capture` スキル）。文字は `--mp-type-*`（85%で実効12px以上）、フォントは `--mp-font-ui`（Inter + Noto Sans JP）を使い、直書きしない。
- 作業はブランチを切って行う。実装をCodexに任せるときは `codex-delegate` スキルを使う。
- ゲーム・WebView2・テストexeを起動する作業では、先に `powershell -NoProfile -File scripts/watch_error_dialogs.ps1` をバックグラウンドで起動する。クラッシュのエラーダイアログはプロセスを止めるが、AIには見えない。検出すると `out/error-dialogs.log` に記録してOKを押し、終了コード3で終わる（終了通知＝ダイアログ検出）。通知が来たら原因を調べてから再起動する。

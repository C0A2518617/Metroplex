---
name: ui-capture
description: Launch the built game and capture/measure the real WebView2 UI (trays, panels, fonts, text below the minimum size). Use after any change under workplace/ (CSS, fonts, HUD/tray components) to confirm it in the running game, or when asked to screenshot or inspect the HUD.
---

# 実機UIの撮影・計測

`workplace/` を変えたら、テストだけで済ませず実機で確かめる。手順は固定。

## 手順

1. ビルド（Web UI も製品に入る）。PowerShell で実行する。bash の `cmd //c` 経由は `build.bat` を見つけられない。

   ```powershell
   .\build.bat build
   ```

2. 撮影と計測。ゲームを起動し、WebView2 のデバッグ接続で全トレイ・主要パネルを開いて撮影し、終了する。

   ```powershell
   powershell -NoProfile -ExecutionPolicy Bypass -File scripts/ui_probe.ps1 -OutDir out/ui-probe-<日付や目的>
   ```

   - 出力（`out/` 配下、コミットしない）: `tray-*.png` 8枚、`panel-*.png`、`idle.png`、`report.json`。
   - 終了コード: 0 は合格、2 は基準未満の文字あり（一覧を標準出力に出す）、1 は失敗。
   - 主な引数: `-Terrain default`（地形あり）、`-Population`、`-UiScale 0.85`、`-MinPx 12`。
   - 前回と比べるときは、別の `-OutDir` に撮って並べる。

3. 画像は1枚ずつ開かず、`dev.bat sheet "out\...\tray-*.png" --columns 4 --output out\sheets\<名前>.jpg` で連結してから読む。小さい文字は連結で縮むので、問題の箇所は元画像を切り出して拡大する。

4. `report.json` の `idle.families` で、使われているフォントを確認する。想定は `Inter, "Noto Sans JP", ...`。`loadedFonts` が `loaded` であること。`Arial` が出たら、フォームの継承漏れ。

## 基準

- 実効12px以上（UI倍率85%の初期値で）。設計値では `--mp-type-caption`（14.2px）以上。`font-size` を直書きせず、`workplace/ui/src/styles/tokens.css` の `--mp-type-*` を使う。
- 新たな `!important` や `:root body #frame ...` のような高詳細度セレクタを足さない。元の指定値を直す。

## 注意

- 撮影中はページ背景を単色に差し替えている（本来は3D画面が透けて見える）。見た目の最終確認ではない。
- ツールボタンはDOMに隠しのものがあるので、スクリプトは見えているものだけを押す。画面構成が変わって数が合わなくなったら、`scripts/ui_probe.cjs` の `TRAYS` と `PANELS` を直す。
- playwright は Codex のランタイム内のものを使う。見つからなければ環境変数 `PLAYWRIGHT_MODULE` にパスを指定する。
- 撮影後にゲームが残っていたら `Stop-Process -Name metroplex`。
- 倍率違い（75/100/125%）、Accessible 密度、OS表示倍率150%は未対応。必要ならUI設定を変えて撮り直す。

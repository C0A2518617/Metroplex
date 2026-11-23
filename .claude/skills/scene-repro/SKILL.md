---
name: scene-repro
description: セーブを読み込み、指定したカメラ位置でゲームを起動して、UIなしのシーン画像を撮る。地形・LOD・影などの「この場所でこう見える」不具合を、ユーザーの実機確認なしで再現・比較するときに使う。
---

# 場面の再現撮影

既存の `scripts/measure_saved_city.ps1` が、セーブ読み込み → カメラ指定 → シーン画像（BMP）まで一度で行う。新しい仕組みは不要。

## 手順

1. 先に `powershell -NoProfile -File scripts/watch_error_dialogs.ps1` をバックグラウンドで起動する（CLAUDE.md）。
2. セーブを選ぶ。最新の自動保存: `$env:LOCALAPPDATA\Metroplex\saves\cities\<id>\autosave_0.mplxsave`（フォルダは更新日時で選ぶ）。
3. カメラ位置は `%LOCALAPPDATA%\Metroplex\logs\metroplex.log` の `Slow play window ... camera=(x,z,height,pitch,yaw)` から取る。時刻はUTC（JSTは+9時間）。
4. 実行（出力先は未作成のフォルダ。`out/` に置く）:

```powershell
.\scripts\measure_saved_city.ps1 -Save <セーブ> -OutputRoot out\<名前> `
  -CameraX <x> -CameraZ <z> -CameraHeight <h> -CameraPitch <p> -CameraYaw <y> `
  -SceneCapture -NoUiPreview -Paused -Seconds 40 -WarmupFrames 900
```

5. 画像は `out\<名前>\result.txt.scene.bmp`。読む前に `python3` + Pillow で JPEG に縮小する。
6. 比較は `-TerrainDebug <lod|normal|shadow|overview-albedo|...>` を変えて同じ座標を撮り、並べて見る。環境変数（`METROPLEX_DEBUG_NO_LANDSCAPE_OVERVIEW` など）は `scripts/` の外で `$env:` に設定してから実行する。

## 注意（検証済みの落とし穴）

- 実際に適用された姿勢は `result.txt` の `camera_*` / `camera_eye_*` にある。必ず確認する。
- ログの `height` と `-CameraHeight` は同じ量ではない可能性がある。2026-11-22 の試行では、ログ775.9を渡すと適用値が1394.7（目の高さ632 m）になり、元の場面と一致しなかった。
- 一致しないときは、`--capture-eye-x/y/z=`（目の実位置を指定する既存の引数、`acceptance_setup.inc`）を使う撮影経路を検討する。`scripts/capture_city_new200k.ps1` が使用例。
- 撮影物・ログはコミットしない。

## 合成テスト島（山・崖・砂浜・ラグーン・湿地・高原・岩礁が5 km 四方に全部ある）

実マップの標高は約1 km 格子なので、5 km の窓には、崖や湿地や山が同居しない。見たい地形が実マップのどこにあるか探す代わりに、合成の島で、毎回同じ場所を撮る。

```powershell
# 島の標高ファイルを生成（out/test_island/、コミットしない）し、全特徴を撮って1枚のシートにする
.\scripts\capture_test_island.ps1 -OutputRoot out\island -Hour 10 -Weather clear
# 一部の特徴だけ、時間帯を変えて
.\scripts\capture_test_island.ps1 -OutputRoot out\island-dusk -Features marsh,lagoon -Hour 18.7
# 任意の姿勢（measure_saved_city.ps1 に直接渡す）
.\scripts\measure_saved_city.ps1 -FreshTerrain japan-full -JapanDem out\test_island\test_island.mjp `
  -OutputRoot out\x -CameraX 0 -CameraZ 0 -CameraHeight 4500 -CameraPitch 1.45 -CameraYaw 0 -CameraTarget 0 `
  -SceneCapture -NoUiPreview -Paused -Seconds 40 -WarmupFrames 900
```

- 島は、原点（東京）を中心にした5 km 四方。座標は、東が +X、北が +Z（メートル）。特徴の位置と地面の高さは `out/test_island/test_island_bookmarks.json`。
- `--japan-dem=<file>` は、1:1の標高を差し替える診断用の起動引数。ヘッダの予約語は「1単位のmm」（0=m、島は100=0.1 m）。海は負の標高で表す（出荷ファイルは無効値）。
- 水は、標高が0 m 以下の所だけ（湖は別種ではなく、海面下の窪み）。
- 画像のタイル化は `scripts/contact_sheet.py <shots.txt> <out.jpg> [列数]`（行は `名前|bmpの絶対パス`）。PowerShell から python を呼んで画像を保存すると、保存されないことがある。Bash で実行する。
- 時間帯・天候の比較は `-Hour`（0〜24）と `-Weather clear|rain`。

## 継ぎ目の測定（近景ページと遠景の境界の明るさの比）

```powershell
.\scripts\measure_seam.ps1 -OutputRoot out\seam -Save <1:1日本のセーブ> `
  -CameraX -9000 -CameraZ 6000 -CameraHeight 160 -CameraPitch 1.1 -CameraYaw 0.8 -CameraTarget 5 `
  -EnvToggles 'METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL=0'
```

- 表現の表示（緑=近景ページ、赤=遠景）と深度の表示から境界の細い帯（両側 8〜30 画素）を作り、最終画像の内側/外側の平均の比を、方向別と距離別（深度の5分位）に出す。1.00 が継ぎ目なし。合否判定ではなく診断の数値（場面で変わる）。
- 距離とともに比が下がるなら、距離に依存する段階（今日の例では、仮想材質の読み出し経路）が原因。
- `-EnvToggles` は、環境変数を切り替えた最終画像を、1つずつ追加で撮って、同じ表にする。
- 2026-11-23 時点の実地図（東京の低地、昼）: 全体 0.983、仮想材質オフ 0.968。

## 出力の大きさ
- `measure_saved_city.ps1` は、実行後に隔離プロファイル（キャッシュ・WebView2・自動セーブ・セーブの複製。100 MB〜1 GB超）を消し、ログだけ `logs/` に残す。全部残すときは `-KeepProfile`。
- `out/` が膨らんだら `scripts/clean_out.ps1`（既定は一覧のみ。`-OlderThanDays 7 -NameLike 'q-*' -Apply` で削除）。

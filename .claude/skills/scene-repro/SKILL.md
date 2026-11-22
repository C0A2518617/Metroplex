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

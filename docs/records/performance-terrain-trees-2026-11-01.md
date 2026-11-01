# 小さな街の重さの調査（2026-11-01）

人口43人の街が約29 FPSしか出ない問題の途中経過。次の作業は**木と地形の軽量化**。

## 測り方

保存都市の計測は `scripts/measure_saved_city.ps1` を使う。元のセーブは必ずコピーしてから渡す。

```powershell
./build.bat build
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/measure_saved_city.ps1 `
  -Save <コピーしたセーブ> -OutputRoot out/perf-<新しい名前> -Speed 1 -Seconds 20 -WarmupFrames 300 `
  -CameraX -520 -CameraZ -2380 -CameraHeight 120 -SceneCapture
```

- 出力先は毎回新しい名前にする。結果は `<OutputRoot>/result.txt`、画像は `result.txt.scene.bmp`。
- カメラ座標は計測に使った街のもの。街が変われば道路の位置に合わせる。
- 検証した街のセーブは `%LOCALAPPDATA%\Metroplex\saves\cities\` の下にある。人口43人の街は `bb36c53b2c70d39274b468e878f11d84`。
- `result.txt` の `actual_population` がその街の人口と合うことを**必ず確かめる**。
- ゲーム起動中は `metroplex.exe` をビルドできない。起動中のプロセスは勝手に終了させず、閉じてもらう。

### 間違えやすい点

- `--perf-city-source` は `--perf-ui-soak` なしでは無視され、人口1,000人の固定シーンを測る。
- `--perf-height` は画面の縦解像度で、カメラの高さではない。カメラは `-CameraHeight`。
- 同じ条件でも28.3〜29.3 FPSのばらつきがある。差は複数回で判断する。

## 結果

条件: 人口43人、1920×1080、3D描画は7割（動的解像度）、graphics=1、上限60、Radeon内蔵GPU（7530U相当）。

| 項目 | 値 |
|---|---:|
| 平均FPS | 約29 |
| 下位1%のFPS | 約17〜18 |
| GPU合計 | 33.5ms |
| 地形 `gpu_terrain_detail_ms` | 12.7ms |
| 建物 `gpu_buildings_ms` | 8.2ms |
| 木 `gpu_vegetation_ms` | 7.8ms |
| 仕上げ `gpu_post_ms` | 4.8ms |
| 水 `gpu_water_ms` | 2.4ms |
| 三角形 / 描画回数 | 約194万 / 136 |

利用者の `settings.ini` は `frame_rate_limit=30` なので、通常プレイでは30で頭打ちになる。GPUに33ms以上かかるため、上限を外すだけでは大きく伸びない。

## 分かっていること

### 地形（12.7ms）

`shaders/terrain.hlsl` の `mainPS` は約1,150行ある。計算を使い回す仕組みが2つあるが、この計測では動いていない。

| 仕組み | 計測値 | 状態 |
|---|---|---|
| 特殊化シェーダー | `specialized_terrain_selected_frames=0` | 既定ON、5種のパイプラインは作成済み。選ばれない理由は未解明 |
| 地形マテリアルキャッシュ | `terrain_material_cache_hit_frames=0` | 有効だが命中も作成も0回。条件の `material_cache_early_occluders` と `use_specialized_terrain` が候補。キーは揺らぎ込みの投影と完全一致で比較している |
| 仮想マテリアル | `virtual_material_selected_frames=0` | 除外が多い。`sampling=29583`（うち `nearplane=26710`）、`water=2332`、`geometry=2672`、`viewport=2784` |

- 入口: `engine/graphics/dx12/dx12_renderer.cpp` の `select_terrain_pipeline`、`material_cache_eligible`、`specialized_terrain_allowed`。
- `METROPLEX_EXPERIMENTAL_SPECIALIZED_TERRAIN=1`、`TERRAIN_MATERIAL_CACHE=1`、`NORMAL_COMPOSITE=1` を試したが数値は変わらなかった。
- `specialized_terrain_selected` は描画の途中で false に初期化される。集計の取り方が誤っている可能性も確かめる。

### 木（7.8ms）

起動ログでは人口43人の街で約100万本を準備している（`Vegetation stands ... scene_source_trees`）。画面の木が少ないのに7.8msかかる理由は未調査。三角形の内訳も未確認。入口は `gpu_vegetation_ms`、`engine/graphics/vegetation_visibility.h`、`docs/guides/vegetation_screen_lod.md`。

## 誤りだった見立て

- 「建物描画がGPU時間の3分の2」は固定シーンを測った結果で、この街には当てはまらない。
- 影の負荷はこの計測の上位に入っていない。解像度512×512は画質の問題として別に扱う。

## 関連して未解決のもの

- 真っ黒に見える建物（給水塔の足元の黒い四角を含む）。原因未調査。
- 起動直後に数秒操作できない。ロード画面が別ウィンドウで画面がずれる。
- 道路脇の茶色い帯。区画の地面の表現らしいが未確定。
- 地形の画質が古く見える（3D描画7割の影響が大きいはず）。軽くなれば解像度を戻す。

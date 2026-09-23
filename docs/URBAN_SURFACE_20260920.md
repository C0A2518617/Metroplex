# 都市表面・接地感の改善（2026-09-20）

添付された Cities: Skylines II の都市部を参照し、既存の SSAO / TAA / Bloom / Tone Map を前提に、影と都市表面を変更した。モデル一式の作り直しや参照画像の加工ではない。

## 実装

### 太陽影

- 単一 2048² から、2048² × 3 層の入れ子型カスケードへ変更。Low は 2 層を描画する。
- 視線深度で単純に切り替える方式ではなく、受光位置の light-space coverage で選択し、隣の層とブレンドする。
- 近景の電柱・縁石と、街区スケールの建物影を同時に保持。従来の Medium 720 m / High 1200 m のカメラ高度での打ち切りを変更した。
- 太陽方向に揃った texel snapping、段階的な投影幅、既存のキャッシュと時刻量子化を利用する。
- 深度バイアスを世界座標のメートル基準に変更。法線方向の受光位置補正、PCF、High の限定的な接触硬化を共通化した。
- 道路、地形、アセット建物、フォールバック建物で同じ影シェーダーを利用。定数が増えたため、light root constants をフレーム別 CBV に変更した。

### 接地影と AA

- 半解像度の broad AO と、フル解像度の小さな接触 AO を組み合わせる。
- 半解像度バッファは可視率だけでなく実サンプルの線形深度・法線を保存。深度と面の向きでアップサンプリングをガイドする。
- 点サンプルの深度と復元位置の画素中心を一致させ、斜面上の偽の凹凸を抑制した。
- 近傍深度の外挿誤差で法線の信頼度を評価。極細の窓枠など、面を推定できない箇所を黒い窪みとして扱わない。
- AO を TAA / FXAA の後に描き足さず、temporal resolve の前に適用。局所光・Bloom はその後で合成する。
- 正射影の深度・位置復元も修正。明るい発光部への適用を弱めるが、これは radiance proxy であり、diffuse/emissive 分離 G-buffer ではない。

### 道路・敷地・素材

- 路面の細部をカメラ高度ではなく画素のワールド座標面積で減衰。近くの路面が広角カメラだけで無地に切り替わらない。
- アスファルトの骨材、舗装パネルごとの値の差、縁石の汚れを調整した。
- 敷地端の変化を UV 比率から実寸幅へ変更。舗装端の汚れ、部分的な苔、芝・砂利・土の端を写真テクスチャ適用後にも残す。
- コンクリートの大判目地と歩道の小判舗装を分離。遠景では細線を減衰させる。
- 裸の鉄・亜鉛だけを導体反射に分け、塗装金属を一律にクローム扱いしない。地表の疑似凹凸も過剰にならない振幅に調整した。

## 利用

`build/web-ui-release/bin/metroplex.exe` を通常通り起動する。影・AO・路面の変更は通常の描画にも適用される。導体の反射などの高度な材質評価は **Cinematic** プリセットで確認できる。ユーザーの画質設定自体は変更していない。

## 検証記録

- 必須の `build.bat build`（web-ui-release 全ターゲット、Web UI 検証）を使用。
- カスケードの入れ子、投影の深度係数、微小パン時の安定性、非有限カメラ入力をテストに追加した。
- AO の実装に合わせて既存のソース契約テストを更新。画像による評価を置き換えるものではない。
- `build-final.log`: 最終版の web-ui-release ビルド・Web UI 検証を通過。
- CPU 系は初回 72 / 73 件を通過。残る `asset_preview` は旧 AO のソース文字列契約だったため実装に合わせて更新し、最終版で `asset_preview` / `mesh_visibility` / `color_space` の 3 件を再実行して通過した。
- `tests-gpu-final.log`: 最終版の GPU / 実機系 18 / 18 件を通過（292.12 秒）。CPU 系の再実行を含め、計 91 件の各テストで成功を確認した。一括実行のログがすべて成功に書き換わったという意味ではない。
- 最終版の実画面 6 枚（昼の street / hero / industrial / distant、夜の street / hero）を出力。昼夜と距離別の画像を確認した。

### 性能（RTX 3080 / 1920 × 1080）

- `benchmark/render_benchmark.json`: Release / **Medium** / VSync 無効、14 区間。correctness / performance / resource plateau の失敗フラグはすべて false、終了コード 0。
- スクリーンショット処理を除く 28,757 フレームの最大フレーム時間は **16.35 ms**。近景移動の p99 は 12.26 ms、街区移動は 13.69 ms。地形穴・無効ページも検出されなかった。
- 5 回のスクリーンショット処理は上記から除外され、最大 66.78 ms。起動やキャプチャを含めて常に 60 fps という結果ではない。
- `cinematic-performance/result.txt`: コピーした 10 万人都市、**Cinematic**、15 時、駅周辺固定カメラ、シミュレーション停止、180 フレーム準備後の 20 秒。60 fps 上限で平均 **58.98 fps**、1% low **48.44 fps**、フレーム時間 p99 **17.28 ms**、平均 GPU **7.24 ms**。
- この追加計測では画像 readback を要求していない。スクリプトが生成する `capture.json` の readback に関する定型注意書きではなく、実際の引数（`--perf-scene-capture` なし）を参照すること。
- 同条件の変更前の性能値は取得していないため、高速化したとは判断しない。Cinematic の測定は停止・固定視点の診断であり、プレイ中や高速移動時の性能を保証しない。

出力: `out/urban-surface-20260919/`

- `before/`: 変更前。同一の 10 万人都市、15 時、Cinematic。
- `verified-day/`, `verified-night/`: 中間確認画像。
- `final/`: 最終画像。BMP と同内容の閲覧用 PNG を保存。
  - [都市俯瞰・昼](../out/urban-surface-20260919/final/tamagawa100k-hero-15.00.png)
  - [道路近景・昼](../out/urban-surface-20260919/final/tamagawa100k-street-15.00.png)
  - [工業地・昼](../out/urban-surface-20260919/final/tamagawa100k-industrial-15.00.png)
  - [遠景・昼](../out/urban-surface-20260919/final/tamagawa100k-distant-15.00.png)
  - [都市俯瞰・夜](../out/urban-surface-20260919/final/tamagawa100k-hero-21.00.png)
  - [道路近景・夜](../out/urban-surface-20260919/final/tamagawa100k-street-21.00.png)
- `tests-cpu.log`, `tests-focused-final.log`, `tests-gpu-final.log`: 回帰テストの記録。
- `benchmark/`, `cinematic-performance/`: 性能計測の生データ。

再現例:

```powershell
& scripts/capture_tamagawa_100k.ps1 -SkipBuild `
  -OutputDirectory out/urban-surface-review `
  -Views @('street','hero','industrial','distant') `
  -Hour 15 -CameraArguments @('--cinematic')
```

## まだ残る差

- 接地影は画面空間の近似であり、画面外や遮蔽された形状からの AO / GI を再現するものではない。
- ごく細い窓枠・縁石の面には画面空間近似と解像度の制限が残る。微細な模様やちらつきを完全に解消したという評価ではない。
- 地面と敷地の**形状そのもの**の四角さ、樹木・中型小物の密度、建物の反復は今回のシェーダー変更だけでは解消しない。
- 導体環境光は解析的な空・地面の近似であり、反射プローブやレイトレーシングではない。
- カスケードには有限の描画範囲と追加コストがある。全高度・全人口で一定 FPS を保証したものではない。
- Cities: Skylines II 級の完成・同等性を認定する記録ではない。今回の重点は、その差の大きい「影・接地・表面材質」の改善。

既存の未コミット変更、モデル監査用画像・CSV、ユーザーのセーブはそのまま保持。コミットは行っていない。

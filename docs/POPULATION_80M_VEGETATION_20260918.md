# 8,000万人動作試験・樹木更新の非同期化（2026-09-18）

## 対象と限界

- ユーザー依頼は8,000万人の動作試験と樹木更新改善。美術・配置密度・モデル・ゲームルールは変更しない。
- Ryzen 9 3900X／RTX 3080／約32 GiB／Windows 11 Pro Insider Preview、web-ui-release、1920×1080、Medium、60 FPS上限。試験同士とビルドは同時に動かさない。
- 80Mは `--play-city=hachiyo` の8都市圏・192チャンクの集約シミュレーション。8,000万人の個別エージェントではない。Sandboxの検査都市であり、Standardで自然成長させた都市ではない。
- 初期人口80,000,000、建物22,646棟、道路14,558本。カタログ不足・描画上限による建物省略は0。測定中は人口も変動する。
- 80M試験は既存 `measure_shinkyo.ps1` の running-pan／120秒。変更前後のx10比較に加えて、変更後はx1も確認。カメラ高度1000m、pan speed 60、ウォームアップ120フレーム。都市全域を踏破した試験ではない。スクリプトは `--flat-terrain` を渡すが、Hachiyoはアプリ側でgenerator 5・RiverValleyへ上書きする。V6河川の20万人試験と混同しない。
- 変更前exe SHA-256 `A95E769A6661099190B84AF2C596120FF5C90F83835ADD89853F54A6DA95ED5A`、変更後 `C2447088AEE843E9808FBD3368692C7D7FEBA3F0634AEBB0CF72EF04A25850B3`。いずれも既存の未コミット変更を含む。

## 実装

- `AsyncTerrainVegetation` の専用1ワーカーへcanonical配置生成・LOD選択・都市敷地除外を移動。実行中1件＋最新待機1件に制限し、カメラ操作の古い待ち行列を溜めない。
- 地形のresident／stored編集ページは所有コピー、生成用Blueprint／height cacheは不変データを共有。resident pageへの生ポインタをコピー先で再構成する。道路も所有コピーを使用。
- カメラ移動中は前の配置を保持して、完了済み結果だけをメインスレッドへ渡す。地形・道路の内容変更や無効化では古い世代の結果を破棄。終了時はワーカーをjoinしてから所有データを解放する。
- 近・中・遠景の密度、最大タイル数、インスタンス上限、stable ID、位置・縮尺・回転の計算は維持。GPU登録・可視判定は引き続き描画スレッドで行うので、更新コスト全体がゼロになるわけではない。
- 計測にワーカー生成時間、メイン側スナップショット時間、完了／破棄／待機数を追加。重い処理を計測から隠さず、フレーム内停止とバックグラウンド処理時間を分ける。

## 比較結果

### 80M・x10・移動カメラ（各120秒）

| 項目 | 変更前 | 変更後 |
| --- | ---: | ---: |
| 平均FPS | 37.99 | 41.18 |
| 下位1% FPS | 20.26 | 22.51 |
| p99フレーム | 44.18 ms | 40.49 ms |
| 最長フレーム | 79.24 ms | 72.74 ms |
| 樹木更新メイン側最大 | 50.57 ms | 0.64 ms |
| 実効速度（要求x10） | x9.496 | x9.904 |
| 保存成功／要求 | 1／1 | 1／1 |

変更前後とも起動・シミュレーション・描画・自動保存は完走。100ms超フレーム0、シミュレーションtickの途絶区間0。変更後の保存キャプチャ最大9.35ms、ワーカー書き込み560.00ms。ただし60 FPSおよび要求速度を完全に満たす性能合格ではない。遅れも記録するため `-AllowSimulationLag` を使用し、スクリプト完走をx10合格へ読み替えない。

- 変更後CPU平均はsimulation 8.90ms、Web UI用snapshot 1.39ms、render call 4.14ms、other 9.84ms。GPUは7.61ms。CPU側の継続負荷が残る。
- 各1回の比較なのでFPS差のすべてを樹木非同期化の効果とは断定しない。ウォームアップ込みの初回スナップショット最大21.86msは、計測区間内の樹木更新最大0.64msとは別に残る。
- この80Mカメラではworld-layer樹木の可視インスタンスは前後とも0（都市側の景観木は別経路）。**森林を含む樹木更新の改善検証は下記の20万人V6試験で行う。** 80M都市で森林まで高負荷だったという証拠にはしない。

### 80M・通常速度・移動カメラ（変更後120秒）

| 項目 | 結果 |
| --- | ---: |
| 平均FPS | 57.63 |
| 下位1% FPS | 33.66 |
| p99フレーム | 25.94 ms |
| 最長フレーム | 62.02 ms |
| 100ms超 | 0回 |
| 実効速度（要求x1） | x1.0003 |
| 保存成功／要求 | 1／1 |

通常速度は実時間どおりに進行。tick間の最長44.79msは50ms固定tick未満で、x1時のtick無しフレームをシミュレーション停止と誤読しない。保存キャプチャ最大7.85ms、ワーカー書き込み548.41ms。変更後x10／x1の各自動保存を、別プロセスの `--validate-save` から読み込み検証し両方PASS（`save-validation.log`）。これはコンテナ／都市データのロード確認であり、80Mの再ロード後プレイを長時間試したわけではない。

### 20万人・V6河川・x10・UI切替／カメラ移動（各600秒）

変更前は `docs/PLAYABILITY_READINESS_20260918.md` に記録したexe `EC6D…9933`（今回の直前exeとの差は案内文修正）。同じseed・品質・カメラ／UIシナリオで再試験した。

| 項目 | 変更前 | 変更後 |
| --- | ---: | ---: |
| 平均FPS | 55.73 | 55.74 |
| 下位1% FPS | 17.92 | 20.58 |
| p99フレーム | 30.93 ms | 30.85 ms |
| 最長フレーム | 2265.25 ms | 295.97 ms |
| 樹木更新メイン側最大 | 2251.44 ms | 5.52 ms |
| 100ms超／500ms超 | 24／1 | 23／0 |
| 保存成功／要求 | 5／5 | 5／5 |

- メイン側の樹木更新最大値は約99.75%減。GPU登録・スナップショット作成も含む。樹木を減らして計測値を良くしたものではない。
- 計測600秒のUI readiness喪失・保存失敗は0。保存用のメイン側キャプチャ最大0.86ms、バックグラウンド書き込み最大278.76ms。
- 起動／ウォームアップ込みでワーカー20件提出・20件完了、終了時実行中0／待機0、121タイル生成。初回生成にはワーカー側で最大5248.61msかかり、総生成時間は7628.92ms。初回や未訪問領域では樹木の到着待ちは残るが、メインスレッドで完了を待たない。
- スナップショット20回、累計21.40ms／最大2.10ms。カメラのみの変更では同じ道路データを共有し、地形のresidentページが変わった場合だけ所有コピーを更新する。
- **平均FPSはほぼ不変。全体の性能問題を解消したとは扱わない。** この樹木修正段階では最長約296msのゾーニング同期生成が残った。後続の[操作停止・交通更新対策](INTERACTION_HITCH_FIXES_20260918.md)で非同期化し、再測定している。最低PC・長時間メモリ安定・初回表示待ちの短縮は別途確認する。
- 交通の見た目には別問題があった。この段階の20万人のroad activity worker完了結果採用は変更前後とも0、80M/x10では前後とも118件採用に対して破棄が多数。後続でカメラによる不必要な棄却と細密形状の生成時間を対策した（上記リンク）。本ページの旧測定を車・歩行者の連続表示の合格へ読み替えない。

## 回帰確認

- 必須 `build.bat build`（web-ui-release、全ターゲット）成功。
- 新規 `metroplex_async_terrain_vegetation_tests`：同期参照とのNear／Mid／Farの配置・stable ID・回転・縮尺のバイト一致、キャッシュ再利用、residentページ変更だけでは再生成しないこと、道路変更前の所有スナップショット維持、道路追加後の除外、resident／stored編集ページの独立性、地形編集単独での古い結果破棄、世代破棄、最新要求への集約、敷地除外、無効化後の復帰、実行中の安全な終了を確認。
- 関連CTest 7/7 PASS：async vegetation、terrain render staging、forest LOD、vegetation visibility、city live restore、placed asset live restore、DX12 smoke。別途Hachiyo fixture回帰もPASS。全84件の一括実行ではない。
- 静的入力の配置一致は確認したが、動いている実ゲーム全フレームのピクセル一致や全マップ探索の保証ではない。

## 再現コマンド

出力先は新しいディレクトリを使い、同時実行しない。

```powershell
.\build.bat build
.\scripts\measure_shinkyo.ps1 -OutputRoot out/perf-80m-vegetation-0918/80m-after -City hachiyo -Seconds 120 -Cases running-pan -Speed 10 -CameraHeight 1000 -Cap60 -AllowSimulationLag
.\scripts\measure_shinkyo.ps1 -OutputRoot out/perf-80m-vegetation-0918/80m-normal -City hachiyo -Seconds 120 -Cases running-pan -Speed 1 -CameraHeight 1000 -Cap60 -AllowSimulationLag
.\scripts\run_ui_soak.ps1 -Seconds 600 -Population 200000 -Terrain river-terrace -FixedSpeed 10 -Cap60 -OutputRoot out/perf-80m-vegetation-0918/200k-v6-after
python3 scripts/summarize_ui_soak.py out/perf-80m-vegetation-0918/200k-v6-after
ctest --test-dir build/web-ui-release -C Release --output-on-failure -R 'metroplex_(async_terrain_vegetation_tests|vegetation_visibility_tests|forest_lod_tests|terrain_render_staging_tests|city_live_restore_roundtrip|placed_asset_live_restore|dx12_smoke)$'
```

証拠は `out/perf-80m-vegetation-0918/` 内の `80m-before/running-pan/`、`80m-after/running-pan/`、`80m-normal/running-pan/` の `result.txt`／`result.txt.frames.csv`／`result.txt.telemetry.csv` と、`200k-v6-after/summary.json`／`completed.json`。20万人の変更前は `out/release-readiness-0918/soak-200k-v6/`。生成物はGit対象外で、上の表はその測定結果を残すもの。

最低PC・数時間安定・全マップ探索・自然成長都市・80M/x10/60 FPSの合格は別のゲートとして残す。

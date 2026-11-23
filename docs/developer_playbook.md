# Developer Playbook

日々の開発で使うコマンド、変更別の検証、撮影・計測・運用の実務手順。迷ったら「**いちばん安い確認を先に**」。環境準備・受入構成・開発フロー・生成物と実行データの契約は [03 開発手順](03_開発手順.md) を正本とする。

## 目次

- [確認の階段](#確認の階段)
- [Git作業の切り分け](#git作業の切り分け)
- [見た目は1枚にまとめて見る](#見た目は1枚にまとめて見る)
- [高画質の積算撮影](#高画質の積算撮影)
- [重さを測る](#重さを測る)
- [よくある変更の最短経路](#よくある変更の最短経路)
- [テスト方針](#テスト方針)
- [記録の残し方](#記録の残し方)
- [フォルダの見取り図](#フォルダの見取り図)
- [建設スクリプトの計測](#建設スクリプトの計測)
- [MV撮影（説明の照合が必要）](#mv-capture)
- [PLATEAU 建物統計の比較](#plateau-建物統計の比較)

## Git作業の切り分け

- 開始時に `git status`、index（ステージ済み差分）、未追跡ファイルを確認し、既存作業を把握する。既存変更は維持し、自分の差分だけを分離してステージする。
- パッチ適用に失敗したら即座に失敗と決めつけず、対象のHEAD・作成元・改行形式・前後の文脈を調べる。改行は `.gitattributes` に従う。
- 未追跡ファイルに既存作業が含まれる場合、ファイル全体を無断で追加しない。必要な差分を分け、ステージ後は staged diff を確認する。
- 分離後に該当する検証をやり直す。復旧の既定手段として `reset`、`stash`、強制削除を使わない。

測定作業での具体例と証跡は [Hachiyo性能記録のGit切り分け](records/hachiyo-performance-2026-11-13.md#gitへの切り分け) を参照。

## 確認の階段

上から順に、変更を確かめられる最初の段で止める。

| 目的 | コマンド | 目安 |
| --- | --- | --- |
| 製品だけビルド | `build.bat build` | 増分 数分 |
| 編集中の回帰 | `build.bat test-fast` | 実行時間は変更・環境に依存 |
| 変更領域の回帰 | `build.bat test-related terrain` | 数分 |
| 見た目を確認 | `dev.bat props ...` / `dev.bat sheet ...` | 実行時間は環境・対象に依存 |
| 実際に遊ぶ | `build.bat run` / `build.bat run new200k` | - |
| 区切りの全回帰 | `build.bat test` | 実行時間は変更・環境に依存 |
| 出荷前 | `build.bat verify-release` | 長い。出荷時のみ |

`test` は毎回の編集で回さない。区切り（コミット前、大きな変更の後）で1回。

`run`の人口指定は作成済み都市のフィクスチャであり、無引数のNew Gameからの成長確認とは別。別の人口フィクスチャ（例: `build.bat run 50000`）も同様に扱う。

## 見た目は1枚にまとめて見る

画像は1枚ずつ開かず、連結して一度に見る。Claude に見せるときも1枚にまとめれば読み込みが1回で済む。

```bat
rem 建物カタログの8体を実レンダラーで撮って1枚にする
dev.bat props growable 5 6 7 30 31 40 55 61
rem 範囲指定・背面・夜
dev.bat props growable 0-7 --view rear --hour 21
rem 人物・車両・木など（kindは --help を参照）
dev.bat props pedestrian 0-5 --close
rem 既にある画像を連結
dev.bat sheet "out\shots\*.png" --columns 4 --output out\sheets\shots.jpg
```

出力は `out/sheets/props/<kind>-<view>-<hour>.jpg`。撮影済みのPNGは再利用するので、モデルを直した後は `--fresh` を付ける。

都市全体を見るときは `dev.bat capture visual24`（8視点×3時刻）を使う。
傾斜地の調査は `powershell -NoProfile -File scripts/capture_slope.ps1` で撮影する（`-Seed`、`-Terrain`、`-OutputDirectory` で変更可能）。
通常の人口20万都市と既存地形を使い、路上・俯瞰・低い斜め視点の PNG と引数・ログを出力する。ログの `Slope dressing` で対象数と擁壁数を確認する（地形・視点によって擁壁が写るとは限らない）。

Use `-FullResTerrain` to disable terrain LOD decimation; compare with a normal capture in a separate output directory.
Set `METROPLEX_DEBUG_ROAD_BURIAL=1` to log road centerline comparisons against published terrain triangles (`missing` counts uncovered samples).
Set `METROPLEX_DEBUG_LANDSCAPE_OVERVIEW=1` to compare each overview and fallback mesh triangle height with the near heightfield at capture.
Use `capture_slope.ps1 -NoLandscapeOverview` to hide both distant ground meshes; unstreamed areas will be missing.

The slope capture defaults to hills with an 8% maximum grade and a 140 m wavelength. Above about 10% terrain can visibly cover roads and lots; stronger relief is useful for investigating this. Roads normally follow terrain, and the apparent burial is under investigation. `-Hills` accepts 0-20%, and `-Wavelength` accepts 60-600 m. For direct launches, `--play-city-terrain-hills=<maximum grade percent>[,<wavelength metres>]` defaults to 8% and 140 m. The maximum is for the continuous terrain; a finite city or sampled grid may not reach it. With `METROPLEX_DEBUG_SLOPE=1`, `Slope terrain` reports sampled generated-height min/max relative to the city center; these differ from the parcel ranges in `Slope dressing`. Roads come from the existing blueprint and construction grade limits still apply. Check the logs and rendered result for road, rail and station issues on steep terrain.

```powershell
powershell -NoProfile -File scripts/capture_slope.ps1 -Views street,rooftops
```

住宅の擁壁・階段は `scripts/capture_slope.ps1 -Views slopewall -Hills 10 -Wavelength 160` で撮影する。前面に擁壁のある住宅を優先し、階段付き、次に擁壁の高さの順に選ぶ。住宅候補がなければ従来の傾斜候補に戻る。`slope-slopewall-metroplex.log` の `Slope wall capture` に住宅の階段付き候補数、選択した用途・擁壁高さ・階段の有無を記録する。候補数が0なら別のシードや地形設定を試す。遮蔽は未判定で、カメラは道路・縁石の位置を取得せず前面から固定3.5 m（25°、高さ1.6 m）に置くため、歩道上や視界の確保は保証されない。

`dev.bat scene curve_train` で `scenes/curve_train.json` の撮影と比較シートを作る。
`dev.bat scene curve_train --set camera.preset=top` で値を変更できる。
`dev.bat scene curve_train --sweep tracks.0.arc.radius=25,40,80,150` で半径を比較する。
結果は `out/sheets/scenes/` に保存し、内容が同じ撮影は再利用する（撮り直しは `--fresh`）。

編集した仕様 JSON は `dev.bat spec-shot assets_source/buildings/specs/res-low-kawara-01.json --band 2 --hour 21 --variants` で再ビルドせず撮影できる。複数 JSON を渡すとゲームは1回だけ起動する。`--view fence,entrance` のように方向を1つまたはカンマ区切りで指定する（`front`, `rear`, `top`, `street`, `fence`, `entrance`）。省略時は従来の4方向。`--shape N` で0始まりの形の変種、`--variants` で色変種も撮る。出力は `out/spec_shots/<id>/` の PNG と `sheet.png`。毎回撮り直す。

日本らしさの開発ループは `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/japan_look_loop.ps1 -Iteration 1 -Build` で撮影する。
結果と実行ログは `out/japan-loop/1/` に保存し、既存の出力を更新する場合は `-Force` を付ける。
`-Night` は昼に加えて21時の夜景を撮影し、`-NightOnly` は夜景だけを撮影する。比較シートは昼の `sheet.jpg` と夜の `sheet-night.jpg` に分かれる。
傾斜地の昼夜は既定で丘陵 8%・波長 140 m。`-SlopeHills 14 -SlopeWavelength 260` で変更できる。
`-Build` は `build.bat build` を実行し、失敗時は撮影を中止する（ログは `build.log`）。
実行ファイルがソースより古い場合も中止する。意図的に続行する場合のみ `-AllowStale` を付ける。
`sheet.jpg` は撮影画像を3列に並べた比較シート（Pillow が必要）。段階ごとに `-SkipFence`、`-SkipSlope`、`-SkipCity` で省略できる。
評価手順と出力名は [日本らしさの開発ループ](records/japan-look-loop.md) を参照。

## 高画質の積算撮影

静止した場面を、指定した秒数だけジッタを変えながら描き続け、線形光で平均して1枚のPNGにする。リアルタイムの画質設定とは別で、輪郭（葉・柵・架線）のサブピクセルAAに効く。

```bat
metroplex.exe --play-city=... --perf-ui-soak --perf-capture=out\shot\perf.txt --perf-scene-capture --perf-scene-png ^
  --perf-seconds=25 --capture-accumulation-seconds=10 --perf-paused --perf-still-camera
```

- `--perf-seconds` は、準備完了＋積算の秒数より長くする（積算の完了までは終了しない）。
- 出力は `perf.txt.scene.png`（積算後の1枚）と `perf.txt.accumulation.json`（サンプル数、実時間、再開回数）。
- 積算中は動的解像度を止め、内部解像度は設定どおり。UIなしのシーンだけを平均する。
- サンプル数はGPU・解像度・シーン等で変わる。過去の特定PCでの実測を現在の性能保証値として扱わない。
- 各サンプルで、影のフィルタとAOのタップを回転させ（ソフトシャドウ・AOのノイズ平滑）、サブピクセルでジッタをかける。高画質（`renderPurpose=4`）で効きが大きい。
- 被写界深度: `--capture-dof-aperture=<レンズ半径m>`（0=無効）と `--capture-dof-focus=<焦点距離m>`（0=カメラ距離）。見える量は、半径が大きいほど強い（例: 高さ140mの俯瞰で半径2m・焦点200m）。
- 動体ブラーは、静止撮影では作れない（時間方向のサンプルが必要）ため、未対応。

## 重さを測る

推測で直さず、前後を同じ条件で測る。静止画撮影のFPSを通常プレイの性能値として扱わない。FPSだけでなく自然終了、準備完了、画質・解像度、入力可能状態を分けて記録する。手順と落とし穴は [調査記録](records/performance-terrain-trees-2026-11-01.md)。`actual_population` が狙った街と合っているかを必ず確かめる。

メインスレッドのどこが重いかは、管理者権限なしで使えるサンプリングプロファイラで見る。

1. 行番号付きのPDBを出す構成にする（`main.cpp`・DX12レンダラー・地形だけに `/Zi` が付く）: `cmake -S . -B build\web-ui-release -DMETROPLEX_PROFILE_SYMBOLS=ON` → ビルド。
2. `METROPLEX_SAMPLE_PROFILE=<出力ファイル>` を付けて `--perf-capture` の計測を走らせる。ウォームアップ解除から計測結果の書き出しまで、約1 msごとにメインスレッドを採取する。読み込みも含めるときは `METROPLEX_SAMPLE_PROFILE_FROM_START=1` も付ける（起動直後から採取する）。
3. 出力は「待機の場所」「最初のエンジン行ごとの自己時間」「末端関数×呼び出し行」「別ファイルの呼び出し元」「行・関数ごとの包含時間」の表。待機（`ZwWaitForAlertByThreadId` など）が多いときは、ロック競合かGPU待ちを疑う。
4. 終わったら `-DMETROPLEX_PROFILE_SYMBOLS=OFF` に戻す。

移動中の見た目の変化は、`METROPLEX_PERF_MOTION_CAPTURE=<フレーム数>` で計測中に最大16枚撮れる（ファイル名にカメラ位置が入る）。同じ位置で止めて撮った画像と並べると、移動後に何が遅れて現れるかがわかる。

## 地形の最適化フラグ（診断用の環境変数）

地形の描画には、3つの最適化がある。既定はすべてオン。環境変数に `0` を設定すると、その1つが切れる（`engine/graphics/dx12/dx12_renderer.cpp`）。

| 環境変数 | 内容 | 開発機での効果（GPU時間） |
| --- | --- | --- |
| `METROPLEX_EXPERIMENTAL_TERRAIN_MATERIAL_CACHE` | 画面解像度の材質キャッシュ（Fill/Reuse） | 最大 +0.09 ms（切ったとき） |
| `METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL` | 仮想材質（atlas）。世界座標のタイルに材質を焼き込んで再利用 | 最大 +0.20 ms |
| `METROPLEX_EXPERIMENTAL_SPECIALIZED_TERRAIN` | 専用の地形パイプライン（仮想材質もこれに依存） | 最大 +0.17 ms |

- 3つとも切っても、開発機のGPUでは最大 +0.29 ms（約5%）。最低仕様機・統合GPUでの測定は未実施（[計画](records/terrain-unification-plan-2026-11-23.md)）。測定するときは、ログの `Reference timing device: adapter=` が実GPUを指していることを先に確認する（リモートデスクトップ越しでは別のアダプタになることがある）。
- 仮想材質は、遠距離で生の描画より暗くなるため、読み出しに補正（`VIRTUAL_FAR_LEVEL_MATCH`、`shaders/terrain.hlsl`）が入っている。切ると補正は働かない。
- 近景ページと遠景の境界の明るさは `scripts/measure_seam.ps1 -EnvToggles '<変数>=0'` で比べられる。

## よくある変更の最短経路

| やること | 触る場所 | 確認 |
| --- | --- | --- |
| 建物・propの形や色 | `engine/assets/`, `engine/graphics/` | `build.bat build` → `dev.bat props` |
| ゲームルール・経済 | `engine/economy/` 等 | `metroplex_growth_lab`（[結果](records/growth-lab-2026-11-01.md)）→ `test-related economy` |
| 道路・交通 | `engine/transport/` | `test-related road` |
| 鉄道・駅 | `engine/rail/` | `test-related "rail\|station"` |
| 地形・水 | `engine/terrain/`, `engine/water/` | `test-related terrain` → 実機 |
| HUD・UI | `workplace/ui/src/` | `npm --prefix workplace/ui run check` |
| シェーダ | `shaders/` | `build.bat build` → `dev.bat props` |
| 保存形式 | `engine/persistence/` | `test-related save` |

## テスト方針

受入構成、ビルド・試験フロー、データ保護の契約は [03 開発手順](03_開発手順.md)。ここでは日常のテスト設計・選び方を扱う。テストが守るのは **壊れると遊べない・データを失うもの** に絞る。

回帰を通すためにテスト条件を緩めない。性能値は同じ条件で比較し、FPSと自然終了、scene/detail準備完了、画質・解像度、入力可能状態を別々に記録する。特定PC・特定ビルドの実測は保証値に読み替えない。

書く:

- ゲームルール（経済、人口、交通、建設可否）
- セーブの往復と互換性
- 起動・描画のスモーク、UIとC++の契約

書かない:

- 1px単位、メッシュhash、頂点数の固定など **見た目を固定するテスト** → `dev.bat props` で目で見る
- ソースコードの文字列を検査するテスト
- 個別の建物・propごとのテスト
- テスト基盤やログ形式そのもののテスト
- 使い捨ての比較ツールをリポジトリに残すこと

新しいCPUテストは1行で足せる。`tests/foo_tests.cpp` を置いて `test-fast` に入る。

`cmake/MetroplexTests.cmake` に1行足す。

```cmake
metroplex_add_test(foo)
```

## 記録の残し方

- 現在の問題と次の作業は [06 現状と課題](06_現状と課題.md) だけに書く。
- 撮影結果・ログ・計測値は `out/` に置き、コミットしない。
- 調査記録は、後で判断に使うものだけ `docs/records/` に短く残す。経緯は git 履歴に任せる。

## フォルダの見取り図

| 場所 | 内容 |
| --- | --- |
| `engine/` | ゲーム本体（C++） |
| `shaders/` | HLSL |
| `workplace/` | 製品HUD（Web UI） |
| `assets_source/` | 編集する資産の元データ（音源・標識の素材もここ） |
| `engine/app/main_parts/` | `main.cpp` の分割先（役割ごとの `.inc`。ローカル変数を共有する1関数のまま） |
| `tests/` | 回帰テスト |
| `scripts/` | 撮影・計測・配布などの開発スクリプト |
| `tools/` | C++製の開発ツールとプローブ |
| `references/` | 制作資料と比較用の参照画像 |
| `docs/` | 仕様と手順 |
| `build/` | ビルドツリー・実行ファイル等のビルド生成物 |
| `out/` | 撮影画像、ログ、計測結果などの実行出力（コミットしない） |

コード配置の見取り図は [00 概要](00_概要.md)、実行データ・生成物の契約は [03 開発手順](03_開発手順.md) を参照。

一時的な作業は `out/` で行う。リポジトリ直下やコミット対象に作業用フォルダを作らない。

Road appearance capture: `powershell -NoProfile -File scripts/capture_roads.ps1 -Build`. Day and 21:00 PNGs, comparison sheets, and command results are saved under `out/roads/`. Omit `-Build` to use an up-to-date executable. The script stops when the executable is stale or an unexpected operation is rejected. Use `-ExpectedRejectSteps 13,14` to warn and continue for specified 1-based steps; every result and reason is recorded in `out/roads/summary.txt`. Road structure diagnostics are logged as `BuildScript road structure` (bridge and tunnel span lengths in metres).

## 建設スクリプトの計測

Road scripts also accept `0 road x1 z1 x2 z2 corridor=Japanese4Lane elevation=fixed:18`. Presets: `JapaneseOneLane`, `Japanese2Lane`, `Japanese2LaneMarked`, `Japanese4Lane`, `Japanese6Lane`, `Japanese8Lane`, `Highway`. Omit elevation or use `elevation=terrain` to follow terrain; `fixed:<m>` specifies an absolute elevation and a grade-separated road; `fixed:<start>:<end>` specifies a graded road with absolute endpoint elevations (the grade-separated lift also applies). Bridge and tunnel spans are inferred from terrain and elevation. The same options work with `roadcurve`.

`--perf-ui-soak` と `--perf-build-script=<path>` を併用すると、シーンの準備ゲートと warmup の後、UTF-8 のスクリプトをプレイヤーコマンドとして実行する。`origin x z` は以降の座標の基準点で、`#` はコメント。各操作行は `秒 road x1 z1 x2 z2 [local|collector|arterial]`、`秒 roadgrid x z 列 行 間隔`、`秒 zone x1 z1 x2 z2 residential|commercial|industrial [density]`、`秒 facility 種類名 x z [rotation]`、`秒 civic Fire|Police|Medical|Education x z [rotation]`、`秒 demolish_road x z`、`秒 speed 倍率`。時刻は昇順、回転はラジアン。サンプルは `scripts/build_scripts/forest_edit.txt`。対象セーブに合わせ origin を設定する。実行中は無限資金を使用するが、立地やアンロック等による拒否は起こり得る。

地域交通は `秒 bus_stop x z`、`秒 harbor x z rotation`、`秒 airfield x z rotation`、`秒 bus_line 停留所ID 停留所ID [...]` で操作できる。施設は通常の配置・支払い処理を使い、港の向きは通常操作と同じく外部航路に合わせる。路線は実在する 2〜128 停留所の ID を順に指定し、片道規制も通常どおり検証する。成功時の `BuildScript` ログに `Applied id=...`、失敗時に通常操作の拒否理由を記録する。

例（runner のその他の必須引数は環境に合わせて指定）:

```sh
python3 out/water-black/runner.py ... --extra=--perf-build-script=scripts/build_scripts/forest_edit.txt
python3 -I scripts/analyze_build_script.py out/shot/perf.txt out/shot/perf.txt.frames.csv out/shot/metroplex.log
```

`perf.txt` の `build_script_step_<n>_frame`, `_seconds`, `_command` と `BuildScript` ログが実行を記録する。後処理は CSV の実行フレームから `frame_ms` の累積 3 秒について最大・フレーム番号・平均と最大フレームの内訳上位 3 項目を表示し、ログでは次のステップまでの `Hitch:` を列挙する。ログ時刻には小数秒もあるが、同じ時刻のイベントはログ順で区別する。計測時間は最後の指定時刻より 5 秒以上長くする。

### 建設バッテリー（7530U / 3080 比較）

`--hitch-threshold-ms=5` で 5 ms 以上の scope を記録する。省略時は従来どおり 25 ms。正の有限値のみ受け付ける。小さい閾値ではログ出力自体も増えるので、A/B と PC 間で同じ閾値を使う（既存3080ログは25 msで取得）。

追加した操作（行頭はスクリプト開始からの実時間・秒、座標はメートル、`origin` を適用）:

| 書式と例 | 経路・意味 |
| --- | --- |
| `0 rail -620 120 -100 120 lanes=4 ground` | `rail x1 z1 x2 z2 [lanes=1\|2\|4] [ground\|elevated\|bridge\|tunnel]`。省略時は1本・地上。自由な直線の座標ジェスチャーを、クリックと共通の `commit_rail_track` へ渡す。束・整地・支払い・履歴・区画更新を含む。既設線へのスナップや駅ポート接続のジェスチャーは対象外。 |
| `6 station -130 300 island 0` | `station x z local\|island\|central [rotation]`。相対式・島式・中央駅の地上代表。座標はUIのカーソル位置で、プレビューと同じ道路スナップ・入口向き補正を適用する。回転はラジアン、省略時0。 |
| `12 depot -450 200 0` | `depot x z [rotation]`。UIと同じ車庫の喉元座標。敷地全体のプレビュー検証と共通確定処理を通す。 |
| `18 rail_demolish -300 243.4` | 地上から垂直のrayで線路を選び、クリックと共通の撤去処理を実行する。建設操作単位・束の撤去も同じ。4本線は中心に線路がないためレール上を指定する。地下線の撤去はこの書式では対象外。 |
| `24 demolish_building 272.048 365.85` | 同じ垂直rayで建物を選び、クリックと共通の撤去・履歴・描画更新を通す。建物がない場合は拒否。 |
| `30 roadcurve -520 400 -300 550 -80 400 local` | 始点・二次曲線の制御点・終点。サンプルした経路を通常の道路コマンドへ渡す。 |
| `36 terrain_lower -300 200 16 0.5` | 中心・半径・下げ幅。既存のブラシ経路。 |
| `42 terrain_level -300 400 96 10` | 中心・半径・目標標高。Levelブラシ（強度1・一定falloff）で整地する。施設・平地線路の準備にも使い、その準備自体を別ステップとして計測する。 |

`BuildScript: step N begin ...` を操作前に、`exec ... result=success|rejected|noop reason=...` を操作後に記録する。`perf.txt` にも `_result` / `_reason` を保存する。`success` は適用、`noop` は有効だが変更なし、`rejected` は立地・アンロック・対象なし等による拒否。拒否の短い時間を「建設が速い」と解釈しない。共通確定処理は `engine/app/main_parts/construction_commits.inc` にあり、通常プレイも同じ関数を使う。スクリプト専用のアンロック回避や保存形式の変更はない。

座標指定の線路・駅・車庫では、カメラ外で退避された端点周辺・確定位置の地形ページをスクリプト入口で再読み込みする。この準備は `build-script-terrain-residency` として別scopeに記録される。確定側の `rail-commit` / earthworks と区別して読む。通常クリックの確定処理や地形の建設条件は変更していない。

`scripts/build_scripts/battery/` の各ファイルは、新しい `--city 1000 --terrain natural` で個別に実行する。原則8秒間隔。地形を準備するファイルでも、街のfixtureは自然地形のまま開始する。`rail_hills` は未編集地形、`rail_ground` は同じ座標を整地した比較。施設のサイズに合わせ道路端からの離隔を指定しているが、実機で `result` の確認が必要。成長で占有が変わる建物撤去も同様。

| ファイル | 対象 |
| --- | --- |
| `roads` | 直線（生活道路・集散道路・幹線）、曲線、格子 |
| `zones` | 住宅・商業・工業、それぞれ小・大 |
| `utilities` | 水道・下水・石油発電・埋立・焼却・公園 |
| `utilities_extra` | 駅前広場・太陽光・風力2種・原子力・通信3種 |
| `civic` | 消防・警察・医療・教育 |
| `rail_ground` / `rail_hills` | 1/2/4本線、それぞれ80m・520m、整地済み平地 / 未編集の起伏地 |
| `rail_structures` | 高架・橋・地下、1/4本線。橋は明示Bridge指定で、河川横断の専用fixtureではない |
| `stations_depot` | 地上駅3種類と車庫 |
| `demolition` | 道路・4本線・既存建物の撤去 |
| `terrain` | 小・大の掘削と整地 |
| `growth` | 道路・供給施設・RCI指定後、10倍速の窓を66秒確保 |

PowerShell、リポジトリ直下で実行する。パッケージの追加は不要。まず単一条件で線路を確認し、全件A/Bへ進む:

```powershell
.\build.bat build
python3 -I scripts/construction_battery.py --battery rail_ground --no-ab --output out/battery/rail-smoke
# 既定A/B: off=通常の非同期水処理、on=--sync-terrain-water（同期処理）
python3 -I scripts/construction_battery.py --repeat 3
# 別のフラグを比較（両条件へ追加する引数は --extra=...）
python3 -I scripts/construction_battery.py --battery terrain --repeat 3 --flag=--sync-terrain-water
# 既存結果から表だけ再生成。exe/runnerは起動しない
python3 -I scripts/construction_battery.py --analyze-only --output out/battery/rail-smoke
```

runner の既定パスは `out/water-black/runner.py`。生成物なので他の環境へ持ち出すときは現行runnerも用意し、必要に応じ `--runner <path>` を指定する。実行ファイルは `--exe <path>` で変更できる。バッテリー実行ごとに別profileを使い、既存セーブは読まない。固定カメラ・UI、撮影なし・等速で開始し、各実行へ `--hitch-threshold-ms=5` を渡す。計測秒数は最後の操作時刻＋12秒の観測＋15秒のwarmup余裕から決める。`--seconds 180` / `--tail-seconds 20` で延長でき、終了時にステップが残ると表と終了コードで通知する。既存の出力フォルダは再利用しない。

結果は `out/battery/<日時>/report.md`。各 `battery-variant-回数/` に `perf.txt`、`perf.txt.frames.csv`、runnerの `run.json` と独自の `battery_run.json` を残す。ゲームログはその下の `profile/**/metroplex.log`、runner出力は親の `*.runner.log`。バッテリーのハッシュ、実コマンド、実人口・地形も確認できる。

ゲームが途中終了してperfファイルを出せなかった場合も、完了したステップの途中ログから表を出す。この場合はcapture未完了を明示し、フレーム時間を補完せず、非ゼロの終了コードを返す。sandbox等で `WebView2 process failed` / `soak Web UI did not become ready` となった場合は、実機での完走と全配置座標の成功確認を行う。

表はステップの開始ログから次の開始ログまでの Hitch を名前別に最大・合計・回数で表示する。同期確定の内側と、その後の deferred flush / 非同期反映の両方を含む。フレーム窓は実行フレーム以上・次の実行フレーム未満（最後はcapture終端）で最大と内訳上位3項目を表示し、`perf.txt` 全体内訳も別に添える。開始ログやフレームが欠けている窓と、未実行ステップは不完全な計測として扱う。最後にvariantごとの全体ランキングを出す。scopeが入れ子なので、名前間の合計を足して停止時間としない。背景の成長も同じ窓へ含まれるので、単発の操作時間と区別し、複数回の同じステップで比べる。PC間のCPU時間比が一定かどうかも実測結果から判断する。

3080列は既定で `C:\Users\sanak\OneDrive\Metroplex\records\202611050035\metroplex.log` の UTC `2026-11-04 15:30:00`〜`15:33:59` を抽出する。パス・時間は `--reference-log` / `--reference-start` / `--reference-end` で変更可能。読めない場合は依頼時の提示値を「提示抜粋」と明示し、未確認の合計や回数は作らない。これは別PCの実プレイ窓であり、バッテリーと同一操作量のA/Bではない。

解析だけの確認:

```powershell
python3 -I tests/construction_battery_test.py
python3 -I scripts/construction_battery.py --help
.\build.bat test-fast
Push-Location workplace/ui
npm.cmd run check
Pop-Location
git diff --check
```


<a id="mv-capture"></a>
## MV 連番・静止画撮影

`scripts/mv/sample_orbit.json` は Hachiyo 向けの 3 秒カメラパス定義例。`pitch`・`yaw`・`fov` はラジアン指定で、出力先は `out/` 配下に限定される。終端時刻 `t` と `fps` から総フレーム数が決まり、`interp` は `linear`・`smoothstep`・`catmull-rom`、`ease` は `none` または `in-out` を指定できる。

```json
{
  "fps": 60, "width": 2560, "height": 1440,
  "output_dir": "out/mv/cut01",
  "start_hour": 17, "hour_per_second": 0, "sim_speed": 1,
  "hide_ui": true, "settle_frames": 90,
  "interp": "catmull-rom", "ease": "in-out",
  "keys": [
    {"t":0, "x":3800, "z":3072, "height":300, "pitch":0.88, "yaw":0.20, "target_height":18, "fov":0.73},
    {"t":3, "x":3880, "z":3072, "height":300, "pitch":0.88, "yaw":0.50, "target_height":18, "fov":0.73}
  ]
}
```

```powershell
.\build.bat build
powershell -NoProfile -File scripts/mv/render_cut.ps1 -Cut cut01 -Json scripts/mv/sample_orbit.json
# 途中再開: 途中終了後に 120 フレーム目から再開する
powershell -NoProfile -File scripts/mv/render_cut.ps1 -Cut cut01 -Json scripts/mv/sample_orbit.json -StartFrame 120
# 既存出力を上書きして撮り直す
powershell -NoProfile -File scripts/mv/render_cut.ps1 -Cut cut01 -Json scripts/mv/sample_orbit.json -Overwrite
```

既存の `frame_000000.png` 等がある場合は `-Overwrite` がないと保護のため停止する。`sim_speed=0` でシミュレーションを停止でき、`hour_per_second` で時刻進行速度を指定できる。各カットは隔離プロファイル（`out/mv/profiles/<Cut>/Metroplex/logs/metroplex.log`）とエラーダイアログ監視付きで実行される。

`hide_ui=true` は UI を非表示にしてシーンのみを出力し、`false` にすると WebView UI を含めて撮影する。

### MV: layer / green-back / fast preview (experimental)
- `"preview": "fast"` (or `-Preview fast`): shadows off + short readiness wait, about 0.6 s/frame on Hachiyo vs ~7 s. The first frame still waits for streaming; new areas can stall ~50 s.
- `"layer": "building"|"road"|"train"`, `"background": "green"`: draws only that draw-pass group, no shadows, empty pixels become pure green (post_process.hlsl chroma key). Known limits: parcel ground slabs remain in the building layer; train layer includes cars; far/tall buildings may stream late (use a longer hold at the start); `transparent` is not implemented (errors out).
- MV runs silence the per-frame VehicleBatchOrder debug logs (they cost ~7 s/frame).
- Skipping Instances/Details passes stops building streaming; keep them for building layer.

### MV growth capture

`powershell -NoProfile -File scripts/mv/render_cut.ps1 -Cut growth -Json scripts/mv/growth_demo.json` renders the growth example to `out/mv/growth_demo`. The JSON `world` overrides `-World` (default `hachiyo`); `blank` selects the `--play-city=1000` fixture with the default terrain settings. This fixture contains an existing city outside the example's negative-coordinate work area; it is not a globally empty new-game world.

Optional `build_script` paths are relative to the repository working directory. Their timestamps are output seconds: steps execute before the first simulation update at or after their timestamp, including frame 0; rejects are logged and do not stop capture. `-StartFrame` replays earlier frames and steps. `sim_speed` accepts 0?1000; each output interval accumulates `sim_speed/fps` simulation seconds, processed in batches of at most 64 fixed ticks before capture. Large values can be CPU-intensive. `hour_per_second` controls the rendered time of day independently.

For a genuinely new city, set `"world": "empty"` or pass `-World empty` (JSON takes precedence). This starts a new game once with no population, buildings or roads, infinite municipal funds, and all unlocks. It waits for the new-city presentation before settling or running the script. `seed` defaults to 1000 and `terrain` to `"natural"`, matching the blank fixture's rolling terrain; `"flat"` selects flat, water-free terrain. These options apply to `empty`. The sample retains `terrain_level` so facility placement has a prepared site.

MV logs `MVGrowth:` at output frame 0, every 30 frames and the last frame, including replayed frames before `-StartFrame`. The counters include zone/frontage cells, formed parcels, development attempts, construction starts and cumulative rejection counts in this order: none, insufficient pressure, no road access, utility shortage, low land value, zoning mismatch, parcel too small, freight constraint, rate limited. Utility ratios are aggregate supply divided by demand (1 when demand is zero); external capital and import availability, private construction budget, import headroom and reachable chunk count help diagnose delivery constraints. Logs are in `out/mv/profiles/<Cut>/Metroplex/logs/metroplex.log`.

## PLATEAU 建物統計の比較

`python3 scripts/plateau/compare.py out/plateau/game.jsonl out/plateau/stats > out/plateau/comparison.md`（Pillow が必要）。ゲーム JSONL は1行1棟で、`height_m`、`footprint` の `width_m`・`depth_m`・`area_m2`、`roof`、`facade` の `texture_id` と任意の `tint`（RGB 0〜1）を受け取る。欠損値は項目ごとに除外し、分母を表示する。壁色は PNG の alpha > 200 の画素を平均する。PLATEAU の壁色は建物単位ではなくテクスチャ単位である。ゲームからの JSONL 書き出しは未実装。

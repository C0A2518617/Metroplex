# Developer Playbook

速く直して、速く確かめるための手順。迷ったら「**いちばん安い確認を先に**」。

## 確認の階段

上から順に、変更を確かめられる最初の段で止める。

| 目的 | コマンド | 目安 |
| --- | --- | --- |
| 製品だけビルド | `build.bat build` | 増分 数分 |
| 編集中の回帰 | `build.bat test-fast` | 実行3秒（84件）、無変更時6秒 |
| 変更領域の回帰 | `build.bat test-related terrain` | 数分 |
| 見た目を確認 | `dev.bat props ...` / `dev.bat sheet ...` | 8体 約30秒 |
| 実際に遊ぶ | `build.bat run` / `build.bat run new200k` | - |
| 区切りの全回帰 | `build.bat test` | テスト実行 約2分15秒（204件） |
| 出荷前 | `build.bat verify-release` | 長い。出荷時のみ |

`test` は毎回の編集で回さない。区切り（コミット前、大きな変更の後）で1回。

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

`dev.bat scene curve_train` で `scenes/curve_train.json` の撮影と比較シートを作る。
`dev.bat scene curve_train --set camera.preset=top` で値を変更できる。
`dev.bat scene curve_train --sweep tracks.0.arc.radius=25,40,80,150` で半径を比較する。
結果は `out/sheets/scenes/` に保存し、内容が同じ撮影は再利用する（撮り直しは `--fresh`）。

## 高画質の積算撮影

静止した場面を、指定した秒数だけジッタを変えながら描き続け、線形光で平均して1枚のPNGにする。リアルタイムの画質設定とは別で、輪郭（葉・柵・架線）のサブピクセルAAに効く。

```bat
metroplex.exe --play-city=... --perf-ui-soak --perf-capture=out\shot\perf.txt --perf-scene-capture --perf-scene-png ^
  --perf-seconds=25 --capture-accumulation-seconds=10 --perf-paused --perf-still-camera
```

- `--perf-seconds` は、準備完了＋積算の秒数より長くする（積算の完了までは終了しない）。
- 出力は `perf.txt.scene.png`（積算後の1枚）と `perf.txt.accumulation.json`（サンプル数、実時間、再開回数）。
- 積算中は動的解像度を止め、内部解像度は設定どおり。UIなしのシーンだけを平均する。
- 目安: 7530U・1080pで10秒に約180サンプル。
- 各サンプルで、影のフィルタとAOのタップを回転させ（ソフトシャドウ・AOのノイズ平滑）、サブピクセルでジッタをかける。高画質（`renderPurpose=4`）で効きが大きい。
- 被写界深度: `--capture-dof-aperture=<レンズ半径m>`（0=無効）と `--capture-dof-focus=<焦点距離m>`（0=カメラ距離）。見える量は、半径が大きいほど強い（例: 高さ140mの俯瞰で半径2m・焦点200m）。
- 動体ブラーは、静止撮影では作れない（時間方向のサンプルが必要）ため、未対応。

## 重さを測る

推測で直さず、前後を同じ条件で測る。手順と落とし穴は [調査記録](records/performance-terrain-trees-2026-11-01.md)。`actual_population` が狙った街と合っているかを必ず確かめる。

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

テストが守るのは **壊れると遊べない・データを失うもの** に絞る。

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
| `build/`, `out/` | 生成物（コミットしない） |

一時的な作業は `out/` で行う。リポジトリ直下やコミット対象に作業用フォルダを作らない。

## 建設スクリプトの計測

`--perf-ui-soak` と `--perf-build-script=<path>` を併用すると、シーンの準備ゲートと warmup の後、UTF-8 のスクリプトをプレイヤーコマンドとして実行する。`origin x z` は以降の座標の基準点で、`#` はコメント。各操作行は `秒 road x1 z1 x2 z2 [local|collector|arterial]`、`秒 roadgrid x z 列 行 間隔`、`秒 zone x1 z1 x2 z2 residential|commercial|industrial [density]`、`秒 facility 種類名 x z [rotation]`、`秒 civic Fire|Police|Medical|Education x z [rotation]`、`秒 demolish_road x z`、`秒 speed 倍率`。時刻は昇順、回転はラジアン。サンプルは `scripts/build_scripts/forest_edit.txt`。対象セーブに合わせ origin を設定する。実行中は無限資金を使用するが、立地やアンロック等による拒否は起こり得る。

例（runner のその他の必須引数は環境に合わせて指定）:

```sh
python3 out/water-black/runner.py ... --extra=--perf-build-script=scripts/build_scripts/forest_edit.txt
python3 -I scripts/analyze_build_script.py out/shot/perf.txt out/shot/perf.txt.frames.csv out/shot/metroplex.log
```

`perf.txt` の `build_script_step_<n>_frame`, `_seconds`, `_command` と `BuildScript` ログが実行を記録する。後処理は CSV の実行フレームから `frame_ms` の累積 3 秒について最大・フレーム番号・平均と最大フレームの内訳上位 3 項目を表示し、ログでは次のステップまでの `Hitch:` を列挙する。ログ時刻は秒単位なので、同じ秒のイベントはログ順で区別する。計測時間は最後の指定時刻より 5 秒以上長くする。

# Metroplex 開発コマンド

ルートの `dev.bat` を共通入口にする。必要環境は従来どおりWindows、python3、CMake、MSVC。facadeは `scripts/dev.py` で既存コマンドへ委譲し、終了コードをそのまま返す。全回帰の正本は **`build.bat test` / `web-ui-release`**、出荷前確認は **`build.bat verify-release`**。

## PCとクラウドのGitHub同期

リポジトリ直下の `cloud_upload.bat` と `cloud_download.bat` で、GitHubと同期する。GitHub認証が済んでいることが前提。

- `cloud_upload.bat`: 変更一覧を表示して確認後、作業ツリーの変更をすべてコミットし、upstreamへpushする。変更がない場合も、既存のローカルコミットをpushする。
- `cloud_download.bat`: 最新のブランチ一覧を取得し、番号または名前で選んだブランチへ切り替えてupstreamをpullする。Enterのみなら現在のブランチを選ぶ。`cloud_download.bat master` のように引数で直接指定もできる。リモートにしかないブランチは追跡ブランチを作成する。同名のブランチが複数のリモートにある場合は `origin/ブランチ名` のように指定する。ローカルだけのコミットがあればrebaseする。未コミット変更がある場合は切り替え前に停止する。変更が競合した場合はrebaseが止まるので、競合を解決して `git rebase --continue`、または `git rebase --abort` を実行する。

両方とも現在のブランチを表示する。クラウド側でも同じGitHubブランチを開いて作業する。pushが拒否された場合は、ダウンロードしてローカルコミットをupstreamの後ろへrebaseしてから再度アップロードする。強制pushや自動マージは行わない。

| コマンド | 委譲先・内容 | 出力先 |
| --- | --- | --- |
| `dev.bat build` | `build.bat build`（製品のみ、Web UI検証） | `build/web-ui-release/` |
| `dev.bat test` | `build.bat test`（全ターゲット、Web UI検証、CTest） | `build/web-ui-release/` |
| `dev.bat certify-lod` | `build.bat certify-lod`（完全GPU行列、内容一致時のみキャッシュ再利用） | `build/web-ui-release/lod-cache/` |
| `dev.bat verify-release` | 全回帰、LOD認証、BC7完全性検証 | `build/web-ui-release/` |
| `dev.bat verify [quick/full/visual]` | `verify_head.bat`。既定quickは上記テスト＋50K状態プローブ | `out/verification/latest/` |
| `dev.bat perf quick` | `scripts/benchmark_city_50000.bat --no-pause`。定常＋建設集中 | `out/city_50000/` |
| `dev.bat perf render` | `scripts/run_render_benchmark.ps1`。既存3回再現性計測 | `out/benchmarks/render/` |
| `dev.bat capture visual24` | `scripts/capture_visual24.ps1` → 既存 `capture_city_200k.ps1` | `out/visual_review/captures/visual24/<UTC-ID>/` |
| `dev.bat visual <preset> ...` | `tools/visual_review/check.py`。画像は明示指定 | `out/visual_review/` |

build/test/verify/perf/captureの作業ディレクトリはリポジトリルート。visualの画像・contextファイルの相対パスは呼び出した作業ディレクトリ基準。レビューの `--output` は `out/visual_review/` 基準。

```bat
dev.bat visual chkdensity -i out\visual_review\legacy-inputs\01.webp --context "公園の空白は意図的"
dev.bat visual chkreference -i out\visual_review\current.png -b out\visual_review\before.png -r references\visual\target.png --output comparisons\reference.json
dev.bat visual general --list-presets
dev.bat visual chkdensity -i out\visual_review\legacy-inputs\01.webp --validate-only
dev.bat --dry-run test
dev.bat capture visual24 -PlanOnly
```

`--dry-run` はサブコマンドの前に置く。`visual <preset>` の後の引数はレビューCLI、`capture visual24` の後の引数は撮影スクリプトへ渡す。

## テスト・Visual QAの境界

C++回帰は `tests/`、Web UI回帰は `workplace/ui/src` の `*.test.ts(x)`、CTest登録は `CMakeLists.txt` に維持する。GeminiのAPI呼び出し・主観所見をCTestや通常回帰の合否に追加しない。Visual Reviewの標準動作は、`needs_attention` / `inconclusive` でも正常受信なら終了0。通信・入力エラーは非0。[ツールの説明](../tools/visual_review/README.md)を参照。

API不要のCLI契約確認は個別に実行できる（CTest登録なし）:

```bat
python3 -B tests\visual_review_cli_tests.py
```

長いビルド・テストの全ログを保存したい場合は既存の `python3 -B scripts/dev_check.py test` を使う。内部で `build.bat test` を呼び、全ログ・終了コード・要約を `out/dev-check/` に保存する。

## ニュー200Kの固定撮影・評価

```bat
scripts\capture_city_new200k.bat
scripts\capture_city_new200k_evaluate.bat
```

両方とも最初に必須の `web-ui-release` をビルドする。撮影専用はPNG/JPEGと一覧を保存し、evaluateは撮影後に `tools/visual_review/check.bat -t general` を呼ぶ。ローカルレビュアーサーバーが必要。APIや通信が失敗した場合は非0で終了し、撮影済み画像は残す。主観評価の `needs_attention` は実行失敗として扱わず、結果に明記する。

`capture_city_new200k.recipe.json` が撮影条件の正本。seed=200000、12準備フレーム、1920×1080、朝08:10。添付された6画像のHUD座標と角度を使う。XYZはカメラの実位置（m）、`yaw_degrees` / `pitch_degrees` は度数で、Pitchは真下=0°・水平=90°。HUD表示は丸められているため元画像の小数精度までは復元できない。画角は通常カメラの垂直FOV 42°、`view_height` は描画距離やLOD用のカメラスパン。撮影時に度数をラジアンへ変換し、`--capture-eye-x/y/z=` で実位置を指定する。シミュレーションは撮影モードで停止する。

| 画像順 | X / Y / Z (m) | Yaw / Pitch |
| --- | --- | --- |
| 1 住宅街 | 761 / 3 / 578 | 101° / 84° |
| 2 川沿い俯瞰 | 376 / 32 / 944 | 235° / 68° |
| 3 中層街路 | 618 / 2 / 417 | 257° / 87° |
| 4 幹線道路俯瞰 | 1215 / 58 / 725 | 279° / 66° |
| 5 踏切 | 816 / 19 / 590 | 24° / 72° |
| 6 交差点 | 452 / 2 / 404 | 84° / 90° |

出力は `out/visual_review/captures/new200k/<UTC-ID>/`。6枚のPNG/JPEG、一覧、評価結果を同じフォルダにまとめる。`index.html` で画像一覧、`capture-manifest.json` で指定条件・撮影時の実カメラ位置と角度・PNG/JPEG・実行ファイルのハッシュを確認できる。撮影時の位置と角度が指定値と一致しない場合は失敗として停止する。ゲームログ、セーブと検査、カメラ列は `_details/` にまとめ、シェーダーハッシュは全体のmanifestへ記録する。撮影は直接PNGへ出力し、BMPは生成しない。都市を1回だけ起動して6地点を連続撮影する。最初は12準備フレーム、カメラ切替後は4フレーム描画してから撮影する。全撮影のタイムアウトは600秒。明示的な撮影位置は地形追従で補正しない。JPEGは原寸quality 92のレビュー用。都市俯瞰/住宅街/鉄道周辺の3組に分けてレビューし、`review-city.json`、`review-housing.json`、`review-rail.json`、集計 `evaluation.json` と `evaluation.md` も同じ出力フォルダに保存する。

```bat
scripts\capture_city_new200k.bat -PlanOnly
scripts\capture_city_new200k_evaluate.bat -PlanOnly
scripts\capture_city_new200k_evaluate.bat -OutputDirectory out\visual_review\captures\new200k\my-run
scripts\capture_city_new200k.bat -SkipBuild
```

`-PlanOnly` は撮影条件を表示するだけでビルド・撮影・レビューを行わない。`-SkipBuild` は既にビルド済みの場合のみ。指定出力先は `out/visual_review/` 内の新しいフォルダとし、既存フォルダを上書きしない。撮影中に実行ファイルが変わった場合も中断して混在を防ぐ。

カーブ・T字・レ字道路と雲の確認には、2026-10-04の報告画像のHUD座標を使う別レシピも用意している。道路5視点と同一方向の空（朝・昼・夕）の計8枚を撮影する。撮影中の交通は停止するため、横断待ちやロックの解消は交通シミュレーションの回帰テストで別途確認する。

```bat
scripts\capture_city_new200k.bat -RecipePath scripts/capture_city_new200k_junctions.recipe.json
```

鋭角合流（HUD `653 / 40 / 630`, Yaw `228°`, Pitch `27°`）と一車線路側帯、混幅カーブの追加確認には `scripts/capture_city_new200k_acute_roads.recipe.json` を同じ `-RecipePath` オプションで指定する。4視点をまとめて撮影する。

通常起動からの道路LOD切替と車・歩行者の更新継続は、`build.bat build` 後に `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/probe_new200k_runtime.ps1 -CaptureScene -OutputRoot out/visual_review/new200k-runtime-check` で検査する。隔離プロファイルで60秒実行し、FarからNearへの復帰と終盤の更新回数・時刻の増加を検証する。固定撮影モードは使用せず、PNG画像・5秒ごとのCSV・判定JSONを保存する。出力先は空のディレクトリを指定する。

## Visual24の条件

新しい固定入力レシピ。200K、seed 200000、flat terrain、120準備フレーム、overview/station/residential/industrial/rail/hero/street/rooftopsの8視点を13:30・18:15・21:00で撮る。既存の200K撮影スクリプトがPNG変換、実行ファイル・シェーダーのハッシュ、セーブ検査を行う。全24枚の一覧は `visual24-manifest.json`、各時間帯の詳細は `capture-manifest.json`。撮影時は事前に `dev.bat build` を実行する。

```bat
dev.bat capture visual24 -Seed 200000 -PrepareFrames 120
dev.bat capture visual24 -OutputDirectory out\visual_review\captures\my-run -Cinematic
```

出力先は `out/visual_review/` 内の新しいディレクトリを使う。`-PlanOnly` はレシピを表示するだけで撮影・API呼び出しを行わない。撮影・セーブ検査の失敗は検出するが、美観のPASS/FAILを判定しない。撮影時間をゲームプレイの性能値として扱わない。

## 配置と旧入口

- オーケストレーションは `scripts/`、独立ツールは `tools/`、参照画像は `references/visual/`、生成物は `out/` または `build/`。
- `作業場/game-client/check.*` は互換ラッパー。元の `01.webp` / `02.webp` は `out/visual_review/legacy-inputs/` に移動。旧ディレクトリでの `check.bat -i 01.webp -t chkdensity` は維持する。
- `presets.json` は元のgame-clientには存在しなかった。現在の外部Geminiサーバーのカタログを `tools/visual_review/presets.json` に保存した。サーバー自体の配置・起動方法は変更していない。
- `scripts/build.py` は `build.bat` へ委譲する互換入口。旧 `--config dev/release` は告知して必須web-ui-releaseへ転送する。
- `run_visual_regression.ps1` / `run_world_visual_matrix.ps1` の既定実行ファイルはweb-ui-releaseに揃えた。既存の出力形式・引数・検証は維持。
- `verify_head.py` の未登録scenario名を登録済み `static` に修正した。都市状態の検証条件と失敗時の終了コードは維持。
- ルートの古いMSVC中間ファイル8個と `release_build_output.txt` は `out/legacy-build-artifacts/` に退避した。素材のWavefront `.obj` は移動していない。ルートにMSVC中間ファイルを再保存しない。

従来のbat・verification/probe・benchmarkの入口は引き続き直接利用できる。

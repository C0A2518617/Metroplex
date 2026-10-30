# 開発手順

コマンドはリポジトリ直下のPowerShellで実行する。受け入れ構成は **`web-ui-release`**。

## 環境を用意する

Windows、Visual Studio 2022のC++ツール、Windows SDK / DX12 / DXC、CMake 3.25以上、Ninja、Git LFS、Python、Node.js / npmを用意する。UI依存は `workplace/ui/package-lock.json` に従う。

```powershell
Get-Command cmake,ninja,python3,git,node,npm
python3 --version
./scripts/check_environment.ps1
```

`build.bat`はMSVCがPATHに無ければ`vswhere`から`VsDevCmd.bat`を探す。手動CMake操作にはDeveloper PowerShellを使う。

## ビルド・試験・起動

```powershell
./build.bat build
./build.bat test-fast
./build.bat test-related terrain
./build.bat test
./build.bat run
./build.bat run new200k
./build.bat run 50000
```

`build` / `run` / `rebuild` は製品ターゲットと必要な資産だけを構築し、Web UIを検証する。`test` は全ターゲットと全CTestを実行する（既定6並列、`CTEST_PARALLEL_LEVEL`で変更。DX12・起動・セーブ受け渡しは`RUN_SERIAL`で単独実行。12コア/14GBで約17分）。

編集中の確認は `test-fast` / `test-related <パターン>` を使う。どちらも [test_plan.py](../scripts/test_plan.py) の分類で試験を選び、[run_test_tier.py](../scripts/run_test_tier.py) がその試験が起動する実行ファイル（とフィクスチャ準備）だけを構築して実行する。全ターゲット構築とWeb UI検証は行わない。

- `test-fast`：`cpu`ラベルかつTIMEOUT 30秒以下の試験（現在161件、無変更時約1分）。
- `test-related <パターン>`：名前・ラベルが正規表現に一致するfast/未分類の試験。slowは実行せず件数だけ表示する。例：`terrain`は11件、共通ヘッダ変更直後でも約3.5分。
- TIMEOUT未設定だった試験の上限は [MetroplexTestTimeouts.cmake](../cmake/MetroplexTestTimeouts.cmake) に実測から設定している。新しい試験はTIMEOUTとラベルを登録時に付けないとfastに入らない。
- コミット前・区切りでは必ず `test` を通す。tierはその代わりにならない。GPUによるLOD認証は `build.bat certify-lod`、出荷前の全回帰＋LOD認証＋BC7検証は `build.bat verify-release`。認証の失敗・未完了は後者を失敗させる。完全な画質評価で候補が不合格になった場合は、正しい元形状フォールバックを出荷できる。

LODの判定条件・撮影行列は変更していない。実行ファイル・シェーダ・評価器などが変わると既存証明は実行時に無効となり、元形状を使う。配布スクリプトも現在の評価結果と配布対象のハッシュを読み取り照合するため、日常ビルドだけでは出荷確認を代替できない。

資産一覧は `scripts/runtime_assets.json`。CMakeはファイル単位の出力と依存を追跡し、無変更時の全ディレクトリコピーを避ける。認証が書き換えた生成マニフェストは、元入力が変わるまで保持する。元のPNGは復旧用に残す。BC7は変更入力と欠落出力に応じて生成し、出荷時には全スライスの形式・寸法・完全なmip列を検査する。

VOICEVOXは開発用生成環境として `assets_source/voicevox` に保持する。`metroplex_voicevox_runtime_smoke` はこのソース資産ルートを直接使う。通常プレイ・配布は生成済みWAVを使い、合成DLL・モデル・辞書をコピーしない。クレジット・利用条件は引き続き同梱する。

`run`の人口指定は作成済み都市のフィクスチャ。無引数のNew Gameからの成長確認とは別に扱う。

ログをファイルへ保存する入口:

```powershell
python3 -X utf8 -B scripts/dev_check.py build
python3 -X utf8 -B scripts/dev_check.py test
```

ログ・終了コード・要約は毎回新しい `out/dev-check/` 配下へ出る。途中確認は `python3 scripts/summarize_dev_log.py <log>`。同じビルドツリーで複数のビルドを同時に動かさない。

`cmake --build --preset web-ui-release` は対象が限定されている。全回帰には `build.bat test`、出荷前の最終確認には `build.bat verify-release` を使う。

## 変更に応じた確認

```powershell
ctest --test-dir build/web-ui-release -N
ctest --test-dir build/web-ui-release -C Release --output-on-failure -R '^対象のCTest名$'
npm --prefix workplace/ui run check
./verify_head.bat quick
```

CTest名とラベルは `CMakeLists.txt`、UIのコマンドは `workplace/ui/package.json` が正本。文書整理ではリンク・参照データ・同梱文書と必須ビルドを確認する。実装変更には関連回帰を実行し、必要な全体確認へ進む。

`verify_head.bat quick`は全テストと50K状態プローブを含む。名前から短時間のCPU単体試験とは解釈しない。[試験計画の三層](T01-test-tiers.md)のplannerは計画を出すだけで、テスト成功を意味しない。

## 撮影と性能調査

共通入口と引数は [scripts/README.md](../scripts/README.md)。`dev.bat build/test/verify/perf/capture/visual`を利用できる。

```powershell
./dev.bat capture visual24 -PlanOnly
./dev.bat capture visual24
./dev.bat perf quick
```

撮影はPNG/JPEG/WebPで新しい`out/`配下へ出す。画像比較では都市、カメラ、時刻、画質、実行ファイルとシェーダの同一性を記録する。新しいレビューをdocsに出力しない。

画像評価は [tools/visual_review/README.md](../tools/visual_review/README.md)を参照。外部APIを用いる主観レビューとCTestを分け、静止画撮影のFPSを通常プレイの性能値にしない。

### 性能改善を比較する

`build.bat`はpresetとキャッシュが同じなら明示configureを省く。CMake入力・資産一覧の変更はNinjaの再生成に任せ、preset/cache変更時は改めてconfigureする。シェーダーは出力と再帰include単位で追跡し、欠落した配置先も復旧する。ビルド識別情報は小さな翻訳単位に閉じ込め、コミット情報だけの変更でアプリ本体を再コンパイルしない。

保存と自然地形のCPU計測ツールは既定ビルドに含めない。明示的に構築し、新規の絶対出力ディレクトリを指定する。保存元はコピーして検証し、往復後のワールド・セッション・メタデータを照合する。旧形式からの移行は同一状態の往復と区別し、必要なら同じ移行済みコピーを比較する。

```powershell
cmake --build build/web-ui-release --target metroplex_performance_probe
./build/web-ui-release/bin/metroplex_performance_probe.exe --output "$PWD/out/storage-new-run" --save "C:/path/to/copied-city.mplxsave"
./build/web-ui-release/bin/metroplex_performance_probe.exe --output "$PWD/out/natural-new-run" --natural-only
python3 scripts/test_natural_new_game.py --exe build/web-ui-release/bin/metroplex.exe --output "$PWD/out/natural-presentation-new-run"
```

最後の試験は自然地形の製品New Game経路を通り、シーンとHUD、GPU完了、入力許可まで確認する。人口フィクスチャの性能撮影は通常起動の表示ゲートを通らないため、HUD表示時刻を通常ユーザーの操作可能時刻に読み替えない。

DX12のPSOログはキャッシュ検索・作成・総時間を分ける。キャッシュは既定OFFで、`METROPLEX_ENABLE_PIPELINE_CACHE=1`で比較用に有効化する。`METROPLEX_DISABLE_PIPELINE_CACHE=1`が優先してキャッシュ利用を止める。同じ実行ファイルでcold/warmを比較できる。キャッシュは実行プロファイル内に置き、アダプター・ドライバー・ルート署名・シェーダー・完全なPSO設定を照合し、不一致や破損は通常作成へ戻る。

`METROPLEX_EXPERIMENTAL_RASTER_SHADOW_COPY=1`は、元の影サンプリングを維持した深度コピーの比較実験。既定OFFで、コピー用PSO・資産が使えない場合は従来のコピーへ戻る。受入画像と移動中の影、GPU時間を検証して採否を決める。`METROPLEX_EXPERIMENTAL_APP_PCH`も既定OFFの比較用オプション。条件を固定して効果を確認してから採否を決める。

## 実行データと復旧

通常の実行データは `%LOCALAPPDATA%\Metroplex\` の `logs/`、`settings.ini`、`saves/`、資産のdraft/published。検証には隔離したプロファイルとコピー都市を使う。既存セーブを移す前にバックアップする。

リンクエラーでexeが使用中の場合はPIDと実行パスを確認する。生成物の削除やプロセスの一括終了を復旧の既定手段にしない。保存の復旧は [SUPPORT.md](SUPPORT.md)、出荷用の構成は [04_RELEASE.md](04_RELEASE.md)を参照する。

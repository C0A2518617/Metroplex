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
./build.bat test
./build.bat run
./build.bat run new200k
./build.bat run 50000
```

`build` / `run` / `rebuild` は製品ターゲットと必要な資産だけを構築し、Web UIを検証する。`test` は全ターゲットと全CTestを実行する。GPUによるLOD認証は `build.bat certify-lod`、出荷前の全回帰＋LOD認証＋BC7検証は `build.bat verify-release`。認証の失敗・未完了は後者を失敗させる。完全な画質評価で候補が不合格になった場合は、正しい元形状フォールバックを出荷できる。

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

## 実行データと復旧

通常の実行データは `%LOCALAPPDATA%\Metroplex\` の `logs/`、`settings.ini`、`saves/`、資産のdraft/published。検証には隔離したプロファイルとコピー都市を使う。既存セーブを移す前にバックアップする。

リンクエラーでexeが使用中の場合はPIDと実行パスを確認する。生成物の削除やプロセスの一括終了を復旧の既定手段にしない。保存の復旧は [SUPPORT.md](SUPPORT.md)、出荷用の構成は [04_RELEASE.md](04_RELEASE.md)を参照する。

# Metroplex — プロジェクト

正本セット: `00_PROJECT`（本ファイル） / `01_GAME_DESIGN` / `02_TECHNICAL` / `03_CONTENT_VISUAL` / `04_RELEASE`。

Windows 11 / C++20 / DirectX 12 の都市建設シミュレーション。プレイヤーは道路・区画・上下水電力・公共・鉄道を通し、集約シミュレーション上で都市を育てる。製品版は `VERSION`（現在 `0.1.0`）。Steam App ID は `5143900`。

実装の中心は `engine/`。`game/` は README だけの予約ディレクトリで **コンパイルされない**。現行ルールは `engine/game`。Vulkan・独自 ECS・ネットワーキング・スクリプティング言語は無い。RHI は第二バックエンドではなく、DX12 がコマンドを直書きする。

## ソース・オブ・トゥルース

| 対象 | 正本 |
| --- | --- |
| シミュレーション・セーブ・ツール・描画契約 | `engine/`、`tests/`、`CMakeLists.txt` |
| プレイヤー UI の見た目・一時状態 | `workplace/`（C++ が金銭・人口・建設・セーブの権威） |
| ランタイム資産の入力 | `assets_source/`。CMake が実行ファイル横の `assets/` へコピーする。`assets/` は生成物 |
| ドキュメント | 本ファイルを含む `docs/00_PROJECT.md` … `docs/04_RELEASE.md`。公開情報 `docs/05_STEAMWORKS.md`。サポート `docs/SUPPORT.md` / `docs/KNOWN_ISSUES.md`。実績パック `docs/steam_achievements/`。連絡シート画像 `docs/model_catalog/images/` |

実装文書の正本は本ファイルを含む 5 ファイル。公開した製品約束は `05_STEAMWORKS.md`、未確認ゲートは `04_RELEASE.md` も合わせて確認する。プレイヤー向けは `docs/SUPPORT.md` / `docs/KNOWN_ISSUES.md`。開発手順は `docs/DEVELOPER_PLAYBOOK.md`。再利用する制作ガイドは `references/production_guides/`、完了済み作業の記録は `references/docs_archive/` に置く。参照資料は現行仕様の正本ではないため、コードや正本と食い違う場合はそちらを優先する。依存は `THIRD_PARTY.md`。

## リポジトリ（触る場所）

| パス | 役割 |
| --- | --- |
| `engine/` | エンジン本体。`app/main.cpp` がエントリ |
| `engine/platform/windows` | Win32 / WebView2 / XAudio2 |
| `engine/graphics/dx12` | DX12 実装。他モジュールは Windows/DX12 ヘッダを直接 include しない |
| `engine/graphics/rhi` | 薄い RHI（現行バックエンドは DX12 のみ） |
| `shaders/` | HLSL。`cmake/MetroplexShaders.cmake` が DXC で `.cso` を出す |
| `tests/` | C++ 回帰。CTest 名は実行ファイル名と一致するものが多い |
| `tools/` | `asset_compiler`、`asset_cli`、`benchmark`、`shipping_probe`、`web_ui_probe` |
| `tools/visual_review/` | Gemini画像レビューの独立クライアントとローカルpreset。advisory、CTest合否とは独立 |
| `references/visual/` | 人間が選ぶ目標・参照画像（PNG/JPEG/WebP）。生成結果は置かない |
| `out/visual_review/` | 撮影画像・レビュー結果。`out/` 全体がGit対象外 |
| `workplace/` | WebView2 HUD。`final.html`、`runtime.js`、`ui/src` |
| `assets_source/` | テクスチャ・音・growable プロジェクト・アイコン SVG |
| `examples/asset_builder/` | Asset CLI のコマンドバッチ例 |
| `scripts/` | `build.bat` 以外の検証・キャプチャ・パッケージ |
| `cmake/` | `MetroplexShaders.cmake`、`MetroplexSteam.cmake` |
| `benchmarks/` | 固定シーン計測メモ（現行契約ではない） |
| `tools-external/model-workbench/` | OBJ 制作の外部ヘルパー。ゲーム権威ではない |

## 必須ビルド

Web UI のビルドには Node.js / npm と `workplace/ui/package-lock.json` の依存が必要。

受け入れ構成は **`web-ui-release`**（Release + `METROPLEX_ENABLE_WEB_UI=ON`）。日常の入口:

```bat
build.bat
build.bat test
build.bat run
build.bat run 50000
build.bat run 200000
build.bat run new200k
build.bat run 1000000
build.bat run 10000000
```

`build.bat run` は New Game。人口引数は決定論フィクスチャ（`--play-city=`）。`CMakePresets.json` の `web-ui-release` **build** プリセットは `metroplex` と probe だけ。試験込みは `build.bat` が全ターゲットを組む。`dev` / `release` / `web-ui` はデバッグ用。CMake オプションの要点:

- `METROPLEX_ENABLE_WEB_UI` — WebView2。受け入れ必須
- `METROPLEX_ENABLE_STEAM` — 既定 OFF。SDK はリポジトリ外（`cmake/MetroplexSteam.cmake`）
- `METROPLEX_DEMO_BUILD` — Demo ルール
- `METROPLEX_ENABLE_TRACY` — 既定 OFF、ヘッダが無いと no-op

主要成果物: `metroplex.exe`、`metroplex_tests.exe`、`metroplex_asset_compiler.exe`、`metroplex_asset_cli.exe`、`metroplex_shipping_probe.exe`、`metroplex_web_ui_probe.exe`、`metroplex_render_benchmark.exe`、`metroplex_benchmark.exe`。

検証: `verify_head.bat quick` = `build.bat test` + 50K 状態プローブ（`out/verification/latest`）。`ctest --test-dir build/web-ui-release -C Release --output-on-failure`。CTest 名は `CMakeLists.txt` の `add_test`（数十件。旧「22」は使わない）。

日常の共通入口は `dev.bat`。build/test/verify/perf/capture/visualの委譲先・引数・保存先は `scripts/README.md`。C++回帰は `tests/`、Web UI回帰は `workplace/ui/src` の `*.test.ts(x)` に維持する。Visual ReviewのAPI呼び出しや主観判定は通常テスト・CTestに追加しない。

実行時データはビルドツリー外: `%LOCALAPPDATA%\Metroplex\`（`logs`、`settings.ini`、`saves`、`assets/drafts`、`assets/published`）。

## エージェント向け規約

- プラットフォーム境界: シミュレーションは Win32/DX12 を include しない。
- Web UI: JS で金銭・需要・建設可否を再計算しない。`engine/ui/web_message_contract.h` と `workplace/ui/src/bridge`。
- アイコン: `assets_source/ui/icons/icon_manifest.inc` が意味名の正本。SVG をランタイムへコピーしない。
- 生成物（`build/`、`workplace/ui/dist`、ステージ済み `bin/web_ui`）はソースではない。
- 依存追加は `THIRD_PARTY.md`。Windows/WebView2 に加え、配布音声には VOICEVOX Core / ONNX Runtime・音声モデル・辞書を同梱する。部品別の版・条件は `assets_source/voicevox/README.md` と同梱ライセンスを参照。
- スタイルの骨格: RAII、contiguous、`PascalCase` 型 / `snake_case` 関数。詳細はコードに従う。

## 都市名フィクスチャ（製品名ではない）

`Shinkyo` / `Hachiyo` / `Tamagawa` / `Machi` は **プレイテスト用の決定論都市・地形・交差点ケース**。ゲームモードでも地域ブランドでもない。

| 名前 | コード上の実体 |
| --- | --- |
| 50K / 200K / 1M / 10M | `population_city_config_for_target`（`engine/app/population_city_fixture.cpp`）。`build.bat run <n>` |
| ニュー200K / 川瀬 | `new200k_city_config` と専用の道路・敷地生成。`build.bat run new200k`。既存200Kとは別の都市 |
| Tamagawa | 目標人口 ≥100000 の seed `0x54414D4147415741`。100K ショーケース |
| Shinkyo | `shinkyo_city_config()`。約 1180 万、80×72 ブロック、`--play-city=shinkyo` |
| Hachiyo | `hachiyo_city_config()`。8000 万メガリージョン。地形は `engine/terrain/hachiyo_region.h` |
| Machi | 道路接合の回帰ケース名。専用都市プロファイルではない |

人口 80M は **チャンク集約** であり、8000 万エージェントではない。都市名レポートをアーキテクチャや性能予算として読まない。残リリース作業は `docs/04_RELEASE.md`。

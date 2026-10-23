# Metroplex

Windows 11 / C++20 / DirectX 12 の都市建設シミュレーション。プレイヤーは道路・区画・電力上下水・公共・鉄道を通し、**チャンク集約**のシミュレーション上で都市を育てる。製品版は `VERSION`（現在 `0.1.0`）。Steam App ID `5143900`。

個体市民・個体車のエージェントシミュレーションではない。鉄道車両だけが権威あるランタイム物体。

## エージェントはここから読む

実装の正本はコード。実装文書の正本は次の 5 ファイル。公開済みの製品約束・リリース要件は [docs/05_STEAMWORKS.md](docs/05_STEAMWORKS.md) を併読する（管理画面の記録は記載日の情報）。

| ファイル | 内容 |
| --- | --- |
| [docs/00_PROJECT.md](docs/00_PROJECT.md) | 製品定義、レイアウト、ビルド・試験、規約 |
| [docs/01_GAME_DESIGN.md](docs/01_GAME_DESIGN.md) | プレイヤー規則（ゾーン、交通、経済、UI） |
| [docs/02_TECHNICAL.md](docs/02_TECHNICAL.md) | 層、sim/render、セーブ（ワールド **v28**）、モジュール |
| [docs/03_CONTENT_VISUAL.md](docs/03_CONTENT_VISUAL.md) | 資産パイプライン、フォーマット、シェーダ |
| [docs/04_RELEASE.md](docs/04_RELEASE.md) | パッケージ、Steam、残リリース作業 |

プレイヤー向け: [docs/SUPPORT.md](docs/SUPPORT.md)、[docs/KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md)。ライセンス: [THIRD_PARTY.md](THIRD_PARTY.md)。

建物の制作: [建物制作教科書](docs/make_building.md) → [事例集](docs/make_building_cases.md)・[記入テンプレート](docs/make_building_templates.md)。API・寸法・検証履歴は [現行実装リファレンス](docs/make_building_implementation.md)。

フィクスチャ名の意味は `docs/00_PROJECT.md` を参照。

## 必須ビルド

受け入れ構成は **`web-ui-release`**（Release + `METROPLEX_ENABLE_WEB_UI=ON`）。

```bat
build.bat
build.bat test
build.bat run
build.bat run 50000
build.bat run 200000
build.bat run new200k
build.bat run 1000000
```

`build.bat run` は New Game。人口引数は決定論フィクスチャ（`--play-city=`）。ショーケースであり、空マップの成長過程ではない。

`verify_head.bat quick` = 試験 + 50K 状態プローブ（`out/verification/latest`）。CTest:

```powershell
ctest --test-dir build/web-ui-release -C Release --output-on-failure
```

CTest は `CMakeLists.txt` の `add_test` が正（数十件。旧「22 テスト」は使わない）。成長建物カタログは `engine/assets/growable_buildings.cpp` の 58 基本シード + 23 追加定義（合計 81）。

実行時データ: `%LOCALAPPDATA%\Metroplex\`（`logs`、`settings.ini`、`saves`、`assets/drafts`、`assets/published`）。

要件の骨格: Windows 11 64-bit、VS 2022 C++、Windows SDK（DX12）、CMake 3.25+、Ninja、Git LFS、Node.js / npm（Web UI の lockfile に対応する版）。Developer PowerShell または `VsDevCmd.bat`。詳細は `docs/00_PROJECT.md`。

## 開発・検証の入口

`dev.bat` は既存コマンドへ委譲する薄い入口。詳細・引数・出力先は [scripts/README.md](scripts/README.md)。`build.bat test` と `web-ui-release` が受け入れの正本。

```bat
dev.bat build
dev.bat test
dev.bat verify
dev.bat perf quick
dev.bat capture visual24
dev.bat visual chkdensity -i out\visual_review\legacy-inputs\01.webp
dev.bat visual chkreference -i out\visual_review\current.png -r references\visual\target.png
```

Gemini Visual Reviewはadvisory。CTestの合否には使用しない。ツールは `tools/visual_review/`、参照画像は `references/visual/`、撮影・レビュー結果は `out/visual_review/`。

## セーブ

都市コンテナ `MPLXCITY` v1。セッション `MPGAMES1` v7。ワールド `MPLXSAVE` format **28**、互換下限 **14**。節バージョンは `docs/02_TECHNICAL.md`。

## 触らないこと

- `game/` はコンパイルされない予約ディレクトリ。現行ルールは `engine/game`
- `assets/` は生成物。入力は `assets_source/`
- 旧 README の suite_v24x キャプチャ件数・FPS・CTest 22・成長建物 30/43・ワールドセーブ v20 は現行契約ではない

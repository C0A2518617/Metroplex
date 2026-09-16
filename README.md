# Metroplex

Windows 11 / C++20 / DirectX 12 の都市建設シミュレーション。プレイヤーは道路・区画・電力上下水・公共・鉄道を通し、**チャンク集約**のシミュレーション上で都市を育てる。製品版は `VERSION`（現在 `0.1.0`）。Steam App ID `5143900`。

個体市民・個体車のエージェントシミュレーションではない。鉄道車両だけが権威あるランタイム物体。

## エージェントはここから読む

実装の正本はコード。文書の正本は次の 5 ファイル。

| ファイル | 内容 |
| --- | --- |
| [docs/00_PROJECT.md](docs/00_PROJECT.md) | 製品定義、レイアウト、ビルド・試験、規約 |
| [docs/01_GAME_DESIGN.md](docs/01_GAME_DESIGN.md) | プレイヤー規則（ゾーン、交通、経済、UI） |
| [docs/02_TECHNICAL.md](docs/02_TECHNICAL.md) | 層、sim/render、セーブ（ワールド **v23**）、モジュール |
| [docs/03_CONTENT_VISUAL.md](docs/03_CONTENT_VISUAL.md) | 資産パイプライン、フォーマット、シェーダ |
| [docs/04_RELEASE.md](docs/04_RELEASE.md) | パッケージ、Steam、残リリース作業 |

プレイヤー向け: [docs/SUPPORT.md](docs/SUPPORT.md)、[docs/KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md)。ライセンス: [THIRD_PARTY.md](THIRD_PARTY.md)。

`docs/archives/` は吸収済みの旧設計メモ。日付付き都市レポート（Shinkyo / Hachiyo / Machi）は削除済み。フィクスチャ名の意味は `00_PROJECT.md`。

## 必須ビルド

受け入れ構成は **`web-ui-release`**（Release + `METROPLEX_ENABLE_WEB_UI=ON`）。

```bat
build.bat
build.bat test
build.bat run
build.bat run 50000
build.bat run 200000
build.bat run 1000000
```

`build.bat run` は New Game。人口引数は決定論フィクスチャ（`--play-city=`）。ショーケースであり、空マップの成長過程ではない。

`verify_head.bat quick` = 試験 + 50K 状態プローブ（`out/verification/latest`）。CTest:

```powershell
ctest --test-dir build/web-ui-release -C Release --output-on-failure
```

CTest は `CMakeLists.txt` の `add_test` が正（数十件。旧「22 テスト」は使わない）。成長建物カタログは `engine/assets/growable_buildings.cpp` の 58 シード。

実行時データ: `%LOCALAPPDATA%\Metroplex\`（`logs`、`settings.ini`、`saves`、`assets/drafts`、`assets/published`）。

要件の骨格: Windows 11 64-bit、VS 2022 C++、Windows SDK（DX12）、CMake 3.25+、Ninja、Git LFS。Developer PowerShell または `VsDevCmd.bat`。詳細は `docs/00_PROJECT.md`。

## セーブ

都市コンテナ `MPLXCITY` v1。セッション `MPGAMES1` v7。ワールド `MPLXSAVE` format **23**、互換下限 **14**。節バージョンは `docs/02_TECHNICAL.md`。

## 触らないこと

- `game/` はコンパイルされない予約ディレクトリ。現行ルールは `engine/game`
- `assets/` は生成物。入力は `assets_source/`
- 旧 README の suite_v24x キャプチャ件数・FPS・CTest 22・成長建物 30/43・ワールドセーブ v20 は現行契約ではない

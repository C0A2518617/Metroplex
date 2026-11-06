# Metroplex

Windows向けの都市建設シミュレーション。C++20 / DirectX 12 / WebView2を使い、人口・雇用・経済・交通を集約して都市を運営する。版は [VERSION](VERSION)、Steam App IDは`5143900`。

## 開発を始める

仕様・開発・制作・リリースの入口は **[docs/README.md](docs/README.md)**。

現在の問題・優先順位・次の作業は **[06 現状と課題](docs/06_現状と課題.md)**。速く確認する手順は **[Developer Playbook](docs/developer_playbook.md)**。

発売範囲と開発目標の最新決定は **[現在の方針](docs/方針.md)**。

```powershell
./build.bat build
./build.bat test-fast
./build.bat run
```

必須構成は **`web-ui-release`**。Pythonは **`python3`**。画像はPNG / JPEG / WebPを使う。

ビルド環境と検証は [開発手順](docs/03_開発手順.md)、共通の開発コマンドは [scripts/README.md](scripts/README.md)。`build.bat run new200k`や人口指定は作成済み都市のフィクスチャで、無引数のNew Gameの成長確認とは区別する。

## 読む場所

| 内容 | 文書 |
| --- | --- |
| コードの配置と作業規約 | [概要](docs/00_概要.md) |
| プレイヤーの規則 | [ゲーム仕様](docs/01_ゲーム仕様.md) |
| システムの責務と保存互換性 | [技術構成](docs/02_技術構成.md) |
| 資産・描画・音声 | [コンテンツ](docs/04_コンテンツ制作.md) |
| パッケージと出荷条件 | [リリース](docs/05_リリース.md) |
| 元の要求と受入状態 | [ロードマップ](docs/roadmap/README.md) |
| 建物の制作 | [教科書](docs/guides/make_building.md) |
| プレイヤー向け | [サポート](docs/SUPPORT.md)・[既知の制約](docs/KNOWN_ISSUES.md)・[都市ネットワーク](docs/city_networks.md) |

実装の正本は`engine/`、テスト登録は`CMakeLists.txt`、編集する資産は`assets_source/`。`build/`・`out/`・ステージ済み資産は生成物。

通常の実行データは`%LOCALAPPDATA%\Metroplex\`。セーブの復旧はサポート文書を参照する。配布ライセンスは [THIRD_PARTY.md](THIRD_PARTY.md)。

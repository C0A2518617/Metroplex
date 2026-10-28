# プロジェクト

MetroplexはWindows向けの都市建設シミュレーション。C++20 / DirectX 12を使い、製品HUDをWebView2で表示する。製品バージョンは [VERSION](../VERSION)、Steam App IDは `5143900`。

プレイヤーは道路、土地利用、上下水・電力、公共施設、鉄道を整備し、人口・雇用・経済・交通がつながる都市を運営する。人口・経済はチャンクで集約する。道路上の可視車両・歩行者と都市全体の集約台帳を区別し、鉄道編成は独立した運行状態を持つ。

## 作業の入口

1. [開発手順](DEVELOPER_PLAYBOOK.md)で環境と必須ビルドを確認する。
2. [ゲーム仕様](01_GAME_DESIGN.md)と[技術構成](02_TECHNICAL.md)から変更対象のコードを探す。
3. [ロードマップ](roadmap/README.md)で元の要求・未完項目・受入条件を確認する。
4. 出荷へ影響する変更は[リリース要件](04_RELEASE.md)と[Steamworks記録](05_STEAMWORKS.md)も照合する。

## コードとデータの配置

| 場所 | 責務 |
| --- | --- |
| `engine/app/` | 起動、都市フィクスチャ、製品ループ、システムの接続 |
| `engine/game/` | セッション、モード、進行、チュートリアル |
| `engine/world/`・各シミュレーションモジュール | 都市状態、経済、建物、交通、公共サービス |
| `engine/statistics/` | 保存される統計履歴と表示に依存しない系列データ |
| `engine/graphics/` | 描画用データ、LOD、可視性。`dx12/`がGPUバックエンド |
| `engine/platform/windows/` | Win32、WebView2、Windowsの入出力 |
| `engine/persistence/`・`engine/shipping/` | ワールド保存、都市コンテナ、配布用診断 |
| `workplace/` | Web UI。`ui/src/`はReact、`runtime.js`等はネイティブ連携 |
| `assets_source/` | 編集する資産入力。実行ファイル横の`assets/`は生成・配置結果 |
| `shaders/`・`cmake/` | HLSL、シェーダと依存のビルド設定 |
| `tests/`・`CMakeLists.txt` | 回帰テストと正式なCTest登録 |
| `tools/`・`scripts/` | コンパイラ、プローブ、撮影、計測、パッケージ化 |
| `references/` | 制作資料、比較の入力、過去資料 |
| `out/`・`build/` | ローカル生成物。実装や仕様の正本にしない |

`game/`直下はREADMEを持つ予約領域。新しい本番ルールは現行の`engine/`へ追加する。

## 作業規約

- 受け入れ構成は必ず **`web-ui-release`**。日常ビルドは `./build.bat build`。
- Pythonは **`python3`** コマンドで実行する。
- 画像は **PNG / JPEG / WebP** を保存・使用する。
- 金銭、人口、需要、建設可否、セーブの権威はC++に置く。Web UIで同じ規則を再実装しない。
- シミュレーションにWin32/DX12依存を持ち込まず、プラットフォーム境界を守る。
- 既存都市を使う調査はコピーと隔離プロファイルで行い、利用者の保存データを保護する。
- 依存と配布ライセンスは [THIRD_PARTY.md](../THIRD_PARTY.md)へ反映する。

実装はコード、テスト対象はCMake、資産入力は`assets_source/`が正本。仕様文書に固定のテスト件数や過去のFPSを契約として持たせない。

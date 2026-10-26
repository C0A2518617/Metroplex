# リリース

製品版番号は [VERSION](../VERSION)。実装、ロードマップの受入、ストアへの約束、外部管理画面の設定を照合してから出荷する。過去の試験ログを現行ビルドの合格へ読み替えない。

## パッケージを作る

必須構成のビルド・必要なテストを通してから、以下を使う。詳細な引数はスクリプトのparamを確認する。

```powershell
./build.bat verify-release
./scripts/package_release.ps1
./scripts/release_candidate.ps1
```

パッケージ先は `out/Metroplex`。exeだけを配布せず、シェーダ、資産、Web UI、依存DLL、ライセンス、バージョンとプレイヤー文書を含める。

| 同梱文書 | 入力 |
| --- | --- |
| `SUPPORT.md` | [サポート](SUPPORT.md) |
| `KNOWN_ISSUES.md` | [既知の制約](KNOWN_ISSUES.md) |
| `CITY_NETWORKS.md` | [都市ネットワーク](city_networks.md) |

前2件はCMake POST_BUILDでもコピーする。これらのパスを変える場合はCMakeと配布スクリプトも更新する。開発用の`steam_appid.txt`は製品パッケージに含めない。ビルド識別は `scripts/write_build_identity.cmake` を参照する。

## Steamの実装と登録素材

Steamは任意のビルド機能。`cmake/MetroplexSteam.cmake`でSDKの場所と `METROPLEX_ENABLE_STEAM`を設定し、SDKをリポジトリへ追加しない。製品起動時の連携は`--steam`、ランタイムは `engine/platform/steam/`。

実績API名は `engine/game/achievement_catalog.h`。既存IDを再利用しない。登録用の画像・API名一覧は [steam_achievements](steam_achievements/index.html)。`registration.json`は参考資料でSteamworksの一括import形式ではない。

実績の資格はStandardの通常New Gameを基準にし、Demo、Sandbox、人口フィクスチャや診断実行と分ける。ライブ解除の成功は実アカウントで確認する。

## 出荷前に確認する残件

現在の進捗・原要求は [ロードマップ](roadmap/README.md)。以下は残件の索引で、文書再構成により完了へ変更していない。

- 通常New Gameの成長経路。最初の住宅の後の非住宅投資、雇用・資材・民間建設の循環と受入条件。
- 道路活動ストレスの頂点フラグ破損。小さなfixtureの成功を原因修正としない。
- 地形LOD・共通材質・天候と雨・設備自給など、限定CPU実装と製品接続の差分。
- 駅の全形式の動線・混雑、エレベーターの乗降、販売設備、旧都市での設備位置の競合。
- 近景の昼夜、画質別、地上と俯瞰の美術とGPU負荷。静止画のFPSを採用しない。
- WebView2での選択・編成削除・前面展望・予算への導線、ロード後と連続操作。
- 最低対象Windows PCの50K / 200K長時間試験、150%表示倍率、初見プレイヤー確認。
- 一般購入者が利用できる正式サポート窓口とWebView2の導入・修復導線。

Steam側の公開説明、言語、運行種別、施設の約束とコードの差分は [05_STEAMWORKS.md](05_STEAMWORKS.md)を確認する。未実装の機能は実装・検証するか、製品約束の見直しを行う。

## 外部管理画面で再確認するもの

記録済みの発売計画は2026-11-20、価格案は$9.99 / ローンチ10%OFF。これらは保存された計画・監査記録で、現在の承認や公開状態はこの文書整理で確認していない。

SteamPipeのビルドとdefault branch、起動設定`--steam`、build review、価格承認、実績schema、サポート窓口、必要な動作環境とWebView2依存を出荷時に確認する。Cloud・Controller・未実装交通機能を型や計画の存在だけで対応済みにしない。

公開・アップロード・Steam管理画面の更新は、ローカルのパッケージ検証とは別の作業として扱う。

配布資産は `scripts/runtime_assets.json` をステージング・コピー・検証で共有する。RmlUi建設UIとライセンス、肖像、タイトル背景を含む。旧ビルドに `assets/voicevox` が残っていても配布しない。合成環境と専用試験は開発側に残し、鉄道アナウンスWAVと必要な利用条件・クレジットを配布する。

`package_release.ps1` はLODの完全評価と現在のインストール済み証跡を読み取り検査する。古い実行ファイル／シェーダに対する判定、壊れた候補、未完了の認証は失敗する。品質基準による候補不採用は元形状での配布を許す。`validate_package.ps1` は共有一覧の欠落・LFSポインターと、全BC7スライスの完全性も検査する。PNGフォールバックは削除しない。

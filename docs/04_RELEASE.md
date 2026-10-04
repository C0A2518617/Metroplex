# リリース・Steam・サポート（現行）

製品バージョンはリポジトリ根の `VERSION`。ビルド同一性は `scripts/write_build_identity.cmake` → `build_identity.h`。Demo は `METROPLEX_DEMO_BUILD`。フルと Demo は同一セーブコンテナ。プレイヤー向けは `docs/SUPPORT.md`、制約は `docs/KNOWN_ISSUES.md`。

旧 `go_to_release.md` の 25 項目＋CS 表は方針メモだった。実装済みは下記「落としたもの」。未確認ゲートを本ファイルに置く。公開済みの製品約束は `05_STEAMWORKS.md` を併読する。

## パッケージ

```powershell
scripts\package_release.ps1
scripts\release_candidate.ps1
```

出力は `out/Metroplex` のみ。含む: `metroplex.exe`、`shaders/`、`assets/`、`web_ui/`（HTML/JS/CSS/アイコン PNG。ソース SVG 無し）、licenses、`VERSION.txt`、`SUPPORT.md`、`KNOWN_ISSUES.md`。Steam 有効時のみ `steam_api64.dll`。**開発用 `steam_appid.txt` をパッケージに入れない。**

CMake POST_BUILD と `package_release.ps1` は `docs/SUPPORT.md` と `docs/KNOWN_ISSUES.md` をコピーする。

外部ゲート（CTest では代替しない）: 最低 PC での 50K/200K 長時間、150% 表示倍率、初見プレイ。旧 `RELEASE_CHECKLIST.md` の日付付き合格印は今日の証明ではない。

## Steam

任意。`cmake/MetroplexSteam.cmake`:

- `-DMETROPLEX_ENABLE_STEAM=ON -DMETROPLEX_STEAM_SDK_ROOT=<sdk>`
- Windows x64 のみ。SDK はコミットしない
- 開発 WD にだけ `build/.../steam-dev/steam_appid.txt`（`5143900`）

ランタイム `engine/platform/steam/steam_runtime.h`。通常起動はスタンドアロン。`--steam` で初期化。`--steam-probe` はウィンドウ無し。書き込みは `enable_achievement_writes` 後。オーバーレイ専用 API は無い。

実績 API 名の正本は `engine/game/achievement_catalog.h`（append-only）。登録アセットは `docs/steam_achievements/`（`registration.json` は参考。Steamworks 一括インポート形式ではない）。

資格: New Game の Standard のみ。Demo/Sandbox/人口フィクスチャ/診断スイッチは除外。引数は fail-closed（無引数、`--steam`、`--borderless` 以外は提出しない）。セッション v1–6 は ineligible。

テスト: `metroplex_achievement_tests`、`metroplex_steam_runtime_tests`、`metroplex_steam_standalone_tests`。ライブ解除は自動テスト外。

## 残リリース作業

詳細な過去作業報告と `out/` の検証成果物は整理済み。この一覧は未確認の外部ゲートと、コードだけでは完了を証明できない項目に絞る。

- Steamworks に実績スキーマを公開し、実アカウントで解除を確認する。公開状態はコード外。
- `05_STEAMWORKS.md` の 2026-11-20 向け要件（登録 Interface 言語、Express / Limited Express、Steam 起動設定）と実装差分を解消する。外部ストアの現況はこの監査で確認していない。
- SUPPORT の窓口は現在 private リポジトリの Issues。一般購入者がアクセスできる正式窓口を決定・検証し、配布文書を更新する。
- この変更の Linux 検査は Windows `web-ui-release` と DX12/WebView2 の受入試験の代替ではない。
- 水・空・浜・夜窓・色調・電線の変更は、全画質の昼夜と地上/俯瞰で Windows 実機を確認する。HLSL のコンパイルと定数バッファ検査だけでは描画品質や GPU 時間を証明しない。
- 列車のクリック・輪郭・ETA・単編成削除・前面展望と、資金から公共サービス予算への導線を本番 WebView2 で確認する。地形編集、橋の下、ロード後、削除連打、150% 表示倍率も対象とする。
- 最低 PC での長時間確認、150% 表示倍率、初見プレイを実施する。
- 近景美術と大都市の性能を、現行ビルド・現行条件で再確認する。古い測定値は現行の合格根拠として使わない。
- 複数都市圏、港スタート、バス・路面電車を製品機能として約束する場合は、対応するゲーム経路を実装するか、ストア説明から外す。
- 専用 BGM が必要なら Music 用クリップを用意する。
- 郵便局、石炭発電所などを製品施設として約束する場合は施設種別と配置経路を追加する。原子力の配置・事故経路は追加済みだが、Windows 実機の表示・セーブ継続・復旧操作確認は必要。

`scripts/package_release.ps1` がコピーする SUPPORT / KNOWN_ISSUES は本パスで `docs/` に復元済み。

## 落としたもの（コード上すでに存在する）

### 既存基盤

- 音声パイプライン・カテゴリ音量・ミュート保存（`settings.ini`、`AudioCategory`）
- ツールバーの意味アイコン（`icon_manifest.inc`、`data-ui-icon`）
- ゾーン密度天井（`zoning_density` → `ParcelRecord::maximum_density`、Inspect に表示）
- 敷地問題マーカー（`engine/ui/building_problems.h`、画面最大 32、Web `buildingProblems`）
- 情報オーバーレイ（`OverlayKind`）
- High プリセットの TAA（`Dx12Renderer`、quality 2）
- 鉄道縦断サンプリング（`engine/rail/rail_vertical_alignment.h`）
- New Game の地形プリセット（`TerrainBlueprintPreset`）
- Steam 実績クライアント（カタログ 10、セーブビット、資格フィルタ）
- 成長カタログ選択 `GrowableBuildingCatalog::select`（用途×密度×レベル）

## フィクスチャとストア画

`--play-city=` はショーケース。New Game の資金・チュートリアルとは別。キャプチャ専用の露出は通常プレイのグレーディングを変えない。旧 suite_v24x ハッシュはスナップショット。

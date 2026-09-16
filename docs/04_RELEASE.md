# リリース・Steam・サポート（現行）

製品バージョンはリポジトリ根の `VERSION`。ビルド同一性は `scripts/write_build_identity.cmake` → `build_identity.h`。Demo は `METROPLEX_DEMO_BUILD`。フルと Demo は同一セーブコンテナ。プレイヤー向けは `docs/SUPPORT.md`、制約は `docs/KNOWN_ISSUES.md`。

旧 `go_to_release.md` の 25 項目＋CS 表は方針メモだった。実装済みは下記「落としたもの」。残作業だけを本ファイルに置く。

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

## 残リリース作業（コードと突き合わせたものだけ）

実装済みの基盤を「未着手」と書かない。品質合格の証拠が無い項目はゲートとして残す。

- 地形・水面をV6へ変更（旧V4セーブ互換は破棄、新規ワールド必須）。緩い岸、浅瀬、水深色、反射、地形正本と表示の一致を実装。[変更と残るAAA品質ゲート](TERRAIN_WATER_V6_20260916.md)。沿岸植生・侵食地形・新海岸プリセット・全LODの見た目確認は未完了。

- Steamworks へ実績スキーマを公開し、`--steam` 実アカウントで解除を確認する。クライアントは `achievement_catalog.h` / `steam_runtime.h`。公開状態はコード外（**未確認**）
- ストア起動オプションに `--steam` を付ける（ダッシュボード作業）
- 複数都市圏を製品約束にするなら `regional::RegionalSystem` を `main.cpp` の tick に載せる。載せないならストア文から外す
- 港スタートを売るなら建設経路を足す。`ConnectionMode::Port/Airport` は `freight::LogisticsSystem`（製品 tick に無い）。現行移住は `migration_feedback.h` の外部流入率
- 専用 BGM が必要なら Music クリップを用意する。現状 Music は ambient WAV 流用（`engine/audio/audio_system.cpp`）
- 郵便局など「一目で用途が分かる」施設は `UtilityFacilityKind` に無い。石炭/原子力プラントも配置列挙に無い（`assets_source/projects/utilities/README.md`）
- バス/路面電車を売るなら `ActiveTravelModeCount`（現在 2: 道路私有・鉄道）と建設 UI が足りない
- 近景美術（窓・車両曲面・道路材・人物・地形の探索性）は部分実装あり。Cities 級の合格証拠は無い。性能ゲート（80M・x10・60 FPS 等）も **未再計測**
- 夜間照明・問題アイコン・地形樹木・Machiの平均負荷を改善済み。ただし操作後の全消灯の完全再現、建物/景観更新の瞬間停止、樹種別の近景品質は残る。[2026-09-16の変更・実測・制約](NIGHT_LIGHTS_PERFORMANCE_20260916.md) を参照。平均FPS改善を性能ゲート合格と扱わない。
- 外部ゲート: 最低 PC、150% 倍率、初見プレイ
- 距離による夜景消失・白い建物、更新時のちらつき、車両位置の不連続、河岸・太陽反射を対策。[9項目の実装・検証・残条件](VISUAL_CONTINUITY_20260916.md) を参照。コード対策と全操作条件の見た目合格を分ける。

`scripts/package_release.ps1` がコピーする SUPPORT / KNOWN_ISSUES は本パスで `docs/` に復元済み。

## 落としたもの（コード上すでに存在する）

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

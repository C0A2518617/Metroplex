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
- 近景美術（窓・車両曲面・道路材・人物・地形の探索性）は部分実装あり。Cities 級の合格証拠は無い。性能ゲート（80M・x10・60 FPS 等）は9月18日に再計測し、**未合格**。樹木修正時点は平均41.18 FPS／実効x9.904（[条件・結果](POPULATION_80M_VEGETATION_20260918.md)）、交通更新復旧後の最終再試験は37.72 FPS／実効x9.314・100ms超0・保存1/1（[後続結果](INTERACTION_HITCH_FIXES_20260918.md)）。瞬間停止対策を大都市の60 FPS達成と混同しない。
- 販売品質の視覚レビューを継続中。[2026-09-17の実装・実画像・未合格ゲート](VISUAL_QUALITY_REVIEW_20260917.md)。地形のTAA明度境界、材質配線、共通樹木、公園芝、雲、日中陰影を改善中。静止画の改善を全LOD・昼夜・移動・起動時の合格と混同しない。
- 日本の地方・都市双方に向けて、6基準建物の入口・店先、日本語看板とUI書体を整備。百貨店・ファミレス・家電量販店の3種を成長カタログへ追加し、関連6テストと昼夜撮影を確認。全体回帰は82/83 PASS、残る旧件数のテストを修正して単独再実行PASS。ユーザーの「ここで区切って次へ進む」に従い今回の作業を終了し、美術改善を自動継続しない。[9月18日の実画像・修正・未合格条件](JAPAN_VISUAL_BASELINE_20260918.md)。密度上限を維持し、全地域を都心風に置換しない。全体のCities級美術合格は未完了。
- 夜間照明・問題アイコン・地形樹木・Machiの平均負荷を改善済み。ただし操作後の全消灯の完全再現、建物/景観更新の瞬間停止、樹種別の近景品質は残る。[2026-09-16の変更・実測・制約](NIGHT_LIGHTS_PERFORMANCE_20260916.md) を参照。平均FPS改善を性能ゲート合格と扱わない。
- 外部ゲート: 最低 PC、150% 倍率、初見プレイ
- 体験4〜7の進行・鉄道・通知/入力/音・保存/言語と、依頼された2段統合UIを実装/自動検証。全体CTest91/91、UI108、Standard/Normal新規都市の2駅/車庫/1系統開業・案内完了・保存/別プロセス再開を確認。ただし**中盤〜終盤の全目標を自然成長で達成する通し試験、実WebView2欠損環境の復旧操作は未完了**。[実装・証拠・残条件](EXPERIENCE_4_7_20260919.md)、[UI対応表](UI_REDESIGN_20260919.md)。数値注入の進行単体テストを通常プレイ達成の代替にしない。
- 非美術の出荷前確認を開始。[9月18日の性能・継続プレイ・初回導線の実測](PLAYABILITY_READINESS_20260918.md)。RTX 3080環境で5万人／20万人を各10分、保存各5/5・UI接続維持を確認。初回案内の旧ボタン説明を修正済み。最低PCの数時間試験・人による初見プレイは未実施。
- 樹木配置更新を専用ワーカーへ移し、密度・stable ID・LODを維持。20万人V6の10分再試験でメイン側最大2251.44ms→5.52ms、500ms超停止1→0回、保存5/5。80Mは通常速度57.63 FPS／x10時41.18 FPS、各120秒・保存成功。[樹木対策時点の実装・比較](POPULATION_80M_VEGETATION_20260918.md)。初回樹木の到着待ちは残る。
- 後続でゾーン表示の同期待ち、カメラ移動による交通表示の更新飢餓、細密車両のCPUメモリ直接描画・列車への重複結合を修正。20万人V6/x10/10分で最長295.97→87.53ms、100ms超23→0回、保存5/5、近景車・人の更新2,403件を確認。ただし平均49.22 FPSで60 FPS未達（以前は交通採用0で55.74 FPSだったため全指標改善とはしない）。建設・保存復元とゾーンの同期参照一致もPASS。初回GPU確保・交通姿勢の失効67件・最低PC／数時間検証は残る。[原因・修正・失敗した中間版も含む実測](INTERACTION_HITCH_FIXES_20260918.md)
- 既存機能の販売品質も並行改善中。[セーブ復旧・初回案内・音の変更と検証範囲](QUALITY_HARDENING_20260917.md)。大型機能追加や外部ゲートの代替ではない。
- 距離による夜景消失・白い建物、更新時のちらつき、車両位置の不連続、河岸・太陽反射を対策。[9項目の実装・検証・残条件](VISUAL_CONTINUITY_20260916.md) を参照。コード対策と全操作条件の見た目合格を分ける。

`scripts/package_release.ps1` がコピーする SUPPORT / KNOWN_ISSUES は本パスで `docs/` に復元済み。

## 落としたもの（コード上すでに存在する）

### 2026-09-18 体験1–3の受入

`todo_one.md` の初回導線・建設撤去・成長経営を実装/自動受入済み。人口投入・工期短縮・固定需要なしの新規都市、3地形と3難易度、公共施設/財政/鉄道までのチュートリアル、実UIの撤去Undo/Redo・保存復元、18都市月の低密度/高密度経営を確認。成長停止、住宅容量、公共会計費目、難易度の税耐性、UI必須field、停止中Undoを修正した。[証拠・条件・未実施範囲](EXPERIENCE_1_3_20260918.md)。これを全ゲームの完成・初見5人・長時間/150%/最低PC・Cities級美術/80M性能ゲートの合格とは扱わない。4〜7の後続は [9月19日統合記録](EXPERIENCE_4_7_20260919.md)を参照。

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

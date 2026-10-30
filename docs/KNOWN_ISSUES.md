# Known Issues

Metroplex `0.1.0`。コードまたは出荷契約で今も正しいものだけ。古い計測値や日付付き作業ログは載せない。

## 現行の制約

- 河川段丘・湖畔盆地は地形generator V6へ移行。旧V4セーブはロードできないため、新規ワールドが必要。セーブの自動変換・削除は行わない。V1–3とHachiyo V5は対象外。
- 本番 HUD は Microsoft Edge WebView2 Evergreen。初期化・遷移・profile 保存に失敗すると原因を表示し、機能を絞ったネイティブ UI へ切り替わる（`engine/platform/windows/webview2_host.cpp`）。
- チュートリアル `TutorialCourse::FirstCity` が教える鉄道は各駅停車 1 系統。快速・運賃戦略・複雑な運行はこのコースの対象外（`engine/game/game_session.h`）。
- Asset Builder の glTF / GLB / FBX はメタデータ契約のみ。プレビュー import は OBJ。Workshop 公開は未実装（`engine/assets/asset_builder.cpp`）。
- 道路上の車・歩行者はリンク流量の表示サンプル（上限 車両 320 / 歩行者 192）。個別エージェントではない（`engine/graphics/road_activity.h`）。
- カメラ範囲なし・個体数上限なしの大量LOD0道路活動メッシュで、packed normalの必須フラグ欠落を断続的に検出する。原因は未確定。`scripts/stress_road_activity.bat --full-sequence` は診断なしで通常の前段試験を含めて実行し、`--suite` は全CTestを直列実行する。引数なしでは段階別診断を実行する。通常回帰の個体数を絞ったことを、この破損の修正とは扱わない。
  通常プレイでは新規CPU形状の検査と最大1,024頂点/フレームの巡回検査を既定で行い、検知時に`%LOCALAPPDATA%\Metroplex\logs\actor_geometry`へJSONを自動保存する（1起動8件、保持32件）。GPUメモリは検査せず、サンプリングのため即時・全件検知や原因の特定を保証しない。原因調査は保留中。開発記録はリポジトリの`docs/records/renderer-remediation.md`。
- バス・路面電車・空港・港の建設ツールは無い。`TravelMode` 列挙と `ConnectionMode::Port/Airport` は製品トレイに出ない。
- 自治体は実在するチャンクを単位に管理する。自治体を作るだけでは新しい土地・住民・外部都市を生成しない。通信・地域・物流の診断更新は原則6シミュレーション秒ごと。保存形式28で保存した都市は以前の実行ファイルでは開けない。
- 高倍率シミュレーションは指定倍率より実効が落ちることがある。x100 を仕様として保証しない。
- パッケージは `docs/SUPPORT.md` と本ファイルを同梱する（`scripts/package_release.ps1`、CMake POST_BUILD）。

## 出荷前に残っている外部ゲート（自動テストでは代替しない）

- 最低対象 Windows 11 PC での 50K / 200K 長時間
- 物理ディスプレイ 150% 表示倍率
- 初見プレイヤー確認

内部 CTest と 50K プローブの成功は、上記の合格ではない。

## English

- River-terrace/lakeside terrain now uses generator V6. V4 saves are unsupported; start a new world. Saves are not automatically migrated or deleted. V1–3 and Hachiyo V5 are unaffected by this compatibility break.
- Full player HUD needs WebView2 Evergreen; native UI is a fallback.
- Tutorial covers one local rail service only.
- glTF/GLB/FBX are metadata-only; OBJ is the importer; no Workshop.
- Road cars/peds are presentation samples, not agents.
- Unbounded, no-camera LOD0 road activity stress runs intermittently detect a missing packed-normal flag. The cause remains unresolved. `scripts/stress_road_activity.bat --full-sequence` includes preceding tests without staging diagnostics; `--suite` runs all CTest tests serially. With no arguments it runs the isolated staging diagnostics. Reducing ordinary regression size does not establish a corruption fix.
  Normal play now checks newly produced CPU geometry and patrols at most 1,024 retained vertices per frame by default. Detected anomalies automatically produce JSON in `%LOCALAPPDATA%\Metroplex\logs\actor_geometry` (eight attempts/session; 32 retained reports). GPU memory is not inspected; sampling does not guarantee immediate detection, complete coverage or identification of the cause. Root-cause investigation remains on hold. Developer notes are in the repository at `docs/records/renderer-remediation.md`.
- No bus/tram/port/airport build tools. Municipal territories use existing world chunks; creating a municipality does not create land or residents. Format28 saves require the updated executable.
- High sim-speed multipliers are not guaranteed.
- External release gates: min-spec soak, 150% DPI, first-play. CTest does not replace them.

# Known Issues

Metroplex `0.1.0`。コードまたは出荷契約で今も正しいものだけ。古い計測値や日付付き作業ログは載せない。

## 現行の制約

- 河川段丘・湖畔盆地は地形generator V6へ移行。旧V4セーブはロードできないため、新規ワールドが必要。セーブの自動変換・削除は行わない。V1–3とHachiyo V5は対象外。
- 本番 HUD には Microsoft Edge WebView2 Evergreen Runtime が必須（ネイティブ UI へのフォールバックは廃止）。未導入または初期化・プロファイル保存に失敗した場合は原因と公式導入/修復ページ（`https://go.microsoft.com/fwlink/p/?LinkId=2124703`）を案内して終了する（`engine/platform/windows/webview2_host.cpp`）。
- 0.1.0 発売範囲ではエディタ（Asset Builder / Road Builder）・MOD・Workshop・Steam実績は延期のため無効化・非同梱としている（`docs/方針.md`）。
- チュートリアル `TutorialCourse::FirstCity` が教える鉄道は各駅停車 1 系統。快速・運賃戦略・複雑な運行はこのコースの対象外（`engine/game/game_session.h`）。
- Asset Builder の glTF / GLB / FBX はメタデータ契約のみ。プレビュー import は OBJ。Workshop 公開は未実装（`engine/assets/asset_builder.cpp`）。
- 道路上の車・歩行者はリンク流量の表示サンプル（上限 車両 320 / 歩行者 192）。個別エージェントではない（`engine/graphics/road_activity.h`）。
- カメラ範囲なし・個体数上限なしの大量LOD0道路活動メッシュで、packed normalの必須フラグ欠落を断続的に検出する。原因は未確定。無制限の独立試験は `metroplex_async_road_activity_tests.exe --terrain-parity-stress-only`、前段試験を含む同一プロセスの試行は環境変数 `METROPLEX_ACTOR_PARITY_STRESS=1` を設定して同exeを引数なしで実行できる。通常回帰の個体数を絞ったことを、この破損の修正とは扱わない。
  通常プレイでは新規CPU形状の検査と最大1,024頂点/フレームの巡回検査を既定で行い、検知時に`%LOCALAPPDATA%\Metroplex\logs\actor_geometry`へJSONを自動保存する（1起動8件、保持32件）。GPUメモリは検査せず、サンプリングのため即時・全件検知や原因の特定を保証しない。
- バス停・バス路線・簡易港・簡易飛行場は交通トレイと操作経路がある。配置、接続、運行、保存復元の一連の実機受入は別途確認する。路面電車の建設ツールは未確認。
- 自治体は実在するチャンクを単位に管理する。自治体を作るだけでは新しい土地・住民・外部都市を生成しない。通信・地域・物流の診断更新は原則6シミュレーション秒ごと。保存形式32で保存した都市は以前の実行ファイルでは開けない。
- 高倍率シミュレーション（最大 x20）は指定倍率より実効が落ちることがある。x10 までは確認済み、x20 の実効速度は仕様として保証しない。
- 日本1:1の地形で、近景ページ（高さ約20〜300 m で描かれる島）が、遠景のオーバービューより暗い矩形に見えることがある。曲率の定義は揃えたが、残りの要因は未特定（傾斜・曲率・被覆・岸距離・材質キャッシュ・プリパスを個別に固定しても残る）。再現は合成テスト島（`scripts/capture_test_island.ps1`）で行える。切り分けの結果（高原 `plateau` の姿勢、内側/外側の箱の平均）: 材質の色（`-TerrainDebug albedo` と `overview-albedo`）は内外でほぼ同じ（差約1〜3%）。ライティング表示は内側が約6%暗く、最終画像は約12%暗い（残りの約7%は地形パスの後の段階）。ピクセルの法線を上向きに固定、頂点の被覆と森の所属を固定、SSAOの出力を無効化しても矩形は残る。追加の切り分け（数値、内側/外側の箱の平均比）: ピクセルの法線を上向きに固定すると比が約1.03〜1.06に戻る（暗さは法線に起因する）。`debugMode == 0` だけで働く処理（季節の芝・森・細部・遠景・仕上げ）を無効化しても残る。SSAOの出力を無効化しても同じ。近景ページの法線の基準長を遠景と同じ±8 m に揃えると、遠景の等高線状の縞が消えて滑らかになるが、矩形は逆に濃くなる（比0.88→0.82）ので採用していない。法線の表示では、傾斜のある場所で近景ページの法線が(0,1,0)に近く、遠景は傾く場所がある。数値の出力（`METROPLEX_DEBUG_LANDSCAPE_OVERVIEW=1` と `METROPLEX_DEBUG_OVERVIEW_CENTER="x,z"` で、同じ地点の真の高さ・法線、遠景メッシュ、近景ページを `RepProbe` としてログに出す）の結果: 近景ページは真の値と一致する。実際の日本地図（東京の低地）では、遠景も高さ0.1〜0.5 m、法線ほぼ同一で一致する。合成テスト島の遠景は、2.4 m 解像度の地形を間引けず、高さが12〜100 m 以上ずれる（島での矩形は誇張）。実地図の境界両側の帯で測ると、アルベドとライティング表示は内外でほぼ同じ（比0.97〜1.00）なのに、最終画像は内側が6〜8%暗い。`METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL=0`（または専用パイプラインの無効化。同じ値）で、比が0.92→0.96に改善する（材質キャッシュの無効化は変化なし）。残りの約3〜4%は未特定。次に疑うのは、仮想材質（atlas）の焼き込み値と生の描画の差（焼き込まれた法線・粗さ・色）。定数の明るさ補正（近景ページ側を約7%明るくする）は試して取り消した: 境界の差は一様でなく、カメラから遠い側（上・左・右）の境界は内側が8〜11%暗いが、近い側（下）はほぼ差がない（補正後は近い側が6%明るすぎる）。距離別に測ると、差は仮想材質（atlas）の読み出し経路に由来し（無効化で遠い側が0.91→0.99）、地形パスの通常経路の処理・時間的AA・材質キャッシュは無関係だった。焼き込みタイルは近距離の細かい質感を含み、遠距離のミップ平均が、生の描画の距離でフェードした地面より暗くなる、と見ている。対策として、仮想材質の読み出し経路に画素フットプリントに応じた補正（`VIRTUAL_FAR_LEVEL_MATCH`、`terrain.hlsl`）を入れた（実地図の境界比: 昼0.88〜0.92→0.98〜1.01、夜0.95〜1.03）。根本原因（焼き込み値と生の描画の差）は未解明で、補正は経験値。
- 夜（特に雪のない岩の斜面）で、環境光を上げても黒いままの地形が一部ある。原因は未特定。
- 海面の空反射は、画面の空だけの画像をキャッシュに使う。地平線すぐ上の反射方向ではキャッシュを使わず（`cinemaWaterSkyCacheHorizonFade`）、直接の空を計算する。極端に低い視点（高さ約25 m、ほぼ水平）では、海の中央に暗い矩形が残ることがある。
- パッケージは `docs/SUPPORT.md` と本ファイルを同梱する（`scripts/package_release.ps1`、CMake POST_BUILD）。

## 出荷前に残っている外部ゲート（自動テストでは代替しない）

- 最低対象 Windows 11 PC での 50K / 200K 長時間
- 物理ディスプレイ 150% 表示倍率
- 初見プレイヤー確認

内部 CTest と 50K プローブの成功は、上記の合格ではない。

## English

- River-terrace/lakeside terrain now uses generator V6. V4 saves are unsupported; start a new world. Saves are not automatically migrated or deleted. V1–3 and Hachiyo V5 are unaffected by this compatibility break.
- Microsoft Edge WebView2 Evergreen Runtime is required for the player HUD (no native UI fallback). If missing or broken, Metroplex displays the error and official Microsoft installation/repair link (`https://go.microsoft.com/fwlink/p/?LinkId=2124703`) and exits cleanly.
- Editors (Asset Builder / Road Builder), MODs, Workshop and Steam Achievements are postponed and disabled in `0.1.0`.
- Tutorial covers one local rail service only.
- glTF/GLB/FBX are metadata-only; OBJ is the importer; no Workshop.
- Road cars/peds are presentation samples, not agents.
- Unbounded, no-camera LOD0 road activity stress runs intermittently detect a missing packed-normal flag. The cause remains unresolved. The isolated unbounded check is `metroplex_async_road_activity_tests.exe --terrain-parity-stress-only`; set `METROPLEX_ACTOR_PARITY_STRESS=1` and run it without arguments to include preceding tests in the same process. Reducing ordinary regression size does not establish a corruption fix.
  Normal play now checks newly produced CPU geometry and patrols at most 1,024 retained vertices per frame by default. Detected anomalies automatically produce JSON in `%LOCALAPPDATA%\Metroplex\logs\actor_geometry` (eight attempts/session; 32 retained reports). GPU memory is not inspected; sampling does not guarantee immediate detection, complete coverage or identification of the cause.
- The transport tray exposes bus stops, bus routes, small harbors and regional airfields; placement, connections, operation and save/restore still need end-to-end verification. A tram construction tool has not been verified. Municipal territories use existing world chunks; creating a municipality does not create land or residents. Format32 saves require the updated executable.
- High sim-speed multipliers (up to 20x) may run slower under load; 10x is verified, and effective speed at 20x is not guaranteed.
- On 1:1 Japan, the resident-page island (drawn at ~20-300 m camera height) can read as a darker rectangle than the surrounding overview. Curvature is now defined identically, but the remaining cause is unidentified (it survives fixing slope, curvature, cover, shore distance, the material cache and prepasses individually). Bisection on the test island plateau (inside/outside box means): material colour (`-TerrainDebug albedo` vs `overview-albedo`) is within 1-3%; the lighting stage is ~6% darker inside and the final image ~12% darker (the rest comes after the terrain pass). Forcing the pixel normal up, forcing vertex cover and woodland, and disabling the SSAO output do not remove it. Numeric follow-up: forcing the pixel normal up restores the inside/outside ratio to ~1.03-1.06, so the darkness comes from the normal; disabling the `debugMode == 0` live blocks or the SSAO output changes nothing. Giving resident pages the same +-8 m normal baseline as the overview removes the overview's contour banding but makes the rectangle darker (0.88 -> 0.82), so it was not adopted. In the normal debug view resident pages read (0,1,0) on sloped ground where the overview tilts. Probe results (`METROPLEX_DEBUG_LANDSCAPE_OVERVIEW=1` plus `METROPLEX_DEBUG_OVERVIEW_CENTER="x,z"` log `RepProbe` lines: true height/normal, overview mesh and resident page at the same points): resident pages match the truth; on the real Tokyo lowland the overview also matches (0.1-0.5 m, near-identical normals); on the synthetic 2.4 m island the overview cannot resolve the terrain and is off by 12-100+ m (so the rectangle there is exaggerated). In thin bands either side of the real-map boundary, albedo and the lighting debug view are equal (ratio 0.97-1.00) yet the final image is 6-8% darker inside. `METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL=0` (or disabling the specialized pipelines, same result) improves the ratio 0.92 -> 0.96; disabling the material cache changes nothing. The remaining ~3-4% is unidentified. Next suspect: baked virtual-material values (colour, normal, roughness) versus live shading. A constant level match (+~7% on resident pages) was tried and reverted: the boundary difference is not uniform - the far edges (top/left/right) are 8-11% darker inside, the near edge (bottom) shows almost none (6% too bright after the match). Measured by distance, the difference comes from the virtual-material (atlas) read path (disabling it lifts the far side 0.91 -> 0.99); the terrain pass live blocks, temporal AA and the material cache are unrelated. Baked tiles carry near-field photographic detail, and their far mips average darker than the live shader's distance-faded ground. Mitigation: a pixel-footprint gain in the virtual-material read path (`VIRTUAL_FAR_LEVEL_MATCH` in `terrain.hlsl`); boundary ratio on the real map: day 0.88-0.92 -> 0.98-1.01, night 0.95-1.03. The root cause (baked vs live values) is still unexplained; the gain is empirical. Reproduce it with the synthetic test island (`scripts/capture_test_island.ps1`).
- At night some terrain (bare rock slopes) stays black even after raising ambient light. Cause unidentified.
- The water's sky reflection uses a cache (the view's sky-only image). Near-horizon reflected directions skip it (`cinemaWaterSkyCacheHorizonFade`) and use the analytic sky; at an extremely low, near-horizontal view (~25 m) a dark rectangle can remain in the middle of the sea.
- External release gates: min-spec soak, 150% DPI, first-play. CTest does not replace them.

# 技術（現行実装）

製品概要とビルドは `00_PROJECT.md`。プレイヤー規則は `01_GAME_DESIGN.md`。資産は `03_CONTENT_VISUAL.md`。

## 層

```
GameSession / 建設コマンド / WebView ブリッジ
        →  platform-neutral engine（world, sim, persist, graphics 生成）
                →  RHI（engine/graphics/rhi）
                        →  Dx12Renderer（engine/graphics/dx12）
```

Win32 は `engine/platform/windows`。音声バックエンドは XAudio2。ジョブは `engine/jobs/job_system.h`（汎用ワーカー。ECS ではない）。

フレーム: シミュレーション 20 Hz と描画が分離。追いつきは最大 **64 tick/フレーム**、バッチ途中で約 8 ms（優先モード 20 ms）超えると yield（`simulation_time_budget`）。太陽提示は別クロック。ゾーン名 `frame` / `simulation` / `rendering`。

## シミュレーションの向き

一方向パイプライン（`ChunkWorld` 人口集約 → 経済 → 輸送 OD → リンク配分）。交通は第二の人口台帳ではない。人口 LOD: Hot / Warm / Cold（`engine/simulation/population_lod.h`、`ChunkState`）。

チャンク座標と地形ページ座標は別。既定の製品フィクスチャでは `chunk_world_size` が小さい格子（50K は 4 チャンク）になり、大規模ベンチマークの 1024 チャンク想定とは別物。

製品 `main.cpp` で **tick されない**（試験・セーブに残る）: `BuildingDevelopmentSystem`、`utilities::UtilitySystem`、`freight::LogisticsSystem`、`MultimodalTransportSystem`、`regional::RegionalSystem`。コアセーブ `MPLXCORE`（`core_simulation_save.h`）は試験用で都市コンテナとは別。

鉄道だけが車両積分。道路アクターは表示。非同期ワーカーは専用プール（地形 2、道路 LOD 1、道路アクター 1、レールメッシュ 1、建物ディテール 1）。輸送 async は人口 **≥ 5e6** かつ smoke/benchmark 以外。失敗は `JobSystem::take_failures`。表示ワーカーは権威 tick を進めない。

地形編集はサンプル undo ジャーナル。非居住ページも backing に残る。`RoadTerrainDependencyIndex` が地形ページ変更を道路セグメントへ戻す。CSR の隣接は変えず延長・自由流コストを更新しうる。

水文: `engine/terrain/hydrology.h`（流域・河川クラス）。地理水域 `water_geography.h`。ゲームプレイの「洪水シミュレーション」ではなく、生成・除外・描画の入力。

交通の完全停止は許容する。`traffic_limits.h` は内部数値と計算量を保護する境界であり、渋滞を消すルールではない。配分はモードごとに1回の入力総量を最大 `1e12`、公開 V/C を最大 `1e6`、反復とワーカーをそれぞれ最大64に制限する。不正な OD 入力は既存フローを書き換える前に拒否し、保存交通の復元も検証後に置き換える。Dijkstra の確定ノード再処理と短い閉路での再帰を防ぐ。

## 描画

`Dx12Renderer`: DX12 のみ（FL 11_0）。**フォワード HDR**（`R16G16B16A16_FLOAT`）。2 フレーム。平行光シャドウは3カスケードと境界ブレンド。ポスト: 半解像度 SSAO、TAA、ブルーム、トーンマップ、DOF。通常プレイの DOF・ブラー・色調は Inspector で調整でき、DOF は既定で無効。`shaders/*.hlsl` → `bin/shaders/*.cso`。`scripts/compile_shaders.py` は basic だけなので CMake を正とする。

壁・屋根の反射は面法線、視線角度、粗さ、Fresnelを使う解析的な空の環境反射。直射ハイライトには影を反映する。近隣建物の反射やレイトレーシングではない。旧形式の複線コリドーは橋も同じ複線幅で描き、水域上の地面用フェンスを作らない。

線路の地上部は灰色バラストの肩と斜面、近距離では約0.65 m間隔のコンクリート枕木と締結板を描く。橋・高架はコンクリート道床、橋には脱線防止ガードを付ける。レールは底部・腹部の酸化色と、視線依存の金属反射を持つ頭部を分ける。橋端と地上線の共有ノードは同じ路盤高さと短い取付勾配を使い、列車の表示高さもこの断面に合わせる。New200Kの川岸を含むページは地形LODによらず水面と同じ元の格子を使い、川底を二重の水面として描かない。

建物問題マーカーは世界座標のアンカーを持つ。重い都市スナップショットは10 Hzのまま、カメラが変化した描画フレームだけ小さな`cityCamera`投影行列を送って既存DOMの位置を更新する。統計の再描画はマウス停止中のホバー月を保持する。グラフは既定で当月の途中値を除外し、チェックボックスで当月を含められる。表示期間を切る前に成長率を計算するため、期間外の比較元も保持する。

生成系（ランタイムメッシュ）: 地形 `terrain_render`、道路 `road_render` / `junction_render` / `corridor_render`、鉄道 `rail_render`、成長建物 `growable_building_mesh`、フォールバック `fallback_building_mesh`、公共/インフラ施設、`parcel_life_dressing`、植生 `terrain_vegetation`、静的インスタンス `static_instances`。アップロードはデルタ（`upload_delta.h`）。可視性 `mesh_visibility.h`。

カメラ: `engine/graphics/product_camera.h`、`metro_view.h`。画質 `GraphicsPreset`。prewarm は表示を飛ばさないソフト予算（`prewarm_budget.h`）。VRAM 数値目標の古いドキュメントは再計測していない。

WebView2 は子ウィンドウコントローラ（CompositionController ではない）。透明領域の入力をネイティブへ転送。道路プレビュー・ゾーンブラシ・選択・ヒートマップは DX12 のまま。

列車選択の ID とトークンは `app/train_selection.h`。クリック時だけ車体ボックスを調べ、選択輪郭は既存の車両描画ループの解決済みポーズへ追加する。`selectedTrain` の路線・種別・編成・駅状態・ETA は C++ が生成し、Web は表示と操作要求だけを行う。ETA は現在位置・速度・制限速度・加減速・停車時間を使う見込みで、固定ダイヤを新設しない。

砂浜の判定は局所水面・水際距離・現標高・傾斜・世界座標のノイズを使う。オーサ地形ページは生成時の水面高度を4 bytes/サンプルで再利用し、既存フラグの空き2ビットで水域種別を保持する。これは描画用キャッシュで、保存形式と状態ハッシュには含めない。旧ページ・ロード時は再生成し、編集済みの高さで浜の可否を再評価する。

非同期地形描画のスナップショットと版ハッシュは、水際分類と法線が参照する同じ LOD 別範囲を使う。大きな依存範囲では全座標を走査せず、存在する編集済みページから集める。小さなサンプル間隔でも空のページ矩形を際限なく走査しない。

## セーブ

コンテナ `MPLXCITY` version **1**（`engine/shipping/city_save.cpp`）。中身:

- セッション: magic `MPGAMES1`、**v7**（実績資格ビット）。v1–6 は読み込み可、実績は ineligible
- ワールド: magic `MPLXSAVE`、`SaveFormatVersion = 26`、互換下限 **14**（`engine/persistence/world_save.h`）

都市ライブラリ: `saves/cities/<city-id>/city.mplxsave` + `autosave_0..2`。同一ディレクトリ temp → 検証 → 原子置換。失敗時は既存を残し `.bak` を試す。`.meta` はカタログ用キャッシュ。レガシー root の manual/quick/autosave は読み込み移行。

ワールドセクション ID は `SaveSectionId`。現行書き込みバージョン（`section_version`）:

| Section | Ver |
| --- | ---: |
| 多くの基本（World, Roads, Sewage, TransportDemand, GoodsFlow, Corridors, PlacedProps, PlacedAssets, RoadDistribution） | 1 |
| Water, BuildingDevelopment, Civic, HousingLandUse, Outcomes, Migration | 2 |
| Terrain, Power, UtilityFacilities | 3 |
| LandValue | 5 |
| Zoning | 4 |
| ParcelBuildings（`BuildingSaveVersion`） | 12 |
| MunicipalFinance | 10 |
| Economy | 19 |
| Disasters | 4 |
| Chronology | 9 |
| Demography | 2 |
| Rail | 15 |

`RoadDistribution` はワールド format **≥23**、`Disasters` は **≥25**、`Demography` は **≥26** で必須。Chronology v9 は複合用途地価・区画、道路平均・混雑延長割合、ごみ在庫・埋立残容量を末尾追加する。v1–8では定義変更前の非住宅空室、地価平均、GDP、複合用途を二重計上した住宅・商業区画、ごみ処理実績、前月人口フローを欠測 -1 として復元する（純増減 -1 は他の4系列が有効なら実値）。Demography v2 は101年齢コホートと月途中の実転入出・端数・最終適用 tick を永続化し、旧セーブはロード時点から追跡する。旧文書のワールド v20 / Chronology v5 は古い。GPU キャッシュは権威外。`BuildingDevelopment` セクションは復元されるが製品は tick しない。

Rail v13 は編成を途中で削除しても残る編成の識別番号と走行側を維持する。データ配置は v12 と同じで、欠番を許容する意味上の更新。旧 v12 以下の都市は読み込めるが、新しい Rail v13 を保存した都市を以前の実行ファイルへ戻して開くことはできないため、切替前のセーブを保管する。

## 主要モジュール

| 領域 | パス |
| --- | --- |
| セッション・実績カタログ | `engine/game/game_session.*`, `achievement_catalog.h` |
| チャンク人口 | `engine/world/chunk_world.*` |
| 経済 | `engine/economy/aggregate_economy.*` |
| 土地利用一式 | `engine/land_use/` |
| 建物 | `engine/building/` |
| 道路・配分 | `engine/transport/`, `engine/corridor/` |
| 鉄道 | `engine/rail/` |
| 電力/水 | `engine/power/`, `engine/water/`, `engine/utilities/` |
| 公共 | `engine/civic/` |
| 財政 | `engine/finance/` |
| 貨物・地域 | `engine/freight/`, `engine/regional/` |
| 永続化 | `engine/persistence/`, `engine/shipping/` |
| 地形 | `engine/terrain/`（blueprint preset: RiverTerrace, MountainBasin, LakesideBasin） |
| UI 契約 | `engine/ui/web_message_contract.*`, `player_ui.*` |
| Steam | `engine/platform/steam/` |

エントリの都市ループは `engine/app/main.cpp`（巨大。契約はヘッダ側を先に読む）。フィクスチャ生成は `population_city_fixture.cpp`。

## 性能（コードに残っている制約だけ）

- 通常プレイは設定の FPS 上限（既定 60）。計測は VSync off の Release
- 道路アクター数は `RoadActivityConfig` の上限。巨大都市でも個体は増えない
- 道路メッシュ LOD は `CorridorRenderLod`（`corridor_render.cpp`、カメラ高）。`RoadVisualLod`（`road_visuals.cpp`）は活動/ゲートウェイ表示用で、現行道路スイープとは別
- CTest は `CMakeLists.txt` の `add_test` が正（数十件）
- DXGI 予算に対するバッファ prewarm キャップ（失敗時 512 MiB 保守値）
- `metroplex.exe` は MSVC `/STACK:8388608`（セーブ検証のスタック）
- 旧 `PERFORMANCE_BUDGET.md` の 10M / 6GB / 120 FPS は **目標メモ**。達成宣言ではない

## 経済フローの単位

内部のGDP、生産・所得、市財政の経常収支はcity-monthの金額。`engine/economy/flow_units.h` が変換の正本で、年額は `annualize(monthly)`（12倍）、年利の月次計上は `monthly_from_annual(annual)`（12分の1）。鉄道の時間当たり収支は境界で `monthly_from_hourly(hourly)` に変換する。現在の連続運行モデルでは30日×24時間＝720時間／city-monthで、運行時間を調整する場所もこのヘッダに集約する。

鉄道は平均日需要を時間当たりに変換する（従業者1人に2通勤乗車／日、住民1人に0.2その他乗車／日）。`rail_economy_calibration.h` に基準をまとめ、編成維持費1200／月、駅維持費120／月、線路維持費0.02／m／月、運行費0.25／発車を明示する。需要と固定維持費をhourへ変換してから鉄道ネットワークで計算し、財務境界でmonthへ戻す。乗車券の運賃は1乗車の同一通貨で、720倍する前提の時額費用に月額係数をそのまま混ぜない。

現金・準備金・債務は残高。Debt/GDPは債務残高÷年額GDP。借入総額は「年額経常収入×設定倍率」と「年額GDP×信用係数（15〜75%）」の小さい方が上限。新規借入は既存債券の年利支払いと年額元本積立（残高÷契約年数）を差し引いた年額返済枠から求める。tick速度は会計間隔を変え、1年＝12会計期間の関係は変えない。旧セーブのGDP・債務残高は保持し、派生Debt/GDPと年tick設定を復元時に更新する。

夜景回帰は初期化1回で4枚（既定夜景、明示20:30、カメラ操作後、昼景）を取得する。撮影時はシミュレーション・踏切の時計を固定し、地形CPU/GPUページの完了を待つ。`--capture-deterministic` は書き出すフレームのTAA履歴とジッターを固定し、画素比較を可能にする。通常の描画のTAAは従来どおり。起動段階・各フレーム・各撮影の時間はログとテスト出力の `timings.json` に残す。CTestの60秒timeoutは維持する。

## 道路の撮影・回帰・手動ストレス診断

`scripts/capture_road_matrix.bat --evaluate` はweb-ui-releaseをビルドし、直線・十字・T字・30度ト字・直角曲がり・曲線・Y字・五差路を一つの平坦なワールドへ配置する。1プロセスで8か所の近景と全景をPNGへ保存し、各画像を `tools/visual_review/check.bat -i <画像> -t real_like_japan --text` で評価する。`--skip-build` で既存ビルドを使用できる。出力は `out/visual_review/captures/road_matrix/` 配下の新規ディレクトリで、画像・評価テキスト/JSON・ギャラリー・実行時間・実行ファイル/画像のハッシュを保存する。

交差点の電線は道路に沿う経路を使う。曲がり角の中継柱は、既存の歩道面に柱の足元が収まり、切下げ・点字ブロック・信号柱の空間を避けられる場合だけ生成する。道路所有の地面の帯から外れる配線と、実際の端点を接続しない中継柱は描画しない。この処理は描画専用で、道路や電力ネットワークのシミュレーション状態は変更しない。

通常の `metroplex_async_road_activity_tests` は18×18の道路と地形generator V6/V5、未編集/常駐解除後の保存済み編集、キャッシュあり/なしのバイト一致、保持済みメッシュの不変性を検証する。個体は車64台・歩行者64人までとし、並列生成の境界（64個体）を引き続き超える。60秒timeoutは変更しない。上限なしの同じケースは `scripts/stress_road_activity.bat`（既存ビルドなら `--skip-build`）で実行する。大量のLOD0メッシュを生成するため通常CTestには含めない。

手動診断の `METROPLEX_DIAGNOSE_ACTOR_GEOMETRY=1` は、個体生成・ワーカーバッファ再確保・完了・メッシュ結合・フロー追加の各段階でpacked normalの必須フラグを検査する。異常のあるバイトを修復して検査を通す処理はない。`build/web-ui-release/bin/metroplex_async_road_activity_tests.exe --buffer-integrity-only` は、道路・地形の処理を呼ばずにバッファ確保/コピー/再確保を検査する手動モード（ピーク約9GiB）。この検査の成功だけでは、道路ストレス実行で検出する破損の原因や解消は確定しない。

段階名は検出位置であり、破損が発生した処理を断定しない。通常の `actor-generated` は追加直後の範囲だけを検査するため、古い頂点の変化は再確保・完了時に初めて見つかる場合がある。診断を有効にした実行だけ、`METROPLEX_ACTOR_GEOMETRY_WORKERS=1..8` で並列分割数を指定できる。個体数・生成順・LOD・出力バイトは変更しない。

結合直後には元ワーカーの頂点列とコピー先の全バイトも比較する。差があれば `actor geometry copy failure` に元/先の頂点番号・アドレス・最初の差分バイト・flags/profileを記録する。その頂点だけ元/先を再読込し、元から別のローカル配列へ再コピーした結果も記録する。破損した元/先は変更しない。これはコピー境界の不一致を示すもので、コピー関数やハードウェアを原因と断定するものではない。`metroplex_async_road_activity_tests.exe --vertex-copy-stress-only` は道路・地形・GPUを使わず、頂点ごとに異なる値の32,584,617頂点を8ワーカーで生成し、再確保・結合・再確保後の元/先の保持検査を4周行う手動モード。前周のメッシュも保持・再検査する。通常CTestには含めない。コピー単独が合格しても道路ストレスの破損解消を意味しない。

`METROPLEX_ACTOR_GEOMETRY_WATCH_WORKER` と `METROPLEX_ACTOR_GEOMETRY_WATCH_VERTEX` を両方指定すると、0始まりのワーカー番号と、そのワーカー内の頂点番号を監視する。結合後の頂点番号ではない。生成した個体の検査後に頂点全体のバイトを保存し、それ以降は個体追加の直前・直後にその1頂点だけを比較するため、古い全頂点の毎回走査は行わない。異常時は生成元と現在の個体ID・種類、地形世代、cache設定、確保先・容量、変わったバイトを記録し、元のバイトは修復しない。`after-append` には個体生成中の再確保も含まれ、書換え元やハードウェア原因を確定するものではない。完了時の `armed=0` は指定頂点が生成されず監視できなかったことを示す。診断を無効にした通常実行はこれらの追加設定を使わない。

### 道路生成の重複処理を検証するCPU回帰

`persistent_local_traffic` の表示段階では、以前から衝突判定の結果で個体を除外していない。その段階だけ衝突グリッドの確保・検索・登録と候補のコピーを省く。優先順位と表示上限、地形サンプルの順序は維持し、ローカル交通の物理更新や非persistent表示の衝突除外は変更しない。

交差点電線の中継柱探索は、角度・高さ・距離の条件を通った組が初めて現れた時だけ既存歩道と信号位置を収集する。収集はメッシュへ追記する前の1回であり、直線接続など中継柱を探せない組ではページ全体を走査しない。既に支持条件を満たさない候補の残りの純粋な判定も省く。`metroplex_road_junction_wire_work_tests` はこの確保量が無関係なページ形状の量に比例しないことと、支持・非支持・多角の接続を検証する。

`metroplex_async_road_activity_tests --persistent-separation-only [snapshot-file]` はV5/V6/V16、キャッシュあり・無効・未指定、個体上限0/1/7/無制限、停止・移動・地形編集・道路編集を検証する。任意のsnapshotには頂点・index・semantic列、明示したinstanceフィールドと非時間metricsを保存でき、変更前後を同じテスト実装で比較する。`--persistent-separation-benchmark` はcold/停止中warm/20Hz更新のCPU時間を出す。電線側の `--benchmark` も変更前後の比較用であり、通常回帰の確保量検査は省略する。いずれもWindows/DX12のFPSや大量生成時の頂点破損の解消を証明するものではない。

### 駅の敷地・乗降高さの契約

Rail v14 は駅レコード末尾に `civic_concourse` を保存する。CentralTenCar はレイアウトにより中央駅舎を持ち、フィクスチャの中央駅は明示したフラグで選ぶ。表示名の変更では建築形状を変更しない。v13 以下を読む時だけ旧 `Central` 名の表示をフラグへ移行する。旧実行ファイルは v14 を読めないため更新前のセーブを保管する。

駅の保護領域は rail 層の共有 site layout から求める。線路・ホームの基本領域と駅舎・広場・反対側入口等の union を、設置判定、ゾーン除外、区画予約、描画で共有する。線路中心を広場のために移動させない。車体配置用の長さは車体長の総和に車間 0.42 m × (両数−1) を加える。物理的な編成長にはさらに両端連結器の突出 0.515 m × 2 を含め、営業開始と直接ランタイム bind の両方でホーム長を検査する（旧 LegacyCompact 互換を除く）。

旧 generic の既知の運動仕様（58.89 m / 100 km/h / 1.0 / 1.3）は v14 読込時に実外形 59.92 m へ移行する。作者付き編成は復元したドキュメントから長さだけを再計算し、保存済み速度・加減速度・位置は保持する。由来が判別できない独自の旧 scalar 長さへ推測による一律加算はしない。

### 独立したホーム長（Rail v15）

`RailStation::platform_length_metres` は線路配置とは独立した保存値。0 は旧レイアウトの既定長を保つ移行値で、65 / 165 / 205 / 245 / 305 m を選択できる（標準車両に対する3 / 8 / 10 / 12 / 15両の目安であり規格値ではない）。`rail_station_spec(station)` を描画・敷地・停止位置・編成適合の共通入力とし、長さを変えても側式2線と島式4線は変換しない。内部の旅客容量も長さから推測して増やさない。

Rail v14以下は長さを0へ移行し、保存済みの駅・線路・停止点IDと位置を保持する。v15は駅のcivicフラグ直後に8バイトの長さを保存し、非有限値や未対応長を拒否する。旧実行ファイルはv15を読めないため、更新前のセーブをバックアップする。ワールド外枠はv26のまま。

### 駅案内のキャッシュとLinux文字

`rail_static_visual_signature` は従来のシミュレーション state hash に駅名、路線名/種別名、路線色、表示される間隔の整数バケットを加える。アプリ側の更新判定と AsyncRailMesh の入力キーで同じ署名を使い、編集中の古い非同期結果も破棄する。需要統計・描画時刻だけで静的案内板を作り直さない。近距離の追加設備/看板構造は別マーカーで測定し、従来の構造・駅名文字予算を保ちつつ、新構造4096頂点・案内文字12000頂点以下を回帰検証する。

Linuxでは `METROPLEX_ENABLE_SYSTEM_FONTS=ON`（既定）かつFreeType/Fontconfig開発環境が見つかれば、インストール済みのフォントを直接ラスタライズする。日本語の選択は実charsetとglyph indexの両方を確認する。フォント・開発環境がなければ欠落/metric-only状態を明示し、偽の日本語グリフに置き換えない。Windowsは既存DirectWrite経路のまま。追加のフォントファイルやライブラリバイナリは同梱しない。

`metroplex_station_equipment_tests` はレイアウト・向き・LOD・保護領域・列車外形・開口部・支持柱との干渉、および実サービスに基づく案内内容を検証する。`metroplex_system_font_rasterization_tests` は利用可能な実フォントのインク、スレッド別atlas、resetと欠字を検証する。この設備追加に新しいセーブ形式変更はない（先行修正のRail v14は引き続き適用）。


### 既存駅の延長操作と安全側の制限

Inspectで駅を選択し、3/8/10/12/15両の候補を選んで延長プレビューを確認してから適用する。現在以下の長さは選べず、線路数やホーム配置は変えない。Applyは駅ID・候補・preview revisionを照合し、建物・道路・無効化した線路を含む物理線路・水域・地形・資金・実編成を現時点でもう一度検査する。地形は固定したレール高さに適合する必要がある。立体交差との敷地投影の交差は、未実装の立体構造を推測せず拒否する。

対象路線は運休し、残存するgeneric/authored車両は「鉄道サービス」で編成数を0へ明示的に減らす。単に一時停止や運休した列車は座標を持つため、延長時に勝手に移動・削除しない。建設費はネットワーク更新成功後に記録し、支払いが拒否された場合はネットワークを復元する。ゾーン予約と履歴は成功後のみ更新する。

ネットワーク側は駅・停止点・線路端・路線IDを保ち、停止点を動かさず両端ポートを外側へ移す。接続した最初の直線・同高の進入線を短くし、0.5m以上残す。短い分割線路を消費する操作、曲線・分岐・共有車庫・他の駅・固定ドキュメント駅の自動再構築は行わず、理由をプレビューに返す。延長は既存駅の安全な長手方向更新であり、任意の進入路線再設計ではない。

### 写真参照部材と乗車位置の情報制約

新しい駅部材は静的描画で、保存形式・駅/停止点/路線IDや予約敷地を変えない。`station_boarding_marks` は空の車両資産参照・既定の実3両運動仕様・明示した番線/進入線・営業中の割当を要求し、未知の編成が同じ番線に混ざる場合は描画情報を返さない。標準車長とドア位置を `train_dimensions.h` に集約し、実車両・乗降表示・床表示が同じ値を使用する。既存の構造hashが車両資産・運動仕様・停車パターン・割当を含むため、変更時は静的床表示も更新対象となる。

材質の共通headerはWindows側のbasic.hlslを使う3系統のshader依存へ追加する。CPUで同じ関数の被覆率・変化量・適用対象を検査できるが、DX12コンパイル/照明の受入をその試験で代用しない。新部材の設備予算はケーブル区間・クランプ・排水・端部金具の個数で見積もり、既存の他レイアウトの4096頂点上限は維持する。

### 駅Inspectorの延長診断と履歴保護

駅Inspectorはホーム長と長さプリセットの両数を運行中の編成や車種依存の収容上限とは分けて表示し、配置・番線/ホーム数・入口方式・段差のないアクセスの有無を示す。通常地上Localの共通IC入口と跨線橋は形状上の設備であり、課金や個別乗客の改札経路探索を意味しない。駅舎/改札の大型化はホーム延長とは別で、未実装の操作を有効な拡張ボタンとして出さない。

Web診断はネイティブの `reasonCode` / `topologyCode` と、停止点または進入経路が関係する `affectedServices` を使う。ブラウザの有効判定・費用は権限ではなく、Apply直前の既存ネイティブ全検査を維持する。運休と車両の引き上げは別の明示操作であり、`setTrainsets:0` は既にSuspendedの運行のみ受け付ける。成功後に実車両を解除し、プレビュー世代は拒否時も進める。

駅延長のUndo/Redoは完全な鉄道保存スナップショットを戻すため、構造hashだけでは後から変更した名称・表示色・運行出力を保護できない。専用の履歴signatureで保存フィールド全体を照合し、間に名称変更やシミュレーション進行があれば安全側で拒否する。稼働中の状態を巻き戻してUndoを強行しない。保存バージョンと通常の構造hashは変更しない。

### 駅メッシュの上限付き容量予約

Local近景の165m fixtureで起きたCPU生成の増加を、同一実行ファイルの容量だけを変えた対照実験と別実行の測定で確認した。頂点・index・構造タグ配列の成長時コピーとfirst-touchを避けるため、見えている通常地上Localの同種chunkだけに長さ/LODと実際の既知字形run数から容量の初期値を与える。形状の生成順、頂点値、index、フォントatlasの内容は変えない。

事前の割当なしeligibility確認で、別レイアウト、固定ドキュメント、サービス由来の可変案内、明らかに大きすぎるchunkを先に除外する。既存容量を含む3配列合計の予約上限は32MiB。未知の文字を予約のために先読みせず、cold textやFarは従来の成長方式を使う。予約は描画要素数の上限ではなく、必要なら通常のvector成長を続ける。不可視だけのsceneには予約しない。

Linuxの独立した168 warm mesh比較と56 cold mesh/font-atlas比較をバイト単位で検証し、対象165m Nearの63サンプル中央値は5.047→1.830msだった。CPUメッシュ生成時間でありGPU/FPSや全ゲームの速度ではない。比較した容量とピークはC++new/new[]要求の範囲で、allocator内部管理、C malloc、既存cache、総RSSやGPUメモリを含めない。他のプラットフォームの性能をこの結果だけで保証しない。

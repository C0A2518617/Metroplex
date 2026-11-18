リポジトリをクローンして最新版のコードを確認します。
ビルドはWindows/DX12環境向けなので、こちらでは静的レビューで非効率箇所を探します。ホットパス(描画・シミュレーションループ)を中心に確認します。
確認できました。全体として**非常に最適化が進んだコードベース**(ワーカースレッド分割、世代管理スケジュール、リビジョンゲートのキャッシュ、LODサブステップ、事前確保バッファ)で、目立つ非効率は少ないのですが、静的レビューでいくつか指摘を挙げます。

## 処理の非効率の指摘(重要度順)

### 1. ホットパスでの `std::hypot` 使用 — **影響大・修正容易**
- `engine/graphics/road_render.cpp:195,225,256,291,427,483,565,677…`(30箇所)、`engine/graphics/rail_render.cpp`(42箇所)、`engine/graphics/metro_view.cpp`(30箇所)ほか計300箇所以上
- 道路/鉄道メッシュの**頂点生成ヘルパー(接線正規化)で毎回呼ばれています**。メッシュ再構築はカメラ移動やLOD更新で頻繁に走る非同期ワーカーのホットループです
- MSVCの `std::hypot(double)` はオーバーフロー/アンダーフロー保護のため `std::sqrt(x*x + z*z)` の概ね**10〜30倍遅い**です。ゲームのワールド座標(±数万m)では二乗してもdoubleの範囲で余裕があり、保護は不要です
- 対応： `std::sqrt(dx*dx + dz*dz)` に置換するだけ。メッシュ構築時間を数%〜十数%削減できる可能性があります

### 2. 鉄道同一サービス判定の線形探索 — **影響中(条件次第)**
- `engine/simulation/city_network_systems.cpp:101-105`
```cpp
for (const auto id : freight_services[from])
    if (std::find(freight_services[to].begin(), ...) != ...) same_service = true;
```
- `route_cost` は物流tick内でゾーンペアに対して呼ばれ、この部分は **O(サービス数[from] × サービス数[to])** の二重線形探索です。路線が増えると二次的に悪化します
- 対応： `freight_services[to]` を `std::unordered_set` にするか、ビットフラグで共通サービス判定をする

### 3. `pole_roots` 重複排除が O(n²) — **影響小**
- `engine/graphics/near_grass.cpp:185-187`:候補ごとに `std::any_of` で既存根を全走査(`std::hypot` も併用)。photomode限定かつクレバス半径で境界付きなので実害は小さいですが、半径を上げると二次成長します

### 4. ガラスインデックス構築の割り当てチャーン — **影響小**
- `engine/graphics/dx12/dx12_renderer.cpp:5668-5677`:`glass_indices` が `reserve` なしで `insert(end, {3要素})` をガラス三角形ごとに実行。`ordered_indices.size()` が上限なので事前reserveか `push_back`×3でスポンジ的な再割り当てを削減できます

### 5. 月次精算のアロケーション — **影響ほぼなし**
- `engine/economy/aggregate_economy.cpp:860-870` (`private_development_operating_surplus`):呼び出しごとに3つのvector確保+ソート。ただし**月1回**の cadence なので無視してよいレベルです

## 評価が高かった点
- `find_nearest_world_chunk`(`engine/world/chunk_world.cpp:383`)は座標一致→ハッシュ、外れ→線形の適切な二段構え
- `CoverageParcelIndex::refresh`(`engine/utilities/coverage_cache.h`)はリビジョン+トポロジキーで完全ゲート済み
- 経済tick(`aggregate_economy.cpp:1432`)は`tick_due_`等のメンバ再利用でゼロアロケーション、Dijkstra結果も起点別にキャッシュ(`city_network_systems.cpp:113-134`)
- 鉄道メッシュは世代管理されたワーカー+スライス分離で毎フレーム再構築を回避

**結論**：最優先は **#1 の `std::hypot` 置換**です。機械的でリスクが低く、ホットループの覆盖率が高いです。次に #2 です。なお、こちらのサンドボックスはLinuxでDX12の実機ビルドができないため、プロファイリングによる確認はできていません(`METROPLEX_FRAME_TRACE` でPhase別計測が既に揃っているので、修正前後で `rail_build_ms` / `road_lod_request_ms` を比較するのが確実です)。

修正PRを作りましょうか?
----
LODまわりを重点的に粗探しします。LOD関連ファイルを特定して確認します。
LODまわりを一通り精査しました。**シミュレーション側に重大な問題、グラフィクス側は概ね良好**です。

## 🔴 重大：シミュレ�ョンLODがゲームプレイで実質機能していない

### 1. チャンク状態がゲーム中に一度も遷移しない
`ChunkWorld::set_state` を呼んでいるのは `chunk_world.cpp` 自身と **テストだけ**(`tests/test_main.cpp:883` 等)。ゲームプレイコード(`engine/app/`、シミュレーション、経済)には呼び出し箇所がありません。全チャンクはデフォルトの `ChunkState::Cold`(`engine/world/chunk_world.h:182`)のまま永久に固定され、**Hot/Warm段階、`materialize`/`dematerialize`、詳細レコード(`chunk.detail()`)更新は出荷ビルドでは一切動きません**。

### 2. Coldの期間ゲートも全面バイパスされている
`AggregateEconomy::local_update_due`(`engine/economy/aggregate_economy.cpp:410`):
```cpp
if (job_capacity_inputs_enabled_) return true;  // 全チャンク毎tick「更新対象」
```
このフラグはゲーム開始最初のシミュレーションステップで**無条件**に立ちます(`engine/app/main_parts/frame_simulation_step.inc:283` の `set_job_capacity_inputs`、`batch_job_capacity_installed` は初回一回のみのガード)。結果として:

- `warm_period=4` / `cold_period=16`(`aggregate_economy.h:424-425`)は**出荷ゲームで一度も効果を発揮しない**
- 全チャンクが**毎tickフル更新**(労働配分+生産+世帯/企業状態)。「LODモード」が実質「全ホット参照モード」

コメントによるとこれは意図的(求人容量が市全体市場なので、古いチャンクが労働者を保持し続ける問題の回避)。ただし**全チャンク一括バイパスではなく、容量が変化したチャンクのダーティセット差分更新**にすれば、正確性を保ったまま期間ゲートを復活できます。

### 3. `PopulationScheduler` がデッドコード
`engine/simulation/population_lod.cpp`(141行)は Hot/Warm/Cold の並列バッチ更新+`JobSystem` 構築を備えたLODスケジューラですが、**ゲームから参照がゼロ**。使用元は `tests/test_main.cpp:3036` のみ。前回の指摘(#1)と合わせると、チャンクLODのインフラは「テスト専用の平行システム」として残っています。

**影響**： 大都市(多数チャンク)でシミュレーションtickがチャンク数に線形で効き続けます。`METROPLEX_FRAME_TRACE` の `simulation_ms` をチャンク数に対してプロットすると、LODが効いていればサブリニアになるはずが、現状はリニアのはずです。

## 🟡 中：LOD状態の1フレーム複数回更新
`visual_road_lod_for_camera`(`world_state_setup.inc:1570`)はラムダ内の `visual_road_band`(ヒステリシス状態)を更新しますが、1フレームに**複数回呼ばれています**(`frame_presentation.inc:187,737,1914`、`road_tools_and_snapshots.inc:452`)。同じ入力なら収束するため実害は小さいものの、ヒステリシス状態機械の進行をフレーム内で複数回進めるのは設計上のスメルです。1フレーム1回の評価に集約すべきです。

## 🟢 小：閾値まわり
- `use_retained_road_lods()`(`world_state_setup.inc:1578`)は**セグメント数8192のハードスレッショル**。境界付近で道路を増減させると retained モードの往復(プリウォームキャンセル+リビルド、`frame_presentation.inc:1909-1916`)が起き得ます。往復防止のヒステリシス(例： 8192で有効化/7600で無効化)の余地があります
- `forest_shadow_geometry_lod`(`forest_lod.h:60`)や `vegetation_visibility.h` でも `std::hypot` 使用(前回の指摘と同根)

## ✅ 良かった点
- `visual_detail_band`(`visual_tuning.h:207`)のヒステリシスは境界±マージンで正しく実装
- `lod_quality.h` の証明書LODは「認証区間内にヒステリシスを保持」(低LOD維持で0.8俎)という珍しい丁寧な設計
- 鉄道メッシュ境界はスナップ量子化+カバレッジ拡張(`frame_presentation.inc:753-775`)でカメラ移動に起因する再構築を抑制
- `forest_shadow_geometry_lod` はシャドウテクセル密度ベースでカスケードスパンで量子化 → カメラ移動でLODフリッカーしない

**結論**： グラフィクスLODは洗練されていますが、**シミュレーションLODは「存在するのにゲームでは無効」というのが最大の粗探し結果**です。修正の優先順位は ①`local_update_due` をダーティセット方式へ(期間ゲート復活)→ ②ゲームプレイ中のチャンク状態遷移の実装(カメラ周辺Hot等)→ ③`PopulationScheduler` の接続か削除、です。

修正PRを出しまか?
---
リポジトリをクローンして中身を確認します。
大規模なC++コードベースですね。致命的な問題箇所を探すため、まず構成とホットパス（シミュレーション・セーブ・メモリ・スレッド）を確認します。
全体的に整備されたコードベースです。致命的になりやすい箇所（スレッド・セーブ/ロード・DX12・インデックス計算）を重点的に検査します。
`route_cache->actor_motion.at(stable_id)` が例外を投げうる箇所を精査します。
調査を終えました。全体をレビューした結果を報告します。

## 総評

[A0A2518617/Metroplex](https://github.com/C0A2518617/Metroplex)（C++20 / DX12 / WebView2 の都市建設シミュ、約1,000ファイル・26MB）は、まず驚くほど防御的に書かれたコードベースです。「典型的な致命バグ」（未初期化、競合、バッファ超過、無限ループ、秘匿情報混入）を重点的に探しましたが、いずれも相当な手厚い保護が入っていました。

- セーブはアトミック置換（`engine/core/atomic_file.cpp:29` — `MoveFileExW` + staging、失敗時に旧ファイル保持）
- ロードはヘッダ・セクション・ファイル全体の3重チェックサム + 境界チェック + メモリ予算（`engine/persistence/world_save.cpp:2603-2617`、`engine/core/bounded_input_stream.h`）
- GPUフェンス待ちに10秒タイムアウトとデバイスロスト診断（`engine/graphics/dx12/dx12_renderer.cpp:381`）
- ベイク済みLODはロード時にマジック・範囲・頂点インデックス・有限性を全検証（`engine/graphics/baked_lod_runtime.cpp:31-38`）
- `scripts/cleanup-metroplex.ps1` は削除対象がワークスペース外・リパースポイントを明示的に拒否する設計。秘密鍵・トークン類の混入なし

## 致命的と言える問題・仕組み

**1. 道路アクター頂点の破損（packed-normalフラグ欠落）— 原因未確定のデータ破損**
これが最大の実害です。自ら `docs/KNOWN_ISSUES.md` で認めている通り、無制限・カメラ範囲なしのLOD0道路活動ストレスで packed-normal 必須フラグが欠落した頂点が**断続的に**出現し、原因は特定されていません。検出はサンプリング依存（毎フレーム最大1,024頂点の巡回、セッション8回、GPUメモリは検査しない）なので、破損が見逃される・遅れて発見される構造です（`engine/graphics/actor_geometry_monitor.cpp:57-58`）。サイレントなジオメトリ破損が原因不明で残っているのは、出荷品質として最も重い課題です。

**2. セーブ互換性の破壊がハードブレーク**
地形ジェネレーターV4以前のセーブはロード不能（V6へ移行、変換・削除なし）。Format28 セーブも旧exeでは開けません（`engine/persistence/world_save.cpp:2606` でバージョン拒否）。エラー表示は丁寧ですが、**マイグレーション機構が存在しない**ため、アップデート直後にプレイヤーの資産が実質失われます。

**3. 高倍速シミュレーションの正しさが未保証**
x100倍速が仕様として保証されていません。長期継続（G01: 1万人到達後12か月維持）の検証は一部通っていますが、経済・輸送バランスの長期保証はまだ狭い条件でしか確認されていません。

## コードレベルの指摘（致命一歩手前）

- `engine/graphics/road_activity.cpp:1356` — `route_cache->actor_motion.at(stable_id)` は `.at()` で `std::out_of_range` を投げ得る形です。現状は同じフレーム内で `motion_for`（3108行目）が必ず同IDを挿入するため安全ですが、挿入経路と参照経路が離れており、将来のリファクタで容易にレンダーパス内例外＝クラッシュに変わる脆弱な構造です。
- 資金・残高がすべて `double`（`engine/finance/municipal_finance.h:150-221`）— 超長期ゲームでの丸め誤差蓄積が無視できない形。破滅的ではありませんが金額の型としては弱い選択です。

結論として、「発見即死」という类のバグは見つかりませんでした。本当に致命的なのはコードの書きミスではなく、**原因不明のまま残された頂点破損（1）と、移行パスのないセーブ互換性破壊（2）**という仕組み側の問題です。これらの修正計画を立てる、または特定ファイルをさらに深く精査する、という場合はお知らせください。
# 技術構成

コードを探すための責務と契約。実装詳細・上限・バージョンを変更するときは、ここだけで判断せずリンク先の宣言・読書き処理・回帰テストを確認する。

## 層と権威

```text
GameSession / 建設コマンド / WebView2ブリッジ
    → 都市の権威状態とプラットフォーム非依存のシミュレーション
    → 描画用スナップショット・メッシュ・LOD
    → RHI / DirectX 12
```

Win32・WebView2・XAudio2はWindowsプラットフォーム側に置く。ジョブシステムは `engine/jobs/`。独自ECSや別GPUバックエンドの存在を前提にしない。

| 対象 | 権威・接続先 |
| --- | --- |
| 進行とモード | `engine/game/game_session.h` |
| 都市集約 | `engine/world/`、`engine/economy/`、`engine/simulation/` |
| 敷地建物・完成容量 | `engine/building/parcel_building.h` |
| 地区の開発圧力 | `engine/building/building_development.h` |
| 道路の編集元 | `engine/transport/road_network_source.h` |
| 鉄道の編成と運行 | `engine/rail/` |
| 物理電力・上下水 | `engine/power/`、`engine/water/` |
| 統合された都市ネットワーク | `engine/app/city_systems_runtime.h`、`city_systems_wiring.inc` |
| UIとのメッセージ | `engine/ui/web_message_contract.h`、`workplace/ui/src/bridge/` |

追加システムは、実貨物在庫、市財政、物理ネットワーク、敷地容量といった既存の所有者へ接続する。診断の予測値から別の人口・建物・供給・資金を生成しない。UIは権威状態のコピーを表示する。

## コンパイル境界と接続点

| 境界 | 所有者・検証 |
| --- | --- |
| 起動引数・Steam起動方針 | `engine/app/launch_options.*`。プラットフォーム処理は呼び出し側が実行 |
| 保存ライブラリの表示用JSON | `engine/app/save_library_snapshot.*`。同期呼び出し中だけカタログを参照し、省略と空配列を区別 |
| 撮影コマンド | `engine/app/photo_commands.*`。検証済みコマンドを受け、描画・カメラへの適用要求を返す |
| 駅歩行者の経路・更新 | `metroplex_station_pedestrian_simulation`。描画/UIヘッダーを推移的にも取り込まない |
| 歩行者と道路の物理接続 | `engine/transport/road_pedestrian_access.h`。描画側の障害物生成処理をアプリ接続点から注入 |
| 履歴・保存される統計 | `engine/statistics/history.*`。表示色・凡例・グラフ定義はUI側 |

保存一覧の値型は `engine/shipping/save_catalog.h` に置き、保存I/Oの `SaveManager` から分離する。

`metroplex_app_contracts` は起動方針、JSON組立、撮影コマンドを独立してコンパイルする。`main.cpp` はウィンドウ、保存、都市更新、描画を接続する所有者で、引き続き大きい。新たな処理は、明示的な入力・返値を持つ境界へ追加する。参照を捕捉する巨大な `.inc` へ置き換えるだけでは責務分離にならない。

駅の出入口、ホーム位置、扉状態、設備の物理配置、歩行姿勢の共有計算は `engine/rail/` と `engine/pedestrian/` に置く。文字表示とメッシュ生成は描画層に残す。経路計算へ渡す障害物問い合わせは必須で、空の代替結果を暗黙に使わない。`tests/rail_dependency_tests.py` は実装からのinclude閉包を追い、描画/UI層への依存と欠落ヘッダーを失敗にする。

### UIメッセージと起動

React送信側の `commandSchema.ts` はコマンド名・フィールド・平坦な値型を規定する。予約された封筒フィールドの上書きを拒否する。数値範囲、列挙値、操作許可の権威は引き続きC++の `validate_web_message` とゲーム状態にある。型が一致しても操作成立を意味しない。新規都市の要求語彙は `engine/game/new_world_request_contract.h`、描画調整の記述子は `engine/graphics/visual_tuning_schema.h` を共有し、受信検証のためだけにアプリの作成状態機械や描画メッシュを取り込まない。

受信スナップショットは明示された版1と移行期の版省略を受け入れ、対応しない明示版やReactが使う壊れた構造を拒否する。不正入力で直前の権威スナップショットを置き換えない。未知の追加情報は互換性のため保持する。

`ready` はReactルートと操作コントローラーの設置後、`hudReady` は最初の権威スナップショットからHUDをコミットした後に通知する。DOMContentLoadedだけで操作可能とは判断しない。RmlUiが描画できない実行モードではWebの操作面を隠さない。

## 更新と描画

シミュレーションは基本20Hz、描画は独立。都市暦と太陽の提示時計を分ける。人口・経済・輸送需要・リンク配分をつなぎ、大都市では集約更新とLODを使う。道路活動の近景個体と全市の集約需要を混同しない。

描画用データは `engine/graphics/`、DX12実装は `engine/graphics/dx12/`、シェーダは `shaders/`。CPU/GPUの頂点属性、フラグ、定数バッファ、インスタンスレイアウトは共有契約として更新する。LOD・可視性・キャッシュは保存された都市の権威状態ではない。

非同期処理を変更するときは、古い結果の採用、編集後の無効化、キャンセル、再ロード、メモリ上限も確認する。静的な幾何テストの成功とDX12上の実画素・実負荷の成功を分ける。

### 描画メモリの所有権

建物テンプレートの `SharedMeshCache` は不変の原本を所有する。建物ごとの変形は出力側に書き、cache hit は shared ownership で原本を pin して読む。他 worker の eviction 後も読者が終わるまで原本を生かす。火災・看板・建設進捗をキャッシュ原本へ書き戻さない。

動的な列車・道路 actor の DEFAULT 資源と UPLOAD staging は、同時に処理される2 frame slot ごとに必要。空のメッシュが120描画 frame 続いた場合だけ、その slot の fence 待機後に staging を解放し、DEFAULT 資源を既存の退役キューへ渡す（`empty_overlay_retention.h`）。一時的な非表示は再利用でき、表示中や一時停止中の非空メッシュは解放しない。再出現時は通常の revision 更新で再転送する。120 frame は秒数ではなく、最小化など描画停止中は猶予も進まない。

退役 DEFAULT 資源は GPU 完了後の共通 pool に入り、pool は既存の16 MiB上限に従う。したがって空メッシュへの移行が即時・全量のVRAM解放を意味するわけではない。編集用CPU原本、非同期世代間の旧完成表示、device復旧用データ、転送中の staging、actor頂点の監視は引き続き保持する。

## 都市の保存

2026-10-23のコード照合値:

| 層 | 識別子 / バージョン | 定義 |
| --- | --- | --- |
| 都市コンテナ | `MPLXCITY` / 1 | `engine/shipping/city_save.cpp` |
| セッション | `MPGAMES1` / 10 | `engine/game/game_session_save.cpp` の `kVersion` |
| ワールド | `MPLXSAVE` / 28、互換下限14 | `engine/persistence/world_save.h` |

ワールド全体と各セクションの版は別。各節の書込み版は `engine/persistence/world_save.cpp` の `section_version`、建物の版は関連する保存実装で確認する。鉄道の現行節は同ファイルの `current_rail_section_version`（照合時16）。固定の表を複製せず、読込みの互換分岐まで確認する。

都市ライブラリは `saves/cities/<city-id>/`。本体とオートセーブを保持し、同一ディレクトリの一時ファイルへ書き、検証後に置換する。失敗時に既存を保持し、検証済み`.bak`を復旧に使う。`.meta`はカタログ用キャッシュ、GPUキャッシュは権威外。

format28はCitySystems節を持ち、通信、自治体所有・税率・協定、物流・交通選択などの状態を保存する。旧都市の地域所有は互換処理で開始する。新形式で保存した都市を以前のexeへ戻して開けるとは保証しない。

地形generatorの互換性はワールド形式の下限だけでは決まらない。generator V4は読込み対象外で、新規都市が必要。セーブを自動変換・削除しない。現在の制約は [KNOWN_ISSUES.md](KNOWN_ISSUES.md)。

保存される履歴の列挙値・サンプル・履歴ストアは `engine/statistics/history.h` が所有し、`world_save.h` はUIの表示モデルを取り込まない。従来のUI名は互換aliasで同じ型を参照する。Chronology節の版9、144項目の順序、旧版1〜8の読込み分岐は維持する。`history_statistics_tests` が独立に組み立てたlittle-endianバイト列、旧版の未収録値、往復、列挙値境界を確認する。

保存変更は、往復、旧形式、途中書込み、無効参照、欠落節、継続シミュレーションを確認する。検証用コピーを使い、利用者の都市を直接更新しない。

## 調査と検証

CTest登録は `CMakeLists.txt`、実行経路は [開発手順](DEVELOPER_PLAYBOOK.md)。道路活動の頂点フラグ破損は [既知の制約](KNOWN_ISSUES.md)と `scripts/stress_road_activity.bat` を参照し、縮小した通常回帰の通過を修正済みの根拠にしない。

未接続の部品は [天候遷移CPU](weather_transition_cpu.md)、限定した家計修正は [設備適格性](household_eligibility_cpu.md)を参照。これらの単独検証を製品全体の機能受入へ拡張しない。

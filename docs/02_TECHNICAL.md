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

保存変更は、往復、旧形式、途中書込み、無効参照、欠落節、継続シミュレーションを確認する。検証用コピーを使い、利用者の都市を直接更新しない。

## 調査と検証

CTest登録は `CMakeLists.txt`、実行経路は [開発手順](DEVELOPER_PLAYBOOK.md)。道路活動の頂点フラグ破損は [既知の制約](KNOWN_ISSUES.md)と `scripts/stress_road_activity.bat` を参照し、縮小した通常回帰の通過を修正済みの根拠にしない。

未接続の部品は [天候遷移CPU](weather_transition_cpu.md)、限定した家計修正は [設備適格性](household_eligibility_cpu.md)を参照。これらの単独検証を製品全体の機能受入へ拡張しない。

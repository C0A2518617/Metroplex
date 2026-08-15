# Metroplex Camera & World Surface Productization

このフェーズの目的は、Metroplexの通常ゲーム画面を、都市建設ゲームとして製品品質のカメラ・Terrain・Water・遠景表示へ完成させることである。

分析だけで終了しないこと。
リポジトリを調査し、自分で実装計画を立て、実装、ビルド、固定ベンチマーク、スクリーンショット確認、修正反復、コミットまで完了すること。

## 製品目標

通常プレイのカメラを、現在の正投影的な地図カメラから、Cities系に近い透視投影の3D都市カメラへ変更する。

CloseからMetropolitanまで連続してZoomでき、次を満たすこと。

- 地面の端、裏側、空洞、黒い余白を見せない
- Terrainが長方形の板として見えない
- Streamingが遅れても地面を欠損させない
- Closeでは道路・建物・高低差を立体的に読める
- Districtでは都市全体の構造を読める
- City／MetropolitanではTerrain、水域、主要道路、鉄道、市街地の塊を地図的に読める
- Zoom Band切替で空白、破裂、極端なpop、長い停止を発生させない
- 現在見えている青い破片状・途切れた線状の描画異常を特定し、正しく描画するか除去する

Cities: Skylines 1を複製する必要はない。
目標は「軽量で、読みやすく、縮小しても世界が存在し続けて見える都市シミュレーション画面」である。

## カメラ要件

通常ゲームカメラはPerspective projectionとする。

- Terrain上の注視点を中心にorbitする
- WASD／中ドラッグで地表に沿ってpan
- ホイール／Q・Eでcamera distanceを連続変更
- 右ドラッグでyaw／pitch変更
- yawは自由回転
- pitchはTerrain下面や極端な真横視点へ入らない安全範囲
- Camera target heightはTerrainに滑らかに追従
- CameraがTerrain内部または下面へ侵入しない
- 近距離で過度な広角歪みを出さない
- Zoom操作で注視点が不自然に移動しない
- Close、Block、District、City、Metropolitanの切替を視覚的に連続させる

現在のOrthographic方式は削除せず、将来のMap View／Planning Viewまたはデバッグ用として分離してよい。

## World Surface要件

Terrain authority、編集済みheight page、Save形式、Simulation stateは原則維持する。

描画側では常に次のcoverage hierarchyを保証する。

Detailed Terrain
→ Coarse／Overview Terrain
→ Horizon skirtまたは安全なfar-ground fallback

詳細Terrainが未生成、Upload中、LOD交換中でも、Overviewまたはfallback groundを残し、空白を見せないこと。

- Overviewはカメラのground footprintより十分広くする
- カメラ移動方向へ安全margin／lookaheadを持つ
- Overviewの有限端が画面へ入る前に再中心化する
- 外周にはhorizon skirt、ground curtain、fog等を使い、断面と裏側を隠す
- 新LODがGPU描画可能になるまで旧LODを保持する
- TerrainとWaterは同じcoverage、座標、LOD、depth方針に従う
- Waterの下にTerrainが存在しない状態を作らない
- Close／Block／Districtの詳細地形とOverviewがZ-fightingしない
- City／Metropolitanでは詳細ページを不必要に保持・描画しない

## 遠景表現

City／Metropolitanでは細かい建物を描き続けない。

最低限、次を読み取れるようにする。

- 地形の高低と大きな地形形状
- 海、湖、河川
- 主要道路
- 鉄道
- 市街地密度または都市のfootprint
- 中心地や主要交通結節点
- 遠距離fogと自然な地平線

現在のCity／Metropolitanの少Draw構造は維持すること。
遠景を詳細Terrainページの大量描画へ戻してはならない。

## 性能・Streaming要件

現在の固定Renderer Benchmarkを回帰試験として使用する。

Release、1920×1080、VSync OFF、固定seedで以下を満たすこと。

- correctness_failed = false
- terrain_holes = 0
- invalid_pages = 0
- nan_detections = 0
- moving／stopped区間のp99が16.67 ms以下
- zoom_transitionのp99が16.67 ms以下
- zoom_transitionの最大frame timeは原則33.3 ms以下
- resident範囲内のpanだけでTerrain geometryを再構築しない
- resource creation数が走行時間に比例して増加し続けない
- Upload buffer／DEFAULT bufferはpool、ring、suballocation等で再利用する
- LOD切替時に大量のCommitted Resourceを一括生成しない
- TerrainとWaterの生成／Uploadをフレーム時間予算で分割する
- City／Metropolitanの少Draw構造を悪化させない
- VRAM使用量を総ワールド面積に比例させない

現在の最大問題であるClose→Block遷移のresource churnとframe spikeを解消すること。

## スクリーンショット要件

固定BenchmarkからClose、Block、District、City、Metropolitanの正しい実フレームを保存する。

各画像は実際に異なるZoom状態でなければならない。

画像内HUDとJSONの以下を一致させる。

- Zoom Band
- camera world height／distance
- visible width
- draw calls
- triangles
- camera position

以下が画像に存在すれば未完了とする。

- 世界の裏側
- Terrainの長方形境界
- 黒い左右余白
- 地面の穴
- ページ境界の亀裂
- 激しいZ-fighting
- 不明な青い破片
- Close画像を別Band名で保存したもの
- 古いHUD状態

## 実装権限

必要なら以下を変更してよい。

- Camera projectionと操作
- Terrain render projection
- Overview／Metropolitan rendering
- Terrain／Water LOD
- Terrain／Water resource lifetime
- DX12 buffer pool、upload ring、resource retirement
- Shader、fog、horizon処理
- Benchmark、診断、テスト

ただし、証拠なく以下を全面書き直してはならない。

- Terrain authoritative heightfield
- Simulation
- Economy
- Save／Load形式
- Road／Railのauthoritative topology
- UI全体
- Asset Editor

Renderer v2を作ること自体を目的にしない。
最短で安定した製品品質へ到達する方式を選ぶこと。

## 必須テスト

自動テストを追加する。

- Perspective camera projectionの有限値／逆変換
- CameraがTerrain下面へ入らない
- 隣接Terrain pageの共有edge座標一致
- LOD交換中も最低1つの有効ground representationが残る
- Overviewがcamera ground footprintを常に覆う
- Camera panだけでは既resident geometryを再構築しない
- Page streamingを繰り返してもGPU resource数が増え続けない
- Terrain編集後に必要範囲だけ再構築される
- Save／Loadがrender residencyに依存しない
- Renderer変更前後でsimulation state hashが一致する

Debug／Release CTest、DX12 smoke、固定Renderer Benchmarkを実行する。

## 作業方法

1. 現在のCamera、Terrain、Water、Overview、DX12 resource pathを調査
2. 短い実装計画を作成
3. 旧方式を壊さないfeature flagまたは段階移行で実装
4. 固定Benchmarkとスクリーンショットで比較
5. Acceptance Criteria未達なら自分で原因を調査して修正
6. 全条件を満たすまで反復
7. ドキュメント更新
8. コミット

途中で細かな方針確認を求めず、技術的に妥当な判断を自律的に行うこと。
ただしSave互換性破壊やTerrain authority全面交換が必要だと判断した場合だけ、実装前に根拠を報告すること。

## 最終報告

最後に以下だけを明確に報告する。

- 実装したアーキテクチャ
- 主な変更ファイル
- Camera操作仕様
- World surface coverage保証
- 改修前後のBenchmark比較
- 各Zoom Bandのスクリーンショット
- Debug／Release／CTest／DX12 smoke結果
- 未解決事項
- Commit hash
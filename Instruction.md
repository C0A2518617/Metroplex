# Instruction.md — Terrain Editing Tool / Tunnel & Underground Foundation

## Goal

Metroplex に **実用的な地形編集ツール**と、道路・鉄道の双方で再利用できる **トンネル / 地下インフラ基盤**を実装する。

これは単なる見た目機能ではない。

最終的に、

**地形を編集する → 切土・盛土する → 道路/線路を地表・高架・地下へ連続的に建設する → トンネル坑口が生成される → 地下区間を編集・撤去できる → Save/Load後も完全に復元される**

ところまでを一つの完成条件とする。

既存の道路、Terrain、Save/Load、建設ツール、Undo/Redo、描画、Simulationを壊さないこと。

---

# Phase 1 — Terrain Editing Core

## 1. Heightfield編集API

現在のTerrain実装を調査し、UIやマウス操作から直接GPUメッシュを書き換えるような実装にはしない。

Terrainの正規状態に対して決定的に編集できるAPIを用意する。

最低限：

* Raise
* Lower
* Level
* Smooth
* Slope

を実装する。

各操作は、

* center
* radius
* strength
* falloff
* target height
* start/end point

など必要なパラメータを明示的に持つ。

同じ初期Terrain + 同じ操作列なら同じ結果になること。

---

# Phase 2 — Terrain Tool UX

プレイヤーが通常ゲーム画面から地形編集できるようにする。

## 必須ツール

### Raise / Lower

ブラシ範囲内の地形を上昇・下降。

ブラシ中心だけ極端に尖らないようfalloffを持つ。

### Level

指定地点の高さを取得し、その高さへ周囲を均す。

クリックまたはスポイト操作で基準高度を取得できること。

### Smooth

周囲のheightfieldから局所的に平滑化する。

繰り返し使用してもNaN、不安定振動、異常な地形崩壊を発生させない。

### Slope

A地点とB地点を指定し、その間に滑らかな勾配を作る。

道路・鉄道・駅前造成で実際に使えること。

---

# Phase 3 — Brush Preview

確定前に編集結果を確認できるようにする。

最低限表示：

* brush radius
* falloff
* center
* target height
* affected area
* estimated earthwork

可能なら、

* 盛土領域
* 切土領域

を視覚的に区別する。

マウスホイールまたはUIでradiusを変更できるようにする。

Strengthも操作中に変更可能にする。

---

# Phase 4 — Terrain Update Performance

地形を1回編集しただけで全マップTerrainを再構築してはならない。

変更されたheightfield領域を特定し、

* dirty page/chunk
* affected mesh
* collision/query data
* normal
* terrain material
* waterとの境界

など必要な範囲だけ更新する。

ブラシをドラッグし続けても巨大なCPU/GPU stallを起こさない設計にする。

既存のTerrain residency / LOD / chunk systemを尊重する。

---

# Phase 5 — Infrastructure / Terrain Interaction

道路および将来の鉄道について、Terrainとの関係を共通化する。

最低限、

* Follow Terrain
* Surface
* Elevated
* Bridge
* Tunnel

を表現できる設計にする。

道路専用Tunnelクラスを作って後で鉄道用をコピーする構造にはしない。

例えば、

`InfrastructureAlignment`

または同等の抽象化によって、

**horizontal alignment + vertical profile**

を分離して扱えるようにする。

各segmentは少なくとも、

* horizontal position
* elevation
* grade
* clearance
* infrastructure mode

を評価可能にする。

---

# Phase 6 — Vertical Alignment

道路/鉄道建設時に高さを指定できるようにする。

建設中に、

* 地表追従
* 高さ固定
* 上昇
* 下降

を選択可能にする。

プレビューには、

* current elevation
* grade %
* ground clearance
* tunnel depth

を表示可能な状態にする。

道路については既存Corridorシステムを破壊せず接続する。

---

# Phase 7 — Tunnel Detection

Infrastructure alignment がTerrainより十分低い場合、自動的にTunnel区間として判定できるようにする。

ただし単純な

`roadY < terrainY`

だけで判定しない。

道路/鉄道断面の、

* width
* height
* required clearance
* lining thickness

を考慮する。

Tunnel区間についてTerrain表面に巨大な溝を掘る必要はない。

**地形そのものと地下Infrastructureは別の空間情報として保持する。**

---

# Phase 8 — Tunnel Portal

Surface/Elevated区間とTunnel区間の境界には坑口を生成する。

最低限：

* Terrainとの交点を求める
* portal positionを決定
* portal orientationをalignment tangentへ合わせる
* 道路幅/線路幅に対応
* Terrainとの隙間を隠す
* 極端な浮遊・埋没を防ぐ

こと。

Portalは将来Assetへ差し替え可能な構造にする。

現段階ではprocedural/simple meshでもよい。

重要なのは **Tunnel systemとPortal Assetを分離すること**。

---

# Phase 9 — Tunnel Rendering

地下区間を通常カメラから常時描画する必要はない。

通常表示では、

* portal
* portal付近
* 必要な地上構造

のみ表示する。

地下表示モードではTerrainを、

* transparent
* cutaway
* hidden

など適切な方法で処理し、地下道路/将来の地下鉄を確認できるようにする。

最低限、地下インフラを選択・編集・撤去できなければならない。

---

# Phase 10 — Underground View

地下インフラ用の表示モードを追加する。

地下モードでは、

* Tunnel roads
* 将来のrail tunnel
* underground stations
* underground junctions

を表示できる設計にする。

今回鉄道・地下駅そのものを実装する必要はない。

ただし後から追加するときにTerrain/Tunnel systemを書き直さなくて済む構造にする。

---

# Phase 11 — Tunnel Junction Rules

今回の最低要件として、通常道路の単純なTunnelを確実に成立させる。

地下交差点については、既存Junction systemを無理に地下へ流用して壊さないこと。

最低限：

* straight tunnel
* curved tunnel
* surface → tunnel
* tunnel → surface
* tunnel → tunnel continuous segment

を成立させる。

地下junctionを実装する場合は、clearanceと立体交差判定を必須とする。

異なる高さのTunnelが交差しただけでintersectionを生成してはならない。

---

# Phase 12 — Clearance / Collision

道路、将来の鉄道、Terrain間について3D clearance判定の基盤を作る。

最低限、

* Surface ↔ Surface
* Surface ↔ Elevated
* Elevated ↔ Elevated
* Tunnel ↔ Surface
* Tunnel ↔ Tunnel

を区別する。

XY平面で交差していてもZ方向に十分なclearanceがあればJunctionを作らない。

これは将来、

* 道路 × 鉄道
* 鉄道 × 鉄道
* 地下鉄
* 地下駅
* 多層高速道路

でも使用する。

---

# Phase 13 — Automatic Earthworks

Surface道路/将来の線路について、必要なら限定的な自動造成を行える基盤を作る。

Infrastructure周辺について、

* flatten
* cut
* fill
* slope transition

を生成できるようにする。

ただし建設するたびTerrainを広範囲に破壊しない。

Corridor幅 + shoulder + configurable margin程度に限定する。

プレイヤーが作った地形を不必要に変更しない。

---

# Phase 14 — Cost Foundation

ゲーム経済へ接続可能なearthwork/tunnel costを算出する。

少なくとも、

* edited terrain volume
* cut volume
* fill volume
* tunnel length
* tunnel cross-section
* portal count

を取得できるようにする。

現時点でbalanceを完成させる必要はない。

ただし「地下化しても地上道路と同額」になるハードコードは避ける。

---

# Phase 15 — Water Interaction

Terrain編集がWater systemを破壊しないこと。

最低限、

* 海岸を削る
* 海岸を盛る
* 河川周辺を編集する

ケースをテストする。

既存Water modelの仕様上リアルタイム流体計算をしないのであれば、勝手に流体シミュレーションを追加しない。

現在のWater/Terrain ownershipに従って必要な境界更新だけ行う。

---

# Phase 16 — Undo / Redo

Terrain編集とTunnel建設はUndo/Redo対象にする。

Terrainについては巨大なworld全体コピーを毎操作保存しない。

変更領域またはcommand/delta方式を使う。

最低限：

1. Terrain編集
2. Undo
3. 完全一致
4. Redo
5. 完全一致

をテストする。

Tunnel建設/撤去についても同様。

---

# Phase 17 — Save / Load

Terrain編集結果と地下Infrastructureを都市Saveへ保存する。

Saveには少なくとも、

* terrain modifications
* infrastructure vertical alignment
* infrastructure mode
* tunnel segments
* portal stateまたは再生成に必要な情報

を保持する。

derived meshやGPU resourceをSaveへ直接保存しない。

Load時にdeterministically再構築する。

Save → Load後に、

* Terrain形状
* 道路位置
* Tunnel判定
* Portal位置
* Network connectivity

が一致すること。

---

# Phase 18 — Tests

最低限、自動テストを追加する。

## Terrain

* Raise determinism
* Lower determinism
* Level
* Smooth stability
* Slope
* chunk/page boundary編集
* Save/Load
* Undo/Redo

## Tunnel

* straight tunnel
* curved tunnel
* surface → tunnel → surface
* portal generation
* tunnel under road
* tunnel under tunnel
* insufficient clearance rejection
* Save/Load connectivity
* demolition
* deterministic reconstruction

---

# Phase 19 — Performance Test

Release buildでTerrain編集を連続実行して計測する。

確認：

* world全体mesh rebuildが発生していない
* world全体GPU uploadが発生していない
* unrelated terrain chunksがdirtyにならない
* tunnel constructionでnetwork全体を毎frame再構築しない
* camera movementだけではTerrain rebuildしない

必要ならProfilerへ、

* terrain_edit
* terrain_dirty_update
* terrain_mesh_update
* infrastructure_vertical
* tunnel_detection
* portal_generation

などのzoneを追加する。

---

# Phase 20 — GUI Playtest

自動テストだけで完成扱いにしない。

実際にmetroplex.exeを起動して、

1. 平地を盛り上げる
2. 山を作る
3. Smoothする
4. 山をSlopeで削る
5. 道路を山へ向かって建設
6. 高度を下げる
7. 道路がTunnelへ入る
8. 山の反対側へ出る
9. Portalが両側に生成される
10. 地下表示へ切り替える
11. Tunnelを選択する
12. Tunnelを撤去する
13. Undoする
14. Saveする
15. ゲームを再起動する
16. Loadする

まで確認する。

スクリーンショットを証跡として保存する。

---

# Architecture Rules

以下は禁止。

* Tunnelを単なる黒い道路テクスチャとして偽装する
* Terrainを貫通しているだけなのにTunnel扱いする
* TunnelのためだけにTerrainへ深い溝を生成する
* 2D交差だけで地下Junctionを生成する
* 地形編集のたびworld全体を再メッシュ化する
* Terrain stateをGPU meshだけに持たせる
* Tunnel道路専用の設計にして鉄道で再実装する
* Saveへderived meshを大量保存する
* Debugだけ通して完成扱いする
* テスト用ダミー実装だけ追加してGUIを確認しない

---

# Scope Control

今回は以下を実装しなくてよい。

* 鉄道そのもの
* 地下駅
* 地下鉄路線
* 複雑な地下高速JCT
* 掘削工事アニメーション
* リアルタイム土砂輸送
* FEM/geotechnical simulation
* リアルタイム地下水
* 完全な流体シミュレーション
* 豪華なTunnel Asset

ただし、**これらを後から追加可能な基盤にはすること。**

特に鉄道を追加するとき、

「道路Tunnelシステムが道路専用なので全部作り直します」

という状態は禁止。

---

# Definition of Done

次の状態になるまで完了扱いにしない。

**Terrain**

* Raise / Lower / Level / Smooth / SlopeがGUIから使用可能
* previewがある
* Undo/Redo可能
* Save/Load可能
* dirty regionだけ更新
* Releaseで連続編集可能

**Tunnel**

* 道路を地表から地下へ連続して建設可能
* 地下から地表へ戻せる
* Portalが自動生成される
* Terrainを不自然に破壊しない
* 3D clearanceが成立
* 地下表示で選択/撤去可能
* Undo/Redo可能
* Save/Load可能
* 将来の鉄道から共通利用可能

最終GUIテストとして、

> **「山を作る → 山へ道路を引く → 地下へ潜らせる → 山の反対側へ出す」**

をプレイヤー操作だけで成立させる。

これが成功した時点でTerrain/Tunnel Foundationを完了とし、次フェーズの **Railway / Station / Depot / Service Pattern** 実装へ進む。

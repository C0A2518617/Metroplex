# 工場13棟の写真室内：共有描画処理の最終監査

2026-10-09制作分、監査日2026-10-10。対象はID16–21・84–90。ソースの読取りによる技術監査であり、この監査ではコード変更、ビルド、試験実行、実機画像の判定を行っていない。

## 結論と修正確認

共有深度処理の識別衝突を1件発見した。工場番号は`vegetationData.y`に保持されるが、`foliageDepthPS`も同じ値を植生LODとして読んでいた。ID19の番号`3`は植生LOD2に相当し、視点原点から10.5–12kmの距離で工場の深度・影が植生の遠景消失処理を受け得た。通常の建物撮影距離では表れない。

`clipFoliageLodTransition`の早期returnが、`traffic == 254U`、建築材質の`assetMaterial` bit31、`vegetationData.x == 0x494e4455U`をすべて要求することを確認した。工場番号をLODとして読む前に終了するため、報告した衝突はソース上解消している。

植生の実際の生成経路も照合した。`terrain_vegetation.cpp`のNear生成は`broadleaf_tree.h`を使用し、幹・枝の`asset_material`は0、葉はbit27・26と下位の種・揺れ・法線情報だけを設定する。`forest_lod.h`のMid/Farは元の幹・枝を保持し、葉にもbit27・26と下位の法線情報を使用する。補助の小型樹冠も追加するのはbit29であり、bit31を使わない。DX12へのアップロードと`foliageInstancedVS`も材質にbit31を追加しない。したがって現在の植生は、安定IDの値によらず今回の工場除外条件を満たさない。植生のLOD計算、隣接LODの準備判定、距離閾値は維持される。

そのほか、今回確認した範囲では修正を要する具体的な退行を発見しなかった。

- 工場の`0x2`上位タグと13棟の番号は、ID15・住宅・カフェの既存タグと分離されている。
- テクスチャ131–143の順序、office／production／rearの分類、8bit番号の復号、窓UVとローカル座標の格納・復号が一致する。新規工場画像のUV反転はID15の旧画像名に適用されない。
- 建物配置の回転・移動は描画位置を更新し、室内照明の建物ローカル座標を保持する。街灯収集は工場タグを除外する。
- 現行Farは写真室内のprovenanceがある場合だけ仕上げを再生成し、旧版は元の形状を選ぶ。現行ID15 revision4、ID16–21 revision3、ID84–90 revision2と旧版登録の対応に不整合は見つからなかった。

## 確認したファイル

- `engine/assets/industrial_interiors.h`、`industrial_rebuilds.h`、`industrial_small.cpp`、`industrial_medium.cpp`、`industrial_heavy.cpp`、`growable_buildings.cpp`
- `engine/graphics/asset_preview.cpp`、`road_render.h`、`growable_building_mesh.cpp`、`street_lighting.h`、`dx12/dx12_renderer.cpp`
- 植生との識別分離の追確認：`engine/graphics/terrain_vegetation.cpp`、`broadleaf_tree.h`、`forest_lod.h`と`shaders/basic.hlsl`の`foliageInstancedVS`
- `shaders/basic.hlsl`、`shaders/industrial_interior_lighting.hlsli`、`assets_source/textures/buildings/textures.manifest`

## 証拠の限界

制作担当からは背面継ぎ目修正後の必須ビルドと関連C++試験8/8成功が報告されている。この監査で再実行した結果ではなく、今回の深度シェーダー修正後の実機受け入れとも区別する。大量配置時のGPU性能、全視点の美観、任意編集済み資産の動作を保証する監査ではない。

制作担当の最終追補（2026-10-10 JST）：深度修正後の必須ビルド、実際のDX12建物タイル・道路可視性・植生常駐の3スモーク検査、13棟156画像の再撮影と変更前52画像を含む梱包照合が成功した。ログ・SHAと画像は[展開の最終記録](industrial_interiors.md)および同書の証拠manifestに記録した。10.5–12kmの特定条件を画像で直接再現した検査とは区別する。

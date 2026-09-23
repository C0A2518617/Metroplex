# 3Dモデル監査用レンダリング

`kansa_result.csv` の各 `モデル名` は、このフォルダを基準にしたPNGの相対パス（拡張子なし）と1対1で対応します。`合否` と `備考` はレビュー担当者が記入する欄で、生成時は全行空欄です。画像はすべて `build/web-ui-release/bin/metroplex.exe` の実ランタイムメッシュを昼12時・close framingで撮影したもので、AI生成画像ではありません。

## カバレッジ（CSV 229行）

|対象|数|主な登録・生成元|
|---|---:|---|
|Built-in growable建物|61|`engine/assets/growable_buildings.cpp`, `japan_commercial_buildings.h`|
|Fallback建物archetype|23|`engine/graphics/fallback_building_mesh.cpp`|
|Utility project / runtime utility / civic|12 / 10 / 8|`assets_source/projects/utilities`、`UtilityFacilityKind` 全10種、4 service × Standard/Major|
|建物runtime variant|2|growable index 15 の通常/alternate detail経路|
|Near樹木 / broadleaf prototype / forest Mid・Far|4 / 4 / 6|`terrain_vegetation.cpp`, `forest_lod.h`|
|Riparian reeds / stones|2 / 3|`riparian_props.h`|
|道路車種 / 動作・塗装variant|6 / 5|`road_activity.cpp` (`VehicleVisualStyle` 全6種)|
|列車|4|ドア・走行variant3、cab/motor/trailerを含む4両編成1|
|人物|15|既存動作variant/crowd 6、outfit×hairのID 0..8 全9組|
|ユーザー設置prop / ParcelLife prop family|5 / 34|`world/placed_props.h`, `parcel_life_dressing.h` の全enum値|
|道路corridor preset / 複合streetscape|10 / 3|`corridor_registry.h` 全preset、道路・高架鉄道・踏切fixture|
|道路構造物|4|Cantilever/Portal橋脚、橋梁、トンネルportal|
|駅 / 追加rail infrastructure|3 / 5|surface local/central、authored preset、elevated/underground local/central、depot|

## 重複・対象外の扱い

- `station` CLI index 3/4 はindex 0/1と同じgeometryなのでCSVには重複登録していません。
- growableの `*-street` captureは同一建物を街路上に反復する文脈画像のため、61件の単体captureとは別モデルとして数えていません。
- forest LODはvariant `% 3` の固有0..2のみを収録しています。
- growableへ組み込まれる屋根OBJ、描画中間mesh、未使用demo/test assetは独立したゲーム内モデルではないため別行にしていません。
- 船・航空機・バス・路面電車は現行コードに専用3D生成経路がなく、移動モード等のシミュレーション表現のみなので対象外です。

# Residential visual projection

## Zoning overlay and actual buildings

The player zoning layer is separate from the renderer-owned building page. The
overlay draws rectangle intent with distinct colors for Residential,
Commercial, Industrial, Mixed, Civic, and NoDevelopment. It is not uploaded
as if it were a built building.

The building projection reads `GeneralizedLandUseSystem`'s `existing`
composition and therefore shows what has actually developed. Economic pressure
and zoning permissions update that composition gradually. A colored zoning
rectangle can contain no buildings when demand is absent, and a high-pressure
use can remain absent when the player has not permitted it.

Civic facilities follow the same authority boundary. Facility IDs, service
types, capacities, enabled state, and chunk locations belong to the civic
simulation and are saved. Civic heatmap geometry and placement previews are
renderer/UI projections; they do not replace the facility records or the
capacity-constrained service solve.

In the debug app, keys `4` through `9` select the designation types, `0`
removes the designation under the cursor, and `Tab` toggles the intent overlay.
Left click paints a small rectangle; `Esc` returns to road/tool mode. The
overlay is a debug aid and is not a second simulation authority.

## Generalized projection prototype

`GeneralizedLandUseVisualProjection` reuses the existing page-local GPU
instancing path and projects aggregate land-use state into visual-only
`BuildingInstance` records. Building instances do not own residents, jobs,
firms, inventory, or other simulation state.

`BuildingArchetype` carries optional per-use visual capacities. Mixed assets
expose Residential and Commercial visual capacity independently; these values
are prototype visual units and are reported separately from authoritative
simulation capacity. The generalized catalog contains residential, commercial,
industrial, and mixed low-poly archetypes.

`VisualLot` is a compact projection helper, not a legal parcel. It stores a
stable ID/seed, road frontage interval, width, bounded depth, setback,
orientation, allowed-use mask, and road ID. Lots reconstruct deterministically
from road geometry, terrain, configuration, and seed. Grade-separated spans and
junction exclusion zones are rejected, while buildings must fit their lot and
align to its road-facing orientation. Commercial and Industrial lots require
road frontage. There is no ownership, rent, land value, tax, or zoning UI.

住宅の建物は `ResidentialHousingSystem` の統計状態を視覚化する投影層です。建物インスタンスは人口・経済・上下水道のシミュレーション主体ではありません。

```text
ResidentialHousingSystem
        |
        v
ResidentialVisualProjection -> BuildingVisualPage -> renderer upload
```

## 現在の実装

`engine/graphics/residential_buildings.*` に、チャンク単位の決定的な CPU 投影を実装しています。

- 4 種類の procedural residential archetype（detached / row house / walkup / apartment tower）を共有メッシュのメタデータとして持つ
- `visual_capacity` を使って、住宅戸数を建物棟数へ圧縮する
- チャンクごとに `BuildingVisualPage` を所有し、GPUへ送る前のインスタンス配列をページ境界で管理する
- IDは world seed、チャンク座標、候補スロット、asset version から決定し、候補列の先頭から採用する
- 容量増加は既存の候補スロットを維持して末尾へ追加する。人口減少・空室変化だけでは建物を再配置しない
- 道路の frontage 候補、道路幅・交差点除外、grade-separated 道路除外、地形高低差・斜度拒否を扱う
- `evict_chunk` / `reload_chunk` でページを破棄・再生成でき、投影ハッシュを再現する
- `buildings` ベンチマークで棟数、戸数、戸/棟、容量誤差、CPU/GPUインスタンス想定メモリ、共有メッシュ、draw数を出力する

`developed_fraction` は候補探索の許容量へ反映します。座標アンカーそのものには掛けず、容量の小さな変化で街区全体が再配置されないことを優先しています。今後、土地被覆を細分化する場合も、既存候補スロットを保存する方式を維持します。

## 代表値

Release benchmark の一例（2026-08-11、ローカル実行）:

```text
population             10,000,000
chunks                 4,096
housing capacity       3,502,080
building instances     144,750
visual capacity        3,445,580
units per building     24.19
projection             75.28 ms
CPU instance bytes     8,127,504
GPU instance bytes     6,948,000
draw count             16,384 (page x archetype upper-bound)
capacity error         mean 7.82%, median 7.37%, P95 16.96%, max 41.05%
```

この数値は「1戸=1棟」ではなく、複数戸を1つの visual instance へ圧縮していることを確認するためのものです。密度ごとの asset 容量差と、候補の重なり拒否により、誤差はチャンクごとに異なります。

## 既知の範囲

DX12 renderer には、共有 unit-cube mesh、36-byte `BuildingGpuInstance`、ページ単位の persistent upload buffer、専用 instanced pipeline、深度テスト、ページ境界のCPU cullingを接続済みです。Release smokeでは実際に建物ページ1、建物20棟、13 draws、GPU 0.036 msを確認しました。これは小規模fixtureの結果であり、145K棟のGPU性能・見た目の合格判定ではありません。実画面の人手確認は別途必要です。

GPUインスタンスのレイアウトは position(3 floats)、rotation/scale(2 floats)、archetype footprint/height/depth(3 floats)、asset id(1 uint)で、36 bytes/instanceです。現在はページ単位1 drawで、asset idに応じた簡易色を使います。shared meshは8 vertices / 36 indices / 336 bytesです。

asset compiler の `.masset` 形式には建物専用mesh payloadをまだ追加していません。現在はprocedural catalogを使い、`BuildingAssetCatalog::validate()` で無効なarchetype metadataを拒否します。用途タグは `Residential / Commercial / Industrial / Mixed / Civic` を保持でき、現在のcatalogはResidentialだけを有効化しています。
# Persistence boundary

Building and lot projections are derived from world, generalized land use,
roads, zoning, and terrain. They are regenerated after load rather than
serialized as authoritative simulation state.

## Current visual-phase update

The current GPU ABI is 40 bytes per instance and includes packed visual flags
for LOD, value, age, condition, material, roof, window, and prop variants.
DX12 uploads separate Near/Medium/Far instance batches per resident page. See
`docs/BUILDING_VISUAL_PIPELINE.md` for the selection, fallback, and validation
contract. The older measurements above remain historical prototype data.
The current Release 10M/4,096/1-tick sample reports 144,750 instances,
12,191,256 CPU instance bytes, 10,422,000 GPU instance bytes, 4,032 shared
mesh bytes, 16,384 projection draw groups, and 77.7723 ms projection time.

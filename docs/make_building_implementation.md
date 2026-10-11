# Metroplex 建物制作：現行実装リファレンス

参照日 **2026-10-08**、ソース基準 [`4590b27`](https://github.com/C0A2518617/Metroplex/commit/4590b272c2292128e14c5503200f0004d8c01610)。
これは旧 `make_building.md` の検証済み住宅・小物API、寸法、サンプル、検証履歴を引き継ぐ資料。
汎用の制作工程は [建物制作教科書](make_building.md)、修正の理由は [事例集](make_building_cases.md)、
新規制作時の記録は [テンプレート](make_building_templates.md) を使う。
以下の単位寸法・許容差・Kind数・seed・回帰上限は特定実装の契約であり、全建物への設計基準ではない。
過去のテスト件数は各作業時点の記録であり、この文書更新で再実行した結果ではない。

## 読み方と現行接続先

- 共通小物を使う: [実装の分担](#実装の分担) → [座標](#座標原寸原点) → [最小例](#共通apiで配置する最小例)。
- 既存住宅へ接続する: [house44の支持条件](#house44の配置と支持条件) → [カタログと直接建設](#建物本体カタログ直接建設への接続)。
- 実行する: [検証コマンド](#検証コマンドと範囲)。CPU確認とWindows受け入れを分ける。

|判断する契約|現行ソースと確認箇所|
|---|---|
|編集データ・材質・配色|[`asset_builder.h`](../engine/assets/asset_builder.h) の `AssetDocument` / `AssetMaterialSlot` / `AssetAppearanceVariant`、[`asset_builder.cpp`](../engine/assets/asset_builder.cpp) の `validate()` / `select_asset_appearance()`|
|公開・互換解決|[`published_asset_catalog.h`](../engine/assets/published_asset_catalog.h)、[`growable_buildings.cpp`](../engine/assets/growable_buildings.cpp) の `GrowableBuildingCatalog::resolve()`。編集revision 0と公開revisionを区別する|
|写真建物の完成敷地|[`photo_building_sites.h`](../engine/assets/photo_building_sites.h) の `indices` / `footprints` / `owns_lot()` と [`photo_detached_lot.h`](../engine/graphics/photo_detached_lot.h)。1/37/38/43と82/83を同じ敷地契約で扱う|
|配色解決済みLOD|[`growable_building_mesh.cpp`](../engine/graphics/growable_building_mesh.cpp) の `build_growable_building_mesh()` / `appearance_far`。`UnderConstruction` を完成Farより先に判別する|
|固定した直接配置seed|[`direct_construction.h`](../engine/building/direct_construction.h) の `direct_building_variation_seed()`、[`main.cpp`](../engine/app/main.cpp) のプレビュー接続、[`direct_construction_tests.cpp`](../tests/direct_construction_tests.cpp)|
|駅の設備・案内・歩行|[`rail_station_information_anchor.h`](../engine/graphics/rail_station_information_anchor.h) の `rail_station_information_anchor()`、[駅設備](STATION_EQUIPMENT_PROTOTYPE.md)、[駅歩行](STATION_PEDESTRIAN_PROTOTYPE.md)。住宅用growableへ一律に登録するものではない|

現行カタログはこの基準SHAで84件。以下にある82件は4棟更新当時の件数であり、
追加2棟後の現在件数ではない。件数の正本は [`growable_buildings.cpp`](../engine/assets/growable_buildings.cpp)。


対象は C++20 の現行 Metroplex。ビルドの正本は [00_PROJECT.md](00_PROJECT.md)、資産形式は [03_CONTENT_VISUAL.md](03_CONTENT_VISUAL.md)。このガイドは住宅を一棟ずつ制作・検証するための手順で、全住宅への一括適用は行わない。

## 実装の分担

|場所|責務|
|---|---|
|[`residential_props.h`](../engine/graphics/residential_props.h)|10種類の `Kind`、共通 `bounds`、`Builder`、形状生成、1個の `append`|
|[`townhouse_household.h`](../engine/graphics/townhouse_household.h)|house44専用の世帯選択、敷地・開口・支持条件を前提にした配置、`Placement`、`plan`、一括 `append`|
|[`townhouse_lot.h`](../engine/graphics/townhouse_lot.h)|house44のアプローチ、物置、駐車枠、境界、地表、家財の呼び出し|
|[`parcel_life_dressing.cpp`](../engine/graphics/parcel_life_dressing.cpp)|生存状態、予算、既存の区画小物、キャッシュ|
|[`japanese_home_life.h`](../engine/assets/japanese_home_life.h)|AssetDocumentへ追加する既存住宅の生活意匠。共通小物APIとは別系統|
|[`parcel_prop_details.h`](../engine/graphics/parcel_prop_details.h)|従来の区画／単独配置小物の生成器。住宅小物APIとは別系統|

共通APIは特定の建物ID、house44の4.6×7.4 mという条件、区画コンテキストを参照しない。どこに何を置くか、実際に支持できるかは呼び出す建物側が決める。`bounds()` は元のhouse44で検証済みの保守的な外形であり、形状の各頂点にぴったり接する最小境界箱ではない。

## 座標、原寸、原点

単位はメートル、Yが上。建物の中心をローカルX/Zの原点とし、サンプルとhouse44は +Z が道路／玄関側。`ParcelFootprint::rotation` と小物の `Builder::heading` はラジアン、Asset Builderの `rotation_degrees` は度である。

`Builder` は `RoadRenderMesh& mesh`、`const ParcelFootprint& f`、`double ground`、`P origin`、`size_t parts`、`bool near`、`double heading` を持つ。`P` は `std::array<double,3>`。`f` の寿命はBuilderより長くする。

1. 小物のローカル頂点を `heading` で回す。
2. 建物ローカル座標の `origin` を加える。
3. `f.rotation` でX/Zを回し、`f.center_x/center_z` を加える。
4. Yは `ground + origin[1] + 頂点Y`。

X/Zの回転式は `x'=x*cos(a)-z*sin(a), z'=x*sin(a)+z*cos(a)`。`heading=0` は既存house44と同じ演算順を通る。`f.width/depth` を使って小物を拡縮しない。建物のbindingにscaleがあっても、自転車・宅配箱などは原寸のまま配置位置と余白を再判定し、入らなければ省略する。原点は設置用の基準であって全種類の最下点や中心ではない。

## 小物カタログ

以下は `bounds(Kind)` の `lo` / `hi`（X,Y,Z）、およびその差（X幅×Y高×Z奥行）。`origin={0,0,0}, heading=0` での値。Waterは家とリールの支持面が同じ高さの場合。

|Kind / 内容|lo → hi (m)|保守的な寸法 (m)|原点・向き|
|---|---|---|---|
|`Bicycle` 自転車|(-.88,0,-.23) → (.90,1.10,.23)|1.78×1.10×.46|車輪がXY面、車体長手はX、前輪／籠が+X。下部設置基準|
|`Delivery` 宅配箱|(-.16,0,-.23) → (.16,.70,.236)|.32×.70×.466|底部中央付近、扉が+Z|
|`Umbrella` 傘立て＋傘|(-.10,0,-.10) → (.10,.94,.10)|.20×.94×.20|底部中央、持ち手の曲面はXY面|
|`Water` 蛇口＋ホースリール|(0,.04,-.65) → (.48,.96,.34)|.48×.92×.99|壁面X=0から+Xへ突出、蛇口Z=.22、リールZ=-.35|
|`Laundry` 物干し|(0,1.28,-.76) → (.47,2.12,.76)|.47×.84×1.52|壁面X=0、竿はZ方向、+Xへ突出。原点Yは家の基準高|
|`Pot` 鉢植え|(-.20,0,-.20) → (.20,.67,.20)|.40×.67×.40|底部中央付近、葉の配列は固定|
|`Can` じょうろ|(-.20,0,-.26) → (.25,.43,.23)|.45×.43×.49|底部中央付近、注ぎ口が+X/-Z側|
|`Cleaning` ほうき＋ちり取り|(-.10,0,-.19) → (.11,1.25,.19)|.21×1.25×.38|下部設置基準、クリップが+Xへ届く。壁と床の両方が必要|
|`Outlet` 屋外コンセント|(0,0,-.075) → (.055,.15,.075)|.055×.15×.15|壁面X=0、取付下端付近、+Xへ突出|
|`Key` 物置錠板|(-.025,0,0) → (.025,.055,.010)|.05×.055×.01|取付下端付近、Z=0面から+Zへ突出|

戸を開ける空間、自転車を引き出す空間、窓、室外機の吸排気・保守空間はこの境界箱に含まない。別途、立体の禁止領域と歩行・搬出経路を確保する。回転後は `lo/hi` の2点だけでなく8隅を回して外形を求める。斜め敷地ではワールドの道路・隣地で切った境界も検査する。

## 共通APIで配置する最小例

```cpp
#include "engine/graphics/residential_props.h"
#include <iostream>
namespace rp = metroplex::graphics::residential_props;

int main() {
    metroplex::graphics::RoadRenderMesh mesh;
    metroplex::building::ParcelFootprint frame{20,30,6,5,.37};
    // 支持高さ2 mのデッキと必要な余白を呼び出し側で検証済みとする。
    rp::Builder b{mesh,frame,2.0,{1.6,0,3.05},0,true};
    b.heading=0; // 建物に対する小物自身の向き
    const auto volume=rp::bounds(rp::Kind::Bicycle);
    const auto primitive_count=rp::append(b,rp::Kind::Bicycle,2.0);
    std::cout << primitive_count << " primitives, envelope width "
              << volume.hi[0]-volume.lo[0] << " m\n";
}
```

`append(Builder&, Kind, double support_height, bool clothes=false)` は既存meshの末尾へ追加し、追加した**プリミティブ数**を返す。小物の個数とは異なる。`b.parts` は累積する。`support_height` はWaterのリールを載せる絶対ワールドYで、他の種類では使わない。`clothes` はLaundryのタオル／シャツだけを切り替える。Waterは蛇口を `b.ground` に固定し、リールだけ支持高さへ置き、接続ホースを合わせ、最後に `b.ground` を戻す。

APIは支持、境界、数値の有限性、予算を自動検査しない。事前にそれらを確定してから呼ぶ。地面と家の高さが違うWaterの外形には、元の境界箱と、そのYを `support_height-b.ground` だけ移動した境界箱の和を使う。`origin[1]` は両方へ共通に加わる。

## 別住宅で実行するサンプル

[`examples/residential_props/courtyard_home.h`](../examples/residential_props/courtyard_home.h) は6×5 mの平屋、玄関、窓、屋根、デッキをAssetDocumentで作り、予約済み9×9 mの平坦地へ8種類の小物を配置する。形状はすべて共通 `append` から生成し、小物の幾何はコピーしない。じょうろには小物自身の90度回転も使う。

- `document()` は建物本体。house44のUUIDやplannerを使わない。
- `layout` はこの平屋専用の配置。玄関前のX=[-.65,.65]を空け、右壁X=3に物干しと蛇口を取り付ける。
- `append_props()` は平屋用の選択・LOD処理。Waterのリールは高さ.08 mのデッキ上、壁付き部品は家の基準高に置く。
- `build()` は `build_asset_preview_mesh()` → `transform_asset_preview_mesh()` → `append_props()`。完成した本体と小物を同じmeshへ出力する。

`metroplex_residential_props_tests assets_source [courtyard.obj]` がこのコードを実行し、回転、種、LOD、入口と敷地境界を検査する。OBJ引数を付けると建物と小物の頂点色付きOBJを出力する（最後のケース：中心12,-9、高さ2、回転π、seed44）。このサンプルは平坦地の制作例であり、実ゲームのカタログや全住宅の描画へ自動登録されない。専用の敷地plan、地形検査、予算・キャッシュ接続は実装先の責任。

## house44の配置と支持条件

既存の `townhouse_household::plan()` は幅4.6 m／奥行7.4 mを各±.01 m以内で要求し、建物meshなし、占有footprintなし、`surface_only`、非有限または0以下の `detail_density` では家財を省略する。形状を縮小して帳尻を合わせない。

世帯は保存されたseedの `%3` で固定される。0は自転車・宅配箱・傘、1は洗濯物・水回り・園芸・掃除、2は宅配箱・鉢植えを中心とする。物干し、水回り、物置錠、園芸などの一部は物置の存在が条件。Outletは支持条件を満たせば共通。`append_parcel_life_dressing()` のhouse44経路は `BuildingEntity::variation_seed`、0なら建物IDを使う。毎フレームの時刻、乱数エンジン、表示順をseedにしない。

支持判定を共通形状APIへ移していない。house44には次の実装をそのまま残している。

- 家に属する部品は `townhouse_house_height`。地形sampler使用時にこの高さが未確定なら省略する。
- Pot/Canは個々の地面高。Key/Cleaningは実際の物置の支持高。物置の壁は頂点ごとに地形へ従うため、物置全体と隣の道具支持領域を9×9点で検査し、高低差 **1 mm以下** の場合だけ固定部品を付ける。
- 各小物の境界を5×5点で調べ、元の区画と `ground_boundary` の両方に含まれることを要求する。非有限の高さや高低差35 mm超は除外。
- Pot/Can/Water/Cleaningの剛体支持面は高低差 **1 mm以下**。Cleaningは物置と床の差も1 mm以下。
- Waterの家側とリール側の高さ差は絶対値 **100 mm以下**。超えた場合は蛇口とリールの組全体を省略する。
- samplerなしの場合は `ground_y` を平坦地の基準高として使う。`Placement::lo/hi` は建物ローカルの配置境界であり、絶対Yへ変換する際は `anchor` を足す。Waterの分離支持高には上記の拡張境界が必要。

house44の通路、窓、給湯器、室外機、物置の戸前、駐車・搬出経路は [`townhouse_lot_review.cpp`](../tools/townhouse_lot_review.cpp) で検証する。サンプリング点の間にある極小の段差まで保証する連続衝突判定ではない。

## 材質、LOD、予算、キャッシュ

共通小物は既存の頂点色と `road_flags=0x8000df05U` を使う。`road_profile/road_coordinates/asset_material` は0、`structural_values` は各頂点に0を追加する。新規テクスチャ、シェーダ、draw passは不要。既存meshに追加する前に、その本体分の `structural_values` も頂点数に揃える（Asset Previewの本体はこの任意streamを埋めないため、サンプルでは0で補完する）。閉じた薄い布／葉面の厚さは合計2 mm、車輪・ホースなどは穴のあるリングを維持する。

`Builder::near=true` は近景、falseは簡略形状。house44では `detail_density>=.75` が近景、それより小さい正値が中景。中景はスポーク、ホース巻き数、リング分割、葉などを減らし、外形・設置座標・seedを変えない。遠景は呼び出し側の `surface_only` 等で家財生成を止める。共通 `append` 自体にはFar用の自動省略はない。

既存の `ParcelLifeDressingBudget` と `ParcelLifeDressingCache` は変更しない。通常の予算は無制限、0は追加禁止。`ParcelLifeProductionMaxVertices/Indices/Props` は32,000 / 150,000 / 28という**明示指定用**の値で、常時適用される上限ではない。house44は一時meshへ敷地全体を組み、予算超過ならまとめて採用しない。既存の集計先は `ResidentialDriveway`。`parts` を小物個数とみなして予算を変更しない。

別住宅でも一時meshで予算を確認し、採用時にindicesへ既存頂点数を加えるなど、部分的な切断を避ける。フレームごとの再生成を避けるため、建物・配置・保存seed・LOD・境界・支持高・地形revisionをキャッシュの入力にする。既存キャッシュにはこれらのhouse44用入力が含まれる。新たな建物用配置設定を足す場合は同期／非同期経路とキャッシュキーの両方へ反映する。

## 建物本体、カタログ、直接建設への接続

1. `assets::AssetDocument` に固有ID、`asset_type=Building`、material、objectを作る。growableには用途、密度、level、footprint、road_frontage、許容scaleを設定し、`assets::validate()` で検証する。編集用保存は `save_document()`。外観の変更は不変リビジョンとして公開する。
2. 組み込みを増やす場合は `make_builtin_growable_buildings()` の定義・ID・生成経路を扱う。外部公開物は `PublishedAssetCatalog::publish()` / `load_directory()` と `GrowableBuildingCatalog::append()`。既存IDを別建物へ使い回さない。
3. `GrowableBuildingCatalog::select()` が用途・密度・敷地・seedから選択し、bindingのrevision/scale/offsetを保存する。`fitted_building_occupancy_footprint()` で実際の建物の中心と向きを得る。敷地中心と建物中心は同じとは限らない。
4. その建物だけの小物plannerを設け、地形、入口、開口、設備、余白を検証して共有APIを呼ぶ。小物はAssetDocumentのobjectとして自動保存されるものではないため、カタログへ本体を登録するだけでは追加されない。
5. 現行の通常描画は `async_parcel_dressing.cpp` と `engine/app/main.cpp` の同期経路が `ParcelLifeDressingContext` を構成する。両方から同じ建物別planを使い、支持高は実際のgrounding結果から渡す。house44の `owns_townhouse_lot()` フラグを他棟へ流用しない。
6. 直接建設の正本は [`direct_construction.h`](../engine/building/direct_construction.h)。`direct_building_spec()` が公開済みBuildingメタデータを読み、`direct_building_key()` はUUID:revision、`commit_direct_building()` が配置検証と課金成功後にworldを確定する。UI側に費用や建設可否の別計算を作らない。

一般の直接建設は最小10×12 mの敷地を取り、本体をscale1で配置する。house44は8.2×8.2 m、offset=(-1.15,.4)、保存seed45の完成敷地を持つ。この特例とWindows／日本語化修正は維持する。別住宅の固定小物を出すには上記の建物別描画接続が必要で、共通API追加だけで直接建設の全建物を変えない。

追加の実装例は [Charcoal Piloti House](piloti_house.md)（新規81）。6.2×10.4 mの固有敷地と専用plannerで
共通小物4種類を使用し、自然選択・直接建設・通常／非同期描画へ接続する。house44の完成敷地フラグやIDは流用しない。
この棟も原寸固定の完成敷地として直接建設の最小面積規則に個別対応する。

ユーザー指定の既存4棟更新は [photo_detached_houses.md](photo_detached_houses.md) を参照。
slot 37 / 1 / 38 / 43 の形状更新は同じUUIDのrevision 2、個別配色付きの現行版はrevision 3。4棟更新時は選択件数82を維持した（その後の82/83追加で現在84）。
保存済みrevision 1は旧形状・寸法、revision 2は写真基準の単色を別の互換解決テーブルで保持し、占有済み敷地や保存済みの配色を変更しない。
編集用AssetDocumentのrevisionは従来どおり0で、公開revisionとは区別する。

### 棟ごとに適した配色と出現比率

[4棟の配色実装](photo_detached_palettes.md) は既存の `AssetAppearanceVariant` と
`select_asset_appearance()` を使う。全棟へ同じ5色を等確率で配らず、棟ごとの形・素材に
合う3〜4組と異なる重みを作者が指定する。写真のチャコールを各棟52〜72%で残し、
別の壁色、屋根、窓枠、木部を一組として選ぶ。これは4棟の外観だけで、地区・年代・
所得・高級住宅のシミュレーションは追加しない。後続の旧来街並み2棟は別の追加作業として末尾に案内する。

素材スロットの名前や役割を確認する。黒い塗装を窓枠と室外機のグリルが共有している
場合、建築部分の面だけを同値の専用スロットへ移してから配色を作る。ガラス、発光、
設備、コンクリート、植栽を一括で染めない。形状・UV・テクスチャの物理スケールは保持し、
明るい壁には既存の適切な明色テクスチャを使う。白いロッジアなど識別に重要な部位は固定する。

自然成長は保存された `variation_seed` とUUIDによる既存の重み付き選択を使う。
直接建設は次の建物IDとUUIDから得た非ゼロseedをカード選択時に固定し、合法な配置の
ゴーストと確定後の建物を同じ配色にする。配置待ち中に自然成長が起きても再抽選しない。
保存・undo/redoは既存のseedを保持する。時刻、カメラ、LOD、フレーム乱数は使わない。
公開済みの配色や重みを後から変える場合は新revisionにし、以前の配色も解決可能に残す。

検証では重みの合計・分布、seedと一覧順への安定性、保護素材、Near/Compact/Farの
形状・UV、保存とundo、旧revisionと未変更資産のハッシュを確認する。実際の本番meshを
使った棟別の配色一覧と、同じカメラの複数棟比較を残す。小さい比較街路は全市の配色比率や
地区生成機能の証明ではない。

## 検証コマンドと範囲

Windowsの受け入れ構成は **web-ui-release**。Developer PowerShellからリポジトリ直下で実行する。

```powershell
./build.bat test
ctest --test-dir build/web-ui-release -C Release --output-on-failure -R 'metroplex_(residential_props_tests|townhouse_lot_review|townhouse_theme_review|parcel_life_dressing_tests|direct_construction_tests)$'
New-Item -ItemType Directory -Force out/residential-props
./build/web-ui-release/bin/metroplex_residential_props_tests.exe assets_source out/residential-props/courtyard.obj
```

LinuxでCPU側を確認する場合（CMake/Ninja/GCC等をPATHへ設定済み）:

```sh
cmake --preset web-ui-release
cmake --build build/web-ui-release --target metroplex_residential_props_tests metroplex_townhouse_lot_review metroplex_townhouse_theme_review metroplex_parcel_life_dressing_tests metroplex_direct_construction_tests -j 4
ctest --test-dir build/web-ui-release --output-on-failure -R 'metroplex_(residential_props_tests|townhouse_lot_review|townhouse_theme_review|parcel_life_dressing_tests|direct_construction_tests)$'
mkdir -p out/residential-props
build/web-ui-release/bin/metroplex_residential_props_tests assets_source out/residential-props/courtyard.obj
```

上の正規表現は切り出し時に成功した重点5件と同じ。追加の非同期敷地回帰は `cmake --build build/web-ui-release --target metroplex_parcel_dressing_worker_tests` と `ctest --test-dir build/web-ui-release --output-on-failure -R '^metroplex_parcel_dressing_worker_tests$'` で確認できるが、切り出し時のLinux環境では変更前ヘッダーでも地表数のアサーションに失敗したため、成功5件には含めていない。

新テストは10種類を単独で検査し、近／中景、洗濯物有無、4方向の建物回転×3方向の小物回転、頂点属性の再現性、原寸、境界箱、非退化三角形、追加時のindex補正、Waterの分離支持、別住宅の本体／入口／敷地とLOD省略を確認する。既存 `townhouse_lot_review` は128seed、回転、地形、境界、支持、道路、駐車経路等を検証する。

切り出し時は変更前 `4c4c3d046c8b042663f4326b56f3e659204ad396` のヘッダーと変更後をGCC 14.2で同時にコンパイルし、4回転×4密度×128seed×5地形条件の10,240ケースを比較した。物置は奇数seedであり、偶数seedでなしとする（独立した組合せ軸ではない）。5,946,968頂点のposition/color/road_coordinatesは `memcmp`、整数属性は厳密な等値比較で検証し、**頂点属性はビット単位で一致**した。配置のorigin/lo/hi/anchor/supportは通常の数値比較であり、配置についてのビット一致検査ではない。部品数、indices、structural_valuesも一致した。浮動小数点演算の異なるコンパイラ間のバイト一致を保証するものではない。

この比較は [`scripts/verify_residential_props_equivalence.py`](../scripts/verify_residential_props_equivalence.py) と [`tests/residential_props_equivalence.cpp`](../tests/residential_props_equivalence.cpp) で再実行できる。ローカルGit履歴に上記コミットが必要。スクリプトは `git show` で旧ヘッダーを一時ディレクトリへ取り出し、名前空間だけ変えて現行ヘッダーと比較する。旧実装はリポジトリへ複製せず、作業ツリーのヘッダーも差し替えない。C++20対応のGCC/Clang系コンパイラを使うLinux向けの比較コマンドで、Windows受け入れや通常CTestの代替ではない。

```sh
python3 scripts/verify_residential_props_equivalence.py --cxx g++
```

切り出しコミット `62c1918` のLinux全176件では161件成功、14件失敗、1件未実行。14件は元の `townhouse_household.h` を同じ作業ツリーへ一時的に差し戻し、対象実行ファイルを再ビルドして失敗14件だけを再実行するとすべて再現した。**別のclean checkoutで全基準スイートを実行した結果ではない**。未実行は `metroplex_demo_transfer_executable_validate` で、Linuxビルドツリーにゲーム実行ファイル `bin/metroplex` がなかったため。全176件の実行後には文書だけを追記し、現行ヘッダー復元後にCPUターゲット153件を再ビルド、重点5件を再実行して成功した。復元後・文書追記後の全176件の再実行は行っていない。

資産読込テストにはGit LFSの実画像が必要で、pointerテキストのままでは画像署名検証等に失敗する。テスト失敗は対象名とログを残し、変更前で再現するか切り分ける。

LinuxのCPU検証やOBJはWindows/MSVC受け入れ、WebView2起動、DXC、DX12実画面・影・GPU性能の確認を代替しない。ここで新たなDX12確認済みとは扱わない。`evaluate*.bat`、`check.bat`、ローカルGemini APIはこの手順では実行しない。Pythonを使う補助作業は `python3` で呼ぶ。生成物は `out/` に保存し、削除済みレビュー資料は復元しない。

追加2棟の旧来街並み資産（82 / 83、商業 / 住宅の単一ゲーム用途）は
[older_neighborhood_buildings.md](older_neighborhood_buildings.md) を参照。
既存82棟とその保存revision・配色を保持して末尾追加し、計84棟とする。

<a id="commercial-hybrid-implementation"></a>
## 商店の実装追補：局所商品画像・立体・通路を接続する

2026-10-11追補。これは次の商店にも使う手順であり、商業資産一括更新の許可やWindows検証済みの宣言ではない。

1. 変更前の公開UUID/revision、documentとNear meshのhash、敷地と用途を保存する。新形状は同じUUIDの新revisionへ登録し、旧revisionは元の素材・敷地・選択倍率を含む文書へ解決する。新しい画像キーも版を含め、旧画像の内容を上書きしない。
2. 原寸の床、入口、棚、カウンター、サービス口を先に構成する。客の経路とスタッフの経路は連続した空間として検査し、写真面を除いても経路が成立することを確かめる。開口は周囲の壁・枠へ分解し、全面ボックスで埋めない。
3. 商品画像は箱または台の局所面へ限定する。材質を商品・箱・ガラス・内装・看板・設備で分け、配色variantから商品色、文字、ガラス、設備を保護する。不透明な商品面と透過ガラスを別材質にし、発光で野菜を明るくする代用をしない。
4. UVは画像の向き、縦横比、トリミング範囲を固定する。画像に描かれた箱縁を実際の縁へ二重に重ねない。面を回転させた後の法線、裏面カリング、側面の材質、隣接面との重なりをproduction meshで確認する。床・台・写真面の同一平面重複を避けるための厚みと離隔はメートルで記録する。
5. 商品の実寸表を作り、少量の立体を画像中の品目・大きさへ合わせる。台、箱底、棚、脚、床の支持を順に追い、立体の底と傾斜面の接点を確認する。一般的な果実寸法の仮置きは観測値と混ぜず「制作上の推定」として記録し、最終画像で過大な球に見えないかを判断する。
6. 店内写真は通路から奥へ退いた棚背面等に配置する。店内の床、通路の幅・高さ、扉、主要な棚の奥行きは実メッシュで作る。店外写真の装飾面、店内画像、実立体の床と棚をレビュー画像内で区別する。
7. 共通のpreview/production mesh経路でNear・Compact・Farを出力する。小さな商品立体を減らしても箱、台、支持、庇、看板は用途を読める範囲で残す。構築途中のFar、ゴースト、回転、同期/非同期、配色seedと保存復元を同じ仕様で確認する。
8. 日夜同一カメラの正面、斜め、背面、屋根、低い入口視点を出力する。実画素で画像面の縁、商品寸法、ガラス、内装の奥行き、通路をレビューし、修正後の最終meshから再撮影する。旧版比較も同じ投影・照明・解像度を使う。

材質キーがあるだけでは素材実体の存在を証明しない。`assets_source`の画像と登録表、配布側の素材を照合し、LFS pointerや未取得画像による単色代替は未確認として記録する。参照写真、生成した素材、最終meshのレンダーは別の成果物であり、生成画像を実装後の証拠へ流用しない。

受け入れ構成は `web-ui-release`。関連検査と集約検査は最終変更後に実行し、同条件の基準SHAと失敗名を比較する。旧版の厳密な形状・hash検査は旧revisionを明示して維持し、現在版には新しい経路・寸法・素材・LOD検査を追加する。Linux CPU画像・頂点数はWindows/DX12の見え方やGPU性能の代替ではない。draw call、VRAM、GPU時間が未計測なら「未計測」と書き、CPUメッシュ縮小から性能改善を推定して合格にしない。

### 営業時刻と描画状態の接続

ID8 revision 3の営業時間設定は作者用の共有schedule定義で、プレイヤー向け各店舗編集UIではない。営業状態はゲーム時刻から導出し、保存データに時刻ごとの状態を重複保存しない。旧revisionへ新しい役割タグや営業時間を遡及適用しない。

メッシュには静的な役割とローカル座標を持たせ、商品・支持脚・値札の一群、閉じたシャッター、作業用灯具、看板、防犯灯を区別する。色・深度・影で同じ表示条件を使う。時刻を受け取る既存constant更新と、状態境界の影キャッシュ更新を、CPUのmesh構築・uploadとは別に計測する。日付跨ぎ、境界の直前・一致・直後、時刻ジャンプ、無効値、Near/Compact/Farを検査し、実画素とnative未検証部分を記録する。

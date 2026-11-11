# 成長建物の仕様 JSON

## ??????????

1. ??????????????????????????????????????m????????????????????
2. `arch-*.json` ???? `id`, `name`, `use`, `density`, `level`, `lot_width`, `lot_depth`, `frontage`, `seed` ? `extends` ???????????????
3. `metroplex_asset_cli spec <????>` ????? `dev.bat spec-shot` ??????

`extends` ??ID???ID??????????????????????????????????????????????????????`masses` ? `storeys` ????????????????????????????????????? `min`/`max`, `any`, `chance` ????????ID????????????????????????????`METROPLEX_BUILDING_SPECS_DIR` ??????????????? `archetypes/` ????

| ?ID | ?? | ?? / ?? | ????? ? ? ?? |
|---|---|---|---|
| `wood-kawara` | ????2??? | residential / low | 12.6 ? 13.8 |
| `siding-house` | ????????2? | residential / low | 10 ? 15 |
| `narrow-three` | ??3??? | residential / low | 4.6 ? 7.4 |
| `bungalow` | ?? | residential / low | 15 ? 13 |
| `dual-family` | ????? | residential / low | 14.6 ? 13 |
| `timber-apartment` | ?????? | residential / medium | 9 ? 14 |
| `steel-apartment` | ???????? | residential / medium | 16 ? 16 |
| `rc-apartment` | RC??????? | residential / medium | 20 ? 15 |
| `slab-apartment` | ????????? | residential / high | 20 ? 18 |
| `midrise-apartment` | ???????? | residential / high | 15 ? 14 |
| `pilotis-apartment` | ????????? | residential / high | 20 ? 16 |
| `shop-house` | ?????????? | commercial / low | 10 ? 10 |
| `kanban-shop` | ???? | commercial / low | 4.5 ? 6 |
| `pencil-building` | ???????? | commercial / medium | 16 ? 16 |
| `roadside-shop` | ???????? | commercial / medium | 24 ? 26 |
| `supermarket` | ??????? | commercial / medium | 28 ? 24 |
| `station-retail` | ?????? | commercial / high | 44 ? 36 |
| `family-restaurant` | ????? | commercial / medium | 18 ? 22 |
| `small-office` | ?????? | office / low | 12 ? 14 |
| `ribbon-office` | ????????? | office / medium | 16 ? 18 |
| `podium-office` | ?????????? | office / high | 30 ? 30 |
| `sawtooth-workshop` | ?????????? | industrial / low | 18 ? 18 |
| `warehouse` | ?? | industrial / low | 26 ? 28 |
| `medium-factory` | ????? | industrial / medium | 24 ? 24 |
| `logistics` | ???? | industrial / high | 28 ? 28 |


このフォルダーの UTF-8 JSON は、C++ が `BuildingSpec` に読み込み、決定的な `AssetDocument` を生成するための入力です。1 ファイル 1 棟です。小文字ケバブの enum と下記のキーだけを使ってください。未知キーはエラーです。実在の企業・店舗・商標は使わず、架空名にしてください。年代表現は不要です。

## 座標と基本ルール

単位はメートル、角度は度です。敷地中心が原点、+X が道路に沿った右、+Y が上、+Z が道路側です。敷地は X が `-lot_width/2`〜`lot_width/2`、Z が `-lot_depth/2`〜`lot_depth/2`。各 mass の矩形、屋根の軒、バルコニーは敷地内に収めます。上部のセットバックは `base` を下部の壁高に合わせます。生成物は 512 オブジェクト、4096 配列インスタンス、256 材質、16 外観変種までです。外壁を試生成して数え、B/C のキット用に 128 オブジェクトと 512 インスタンスを予約します。

## トップレベル

| キー | 型・既定値 | 意味 |
|---|---|---|
| `id` | 必須文字列 | 安定した識別子。小文字英数字と `-`、1〜64 バイト。変更すると別建物として扱われる |
| `revision` | 整数、1 | 公開 revision。生成結果を変更してセーブに影響するとき増やす。編集用 document 自体の revision は 0 |
| `name` | 必須文字列 | 表示名、最大 96 UTF-8 バイト |
| `use` | `residential` | `residential`, `commercial`, `office`, `industrial` |
| `density` | `low` | `low`, `medium`, `high` |
| `level` | 1 | 富裕度 1〜3 |
| `lot_width`, `lot_depth` | 10, 15 | 敷地寸法、それぞれ 2〜256 |
| `frontage` | 10 | 接道幅。正で `lot_width` 以下 |
| `seed` | 1 | 符号なし 64 bit 整数。見た目の選択だけに使う |
| `masses` | 必須配列 | 1〜8 個の mass |
| `ground` | `residential` | `residential`, `shop`, `shop-house`, `lobby`, `pilotis`, `loading` |
| `storefront` | オブジェクト | 店舗・入口の仕様。省略可 |
| `attachments` | オブジェクト | 設備の上限・有無。省略可 |
| `variants` | 3 | 外壁・見切り・屋根の色変種数、0〜16 |
| `site` | `default` | `default` は従来の敷地、`landscaped` は用途に応じた舗装・砂利・植栽。戸建てには飛び石・庭木・物置、集合住宅には駐輪屋根も空きに応じて配置する |

## mass

| キー | 型・既定値 | 意味 |
|---|---|---|
| `width`, `depth` | 8, 10 | 外壁の平面寸法、各 2〜256 |
| `x`, `z` | 0, 0 | 敷地中心から mass 中心へのオフセット |
| `base` | 0 | mass の始まる高さ |
| `storeys` | 必須配列 | 下から順番の階グループ、1〜16 個 |
| `roof` | `gable` | `gable`, `hip`, `shed`, `flat`, `flat-parapet`, `sawtooth`, `mansard`, `butterfly` |
| `roof_material` | `kawara` | `kawara`, `slate`, `folded-metal`, `corrugated`, `membrane` |
| `roof_pitch_deg` | 25 | 勾配角 0〜60 |
| `eave` | 0.45 | 軒の出 0〜2。敷地境界内に必要 |
| `span` | 0 | 開口の配置ピッチ。0 は自動（約 3 m）、指定時 1〜20 |
| `podium_storeys` | 0 | mass の下から 0〜2 階を基壇とする |
| `podium_finish`, `podium_color` | 省略 | 基壇の仕上げ・色。storey の `finish`, `color` と同じ値を使い、省略した項目は元の階の指定を使う |
| `crown` | `default` | `default`, `parapet`, `louvres`, `penthouse`。後ろの3つは陸屋根専用、塔屋は幅・奥行き3m以上 |
| `corner_cut` | 0 | 四隅の切り欠き幅。0 または 0.2m 以上、短辺の24%以下 |
| `corner_windows` | false | 切り欠き面を腰壁付き窓にする。`corner_cut` は 0.4m 以上 |
| `terrace_rail` | false | 同じ高さに載る、平面内に収まった上部 mass がある陸屋根の露出端に手すりを付ける |
| `loading_entrances` | 空配列 | 搬入口の列。各要素は `side`（`front`, `back`, `left`, `right`）、面の中心からの `position`（m）、`count`（1〜8）、1口の `width`（m）。間隔は0.25m。`ground: "loading"` の地上 mass のみに指定する |
| `gallery_units` | 0 | `continuous` 片廊下の各階の住戸数。0 は従来の自動配置。1〜16 を指定すると各住戸に扉・表札・メーターボックスを設ける |

## storey

| キー | 型・既定値 | 意味 |
|---|---|---|
| `count` | 1 | 同じ仕様を繰り返す階数、1〜32 |
| `height` | 2.9 | 階高、2〜8 |
| `finish` | `mortar` | `mortar`, `sprayed-plaster`, `fibre-siding`, `metal-siding`, `board`, `ceramic-tile`, `brick`, `exposed-concrete`, `precast`, `curtain` |
| `color` | 空文字 | `ivory`, `cream`, `warm-gray`, `blue-gray`, `charcoal`, `brick`, `white`, `sand` または `#rrggbb`。空文字なら仕上げの既定色 |
| `window` | `sliding` | `sliding`, `sliding-grille`, `fixed`, `ribbon`, `tall`, `small`, `louvre` |
| `window_width`, `window_height` | 1.6, 1.1 | 開口寸法 |
| `sill` | 0.9 | 床から開口下端まで。`sill + window_height` は階高より 0.1 以上小さくする |
| `balcony` | `none` | `none`, `railing`, `solid-parapet`, `perforated-panel`, `continuous`（背面の片廊下） |
| `balcony_depth` | 0.9 | 出幅 0.2〜3 |
| `cornice` | false | 水切り帯を付ける |
| `pilasters` | false | 開口の間の壁に付け柱を付ける |
| `emphasized_mullions` | false | 窓・連窓の方立を太くする |
| `spandrel_color` | 空文字 | 窓下の腰壁帯の色。`color` と同じ書式 |
| `side_tall_windows` | false | 上階の妻側窓を縦長にする |
| `gallery_solid` | false | `continuous` の片廊下を手すり壁にする |
| `highside_ribbon` | false | 側面・背面の高所に連窓を設ける |
| `guard_material` | `default` | `default`, `glass`, `perforated`, `lattice`, `solid`。バルコニーまたは片廊下の手すり材を指定 |
| `tenant_window_text`, `tenant_projecting_text`, `tenant_style` | 空文字 | 各階の窓文字看板と袖看板の文字・スタイル。看板は既存 sign catalog から選び、同一グループの `count` 階に繰り返す |

### 追加指定の最小例

以下はそれぞれ既存 JSON の該当オブジェクトに追加する断片です。看板の文字は架空の名称を使います。

```json
"loading_entrances": [{"side":"right", "position":0, "count":2, "width":2.5}]
```

```json
"gallery_units": 3,
"storeys": [{"count":2, "balcony":"continuous"}]
```

```json
"storeys": [{"count":1, "tenant_window_text":"喫茶", "tenant_projecting_text":"喫茶", "tenant_style":"navy-white"}]
```

```json
"storefront": {"signs":[{"kind":"rooftop", "text":"喫茶", "roof_mass":1}]}
```

`roof_mass` は `masses` 配列の0始まりのインデックスです。省略した場合は従来どおり道路側 mass に取り付けます。

`ribbon` は上階の各面に連続した開口と縦枠を生成します。バルコニー付き上階の道路側は、寸法を省略した場合も掃き出し窓に近い寸法にします。`continuous` は背面の片廊下で、道路側に掃き出し窓、背面に住戸扉と小窓を配置します。敷地には砂利、壁際の犬走りと入口アプローチを生成し、道路側に十分な余地のある住宅以外では駐車面を設けます。

高密度の商業・オフィスでは、上階の側面・背面にも指定した `span` と窓幅を反映し、従来より多くの窓を配置します。連窓にしたい階は `window: "ribbon"` を指定できます。基壇と塔は別の storey グループまたは mass にし、それぞれの `finish` と `color` を指定できます。工場の `metal-siding` は縦筋の金属材になります。敷地の基本面は砂利で、駐車面などはその上に配置します。

## storefront と attachments

`storefront` のキーは `type`（キットで解釈する文字列、例 `glass-sash`, `shutter`）、`bays`（1〜32、既定 1）、`signs`（配列、最大 32）。看板は `{ "kind": "fascia", "text": "Aoba", "style": "navy-mincho" }` の形で、`kind` は `none`, `fascia`, `projecting`, `rooftop`, `noren`, `awning`, `standing`, `enamel`, `wall-lettering`, `lit-box`。看板文字とスタイルは B のアトラスに無ければ汎用表示になります。

`attachments` の `ac_units`, `water_heaters`, `meters` は住宅では省略時に住戸数を目安に自動配置します。住宅以外の省略時は順に 0、0、1 です。`downpipes` は省略時 2 です。明示した個数 0〜32 は「最大個数」です。真偽値 `laundry_poles`, `rooftop_tank`, `rooftop_cooling`, `ducts`, `ladder`, `antenna`, `satellite_dish`, `planters`, `bicycle`, `vending_machine` はすべて既定 false です。実際の配置は空き壁面などに依存します。

追加項目は `loading_shutters`（0〜8、0 は従来の搬入口）、`garden_trees`（0〜2、`landscaped` の戸建てでは 0 も自動で1本）、真偽値 `truck_yard`, `external_stair`, `tank`, `silo`, `cooling_tower`, `pipe_rack`, `garden_shed`, `bicycle_shelter`, `entrance_canopy` です。真偽値の既定はすべて false。搬入口は `ground: "loading"` の正面に、指定数を幅に応じて収めます。工業設備と外階段は industrial 用で、外階段は陸屋根まで届く高さ・余地がある場合に作ります。設備・樹木・物置・駐輪屋根は空き地とオブジェクト予算が足りなければ省略します。`truck_yard` または工業の `landscaped` は正面の駐車面を区画線なしのアスファルトにします。敷地内に正面の余地が必要です。`entrance_canopy` は住宅・ロビーの庇を広げます。

## 良い例

```json
{
  "id": "res-low-example-01", "revision": 1, "name": "Example House",
  "use": "residential", "density": "low", "level": 1,
  "lot_width": 10, "lot_depth": 15, "frontage": 10, "seed": 42,
  "ground": "residential", "variants": 3,
  "masses": [{"width": 7.4, "depth": 9, "roof": "gable", "roof_material": "kawara",
    "storeys": [{"count": 2, "height": 2.9, "finish": "mortar",
      "color": "#d8cfbb", "window": "sliding-grille", "balcony": "none"}]}],
  "attachments": {"ac_units": 1, "water_heaters": 1}
}
```

同じ仕様と seed は同じ生成結果になります。`shop` と `shop-house` は正面 1 階を B のキットに渡し、他の面と上階を外壁ジェネレータが作ります。屋根・店舗・設備の実装がまだ統合されていない worktree では、それらが見えない状態が正常です。

## エラーと対処

エラーには `$.masses[0].storeys[0].window` のような JSON パスを表示します。`unknown key` は綴りか不要なキーを直します。enum はアンダースコアではなく `sliding-grille` のように小文字ケバブを使います。敷地外なら `width`／`depth`／`eave`／`balcony_depth` を小さくするか `x`／`z` を移します。窓が階からはみ出す場合は `sill` または `window_height` を減らします。オブジェクト見積もり超過なら階数や mass 数を減らすか `span` を広げます。JSON にコメント、末尾カンマ、重複キーは使えません。

## 開発時の差し替え

通常は CMake がこのフォルダーの JSON をビルドに埋め込みます。`METROPLEX_BUILDING_SPECS_DIR` に別のフォルダーを指定すると、次回カタログ作成時にそのフォルダーの `.json` を優先して読みます。重複 ID はエラーです。`METROPLEX_GENERATED_BUILDINGS=off|mix|only` でカタログを切り替えます（既定 `only`）。`only` は生成建物がある用途・密度・レベルのセルで旧建物を新規選択から外しますが、保存済み revision は解決できるよう残します。 `only` ではカタログの一覧インデックスが変わります。固定インデックスの既存テストや撮影は `off` を指定するか UUID で参照してください。

## 敷地の詳細指定

`site` は従来の文字列 `"default"` / `"landscaped"` または次のオブジェクトです。

```json
"site": {"kind":"landscaped", "boundary":"cb-decorative", "gate":"right", "carport":true, "street_wall":false}
```

`site.wall_height` sets the decorative block wall body height to `"auto"` (default), `0.9`, `1.0`, `1.2`, `1.4`, or `1.6` metres. Automatic selection uses 20%, 35%, 25%, and 20% respectively. Walls above 1.2 m have inward buttresses where space permits.

`boundary` は `auto`, `none`, `cb-decorative`, `slat-aluminium`, `hedge`, `welded-mesh`、`gate` は `auto`, `left`, `centre`, `right`。`carport` は真偽値で、省略時は敷地に余裕のある戸建てから決定的に選びます。商業・オフィスに `street_wall: true` を指定すると、mass 群を道路際と隣地境界に合わせ、側面の窓を省きます。敷地外にはみ出す正面バルコニーは省きます。

`kind`, `boundary`, `gate` は `{"any":[...]}`、`carport`, `street_wall` は `{"chance":0.6}` の形式でも指定できます。

低密度住宅の mass 群は敷地の側方に約 0.65 m の余地を残すよう横幅を調整します。単独 mass では前後の空きも調整します。住宅の `attachments` に `ac_units`, `water_heaters`, `meters` を省略すると住戸数を目安に自動配置し、明示した数値は従来どおり上限です。いずれも空き壁面と生成予算が不足する場合は配置数が減ります。

## 形の変種と値の幅

`variants_count` は形の変種数（1〜64、既定 1）です。各変種は `seed` と 0 始まりの変種番号から決定され、独立した AssetDocument と UUID を持ちます。0 番の UUID は既存の仕様 ID と同じです。`variants` は各 AssetDocument 内の色の見え方の数であり、形の変種数とは別です。省略した既存仕様の結果は変わりません。検証では各変種を実際に生成します。指定可能な範囲のすべての組み合わせを検査するものではありません。

| 対象 | 幅を指定できるキー | 書式 |
|---|---|---|
| mass | `width`, `depth`, `x`, `z`, `base`, `roof_pitch_deg`, `eave`, `span`, `corner_cut` | 数値範囲 |
| mass | `podium_storeys`, `gallery_units` | 整数範囲 |
| mass | `roof`, `roof_material`, `podium_finish`, `crown` | 選択肢 |
| mass | `podium_color` | 色の選択肢 |
| storey | `count` | 整数範囲 |
| storey | `height`, `window_width`, `window_height`, `sill`, `balcony_depth` | 数値範囲 |
| storey | `finish`, `window`, `balcony`, `guard_material`, `tenant_style` | 選択肢。`balcony` は確率も可 |
| storey | `color`, `spandrel_color` | 色の選択肢 |
| storefront | `bays` | 整数範囲 |
| storefront | `type`, 各 `signs` の `kind`, `style` | 選択肢 |
| attachments | `ac_units`, `water_heaters`, `meters`, `downpipes`, `loading_shutters`, `garden_trees` | 整数範囲 |
| site | `kind`, `boundary`, `gate` | 選択肢 |
| site | `carport`, `street_wall` | 真偽値の確率 `{"chance":0.6}` |

範囲は `{"min":2,"max":3}` のように両端を指定します。整数は両端を含み、実数は範囲内から選びます。選択肢は `{"any":["gable","hip"]}`、重み付きは `{"any":[["gable",3],["hip",1]]}` です。重みは正の数です。色は `{"any":["ivory","sand"]}` または ` ["ivory","sand"]` と書けます。バルコニーは `{"chance":0.6,"value":"railing"}` と書け、外れた場合は `none` になります。各候補は通常の単一値と同じ値を指定します。固定値も引き続き使えます。`id`, `use`, `density`, `level`, `lot_width`, `lot_depth` など上表にないキーは固定値です。

戸建ての例:
```json
{"id":"width-house","name":"House","variants_count":8,"seed":21,
 "masses":[{"width":{"min":7,"max":8},"depth":9,"roof":{"any":[["gable",3],["hip",1]]},
 "storeys":[{"count":2,"height":{"min":2.8,"max":3.1},"color":["ivory","sand"],"window":{"any":["sliding","sliding-grille"]}}]}]}
```

マンションの例:
```json
{"id":"width-apartment","name":"Apartment","variants_count":8,"seed":31,
 "lot_width":16,"lot_depth":20,"frontage":16,
 "masses":[{"width":12,"depth":12,"roof":"flat","storeys":[{"count":{"min":3,"max":4},"finish":{"any":["mortar","ceramic-tile"]},"balcony":{"chance":0.6,"value":"railing"}}]}],
 "attachments":{"ac_units":{"min":1,"max":3}}}
```

商店の例:
```json
{"id":"width-shop","name":"Shop","use":"commercial","ground":"shop","variants_count":6,"seed":41,
 "masses":[{"width":8,"depth":10,"roof":{"any":["gable","hip"]},"storeys":[{"count":2,"window":{"any":["sliding","tall"]}}]}],
 "storefront":{"type":{"any":["glass-sash","shutter"]},"signs":[{"kind":"fascia","text":"Aoba","style":{"any":["navy-mincho","red-gothic"]}}]}}
```

## 仕様の撮影

`dev.bat spec-shot path/to/spec.json [path/to/another.json ...] --band 0 --hour 12` で再ビルドせず実レンダラーで撮影します。`out/spec_shots/<id>/` に4方向の PNG と `sheet.png` を出力します。`--view fence,entrance` のように方向を1つまたはカンマ区切りで指定できます（`front`, `rear`, `top`, `street`, `fence`, `entrance`）。省略時は従来の4方向です。`fence` は道路側の塀、`entrance` は玄関・門柱付近を撮ります。塀がない場合は道路側の敷地境界を基準にします。`--shape N` は0始まりで `variants_count` 未満の形の変種を指定し、`--variants` は別途色変種も撮影します。基本画像の出力名は `<view>.png` です。

### Site life details

`site.life` accepts `none`, `light`, `normal` (default), or `rich`. Houses target 0, 1-2, 3-4, or 4-5 kinds respectively; details are omitted when space or budget is insufficient. Apartments use bicycles and refuse bins. Weighted choices such as `{"any":[["normal",3],["rich",1],["light",2]]}` are supported. `none` adds no life details.

## Object budget classes

`budget` defaults to `standard` (512 objects). `tower` allows 768 objects and is restricted to high-density, level 3 residential or office specifications with a tower facade. Both classes retain the 4096 expanded-instance limit and reserve 128 objects and 512 instances for kits. Existing specifications without `budget` remain standard.


### Apartment extensions

- Storey `gallery_front` (boolean, default `false`) moves a `continuous` gallery to the front (+Z); `gallery_units` places its doors on that side. `guard_material` selects the existing glass, lattice, or solid guard. `gallery_pillar_spacing` (0 to disable, otherwise 1?20 m) and `gallery_pillar_width` (0.04?0.5 m, default 0.1) add steel columns along the gallery. The ground floor remains governed by `ground`.
- Storey `balcony_boxes` is an opt-in object with `pitch` (1.6?4 m, default 2.4) and `depth` (0.2?2 m, default 1). It requires a non-continuous `balcony`; front openings and projecting slabs repeat across the facade. Use `guard_material` for glass or solid panels; other settings use metal rails. `ac_units` and `laundry_pole` are probabilities from 0 to 1 (default 0) for deterministic near-LOD details; `divider_color` adds a colored partition. The slab and guard arrays are visible at mid LOD and rail uprights at near LOD. The lot must include the projection.
- Storey `finish` and mass `podium_finish` also accept `standing-seam` (arrayed vertical metal ribs) and `cedar` (wood-colored wall material). `color` can override either tint.
- Mass `eave` accepts 0?2.5 m; the roof must still fit within the lot.

```json
{"gallery_units":4, "storeys":[{"count":1}, {"count":2, "balcony":"continuous", "gallery_front":true, "gallery_pillar_spacing":3, "gallery_pillar_width":0.1, "guard_material":"glass"}]}
```

```json
{"storeys":[{"count":1}, {"count":4, "balcony":"railing", "guard_material":"lattice", "balcony_boxes":{"pitch":2.4, "depth":1.0, "ac_units":0.7, "laundry_pole":0.4, "divider_color":"blue-gray"}}]}
```

These options share the standard 512 object / 4096 instance budget. Facade validation reserves 128 objects and 512 instances for the other kits. Individual openings and rail upright groups cost objects; long facades with small pitch can exceed the budget and must be validated.

### Additional apartment options

- `ground: "open-gallery"` retains residential ground-floor walls and openings. When the upper continuous front gallery specifies `gallery_pillar_spacing`, its columns extend to the base of that mass. Provide enough lot depth for the gallery.
- `balcony_boxes.slab: "none"` omits the individual floor slabs; the default `"individual"` retains the existing array of separate slabs. Guards remain separate per opening.
- `finish: "sprayed-plaster"` with an explicit `color` uses an untextured material, so the specified color is not multiplied by the default plaster texture. Explicit `tower_textures.wall` still takes precedence. Omitting `color` preserves the previous material. Lighting and weathering still affect the rendered result.
- `attachments.outer_stair` accepts `side` (`front`, `back`, `left`, `right`), `width` (0.6?2 m), `floors` (currently 2), `material` (`steel`), and `rail_height` (0.7?1.5 m). The straight flight uses the ground-floor height and is omitted when the facade or lot cannot accommodate it or the remaining object budget is insufficient.

```json
{"ground":"open-gallery", "attachments":{"outer_stair":{"side":"left","width":1.0,"floors":2,"material":"steel","rail_height":1.0}}}
```

```json
{"storeys":[{"finish":"sprayed-plaster","color":"#e8e8e3","balcony":"railing","balcony_boxes":{"pitch":2.2,"depth":0.6,"slab":"none"}}]}
```

These options use the existing 512 object / 4096 instance limits. The stair consumes approximately 25 objects per flight at a 3 m floor height; its details use mid LOD.

Roof equipment options under `attachments` are `water_tanks` (0?3 white cylindrical tanks on supports), `perforated_screen` (boolean stair penthouse with a perforated facade), `roof_sign_box` (boolean penthouse with a blank sign), and `roof_fence` (`kind`: `mesh`, `rail`, or `parapet`; `height`: 0.5?3 m). These apply to the highest eligible flat roof, use mid LOD, and require sufficient roof space and object budget. The screen and sign share one penthouse. Existing automatic equipment can overlap these requested elements; inspect the result when combining them.

```json
{"attachments":{"water_tanks":2,"perforated_screen":true,"roof_fence":{"kind":"mesh","height":2.0}}}
```

Mass `roof_material: "metal-dark"` gives a dark untextured metal roof with a wood-colored soffit; use with `roof: "hip"` or `"shed"` and `eave` up to 2.5 m. The projection must fit inside the lot.

### Gallery and balcony controls

`balcony_boxes.width` specifies an individual balcony width in metres (1.6 to 3.4, no greater than `pitch`). Omit it for the previous automatic width. `depth` controls projection. For a continuous gallery, `divider_pitch` (1.6 to 4 m) and `divider_color` together add full-depth partitions. `gallery_pillar_color` and `gallery_guard_color` accept palette IDs or `#rrggbb`; omitted colors retain their previous defaults. Explicit `guard_material: "lattice"` keeps the uprights at mid LOD.

```json
{"storeys":[{"count":5,"balcony":"continuous","gallery_front":true,"balcony_depth":1.2,"guard_material":"lattice","gallery_pillar_spacing":3,"gallery_pillar_color":"#4a3a32","gallery_guard_color":"#aab0ad","divider_pitch":3.6,"divider_color":"#789c9a"}]}
```

```json
{"storeys":[{"count":4,"balcony":"railing","guard_material":"lattice","balcony_boxes":{"pitch":3.6,"width":3.4,"depth":1.0}}]}
```

Dividers are one repeated object per storey group; lattice uprights use array instances and can increase the expanded-instance count. The standard 512-object / 4096-instance limits and facade reservations still apply. Validate each complete specification, especially long, high blocks.

### Danchi court

`site: "danchi-court"` selects brick-red paving, a lawn strip, a bicycle shelter and a slide. An object form allows `paving` (`brick-red`, `asphalt`, `paving-grey`), `grass_ratio` (0 to 1, proportion of the entire lot), `bicycles` (0 to 20), and boolean `shelter` and `slide`. Defaults are 0.25, 10, true and true. The lawn is a rectangular strip along the rear of the lot; buildings can cover it. Props require unobstructed space and available attachment budget and may be omitted. Use existing `boundary: "hedge"` and `attachments.garden_trees` for planting.

```json
{"site":{"kind":"danchi-court","paving":"brick-red","grass_ratio":0.3,"bicycles":10,"shelter":true,"slide":true,"boundary":"hedge"},"attachments":{"garden_trees":2}}
```

Storey `window_sill_rail: true` adds a shallow ledge and vertical rail below each upper front window when at least 0.36 m of setback is available. Use `window_width`, `window_height` and `sill` to set the opening dimensions, for example `"window_width":1.2, "window_height":1.6, "sill":0.8`. These rails consume three objects per opening group and repeated instances per floor.

`attachments.entrance_arch: true` replaces the standard entrance canopy with a shallow segmented arch when there is sufficient frontage and setback. The standard small flat canopy remains available without the key. The arch adds up to seven objects.

`rail_frame_color` on a storey sets the metal rail and uprights of ordinary and box balconies to a palette ID or `#rrggbb`. It takes precedence over `gallery_guard_color` for ordinary balcony metal; omitted preserves the previous color. Tower facades use their separate guard path and do not use this key.

### Window details

Storey options are opt-in objects. `window_frame` accepts `width` (0.05–0.14 m, default 0.05), `color`, and `depth` (0.08–0.20 m, default 0.11). It recesses the glass and makes the frame visible at mid LOD. `window_surround` accepts `width` (0.02–0.30 m, default 0.08) and `color`; it adds four surface bands. `window_grille` accepts `kind` (`bars` or `lattice`), `spacing` (0.1–1 m), `width` (0.03–0.05 m), and `color`. `window_shutter` accepts `kind` (`louver` or `storm`), `color`, and `open` (0–1 probability, default 1); its selection is deterministic per opening group. `window_header` accepts `depth` (0.05–0.5 m) and `color`. Colors accept palette IDs or `#rrggbb`. These details use mid LOD and consume the existing object and expanded-instance budgets. Legacy windows are unchanged when options are omitted. Tower facades currently support frames and vertical bars on their long faces; their other options are not applied.

### Apartment roof and wall details

Mass `roof_ridge` accepts `long` or `short` for a gable roof; hip roofs support `long` only. Omission retains the legacy orientation. `roof_edge_band` on a flat roof accepts `color` and `depth` (0.05 to 1 m), with a 0.15 m high perimeter band. `wall_sign` accepts `side` (`front`, `back`, `left`, `right`), `width`, `height`, and `color` for a blank surface panel. Storey `window_sill_wall` accepts `width_extra` (0 to 1 m), `depth` (0.05 to 0.5 m), and `color`, adding a wall below upper front windows. Colors use `#rrggbb`. These details consume the existing object and instance budgets.

Storey `standing_seam_width` (0.025 to 0.1 m) opts into thicker standing-seam ribs on the window-height wall piers, to conserve objects. Omission preserves the previous ribs.

For a gable with `roof_ridge`, `eave_gable` optionally sets the overhang at the gable ends (0 to 2.5 m); it defaults to `eave`, which controls the sloping eaves. The roof must fit inside the lot.


### Balcony side enclosure

Storey `balcony_side` is opt-in: `kind` is `none` (default, preserving legacy geometry), `wall`, or `rail`; `height` is 1.1?2.4 m (default 1.1), and `color` accepts a palette ID or `#rrggbb`. It encloses both sides of each box balcony or both ends of a continuous gallery. The panels and rail returns use near LOD. Continuous `divider_height` sets the floor-to-top height of the rectangular full-depth divider (1.1?2.2 m, default 1.5); `divider_pitch` and `divider_color` remain required together. Dividers use near LOD. Tower balconies also accept `kind: "wall"` for end walls; their existing guard returns and partitions otherwise use the tower facade path.

`balcony_boxes.rail_kind` may be `solid`, `glass`, or `lattice`. Lattice adds a 0.64 m front parapet below the metal railing; omitting the key preserves the existing `guard_material` behavior. New sides are repeated across balconies and floors within the existing object and instance limits.

### Explicit shape variants

`shapes` optionally provides one override object per `variants_count`, in variant order. Each object may override `lot_width`, `lot_depth`, `frontage`, `masses`, and `site`; arrays such as `masses` replace the shared array, while site fields merge with the shared site. All resolved shapes are validated and generated independently. This allows different lot sizes without changing a specification's use, density, or identity.

```json
{"variants_count":2,"lot_width":8,"lot_depth":12,"frontage":8,"masses":[{"width":6,"depth":6,"storeys":[{}]}],"shapes":[{}, {"lot_width":11,"lot_depth":15,"frontage":11,"masses":[{"width":8,"depth":7,"storeys":[{}]}]}]}
```

Storey `siding_seams: true` opts fibre siding into untextured explicit wall color and horizontal joints 0.03 m high at 0.45 m spacing, clipped around openings. Joints use mid LOD and consume objects per wall section. `attachments.porch_column: true` adds a 0.15 m column and a 1.2 m deep, 0.15 m thick residential entrance canopy, with steps when space permits. Both default to false.


`attachments.house_details: true` opts a low-density house into fixed spec mass placement, a 3 m by 1.2 m pitched porch, a clipped entrance accent, and a white gate pillar. When `site.carport` is true, a 2.5 m by 5.4 m side carport is placed on the left if the mass leaves at least 2.6 m to the left lot edge and lot depth is at least 5.5 m; otherwise it is omitted. Provide roof and porch setbacks within the lot. The option uses the standard object budget.


`house_details` uses a wall-colored gable, three front windows per floor, a centered 3.2 m balcony, lawn and a 1.2 m concrete approach. With `cb-decorative` it creates a 0.9 m plaster wall and planting strip. A side carport needs 2.6 m clearance and uses a 2.5 m wide, 0.12 m thick dark aluminium roof. The 0.9 m wall height can also be specified with `site.wall_height`.


`site.yard: "detached"` opts `house_details` houses into a soil and gravel lot with a rectangular edged lawn, planting, a symbol tree, approach joints and concrete-block boundary joints. Parking joints and a driveway curb appear when parking fits. These details use mid LOD; omission retains the legacy yard. The layout adapts to available space, so narrow lots may have reduced planting or side paths.

# Metroplex 3Dモデル台帳

> 基準日: 2026-09-05 / 対象: Demo 1の現行ワークツリー / 合計: 141件

## 対象範囲と判定基準

Metroplex Demo 1で使うモデル実体とプロシージャル描画系を中心に、比較対象となるメタデータ／検証fixtureまで棚卸しした台帳です。成長建物、汎用フォールバック建物、公共施設、インフラ施設、Asset Builderプロジェクト、MTX建物メタデータ、OBJ検証モデル、鉄道、道路・交差点、および33種すべての`ParcelLifePropFamily`を収録しています。回転・LOD・色違い・自動生成された個々の配置物は別件に数えず、同じ生成系は1モデルファミリーとしてまとめています。

「改修済みか」はモデル／生成メッシュの品質を主に判定します。ただし、この列だけで通常プレイから建設・表示できるとはみなさず、同じ行の「実ゲーム使用状況」と末尾の「残件・接続上の注意」を必ず合わせて読みます。

- **はい** — 現行の品質改修が完了し、実DX12画像または生成された実メッシュの個別検査で確認済みのもの。通常プレイへの接続済みを単独で保証する判定ではありません。
- **一部** — 品質改修が一部分に留まり、追加改修を要するもの。
- **いいえ** — 対象となる実モデルが未改修のもの。
- **対象外** — 3Dモデルではないメタデータ、または実ゲームで未使用の検証fixture。

| 判定 | 件数 |
|---|---:|
| はい | 133 |
| 一部 | 0 |
| いいえ | 0 |
| 対象外 | 8 |
| **合計** | **141** |

写真は原則として`build/web-ui-release`の現行DX12描画から固定保存したものです。成長建物の標準撮影は8ページへ拡張し、G01〜G43を全件収録しました。区画小物だけは、実メッシュを1 familyずつ分離して検査できる決定論的ソフトウェア投影を証拠画像にしています。主要カテゴリの全体像は次の画像で確認できます。

通常ゲームへの接続も別途検証しています。成長建物の本体を実際に生成できたIDだけへ区画小物を付けるため、メッシュ上限や地形条件で本体が棄却された空き地へ駐車場・庭だけが残ることはありません。公共施設とゲーム内インフラ施設は、回転した敷地全面の編集済み地形を調べ、最も高い地点へ剛体の建物を据えて高低差を基礎で吸収します。また、ゲーム内インフラ施設の配置姿勢と鉄道車両の位置・停車・進行状態はSave/Load対象です。

![成長建物一覧](model_catalog/images/growable_contact_sheet.jpg)
![フォールバック建物23種](model_catalog/images/fallback_buildings_23_labeled.png)
![公共施設一覧](model_catalog/images/civic_contact_sheet.jpg)
![インフラ施設一覧](model_catalog/images/utility_contact_sheet.jpg)
![交通モデル一覧](model_catalog/images/transport_contact_sheet.jpg)
![道路モデル一覧](model_catalog/images/road_catalog_overview.jpg)
![区画小物33種](model_catalog/images/parcel_life_props_33.png)
![Asset Builder追加インフラ6種](model_catalog/images/asset_utilities_6_labeled.jpg)

## 台帳の更新方法

1. `engine/assets`、`engine/graphics`、`engine/rail`、`engine/transport`、`assets_source`で識別子と実装経路を確認する。
2. 必須構成の`build/web-ui-release`をビルドし、該当する決定論的レンダラーテストを実行する。
3. 不足する近景写真を撮影し、`docs/model_catalog/images`の対応画像だけを差し替え、写真リンクと判定を更新する。
4. ゲーム接続状況や残件を末尾の一覧へ追記する。

## 成長建物（Growable）— 43件

43件すべてが`make_builtin_growable_buildings()`で生成され、実ゲームの成長建物カタログへ登録されています。`G01`はdefinition index 0で、安定したAssetRevision UUIDは`0x47524F5741424C45 + index`から生成されます。

| 日本語名 | 改修済みか | 現状の写真 | 識別子 / 英名 | 実ゲーム使用状況 | 備考 |
|---|---|---|---|---|---|
| 楓の戸建て | はい | [page 01](model_catalog/images/growable_page_01.jpg) | G01 / Maple Detached | 使用中 | 低密度住宅 |
| 杉のコテージ | はい | [page 01](model_catalog/images/growable_page_01.jpg) | G02 / Cedar Cottage | 使用中 | 低密度住宅 |
| 水路沿い連棟住宅 | はい | [page 01](model_catalog/images/growable_page_01.jpg) | G03 / Canal Row House | 使用中 | 低密度住宅 |
| 桜の低層集合住宅 | はい | [page 01](model_catalog/images/growable_page_01.jpg) | G04 / Sakura Walkup | 使用中 | 中密度住宅 |
| 川辺の集合住宅 | はい | [page 01](model_catalog/images/growable_page_01.jpg) | G05 / Riverside Flats | 使用中 | 中密度住宅 |
| 中庭集合住宅 | はい | [page 01](model_catalog/images/growable_page_01.jpg) | G06 / Garden Court | 使用中 | 中密度住宅 |
| メトロレジデンス | はい | [page 02](model_catalog/images/growable_page_02.jpg) | G07 / Metro Residence | 使用中 | 高密度住宅 |
| スカイライン集合住宅 | はい | [page 02](model_catalog/images/growable_page_02.jpg) | G08 / Skyline Apartments | 使用中 | 高密度住宅 |
| 角地食料品店 | はい | [page 02](model_catalog/images/growable_page_02.jpg) | G09 / Corner Grocery | 使用中 | 低密度商業 |
| 近隣カフェ | はい | [page 02](model_catalog/images/growable_page_02.jpg) | G10 / Neighborhood Cafe | 使用中 | 低密度商業 |
| 市場アーケード | はい | [page 02](model_catalog/images/growable_page_02.jpg) | G11 / Market Arcade | 使用中 | 低密度商業 |
| 中央商店街 | はい | [page 02](model_catalog/images/growable_page_02.jpg) | G12 / Central Shops | 使用中 | 中密度商業 |
| 駅前モール | はい | [page 02](model_catalog/images/growable_page_02.jpg) | G13 / Station Mall | 使用中 | 中密度商業 |
| 商業プラザ | はい | [page 03](model_catalog/images/growable_page_03.jpg) | G14 / Commerce Plaza | 使用中 | 高密度商業 |
| 大型百貨店 | はい | [page 03](model_catalog/images/growable_page_03.jpg) | G15 / Grand Department | 使用中 | 高密度商業 |
| 修理工房 | はい | [page 03](model_catalog/images/growable_page_03.jpg) | G16 / Repair Workshop | 使用中 | 低密度工業 |
| 軽加工場 | はい | [page 03](model_catalog/images/growable_page_03.jpg) | G17 / Light Fabrication | 使用中 | 低密度工業 |
| 地域倉庫 | はい | [page 03](model_catalog/images/growable_page_03.jpg) | G18 / Local Warehouse | 使用中 | 低密度工業 |
| 組立工場 | はい | [page 04](model_catalog/images/growable_page_04.jpg) | G19 / Assembly Works | 使用中 | 中密度工業 |
| 貨物処理施設 | はい | [page 04](model_catalog/images/growable_page_04.jpg) | G20 / Freight Processing | 使用中 | 中密度工業 |
| メトロ鋳造所 | はい | [page 04](model_catalog/images/growable_page_04.jpg) | G21 / Metro Foundry | 使用中 | 高密度工業 |
| 自動化工場 | はい | [page 04](model_catalog/images/growable_page_04.jpg) | G22 / Automated Plant | 使用中 | 高密度工業 |
| スタートアップ工房 | はい | [page 04](model_catalog/images/growable_page_04.jpg) | G23 / Startup Studio | 使用中 | 低密度オフィス |
| 公共会計事務所 | はい | [page 04](model_catalog/images/growable_page_04.jpg) | G24 / Civic Accountants | 使用中 | 低密度オフィス |
| デザイン事務所 | はい | [page 04](model_catalog/images/growable_page_04.jpg) | G25 / Design House | 使用中 | 低密度オフィス |
| メトロビジネスセンター | はい | [page 05](model_catalog/images/growable_page_05.jpg) | G26 / Metro Business Center | 使用中 | 中密度オフィス |
| 港湾オフィス | はい | [page 05](model_catalog/images/growable_page_05.jpg) | G27 / Harbor Offices | 使用中 | 中密度オフィス |
| 三日月テック | はい | [page 05](model_catalog/images/growable_page_05.jpg) | G28 / Crescent Tech | 使用中 | 中密度オフィス |
| メトロプレックス塔 | はい | [page 05](model_catalog/images/growable_page_05.jpg) | G29 / Metroplex Tower | 使用中 | 高密度オフィス |
| オーロラコーポレート | はい | [page 05](model_catalog/images/growable_page_05.jpg) | G30 / Aurora Corporate | 使用中 | 高密度オフィス |
| テラス集合住宅 | はい | [page 06](model_catalog/images/growable_page_06.jpg) | G31 / Terrace Residence | 使用中 | 高密度住宅 |
| ツインコート住宅 | はい | [page 06](model_catalog/images/growable_page_06.jpg) | G32 / Twin Court | 使用中 | 高密度住宅 |
| 鉄道ギャラリア | はい | [page 06](model_catalog/images/growable_page_06.jpg) | G33 / Railway Galleria | 使用中 | 高密度商業 |
| 市場タワー | はい | [page 06](model_catalog/images/growable_page_06.jpg) | G34 / Civic Market Tower | 使用中 | 高密度商業 |
| 公共段状オフィス | はい | [page 06](model_catalog/images/growable_page_06.jpg) | G35 / Civic Step Offices | 使用中 | 高密度オフィス |
| ゲートウェイツインオフィス | はい | [page 06](model_catalog/images/growable_page_06.jpg) | G36 / Gateway Twin Offices | 使用中 | 高密度オフィス |
| 町家店舗住宅 | はい | [page 07](model_catalog/images/growable_page_07.jpg) | G37 / Machiya Shop House | 使用中 | 低密度住宅 |
| 小型寄棟住宅 | はい | [page 07](model_catalog/images/growable_page_07.jpg) | G38 / Compact Hipped House | 使用中 | 低密度住宅 |
| 狭小片流れ住宅 | はい | [page 07](model_catalog/images/growable_page_07.jpg) | G39 / Narrow Mono House | 使用中 | 低密度住宅 |
| 角地パサージュ | はい | [page 07](model_catalog/images/growable_page_07.jpg) | G40 / Corner Passage | 使用中 | 中密度商業 |
| 路地中庭集合住宅 | はい | [page 07](model_catalog/images/growable_page_07.jpg) | G41 / Alley Court Flats | 使用中 | 中密度住宅 |
| テラス商業施設 | はい | [page 07](model_catalog/images/growable_page_07.jpg) | G42 / Terrace Exchange | 使用中 | 中密度商業 |
| 分割アトリウムオフィス | はい | [page 08](model_catalog/images/growable_page_08.jpg) | G43 / Split Atrium Offices | 使用中 | 中密度オフィス |

## 汎用フォールバック建物 — 23件

固有の成長建物が割り当てられなかった区画に使われるプロシージャル・フォールバックです。通常の開発・再開発は用途／密度に適合する候補と決定論的seedから選択し、23 archetypeすべてへ到達できることをゲーム経路の回帰テストで確認しています。ローカル`+Z`を道路正面へ統一し、入口・店頭・壁面設備が背面へ回らないようにしました。カメラ距離を受け取らない投影経路では密度をLODの代用にせずNearを使用し、各archetypeにはNear / Medium / Far 3LODを保持しています。L字／段状／ツインブロックの屋根・露出テラスを実形状どおりに分割し、瓦・金属屋根・ソーラーパネル・壁面設備の材質分類も修正しました。ラベル付きDX12一覧で23種を個別確認済みです。

| 日本語名 | 改修済みか | 現状の写真 | 識別子 / 英名 | 実ゲーム使用状況 | 備考 |
|---|---|---|---|---|---|
| 戸建て | はい | [23種個別](model_catalog/images/fallback_buildings_23_labeled.png) | 1 / detached | fallback使用中 | 切妻屋根、玄関庇、住宅外壁 |
| 連棟住宅 | はい | [23種個別](model_catalog/images/fallback_buildings_23_labeled.png) | 2 / row_house | fallback使用中 | 連続棟、住戸分節、反復窓 |
| 低層集合住宅 | はい | [23種個別](model_catalog/images/fallback_buildings_23_labeled.png) | 3 / walkup | fallback使用中 | 低層マス、外廊下・バルコニー |
| 集合住宅タワー | はい | [23種個別](model_catalog/images/fallback_buildings_23_labeled.png) | 4 / apartment_tower | fallback使用中 | 塔状マス、屋上設備、縦窓帯 |
| 切妻低層住宅 | はい | [23種個別](model_catalog/images/fallback_buildings_23_labeled.png) | 5 / low_residential_pitched | fallback使用中 | 深い軒の切妻屋根、玄関 |
| バルコニー中層住宅 | はい | [23種個別](model_catalog/images/fallback_buildings_23_labeled.png) | 6 / mid_residential_balcony | fallback使用中 | 中層住棟、連続バルコニー |
| 基壇付き高層住宅 | はい | [23種個別](model_catalog/images/fallback_buildings_23_labeled.png) | 7 / high_residential_podium | fallback使用中 | 基壇・塔の段差、屋上設備 |
| 小規模店舗 | はい | [23種個別](model_catalog/images/fallback_buildings_23_labeled.png) | 10 / small_shop | fallback使用中 | 店頭窓、庇、看板 |
| 小規模オフィス | はい | [23種個別](model_catalog/images/fallback_buildings_23_labeled.png) | 11 / small_office | fallback使用中 | 玄関、窓グリッド、陸屋根 |
| 商業ブロック | はい | [23種個別](model_catalog/images/fallback_buildings_23_labeled.png) | 12 / commercial_block | fallback使用中 | 大型商業マス、店頭帯、屋上設備 |
| オフィスタワー | はい | [23種個別](model_catalog/images/fallback_buildings_23_labeled.png) | 13 / office_tower | fallback使用中 | 高層比率、縦横窓、頂部処理 |
| 商住街区店舗 | はい | [23種個別](model_catalog/images/fallback_buildings_23_labeled.png) | 14 / mixed_street_retail | fallback使用中 | 店舗基壇、住宅上層、庇 |
| 低層オフィス | はい | [23種個別](model_catalog/images/fallback_buildings_23_labeled.png) | 40 / office_lowrise | fallback使用中 | 低層執務棟、玄関キャノピー |
| 中層オフィス | はい | [23種個別](model_catalog/images/fallback_buildings_23_labeled.png) | 41 / office_midrise | fallback使用中 | 中層セットバック、外壁分節 |
| グリッド高層オフィス | はい | [23種個別](model_catalog/images/fallback_buildings_23_labeled.png) | 42 / office_tower_grid | fallback使用中 | 格子外装、塔頂、設備 |
| 工房 | はい | [23種個別](model_catalog/images/fallback_buildings_23_labeled.png) | 20 / workshop | fallback使用中 | 工房マス、金属屋根、排気設備 |
| 倉庫 | はい | [23種個別](model_catalog/images/fallback_buildings_23_labeled.png) | 21 / warehouse | fallback使用中 | 長大屋根、搬入口、庇 |
| 工場シェッド | はい | [23種個別](model_catalog/images/fallback_buildings_23_labeled.png) | 22 / factory_shed | fallback使用中 | 工場ベイ、換気・煙突設備 |
| 物流施設 | はい | [23種個別](model_catalog/images/fallback_buildings_23_labeled.png) | 23 / logistics_facility | fallback使用中 | 荷捌き面、ドック、長庇 |
| 商住店舗住宅 | はい | [23種個別](model_catalog/images/fallback_buildings_23_labeled.png) | 30 / mixed_shop_house | fallback使用中 | 店頭階、住宅階、屋根分離 |
| 商住中層 | はい | [23種個別](model_catalog/images/fallback_buildings_23_labeled.png) | 31 / mixed_midrise | fallback使用中 | 商業基部、住宅窓・バルコニー |
| 商住基壇タワー | はい | [23種個別](model_catalog/images/fallback_buildings_23_labeled.png) | 32 / mixed_podium_tower | fallback使用中 | 商業基壇、住宅塔、屋上設備 |
| 公共市場ホール | はい | [23種個別](model_catalog/images/fallback_buildings_23_labeled.png) | 33 / civic_market_hall | fallback使用中 | 大屋根、市場入口、サービス設備 |

## 公共施設 — 4件

| 日本語名 | 改修済みか | 現状の写真 | 識別子 / 英名 | 実ゲーム使用状況 | 備考 |
|---|---|---|---|---|---|
| 消防署 | はい | [消防](model_catalog/images/civic_fire.jpg) | C01 / Fire | 使用中 | 3連車庫、2階詰所、訓練塔、出動レーン、個別夜間点灯 |
| 警察署 | はい | [警察](model_catalog/images/civic_police.jpg) | C02 / Police | 使用中 | 3階庁舎、受付、幾何学徽章、パトカー、通信設備、個別夜間点灯 |
| 診療所・病院 | はい | [医療](model_catalog/images/civic_healthcare.jpg) | C03 / Healthcare | 使用中 | 3階病棟、外来・救急入口、医療十字、屋上設備、個別夜間点灯 |
| 小学校 | はい | [小学校](model_catalog/images/civic_education.jpg) | C04 / Education | 使用中 | authored material、窓帯、屋根、設備、植栽、夜間点灯 |

## ゲーム内インフラ施設 — 8件

| 日本語名 | 改修済みか | 現状の写真 | 識別子 / 英名 | 実ゲーム使用状況 | 備考 |
|---|---|---|---|---|---|
| 配水塔・上水施設 | はい | [上水](model_catalog/images/utility_water.jpg) | U01 / WaterPlant | 配置・描画中 | 槽、支柱ブレース、配管、梯子、ポンプ小屋 |
| 下水処理場 | はい | [下水](model_catalog/images/utility_sewage.jpg) | U02 / SewagePlant | 配置・描画中 | 水面付き沈殿池、曝気槽、歩廊、管理棟 |
| 石油火力発電所 | はい | [電力](model_catalog/images/utility_power.jpg) | U03 / OilPowerPlant | 配置・描画中 | 防油堤、タンク、配管、発電棟、煙突、変電設備 |
| 最終処分場 | はい | [埋立地](model_catalog/images/utility_landfill.jpg) | U04 / Landfill | 視覚のみ | 廃棄物シミュレーション/UI未接続 |
| ごみ焼却施設 | はい | [焼却炉](model_catalog/images/utility_incinerator.jpg) | U05 / WasteIncinerator | 視覚のみ | 廃棄物シミュレーション/UI未接続 |
| メガソーラー | はい | —（DX12昼夜確認） | U06 / MegaSolar | 配置・描画・発電中 | Asset Builder project正本、64×52 m、発電300 |
| 風力発電機 | はい | —（DX12昼夜確認） | U07 / WindTurbine | 配置・描画・発電中 | Asset Builder project正本、24×70 m、43.5 m高、発電160 |
| 大型風力発電機 | はい | —（DX12昼夜確認） | U08 / LargeWindTurbine | 配置・描画・発電中 | Asset Builder project正本、72×70 m、124 m高、発電600 |

## Asset Builder用インフラプロジェクト — 12件

ここに並ぶのは編集可能な`.massetproj`です。12件すべてについて、各`commands.json`を空のドキュメントへ再生した結果が対応する`.massetproj`と同じ決定論的hashになることを検証しています。追加改修した7件は、これに加えて部品数・展開instance数・材質数・triangle数・用途固有部品・外形寸法の品質ゲートを通しています。メガソーラー、風力、大型風力は同じprojectを正本として通常プレイへ採用済みで、残るprojectはゲーム内のプロシージャル・インフラメッシュとは別原稿のため未接続です。

| 日本語名 | 改修済みか | 現状の写真 | 識別子 / 英名 | 実ゲーム使用状況 | 備考 |
|---|---|---|---|---|---|
| 石炭火力発電所 | はい | [追加6種](model_catalog/images/asset_utilities_6_labeled.jpg) | a5510001… / Coal Power Plant | Asset Builderのみ（通常プレイ未接続） | 20部品、ボイラー棟・石炭設備・煙突 |
| 石油火力発電所 | はい | [電力](model_catalog/images/utility_power.jpg) | a5510002… / Oil Power Plant | Asset Builderのみ（同用途runtimeあり） | 13部品、配管・タンク拡張 |
| 原子力発電所 | はい | [追加6種](model_catalog/images/asset_utilities_6_labeled.jpg) | a5510003… / Nuclear Power Plant | Asset Builderのみ（通常プレイ未接続） | 20部品、原子炉建屋・冷却塔・付帯設備 |
| メガソーラー | はい | [追加6種](model_catalog/images/asset_utilities_6_labeled.jpg) | a5510004… / Mega Solar Farm | 通常プレイの供給施設「メガソーラー」へ採用 | 18部品、傾斜パネル列・変電設備。配置・保存・発電300へ接続 |
| 風力発電機 | はい | [追加6種](model_catalog/images/asset_utilities_6_labeled.jpg) | a5510005… / Wind Turbine | 通常プレイの供給施設「風力発電機」へ採用 | 18部品、43.5 m、発電160、航空障害灯 |
| 配水塔 | はい | [上水](model_catalog/images/utility_water.jpg) | a5510006… / Water Tower | Asset Builderのみ（同用途runtimeあり） | 13部品、ブレース・梯子・配管 |
| 上水ポンプ場 | はい | [追加6種](model_catalog/images/asset_utilities_6_labeled.jpg) | a5510007… / Water Pump Station | Asset Builderのみ（通常プレイ未接続） | 19部品、ポンプ棟・貯水槽・配管 |
| 汚水ポンプ場 | はい | [追加6種](model_catalog/images/asset_utilities_6_labeled.jpg) | a5510008… / Sewage Pump Station | Asset Builderのみ（通常プレイ未接続） | 20部品、ポンプ棟・槽・配管・換気設備 |
| 下水処理場 | はい | [下水](model_catalog/images/utility_sewage.jpg) | a5510009… / Sewage Treatment Plant | Asset Builderのみ（同用途runtimeあり） | 14部品、水面・歩廊・曝気系 |
| 最終処分場 | はい | [埋立地](model_catalog/images/utility_landfill.jpg) | a551000a… / Landfill | Asset Builderのみ（同用途の視覚runtimeあり） | 12部品、造成セル・浸出水系 |
| ごみ焼却施設 | はい | [焼却炉](model_catalog/images/utility_incinerator.jpg) | a551000b… / Waste Incinerator | Asset Builderのみ（同用途の視覚runtimeあり） | 14部品、投入棟・煙突・搬入ヤード |
| 大型風力発電機 | はい | —（DX12昼夜確認） | a551000c… / Large Wind Turbine | 通常プレイの供給施設「大型風力発電機」へ採用 | 22部品、124 m、発電600、三段塔体・開閉器・作業床・航空障害灯 |

## 鉄道モデル

| 日本語名 | 改修済みか | 現状の写真 | 識別子 / 英名 | 実ゲーム使用状況 | 備考 |
|---|---|---|---|---|---|
| 線路・軌道 | はい | [鉄道回廊](model_catalog/images/rail_corridor.jpg) | rail visual code 21 / Track | 使用中 | 曲線、標高、枕木、バラスト |
| 駅舎・ホーム | はい | [駅](model_catalog/images/rail_station.jpg) | rail visual code 29 / Station | 使用中 | 屋根、ホーム、点字、夜間灯 |
| 車両基地 | はい | [車両基地](model_catalog/images/rail_depot_and_train.jpg) | rail visual code 30 / Depot | 使用中 | 留置・整備用の低ポリ施設 |
| 通勤電車 | はい | [列車](model_catalog/images/rail_depot_and_train.jpg) | rail visual code 31 / Train | 使用中 | 車体、窓、前尾灯、屋上機器 |
| 駅構内旅客 | はい | [駅](model_catalog/images/rail_station.jpg) | station passenger overlay | 使用中 | 動的オーバーレイ |

## 道路・交差点モデル — 9件

4断面、曲線・行き止まり、3交差点をそれぞれ専用のDX12一覧で確認済みです。交差点中央を横切っていたX字状の不要線を除去し、選定した優先方位に信号・停止線・横断歩道を揃えました。信号柱脚は交差点面から歩道／路肩側へ退避させ、車両灯器は流入方向へ、歩行者灯器は横断方向へ正対させています。軸に平行でない斜め交差点についても、灯器bodyのbasisと表示面の向きをメッシュ座標で検査する回帰テストを追加しています。

| 日本語名 | 改修済みか | 現状の写真 | 識別子 / 英名 | 実ゲーム使用状況 | 備考 |
|---|---|---|---|---|---|
| 生活道路 | はい | [道路断面4種](model_catalog/images/road_catalog_sections.jpg) | RoadProfile::Local | 使用中 | 狭幅断面、路肩・縁石、住宅地小物 |
| 集散道路 | はい | [道路断面4種](model_catalog/images/road_catalog_sections.jpg) | RoadProfile::Collector | 使用中 | 車線階層、歩道、道路付属物 |
| 幹線道路 | はい | [道路断面4種](model_catalog/images/road_catalog_sections.jpg) | RoadProfile::Arterial | 使用中 | 多車線断面、中央帯、区画線 |
| 高容量道路・高速道路 | はい | [道路断面4種](model_catalog/images/road_catalog_sections.jpg) | RoadProfile::HighCapacity | 使用中 | 中央分離、路肩、防護柵、LOD |
| 曲線・分岐道路 | はい | [線形2種](model_catalog/images/road_catalog_alignments.jpg) | RoadVisualGeometry::Curve | 使用中 | 接線方向へ連続する舗装・区画線、地形追従 |
| 行き止まり | はい | [線形2種](model_catalog/images/road_catalog_alignments.jpg) | RoadVisualGeometry::DeadEnd | 使用中 | 終端舗装・縁石を閉合、中央Xなし |
| T字交差点 | はい | [交差点3種](model_catalog/images/road_catalog_junctions.jpg) | RoadJunctionKind::T | 使用中 | 中央X除去、主従方向に停止線・横断歩道、柱脚退避 |
| 十字交差点 | はい | [交差点3種](model_catalog/images/road_catalog_junctions.jpg) | RoadJunctionKind::Cross | 使用中 | 対向流入へ信号を正対、横断歩道・柱脚位置を整理 |
| 多枝交差点 | はい | [交差点3種](model_catalog/images/road_catalog_junctions.jpg) | RoadJunctionKind::MultiEdge | 使用中 | 選定優先軸へ信号・停止線を整列、中央Xと重複灯器を除去 |

## 区画小物（ParcelLifePropFamily）— 33件

決定論的に配置される近景用の区画小物です。ローカル`+Z`を道路正面へ統一し、前庭・店頭小物を`+Z`側、裏庭・保管物を`-Z`側へ配置します。各小物は建物footprintと標準0.25 mのclearanceを避け、4 × 10 mの狭小区画で駐車車両が建物へ重なる候補を棄却する回帰テストを通しています。表示revisionにはcapacity・lifecycleと4段階のoccupancy activityを含め、小さな占有率変化では無駄に全体を再構築せず、見た目が変わる段階では確実に更新します。小物単位で重心下の地形高をsampleして剛体のまま上下させ、地面パッチを含む頂点は共通のauthored-material lighting / shadow契約を使います。

全33 familyを、全分岐の理論最大を収容する1区画あたり1,754頂点・8,316 index・27 propsの本番予算で個別生成し、形状、材質、回転、敷地内収まりを検査しました。2,560区画の回帰テストでは実測最大18 props・1,096頂点・5,142 indexで、選択済み小物の予算落ち0件を確認しています。掲載画像はDX12画面ではなく、生成された実メッシュを1 familyずつ分離した決定論的ソフトウェア投影です。したがって、実メッシュ個別検査を根拠として**はい**と判定しています。

| 日本語名 | 改修済みか | 現状の写真 | 識別子 / 英名 | 実ゲーム使用状況 | 備考 |
|---|---|---|---|---|---|
| ブロック塀 | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P01 / BlockWall | 使用中 | 基礎・塀身・笠木・端柱を分節 |
| メッシュフェンス | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P02 / MeshFence | 使用中 | 3本柱、上下レール、斜材 |
| カーポート | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P03 / Carport | 使用中 | 4本柱、傾斜屋根、雨樋、床盤 |
| 自転車 | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P04 / Bicycle | 使用中 | 2輪、ダイヤモンドフレーム、サドル、ハンドル |
| スクーター | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P05 / Scooter | 使用中 | 2輪、デッキ、車体、ステム、シート |
| 郵便受け | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P06 / Mailbox | 使用中 | 支柱、投函口、前扉、傾斜天板、基礎 |
| ごみネット | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P07 / GarbageNet | 使用中 | 4本柱、囲いネット、上桟、ごみ袋 |
| 自販機 | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P08 / VendingMachine | 使用中 | 商品3段、決済部、取出口、発光看板、脚 |
| のぼり旗 | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P09 / BannerFlag | 使用中 | 基台、旗竿、横棒、ずらした2面の旗布 |
| 案内看板 | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P10 / SandwichBoard | 使用中 | A型両面板、蝶番、接地脚 |
| カラーコーン | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P11 / TrafficCone | 使用中 | ゴム基台、橙白帯、3段テーパー |
| 駐輪場 | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P12 / BikeParking | 使用中 | フレーム付き自転車2台、屋根、支柱 |
| 小型ごみ箱 | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P13 / SmallBin | 使用中 | 本体、蓋、投入口、取手、ペダル |
| パレット | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P14 / Pallet | 使用中 | 3本ランナー、5枚スラット、微回転 |
| コンテナ | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P15 / Container | 使用中 | 上下レール、5本リブ、観音扉、ロック棒 |
| ドラム缶 | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P16 / Drum | 使用中 | 円筒胴、上下補強帯、天蓋 |
| 構内フェンス | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P17 / YardFence | 使用中 | 4本柱、上下レール、3区画の斜材 |
| 車止め | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P18 / Bollard | 使用中 | 3本列、柱脚、円筒柱、反射帯 |
| 植栽プランター | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P19 / Planter | 使用中 | 四周壁、土面、3株の植栽 |
| 駐輪ラック | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P20 / BikeRack | 使用中 | 3基の逆U字ラック、2本の基礎レール |
| 駐車軽自動車 | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P21 / ParkedKei | 使用中 | 軽規格車体、個別窓、4輪、前後灯 |
| 駐車セダン | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P22 / ParkedSedan | 使用中 | セダン比率、個別窓、4輪、前後灯 |
| 駐車バン | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P23 / ParkedVan | 使用中 | 高いキャビン、個別窓、4輪、前後灯 |
| 駐車トラック | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P24 / ParkedTruck | 使用中 | 運転台、リブ付き荷箱、4輪、前後灯 |
| 歩行者 | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P25 / Pedestrian | 使用中 | 2脚、胴、両腕、頭部、服色差 |
| 自転車走行者 | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P26 / Cyclist | 使用中 | 2輪、閉じた車体フレーム、シート柱、乗員 |
| 住宅砂利 | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P27 / ResidentialGravel | 使用中 | テクスチャ台形、ずらした踏石3枚 |
| 住宅進入路 | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P28 / ResidentialDriveway | 使用中 | 締固め土、2本の轍、道路際見切り |
| 舗装前庭 | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P29 / PavedForecourt | 使用中 | 舗装材、駐車区画線、黄色誘導帯 |
| 工業ヤード | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P30 / IndustrialYard | 使用中 | 広幅ヤード、荷捌き警戒線、油染み |
| 樹木 | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P31 / Tree | 使用中 | 幹・枝、広葉／円錐／二段樹冠の3形状 |
| 低木 | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P32 / Shrub | 使用中 | 大小3株、3色の葉群 |
| エアコン室外機 | はい | [33種個別](model_catalog/images/parcel_life_props_33.png) | P33 / AirConditioner | 使用中 | 筐体、正面スリット、円形ファン、脚 |

## MTX建物メタデータ — 7件

MTXレコードにはLOD名、マテリアルID、フットプリント、付属物スロットがありますが、実体となるメッシュデータはありません。現状はゲーム内モデルではなく、レジストリ／テスト用データです。

| 日本語名 | 改修済みか | 現状の写真 | 識別子 / 英名 | 実ゲーム使用状況 | 備考 |
|---|---|---|---|---|---|
| 戸建て住宅 | 対象外 | —（メッシュなし） | 1001 / DetachedHouse | registry/testのみ | 3Dモデルではなくproc_*参照メタデータ |
| 集合住宅 | 対象外 | —（メッシュなし） | 1002 / Apartment | registry/testのみ | 3Dモデルではなくproc_*参照メタデータ |
| オフィス | 対象外 | —（メッシュなし） | 1003 / Office | registry/testのみ | 3Dモデルではなくproc_*参照メタデータ |
| 商店 | 対象外 | —（メッシュなし） | 1004 / Retail | registry/testのみ | 3Dモデルではなくproc_*参照メタデータ |
| 工場 | 対象外 | —（メッシュなし） | 1005 / Factory | registry/testのみ | 3Dモデルではなくproc_*参照メタデータ |
| 倉庫 | 対象外 | —（メッシュなし） | 1006 / Warehouse | registry/testのみ | 3Dモデルではなくproc_*参照メタデータ |
| 公共施設 | 対象外 | —（メッシュなし） | 1007 / Civic | registry/testのみ | 3Dモデルではなくproc_*参照メタデータ |

## OBJプレビュー検証モデル — 1件

| 日本語名 | 改修済みか | 現状の写真 | 識別子 / 英名 | 実ゲーム使用状況 | 備考 |
|---|---|---|---|---|---|
| アセットビルダー検証モデル | 対象外 | —（検証fixture） | OBJ-01 / asset_builder_demo.obj | Asset Preview testのみ | 実ゲーム未使用の9頂点・9面検証形状 |

## 残件・接続上の注意

- 台帳対象の実モデルは**未改修0件**、部分改修0件です。
- `web-ui-release`の実プレイ用50,000人都市で住宅・工業の近景を再撮影し、成長建物・フォールバック建物・区画小物が同じ実行経路に載ることを確認しています。フォールバック23種の再撮影結果も台帳画像と同一です。
- 公共施設4種とゲーム内インフラ施設8種は、平地だけでなく回転敷地内の孤立した山・窪み、ページ退避後の編集済み地形についても接地回帰テスト済みです。
- ゲーム内インフラ施設と汎用鉄道車両は、保存後に消える／管理列車と二重化する問題を修正し、別プロセスでのSave→Loadまで検証しています。
- 石炭火力、原子力、上水ポンプ、汚水ポンプのAsset Builderプロジェクトは視覚改修・追加品質ゲートまで完了していますが、通常プレイには未接続です。メガソーラー、風力、大型風力は通常プレイの建設・ゲーム描画・発電・保存へ採用済みです。
- 最終処分場とごみ焼却施設は見た目と写真まで完成していますが、正式な廃棄物シミュレーションと通常の建設UIには未接続です。
- MTX 7レコードはメッシュを持たないメタデータ、OBJ 1件は実ゲーム未使用の検証fixtureであるため、8件とも改修判定の対象外です。
- 区画小物33件の証拠は実メッシュ個別検査用の決定論的ソフトウェア投影であり、DX12実画面ではありません。

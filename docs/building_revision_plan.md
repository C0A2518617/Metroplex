# 建物修正計画

更新日: 2026-10-09

RCIOの組み込み建物84件と、建設可能な公共施設・ユーティリティ・公園・駅・鉄道車庫18件を対象に、建物・施設を一件ずつ作り込む計画の進捗を記録する。現在は **全102件・修正済み15件・未修正87件**。建設メニュー外の大型公共施設4件も別枠で記録し、それを含めると **全106件・修正済み15件・未修正91件**。

RCIOのIDは組み込みカタログのスロット番号（0始まり）。ジャンルはゲーム上の用途・密度、名前は現在のカタログ表示名を記載する。その他の施設には共通の数値カタログIDがないため、コード上の種類名を使った本計画用の識別子を記載する（`civic:サービス:規模`、`utility:種類`、`rail:種類`）。配置済み建物・施設の個体IDやアセットUUIDとは異なる。

「修正済み」は、今回の計画で個別に作り込んだ次のRCIO13件と、ユーザー指定で修正済みとする駅2件を指す。その他の「未修正」は今後の対象であり、過去の一括調整や既存のモデル更新が一切ないという意味ではない。

- ID44: Two Tone Townhouse — 最初に作り込んだ狭小住宅。自転車・物置・駐車場付き。
- ID81: Charcoal Piloti House — 1階が駐車場、2階以上が住居の黒い3階建て。
- ID37: Broad Charcoal Deck House — 横に広く、ウッドデッキのある黒い2階建て。
- ID1: Raised Entry Charcoal House — 階段で上がる玄関と縦長窓が特徴の2階建て。
- ID38: White Loggia Charcoal House — 白い壁に囲まれた奥まったバルコニーのある3階建て。
- ID43: Lantern Gable House — 切妻屋根・天窓・暖かい玄関照明を備えた細身の3階建て。
- ID82: Teal Tile Shutter House — 青緑のタイル・シャッター・自販機がある古い店舗兼住宅風の建物。ゲーム上は低密度商業。
- ID83: Ochre Workshop House — 黄土色の外壁・赤茶の瓦屋根・車庫がある古い住宅。
- ID0: Shirakabe Kawara House — 旧Maple Detachedを置き換えた、白壁・濃茶の木組み・段違いの瓦屋根・丸窓・格子を持つ2階建て和風住宅。詳細は[制作記録](kawara_house.md)を参照。
- ID2: Colonnade Wave Villa — 旧Canal Row Houseを置き換えた、波打つ天蓋、4本の古典主義風円柱、アイアンワーク門扉・手摺を備えたネオクラシカルな白い大邸宅。詳細は[制作記録](photo_houses_colonnade_and_louver.md)を参照。
- ID36: Ochre Louver House — 旧Machiya Shop Houseを置き換えた、黄土色の土壁、黒の縦格子ルーバー、段違い切妻屋根、和の表札を持つ焼杉板塀と秋のモミジを備えた和モダン住宅。詳細は[制作記録](photo_houses_colonnade_and_louver.md)を参照。
- ID3: Modern Eaves Court Villa — 旧Sakura Walkupを置き換えた、深い水平軒・木目羽目板軒天・ダウンライト・中央2層ガラス吹き抜けアトリウム・ダークストーン擁壁・自然石景石を持つモダン豪邸。詳細は[制作記録](photo_houses_modern_eaves_and_tile_gate.md)を参照。
- ID4: Yamate Tile Gate Estate — 旧Riverside Flatsを置き換えた、和瓦葺き長屋門・総ボーダータイル擁壁・2連ビルトインガレージ・黒松庭園・パノラマバルコニーを持つ日本のお屋敷。詳細は[制作記録](photo_houses_modern_eaves_and_tile_gate.md)を参照。
- rail:LocalThreeCar: ローカル駅 — 3両・2面2線。修正済みとして管理する。
- rail:CentralTenCar: 中央駅 — 10両・2面4線。修正済みとして管理する。

ID3 / ID4 は同日 revision 3 へ再修正。Two Tone Townhouse の住宅としての納まりを基準に、
実勾配の瓦屋根、開いた窓枠・門扉、高台の支持、連続する玄関動線を作り直した。
件数は変わらない。[修正記録と比較画像](estate_refinement.md)。

駅の地上・高架・地下は同じ駅種の構造違いとして扱い、別件に数えない。配色・LOD違い、旧セーブ用の駅形式、道路・線路・車両・小物、建設メニューに未採用の制作プロジェクトは対象件数に含めない。

## RCIO一覧（84件）

| ID | ジャンル | 名前 | 修正済みか |
| ---: | --- | --- | --- |
| 0 | 住宅（低密度） | Shirakabe Kawara House | 修正済み |
| 1 | 住宅（低密度） | Raised Entry Charcoal House | 修正済み |
| 2 | 住宅（低密度） | Colonnade Wave Villa | 修正済み |
| 3 | 住宅（低密度） | Modern Eaves Court Villa | 修正済み |
| 4 | 住宅（低密度） | Yamate Tile Gate Estate | 修正済み |
| 5 | 住宅（中密度） | Garden Court | 未修正 |
| 6 | 住宅（高密度） | Metro Residence | 未修正 |
| 7 | 住宅（高密度） | Skyline Apartments | 未修正 |
| 8 | 商業（低密度） | Corner Grocery | 未修正 |
| 9 | 商業（低密度） | Neighborhood Cafe | 未修正 |
| 10 | 商業（低密度） | Market Arcade | 未修正 |
| 11 | 商業（中密度） | Central Shops | 未修正 |
| 12 | 商業（中密度） | Station Mall | 未修正 |
| 13 | 商業（高密度） | Commerce Plaza | 未修正 |
| 14 | 商業（高密度） | Grand Department | 未修正 |
| 15 | 工業（低密度） | Repair Workshop | 未修正 |
| 16 | 工業（低密度） | Light Fabrication | 未修正 |
| 17 | 工業（低密度） | Local Warehouse | 未修正 |
| 18 | 工業（中密度） | Assembly Works | 未修正 |
| 19 | 工業（中密度） | Freight Processing | 未修正 |
| 20 | 工業（高密度） | Metro Foundry | 未修正 |
| 21 | 工業（高密度） | Automated Plant | 未修正 |
| 22 | オフィス（低密度） | Startup Studio | 未修正 |
| 23 | オフィス（低密度） | Civic Accountants | 未修正 |
| 24 | オフィス（低密度） | Design House | 未修正 |
| 25 | オフィス（中密度） | Metro Business Center | 未修正 |
| 26 | オフィス（中密度） | Harbor Offices | 未修正 |
| 27 | オフィス（中密度） | Crescent Tech | 未修正 |
| 28 | オフィス（高密度） | Metroplex Tower | 未修正 |
| 29 | オフィス（高密度） | Aurora Corporate | 未修正 |
| 30 | 住宅（高密度） | Terrace Residence | 未修正 |
| 31 | 住宅（高密度） | Twin Court | 未修正 |
| 32 | 商業（高密度） | Railway Galleria | 未修正 |
| 33 | 商業（高密度） | Civic Market Tower | 未修正 |
| 34 | オフィス（高密度） | Civic Step Offices | 未修正 |
| 35 | オフィス（高密度） | Gateway Twin Offices | 未修正 |
| 36 | 住宅（低密度） | Ochre Louver House | 修正済み |
| 37 | 住宅（低密度） | Broad Charcoal Deck House | 修正済み |
| 38 | 住宅（低密度） | White Loggia Charcoal House | 修正済み |
| 39 | 商業（中密度） | Corner Passage | 未修正 |
| 40 | 住宅（中密度） | Alley Court Flats | 未修正 |
| 41 | 商業（中密度） | Terrace Exchange | 未修正 |
| 42 | オフィス（中密度） | Split Atrium Offices | 未修正 |
| 43 | 住宅（低密度） | Lantern Gable House | 修正済み |
| 44 | 住宅（低密度） | Two Tone Townhouse | 修正済み |
| 45 | 商業（高密度） | Ekimae Tenant Building | 未修正 |
| 46 | 商業（高密度） | Shopping Street Block | 未修正 |
| 47 | オフィス（高密度） | Station Side Offices | 未修正 |
| 48 | オフィス（高密度） | Business Street Slab | 未修正 |
| 49 | 商業（中密度） | Shotengai Terrace | 未修正 |
| 50 | 商業（中密度） | Corner Clinic Shops | 未修正 |
| 51 | オフィス（中密度） | Local Business House | 未修正 |
| 52 | オフィス（中密度） | Rail Side Studio | 未修正 |
| 53 | 商業（中密度） | Civic Terrace Block | 未修正 |
| 54 | オフィス（中密度） | Canal Office Block | 未修正 |
| 55 | 住宅（中密度） | Neighbourhood Court Block | 未修正 |
| 56 | 商業（低密度） | Shopping Street Hall | 未修正 |
| 57 | オフィス（低密度） | Neighbourhood Clinic | 未修正 |
| 58 | 商業（中密度） | Mitsuba Department Store | 未修正 |
| 59 | 商業（低密度） | Family Restaurant Hoshino | 未修正 |
| 60 | 商業（高密度） | Hikari Camera & Electronics | 未修正 |
| 61 | 住宅（中密度） | Canal Balcony Slab | 未修正 |
| 62 | 住宅（中密度） | Garden L Apartments | 未修正 |
| 63 | 住宅（中密度） | Open Court Apartments | 未修正 |
| 64 | 住宅（高密度） | Parkside Long Residence | 未修正 |
| 65 | 住宅（高密度） | Station Courtyard Residence | 未修正 |
| 66 | 商業（低密度） | Covered Shopping Row | 未修正 |
| 67 | 商業（低密度） | Market Street Terrace | 未修正 |
| 68 | 商業（中密度） | Corner Retail Court | 未修正 |
| 69 | 商業（高密度） | Department Court Block | 未修正 |
| 70 | オフィス（中密度） | Horizontal Office House | 未修正 |
| 71 | オフィス（中密度） | Civic L Offices | 未修正 |
| 72 | オフィス（高密度） | Business Garden Court | 未修正 |
| 73 | 商業（中密度） | Neon Lane Tenants | 未修正 |
| 74 | 商業（高密度） | Koyo Entertainment | 未修正 |
| 75 | 商業（中密度） | Luna Corner | 未修正 |
| 76 | 商業（高密度） | Hoshi Department Tower | 未修正 |
| 77 | オフィス（高密度） | Aster Blade Offices | 未修正 |
| 78 | オフィス（高密度） | Nami Crown Offices | 未修正 |
| 79 | オフィス（高密度） | Mirai Exchange | 未修正 |
| 80 | 住宅（高密度） | Sora Terrace Residence | 未修正 |
| 81 | 住宅（低密度） | Charcoal Piloti House | 修正済み |
| 82 | 商業（低密度） | Teal Tile Shutter House | 修正済み |
| 83 | 住宅（低密度） | Ochre Workshop House | 修正済み |

## 公共施設（4件）

`CivicServiceType`の4サービスを、建設メニューで使う`Standard`として記載する。

| ID | ジャンル | 名前 | 修正済みか |
| --- | --- | --- | --- |
| civic:Fire:Standard | 公共施設（消防） | 消防署 | 未修正 |
| civic:Police:Standard | 公共施設（警察） | 警察署 | 未修正 |
| civic:Healthcare:Standard | 公共施設（医療） | 総合病院 | 未修正 |
| civic:Education:Standard | 公共施設（教育） | 小学校 | 未修正 |

## ユーティリティ・公園・広場（11件）

`UtilityFacilityKind`の全11種類。電力・上下水道・ごみ処理9件と、公園・駅前広場2件を含む。

| ID | ジャンル | 名前 | 修正済みか |
| --- | --- | --- | --- |
| utility:WaterPlant | 上水道 | 給水塔 | 未修正 |
| utility:SewagePlant | 下水道 | 下水処理場 | 未修正 |
| utility:OilPowerPlant | 電力 | 石油火力発電所 | 未修正 |
| utility:Landfill | ごみ処理 | 埋立処分場 | 未修正 |
| utility:WasteIncinerator | ごみ処理 | ごみ焼却場 | 未修正 |
| utility:PocketPark | 公園 | ポケットパーク | 未修正 |
| utility:StationPlaza | 広場 | 駅前広場 | 未修正 |
| utility:MegaSolar | 電力 | メガソーラー | 未修正 |
| utility:WindTurbine | 電力 | 風力発電機 | 未修正 |
| utility:LargeWindTurbine | 電力 | 大型風力発電機 | 未修正 |
| utility:NuclearPowerPlant | 電力 | 原子力発電所 | 未修正 |

## 鉄道施設（3件）

建設可能な駅2種類と鉄道車庫。駅の種類は`RailStationLayout`、車庫は`RailDepot`に対応する。

| ID | ジャンル | 名前 | 修正済みか |
| --- | --- | --- | --- |
| rail:LocalThreeCar | 鉄道（駅） | ローカル駅（3両・2面2線） | 修正済み |
| rail:CentralTenCar | 鉄道（駅） | 中央駅（10両・2面4線） | 修正済み |
| rail:Depot | 鉄道（車庫） | 鉄道車庫 | 未修正 |

## 別枠：大型公共施設（4件・建設メニュー外）

`CivicFacilityArchetype::Major`の4サービス。標準の公共施設とは別枠で管理し、建設可能な102件の集計には含めない。名前の「大型」は本計画で規模を区別するための表記。

| ID | ジャンル | 名前 | 修正済みか |
| --- | --- | --- | --- |
| civic:Fire:Major | 公共施設（消防・大型） | 大型消防施設 | 未修正 |
| civic:Police:Major | 公共施設（警察・大型） | 大型警察施設 | 未修正 |
| civic:Healthcare:Major | 公共施設（医療・大型） | 大型医療施設 | 未修正 |
| civic:Education:Major | 公共施設（教育・大型） | 大型教育施設 | 未修正 |

## 更新方法

次の建物・施設を修正するときは、[建物制作ガイド](make_building.md)に沿って未修正の行から対象を選ぶ。実装・見た目・配置・保存互換・LODの確認と必要なビルド／テストを終えてから、該当行の名前と状態、冒頭の件数、更新日を更新する。建物・施設を追加した場合は対応する一覧に識別子の行も追加する。

分類・種類の参照元は、RCIOが`engine/assets/growable_buildings.cpp`、公共施設が`engine/civic/civic_services.h`、ユーティリティが`engine/ui/player_ui.h`、駅・車庫が`engine/rail/rail_network.h`。建設メニューへの登録は`engine/app/main.cpp`のconstruction catalogを参照する。

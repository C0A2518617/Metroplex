# 建物修正計画

更新日: 2026-10-11

RCIOの組み込み建物91件と、建設可能な公共施設・ユーティリティ・公園・駅・鉄道車庫18件を対象に、建物・施設を一件ずつ作り込む計画の進捗を記録する。現在は **全109件・修正済み66件・未修正43件**。建設メニュー外の大型公共施設4件も別枠で記録し、それを含めると **全113件・修正済み66件・未修正47件**。

RCIOのIDは組み込みカタログのスロット番号（0始まり）。ジャンルはゲーム上の用途・密度、名前は現在のカタログ表示名を記載する。その他の施設には共通の数値カタログIDがないため、コード上の種類名を使った本計画用の識別子を記載する（`civic:サービス:規模`、`utility:種類`、`rail:種類`）。配置済み建物・施設の個体IDやアセットUUIDとは異なる。

「修正済み」は、今回の計画で個別に作り込んだ次のRCIO64件と、ユーザー指定で修正済みとする駅2件を指す。その他の「未修正」は今後の対象であり、過去の一括調整や既存のモデル更新が一切ないという意味ではない。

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
- ID5 / 6 / 7 / 30 / 31 / 40 / 55 / 61 / 62 / 63 / 64 / 65 / 80: 集合住宅13棟 — 中密度6棟・高密度7棟を、日本の団地・賃貸・マンションの個別類型からrevision 2へ再制作。外階段・外廊下・住戸玄関・バルコニー・中庭・完成敷地を作り分けた。[コンセプト・編集元・実機画像・比較・検証](residential_rebuilds.md)。
- ID15–21 / 84–90: 工業14棟 — 既存7棟をrevision 2へ再制作し、新規7棟をrevision 1で追加。町工場、板金、物流、鋳物、ロボット、織物、食品、冷蔵、木材、印刷、塗料、金属回収を個別に設計。[コンセプト・参照資料・編集元・画像・検証](industrial_rebuilds.md)。
- ID15: Repair Workshop — 写真室内のrevision 3実証後、revision 4で室内6種類、部屋ごとの点灯差、社名看板、立体作業台・工具箱、緑の歩行帯を仕上げた。[最新の実機比較と限界](workshop_polish.md)。件数は変わらない。
- ID16–21 / 84–90: 残りの工業13棟 — 専用13アトラスの昼夜室内、奥の写真壁、支持された作業設備・照明を追加し、16–21はrevision 3、84–90はrevision 2へ更新。ID15のrevision 4を維持し、工業分22旧版を保存する。[実装・点灯時間・検証状況](industrial_interiors.md)。最終ビルド・関連8試験・DX12スモーク3試験と、写真面接合修正後の13棟の独立画像レビューは成功。最終深度処理修正版の再撮影156画像・変更前52画像と証拠梱包の照合も成功。件数は変わらない。
- ID22 / 23 / 24 / 57: 低密度オフィス4棟 — 小規模制作事務所、地域の会計事務所、設計事務所、街のクリニックをrevision 2へ再制作。旧revision 1の形・敷地・配色を保持する。[制作記録・実モデルCPU画像・検査](low_office_rebuilds.md)。LinuxでのCPU検査・画像レビュー完了を示す件数であり、この4棟のWindows/DX12実機受け入れは未実施。
- ID25 / 26 / 27 / 42 / 51 / 52 / 54 / 70 / 71: 中密度オフィス9棟 — 日本の中規模事務所・雑居ビルをrevision 2へ再制作。年代・階数・間口・建物形状・窓割り・玄関・テナント案内・屋上設備・外階段・駐輪を個別に設計し、保存seedによる複数配色と原寸の完成敷地を備える。旧revision 1の形・敷地・配色と、直前の低密度4棟revision 2を保持する。[制作記録・実モデルCPU画像・検査](medium_office_rebuilds.md)。この9件の計上はLinuxのproduction経路によるCPU検査・画像レビューの範囲に限る。Windows/DX12での見え方、都市全体のGPU性能、既存の大量頂点破損、masterの合格を示すものではない。
- ID28 / 29 / 34 / 35 / 47 / 48 / 72 / 77 / 78 / 79: 高密度オフィス10棟 — 石張り本社塔、ガラス本社、段状庁舎、双塔、駅前狭幅塔、横長業務棟、中庭型、縦フィン塔、三段の冠、高いロビーを持つ交流ビルへrevision 2で再制作。入口・風除室・庇・サービス通路・屋上設備の支持と接続を個別設計し、3配色・原寸敷地・保存seedとLODの一致を備える。旧154revisionを保持。[制作記録・最終CPU画像・検査](high_office_rebuilds.md)。この10件はLinuxのproductionメッシュによるCPU検証・実画素レビューの範囲で計上する。Windows/DX12本番、都市全体のGPU性能、既存の大量頂点破損、master合格は未検証。
- ID8: Corner Grocery（青葉青果）— revision 2の原寸店舗・局所画像・実寸商品・3配色を保存し、営業中／閉店作業中／閉店後を描画するrevision 3へ更新。商品と移動台の撤去、収納、シャッター、販売・作業・防犯照明を共通営業時間へ接続する。旧revision 1/2を含む既存165revisionを保持。[店舗の制作記録](grocery_rebuild.md)・[営業状態と検証記録](grocery_operations.md)。新素材2枚の既存LFS verify403により**リモート公開は保留**。Linux CPUとWindows/DX12を区別し、後者は未検証。経済処理および他の商業28棟は変更しない。
- rail:LocalThreeCar: ローカル駅 — 3両・2面2線。修正済みとして管理する。
- rail:CentralTenCar: 中央駅 — 10両・2面4線。修正済みとして管理する。

ID3 / ID4 は同日 revision 3 へ再修正。Two Tone Townhouse の住宅としての納まりを基準に、
実勾配の瓦屋根、開いた窓枠・門扉、高台の支持、連続する玄関動線を作り直した。
件数は変わらない。[修正記録と比較画像](estate_refinement.md)。

集合住宅13棟は、正式 `web-ui-release` ビルド、関連17テスト、旧版・保存互換・原寸配置・LODの検査、
実機104画像の独立レビューを完了した。これで **住宅25件はすべて修正済み**。

工業14棟の初回制作では、正式 `web-ui-release` ビルド、関連16テスト、旧7版の保存互換・原寸配置・LOD・動線・基礎の検査、実機112画像・Cycles140画像・旧7棟比較の独立レビューを完了した。**工業14件もすべて修正済み**。全体テストに残る既知の失敗と、都市撮影4件の分離再検証は制作記録に区別して記載する。13棟への写真室内展開は別の更新であり、受け入れ状況は[今回の記録](industrial_interiors.md)を参照する。

| RCIO用途 | 全件 | 修正済み | 未修正 |
| --- | ---: | ---: | ---: |
| 住宅 | 25 | 25 | 0 |
| 商業 | 29 | 2 | 27 |
| オフィス | 23 | 23 | 0 |
| 工業 | 14 | 14 | 0 |
| 合計 | 91 | 64 | 27 |

駅の地上・高架・地下は同じ駅種の構造違いとして扱い、別件に数えない。配色・LOD違い、旧セーブ用の駅形式、道路・線路・車両・小物、建設メニューに未採用の制作プロジェクトは対象件数に含めない。

## RCIO一覧（91件）

| ID | ジャンル | 名前 | 修正済みか |
| ---: | --- | --- | --- |
| 0 | 住宅（低密度） | Shirakabe Kawara House | 修正済み |
| 1 | 住宅（低密度） | Raised Entry Charcoal House | 修正済み |
| 2 | 住宅（低密度） | Colonnade Wave Villa | 修正済み |
| 3 | 住宅（低密度） | Modern Eaves Court Villa | 修正済み |
| 4 | 住宅（低密度） | Yamate Tile Gate Estate | 修正済み |
| 5 | 住宅（中密度） | Garden Court | 修正済み |
| 6 | 住宅（高密度） | Metro Residence | 修正済み |
| 7 | 住宅（高密度） | Skyline Apartments | 修正済み |
| 8 | 商業（低密度） | Corner Grocery | 制作済み（CPU確認、LFS公開保留） |
| 9 | 商業（低密度） | Neighborhood Cafe | 未修正 |
| 10 | 商業（低密度） | Market Arcade | 未修正 |
| 11 | 商業（中密度） | Central Shops | 未修正 |
| 12 | 商業（中密度） | Station Mall | 未修正 |
| 13 | 商業（高密度） | Commerce Plaza | 未修正 |
| 14 | 商業（高密度） | Grand Department | 未修正 |
| 15 | 工業（低密度） | Repair Workshop | 修正済み |
| 16 | 工業（低密度） | Light Fabrication | 修正済み |
| 17 | 工業（低密度） | Local Warehouse | 修正済み |
| 18 | 工業（中密度） | Assembly Works | 修正済み |
| 19 | 工業（中密度） | Freight Processing | 修正済み |
| 20 | 工業（高密度） | Metro Foundry | 修正済み |
| 21 | 工業（高密度） | Automated Plant | 修正済み |
| 22 | オフィス（低密度） | Startup Studio | 修正済み（CPU確認、DX12未検証） |
| 23 | オフィス（低密度） | Civic Accountants | 修正済み（CPU確認、DX12未検証） |
| 24 | オフィス（低密度） | Design House | 修正済み（CPU確認、DX12未検証） |
| 25 | オフィス（中密度） | Metro Business Center | 修正済み（CPU確認、DX12未検証） |
| 26 | オフィス（中密度） | Harbor Offices | 修正済み（CPU確認、DX12未検証） |
| 27 | オフィス（中密度） | Crescent Tech | 修正済み（CPU確認、DX12未検証） |
| 28 | オフィス（高密度） | Metroplex Tower | 修正済み（CPU確認、DX12未検証） |
| 29 | オフィス（高密度） | Aurora Corporate | 修正済み（CPU確認、DX12未検証） |
| 30 | 住宅（高密度） | Terrace Residence | 修正済み |
| 31 | 住宅（高密度） | Twin Court | 修正済み |
| 32 | 商業（高密度） | Railway Galleria | 未修正 |
| 33 | 商業（高密度） | Civic Market Tower | 未修正 |
| 34 | オフィス（高密度） | Civic Step Offices | 修正済み（CPU確認、DX12未検証） |
| 35 | オフィス（高密度） | Gateway Twin Offices | 修正済み（CPU確認、DX12未検証） |
| 36 | 住宅（低密度） | Ochre Louver House | 修正済み |
| 37 | 住宅（低密度） | Broad Charcoal Deck House | 修正済み |
| 38 | 住宅（低密度） | White Loggia Charcoal House | 修正済み |
| 39 | 商業（中密度） | Corner Passage | 未修正 |
| 40 | 住宅（中密度） | Alley Court Flats | 修正済み |
| 41 | 商業（中密度） | Terrace Exchange | 未修正 |
| 42 | オフィス（中密度） | Split Atrium Offices | 修正済み（CPU確認、DX12未検証） |
| 43 | 住宅（低密度） | Lantern Gable House | 修正済み |
| 44 | 住宅（低密度） | Two Tone Townhouse | 修正済み |
| 45 | 商業（高密度） | Ekimae Tenant Building | 未修正 |
| 46 | 商業（高密度） | Shopping Street Block | 未修正 |
| 47 | オフィス（高密度） | Station Side Offices | 修正済み（CPU確認、DX12未検証） |
| 48 | オフィス（高密度） | Business Street Slab | 修正済み（CPU確認、DX12未検証） |
| 49 | 商業（中密度） | Shotengai Terrace | 未修正 |
| 50 | 商業（中密度） | Corner Clinic Shops | 未修正 |
| 51 | オフィス（中密度） | Local Business House | 修正済み（CPU確認、DX12未検証） |
| 52 | オフィス（中密度） | Rail Side Studio | 修正済み（CPU確認、DX12未検証） |
| 53 | 商業（中密度） | Civic Terrace Block | 未修正 |
| 54 | オフィス（中密度） | Canal Office Block | 修正済み（CPU確認、DX12未検証） |
| 55 | 住宅（中密度） | Neighbourhood Court Block | 修正済み |
| 56 | 商業（低密度） | Shopping Street Hall | 未修正 |
| 57 | オフィス（低密度） | Neighbourhood Clinic | 修正済み（CPU確認、DX12未検証） |
| 58 | 商業（中密度） | Mitsuba Department Store | 未修正 |
| 59 | 商業（低密度） | Family Restaurant Hoshino | 未修正 |
| 60 | 商業（高密度） | Hikari Camera & Electronics | 未修正 |
| 61 | 住宅（中密度） | Canal Balcony Slab | 修正済み |
| 62 | 住宅（中密度） | Garden L Apartments | 修正済み |
| 63 | 住宅（中密度） | Open Court Apartments | 修正済み |
| 64 | 住宅（高密度） | Parkside Long Residence | 修正済み |
| 65 | 住宅（高密度） | Station Courtyard Residence | 修正済み |
| 66 | 商業（低密度） | Covered Shopping Row | 未修正 |
| 67 | 商業（低密度） | Market Street Terrace | 未修正 |
| 68 | 商業（中密度） | Corner Retail Court | 未修正 |
| 69 | 商業（高密度） | Department Court Block | 未修正 |
| 70 | オフィス（中密度） | Horizontal Office House | 修正済み（CPU確認、DX12未検証） |
| 71 | オフィス（中密度） | Civic L Offices | 修正済み（CPU確認、DX12未検証） |
| 72 | オフィス（高密度） | Business Garden Court | 修正済み（CPU確認、DX12未検証） |
| 73 | 商業（中密度） | Neon Lane Tenants | 未修正 |
| 74 | 商業（高密度） | Koyo Entertainment | 未修正 |
| 75 | 商業（中密度） | Luna Corner | 未修正 |
| 76 | 商業（高密度） | Hoshi Department Tower | 未修正 |
| 77 | オフィス（高密度） | Aster Blade Offices | 修正済み（CPU確認、DX12未検証） |
| 78 | オフィス（高密度） | Nami Crown Offices | 修正済み（CPU確認、DX12未検証） |
| 79 | オフィス（高密度） | Mirai Exchange | 修正済み（CPU確認、DX12未検証） |
| 80 | 住宅（高密度） | Sora Terrace Residence | 修正済み |
| 81 | 住宅（低密度） | Charcoal Piloti House | 修正済み |
| 82 | 商業（低密度） | Teal Tile Shutter House | 修正済み |
| 83 | 住宅（低密度） | Ochre Workshop House | 修正済み |
| 84 | 工業（低密度） | Sawtooth Textile Works | 修正済み |
| 85 | 工業（中密度） | Prepared Food Factory | 修正済み |
| 86 | 工業（中密度） | Refrigerated Distribution Depot | 修正済み |
| 87 | 工業（低密度） | Timber Processing Yard | 修正済み |
| 88 | 工業（中密度） | Urban Printing Works | 修正済み |
| 89 | 工業（高密度） | Coatings Chemical Works | 修正済み |
| 90 | 工業（高密度） | Metal Recovery Works | 修正済み |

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

`CivicFacilityArchetype::Major`の4サービス。標準の公共施設とは別枠で管理し、建設可能な109件の集計には含めない。名前の「大型」は本計画で規模を区別するための表記。

| ID | ジャンル | 名前 | 修正済みか |
| --- | --- | --- | --- |
| civic:Fire:Major | 公共施設（消防・大型） | 大型消防施設 | 未修正 |
| civic:Police:Major | 公共施設（警察・大型） | 大型警察施設 | 未修正 |
| civic:Healthcare:Major | 公共施設（医療・大型） | 大型医療施設 | 未修正 |
| civic:Education:Major | 公共施設（教育・大型） | 大型教育施設 | 未修正 |

## 更新方法

次の建物・施設を修正するときは、[建物制作ガイド](make_building.md)に沿って未修正の行から対象を選ぶ。実装・見た目・配置・保存互換・LODの確認と必要なビルド／テストを終えてから、該当行の名前と状態、冒頭の件数、更新日を更新する。建物・施設を追加した場合は対応する一覧に識別子の行も追加する。

分類・種類の参照元は、RCIOが`engine/assets/growable_buildings.cpp`、公共施設が`engine/civic/civic_services.h`、ユーティリティが`engine/ui/player_ui.h`、駅・車庫が`engine/rail/rail_network.h`。建設メニューへの登録は`engine/app/main.cpp`のconstruction catalogを参照する。

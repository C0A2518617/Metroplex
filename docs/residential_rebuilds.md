# 日本の集合住宅13棟の再制作

2026-10-09。基準コミット `2586d94`。中密度6棟・高密度7棟を個別に設計し直す作業の統合記録。
Two Tone Townhouse の「床・開口・支持・設備・道路から玄関までのつながり」を品質基準にした。
今回は文章のコンセプトから設計したオリジナルであり、元写真との一致や実在建築の再現を主張しない。
Astra Highの制作担当3人と、制作とは別のAstra Highレビュー担当1人で分担し、親タスクが登録・配置・保存・描画を統合した。

![13棟の外観一覧（Cycles、実メッシュ）](visual-reviews/residential-rebuilds-2026-10-09/residential-overview.jpg)

## コンセプトと編集元

| ID | 編集元・名称 | 外観の階数 | 完成敷地 | 形にしたコンセプト |
|---:|---|---:|---|---|
| 5 | [Garden Court](../assets_source/projects/buildings/garden-court.massetproj) | 4 | 16 × 16m | 平成初期の茶色小タイル、家族向けの深いバルコニー |
| 6 | [Metro Residence](../assets_source/projects/buildings/metro-residence.massetproj) | 8 | 15 × 14m | 細身の都市型賃貸、灰色タイルと側部階段塔 |
| 7 | [Skyline Apartments](../assets_source/projects/buildings/skyline-apartments.massetproj) | 11 | 20 × 16m | 駅前の平成型ファミリーマンション、縦に揃う白い柱 |
| 30 | [Terrace Residence](../assets_source/projects/buildings/terrace-residence.massetproj) | 8 | 20 × 18m | 土色の段状テラス、上階ほど後退する実床と植栽 |
| 31 | [Twin Court](../assets_source/projects/buildings/twin-court.massetproj) | 9 | 24 × 18m | 二つの住棟と実際に抜けた庭、後方の共用コア |
| 40 | [Alley Court Flats](../assets_source/projects/buildings/alley-court-flats.massetproj) | 4 | 9 × 14m | 狭い街路の単身賃貸、外階段・外廊下・小バルコニー |
| 55 | [Neighbourhood Court Block](../assets_source/projects/buildings/neighbourhood-court-block.massetproj) | 5 | 28 × 16m | 昭和後期の階段室型団地、二住戸ずつの踊場 |
| 61 | [Canal Balcony Slab](../assets_source/projects/buildings/canal-balcony-slab.massetproj) | 5 | 20 × 15m | 川側の連続バルコニーと道路側の外廊下 |
| 62 | [Garden L Apartments](../assets_source/projects/buildings/garden-l-apartments.massetproj) | 3 | 19 × 18m | ベージュサイディングの木造賃貸、小庭を囲むL字 |
| 63 | [Open Court Apartments](../assets_source/projects/buildings/open-court-apartments.massetproj) | 3 | 24 × 22m | コンクリートと木のコーポラティブ住宅、開いた中庭 |
| 64 | [Parkside Long Residence](../assets_source/projects/buildings/parkside-long-residence.massetproj) | 8 | 28 × 18m | 公園に面する横長の家族向け住棟、共用コアと背面連絡廊下 |
| 65 | [Station Courtyard Residence](../assets_source/projects/buildings/station-courtyard-residence.massetproj) | 8 | 24 × 24m | 静かなタイル外壁と内側の共用廊下、門から続く中庭 |
| 80 | [Sora Terrace Residence](../assets_source/projects/buildings/sora-terrace-residence.massetproj) | 11 | 24 × 22m | 白い二翼の段状集合住宅、空中の抜けと利用できるテラス |

階数は外観の設計値。ゲームの既存容量・価格計算の階数は変更しない。
Y上、+Z道路、接地0m、縮尺1。大きさを保つため、全敷地が収まらない候補には新形状を選ばない。
自然成長は既存の敷地形成・適合選択を使う。任意の小区画がすべてこの13棟になる仕様ではない。

担当ごとの寸法・通行座標・仮定・素材・修正内容は
[中密度6棟](residential-medium-2026-10-09.md)、
[都市型高密度4棟](residential-urban-high-2026-10-09.md)、
[中庭・段状高密度3棟](residential-court-high-2026-10-09.md)に記録した。

## 実装と保存互換

- 新規選択は従来の13個のUUID・スロットを維持して **revision 2** を使用する。カタログ総数84件は不変。
- 元の **revision 1** は生成器を変更せず保持し、同一コンパイラの変更前hashと照合する。編集元にも `projects/buildings/archive/*-revision1.massetproj` を保存した。
- 配置済みの旧セーブは旧形状・旧占有範囲のまま復元する。新形状への自動移行は行わない。
- 直接配置は本体・階段・外構を含む完成敷地を原寸で予約する。自然成長は大きい区画でも原寸のまま道路側へ寄せる。
- 完成敷地には汎用の庭・塀・駐車物を重ねず、作者が設備や自転車、植栽と通路を配置する。
- 元の仕上げを含む3配色を登録した。主外壁slot0だけを控えめに変え、ガラス・金属・木・設備・植栽の役割は保護する。直接建設の色選択も保存seedを使用する。
- Farは解決済みの素材を引き継ぐ。中庭側の薄い面には必要に応じ `[face ±X]` を指定し、原点からの距離に頼らずCompactの表面を保つ。
- 屋上防水は全13棟で `roof_waterproof_japan_02` の4m反復、小口タイルは0.90m反復。既存の素材実寸の回帰検査を維持した。

登録・共有敷地契約は `engine/assets/residential_rebuilds.h`、`photo_building_sites.h`、
`growable_buildings.cpp`、`engine/building/direct_construction.h`。
新しいshader、経済項目、保存フォーマットは追加していない。

## 実メッシュの予算

production preview compilerで配列を展開した値。Near = Compact + Detail。
配置時に既存の基礎が24頂点加わる場合も、Near50,000・Far9,000未満を確認した。

| ID | objects / materials | Near頂点 | Compact頂点 | Detail頂点 | Far頂点 | Near / Far三角形 |
|---:|---:|---:|---:|---:|---:|---:|
| 5 | 212 / 12 | 17,832 | 4,528 | 13,304 | 5,808 | 8,820 / 2,868 |
| 6 | 166 / 13 | 23,112 | 2,628 | 20,484 | 3,280 | 11,556 / 1,640 |
| 7 | 177 / 13 | 37,776 | 3,784 | 33,992 | 4,540 | 18,888 / 2,270 |
| 30 | 486 / 13 | 27,912 | 3,916 | 23,996 | 4,600 | 13,956 / 2,300 |
| 31 | 345 / 13 | 49,368 | 5,500 | 43,868 | 7,028 | 24,684 / 3,514 |
| 40 | 176 / 12 | 14,184 | 3,740 | 10,444 | 4,788 | 7,020 / 2,376 |
| 55 | 270 / 12 | 25,824 | 7,604 | 18,220 | 7,632 | 12,792 / 3,780 |
| 61 | 253 / 12 | 29,400 | 6,316 | 23,084 | 7,740 | 14,628 / 3,852 |
| 62 | 258 / 12 | 17,256 | 4,056 | 13,200 | 5,160 | 8,532 / 2,544 |
| 63 | 383 / 12 | 26,856 | 5,832 | 21,024 | 8,832 | 13,332 / 4,380 |
| 64 | 153 / 13 | 31,840 | 5,820 | 26,020 | 4,580 | 15,884 / 2,254 |
| 65 | 187 / 13 | 41,080 | 8,556 | 32,524 | 7,020 | 20,504 / 3,474 |
| 80 | 391 / 13 | 44,780 | 9,888 | 34,892 | 7,708 | 22,354 / 3,818 |

頂点・三角形・編集オブジェクトの検査とGPU性能は別。大量配置時のGPU時間、VRAM、draw call、
LOD遷移のフレームスパイクは今回の表から保証せず、未計測として残す。

## 通行の検査と独立レビュー

`tools/{medium,urban,court}_residences_clearance.h` がproduction meshの実三角形を検査する。
階段の支持面、段上の2mの頭上、踊場・廊下・住戸入口、幅を持つ主要経路をサンプルで確かめた。
これはゲーム用形状の確認で、室内全体や可動建具を含む全身の連続掃引・実建築の認証ではない。
閉じた戸を通過先として扱う箇所は、開閉を仮定する範囲を各記録・検査コードに明記した。

独立レビューで、中庭型の手摺による橋の閉塞、背面連絡床の欠落、共用廊下に面する玄関の欠如、
Twinのベンチ・植栽による入口の閉塞を発見して修正した。舗装の同一平面重複も屋根画像で発見して除去した。
[独立レビューと修正確認](residential-independent-review-2026-10-09.md)。

## 画像の証拠

実機は `web-ui-release` のDX12、各棟の正面・斜め・背面・左・右・屋根・低角度・夜の8方向。
Cyclesは同じproduction頂点・UV・素材flagとmanifest順の実テクスチャを使い、
全周・実際の高さ1.65mの街路視点・夜・Compact・Farを確認する。実機の低角度画像は正投影寄りで、
Cyclesの歩行者高さの透視画像と同一のカメラではない。

before/afterは旧rev1と新rev2の両方が入る共通boundsから同じカメラ・光・投影・解像度を設定した。
高さや敷地の変化もそのまま示す。色は元の仕上げ `original`。
縮小コンタクトシートを以下に保存し、元PNG・mesh・素材照合・各captureログは `out/visual-reviews/residential-rebuilds/` に残す。
接合部は元解像度画像と実三角形で検査し、縮小画像だけで合否を判断しない。

| 棟 | DX12 | オフライン | 比較 |
|---|---|---|---|
| 5 Garden Court | [実機8方向](visual-reviews/residential-rebuilds-2026-10-09/house-5-native.jpg) | [Cycles10方向・LOD](visual-reviews/residential-rebuilds-2026-10-09/house-5-cpu.jpg) | [同条件before/after](visual-reviews/residential-rebuilds-2026-10-09/house-5-comparison.jpg) |
| 6 Metro Residence | [実機8方向](visual-reviews/residential-rebuilds-2026-10-09/house-6-native.jpg) | [Cycles10方向・LOD](visual-reviews/residential-rebuilds-2026-10-09/house-6-cpu.jpg) | [同条件before/after](visual-reviews/residential-rebuilds-2026-10-09/house-6-comparison.jpg) |
| 7 Skyline Apartments | [実機8方向](visual-reviews/residential-rebuilds-2026-10-09/house-7-native.jpg) | [Cycles10方向・LOD](visual-reviews/residential-rebuilds-2026-10-09/house-7-cpu.jpg) | [同条件before/after](visual-reviews/residential-rebuilds-2026-10-09/house-7-comparison.jpg) |
| 30 Terrace Residence | [実機8方向](visual-reviews/residential-rebuilds-2026-10-09/house-30-native.jpg) | [Cycles10方向・LOD](visual-reviews/residential-rebuilds-2026-10-09/house-30-cpu.jpg) | [同条件before/after](visual-reviews/residential-rebuilds-2026-10-09/house-30-comparison.jpg) |
| 31 Twin Court | [実機8方向](visual-reviews/residential-rebuilds-2026-10-09/house-31-native.jpg) | [Cycles10方向・LOD](visual-reviews/residential-rebuilds-2026-10-09/house-31-cpu.jpg) | [同条件before/after](visual-reviews/residential-rebuilds-2026-10-09/house-31-comparison.jpg) |
| 40 Alley Court Flats | [実機8方向](visual-reviews/residential-rebuilds-2026-10-09/house-40-native.jpg) | [Cycles10方向・LOD](visual-reviews/residential-rebuilds-2026-10-09/house-40-cpu.jpg) | [同条件before/after](visual-reviews/residential-rebuilds-2026-10-09/house-40-comparison.jpg) |
| 55 Neighbourhood Court Block | [実機8方向](visual-reviews/residential-rebuilds-2026-10-09/house-55-native.jpg) | [Cycles10方向・LOD](visual-reviews/residential-rebuilds-2026-10-09/house-55-cpu.jpg) | [同条件before/after](visual-reviews/residential-rebuilds-2026-10-09/house-55-comparison.jpg) |
| 61 Canal Balcony Slab | [実機8方向](visual-reviews/residential-rebuilds-2026-10-09/house-61-native.jpg) | [Cycles10方向・LOD](visual-reviews/residential-rebuilds-2026-10-09/house-61-cpu.jpg) | [同条件before/after](visual-reviews/residential-rebuilds-2026-10-09/house-61-comparison.jpg) |
| 62 Garden L Apartments | [実機8方向](visual-reviews/residential-rebuilds-2026-10-09/house-62-native.jpg) | [Cycles10方向・LOD](visual-reviews/residential-rebuilds-2026-10-09/house-62-cpu.jpg) | [同条件before/after](visual-reviews/residential-rebuilds-2026-10-09/house-62-comparison.jpg) |
| 63 Open Court Apartments | [実機8方向](visual-reviews/residential-rebuilds-2026-10-09/house-63-native.jpg) | [Cycles10方向・LOD](visual-reviews/residential-rebuilds-2026-10-09/house-63-cpu.jpg) | [同条件before/after](visual-reviews/residential-rebuilds-2026-10-09/house-63-comparison.jpg) |
| 64 Parkside Long Residence | [実機8方向](visual-reviews/residential-rebuilds-2026-10-09/house-64-native.jpg) | [Cycles10方向・LOD](visual-reviews/residential-rebuilds-2026-10-09/house-64-cpu.jpg) | [同条件before/after](visual-reviews/residential-rebuilds-2026-10-09/house-64-comparison.jpg) |
| 65 Station Courtyard Residence | [実機8方向](visual-reviews/residential-rebuilds-2026-10-09/house-65-native.jpg) | [Cycles10方向・LOD](visual-reviews/residential-rebuilds-2026-10-09/house-65-cpu.jpg) | [同条件before/after](visual-reviews/residential-rebuilds-2026-10-09/house-65-comparison.jpg) |
| 80 Sora Terrace Residence | [実機8方向](visual-reviews/residential-rebuilds-2026-10-09/house-80-native.jpg) | [Cycles10方向・LOD](visual-reviews/residential-rebuilds-2026-10-09/house-80-cpu.jpg) | [同条件before/after](visual-reviews/residential-rebuilds-2026-10-09/house-80-comparison.jpg) |

## 再現

```powershell
python3 scripts/dev_check.py build
build/web-ui-release/bin/metroplex_residential_rebuild_review.exe assets_source out/visual-reviews/residential-rebuilds
python3 scripts/review_residential_rebuilds.py --reuse-exports --samples 16
python3 scripts/review_residential_rebuilds.py --reuse-exports --samples 16 --before --comparison --views three-quarter
python3 scripts/review_residential_rebuilds.py --reuse-exports --samples 16 --comparison --views three-quarter
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/capture_residential_rebuilds.ps1
python3 scripts/contact_residential_rebuilds.py
```

BlenderがPATHに必要。実機captureは専用profileを使用し、各PNGのhashと実行exeのhashをmanifestへ記録する。
元テクスチャがLFS pointerならオフライン描画を停止し、代替テクスチャを捏造しない。

最終DX12画像104枚は、分離した3つのprofileで撮影し、同一実行ファイルのSHA256と全画像hashを照合して集約した。
[実機manifest](visual-reviews/residential-rebuilds-2026-10-09/native-manifest.json)、
[編集元・コードのhash](visual-reviews/residential-rebuilds-2026-10-09/source-hashes.json)、
[Cycles条件](visual-reviews/residential-rebuilds-2026-10-09/render-manifest.json)、
[Cycles・縮小画像hash](visual-reviews/residential-rebuilds-2026-10-09/image-hashes.json)。
独立Astraレビュー担当は、最終素材での104方向画像を再確認し、未解決の指摘なしと記録した。

## 最終検証

正式な `web-ui-release` ビルドとstaged Web UI検証は成功。
[ビルドログ](visual-reviews/residential-rebuilds-2026-10-09/final-build.log)。
正本から出力した13棟のレビューでは、旧版hash、編集/runtime/saveの往復、自然成長の実binding、
4方向の直接建設、支払失敗の原子性、実三角形の動線、敷地内bounds、配色・LOD予算を確認した。
[13棟レビュー](visual-reviews/residential-rebuilds-2026-10-09/review.log)。

最終の対象・周辺テストは **17 / 17 成功**。
[対象CTestログ](visual-reviews/residential-rebuilds-2026-10-09/final-targeted-ctest.log)。
住宅・旧写真住宅・古い住宅街・形状・preview・アセット操作・直接建設・小物・基礎・配色・
Two Tone/Pilotiに加え、素材実寸と低密度から高密度への再開発・保存を含む。

先行して行った全213件は **202成功 / 11失敗**。
[全体CTestログ](visual-reviews/residential-rebuilds-2026-10-09/full-ctest.log)。
そのうち4件は、最終再実行で成功した。

- Kansa: 原寸の完成敷地に合わせて集合住宅の選択fixtureを拡大し、旧版の形状検査はarchiveへ向けた。
- Asset command: 現行revision 2を検査し、小さすぎる集合住宅区画は選択されないことを確認した。
- Parcel life dressing: タイルと屋上防水の実寸・素材経路を制作ソースで修正した。
- Core simulation: 完成敷地が入る再開発fixtureに変更し、低密度から高密度への実bindingを復旧した。
  旧部品名の前提を新版の所有・原寸・専用形状検査へ置き換え、追加される支持基礎は1件と確認した。
  binding欠落時の失敗検査からnull参照へ進まないガードも追加した。

以下7件は前回の[検証記録](estate_refinement.md#検証結果)にも残っていた失敗で、今回も未解決。
全体が成功したとは扱わず、最終版で全213件をもう一周したという意味でもない。

- `metroplex_station_equipment_tests`
- `metroplex_station_photo_details_tests`
- `metroplex_building_detail_tests`
- `metroplex_parcel_dressing_worker_tests`
- `metroplex_tests`
- `metroplex_asset_station_train_tests`
- `metroplex_shinkyo_startup_regression`

全体ログは最終修正前の実行記録で、最終17件のログと区別する。
GPUの大量配置性能と建具の動的開閉・全身連続掃引は未検証のまま残す。

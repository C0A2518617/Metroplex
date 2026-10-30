# 建物制作の事例集

[教科書](make_building.md) の原則を、実際のMetroplexの修正に対応させる。
確認日 **2026-10-08**（Colonnade Villa改修追補 **2026-10-09**）、ソース基準 [`4590b27`](https://github.com/C0A2518617/Metroplex/commit/4590b272c2292128e14c5503200f0004d8c01610)。
数値は各モデル・fixture・当時の版に限る。ここに引いたテストや画像は過去の記録であり、今回の文書編集で再実行した結果ではない。
各詳細資料の制作経緯は履歴として読み、本書は確認できた形状・実装・検証だけを根拠にする。

## 索引

|事例|再利用する教訓|
|---|---|
|[44の屋根材](#roof-role)|素材名と実面の役割を照合する|
|[44の完成敷地](#townhouse-lot)|制作fixtureと直接配置で本体・外構を共有する|
|[44の支持高](#anchors)|家・物置・地面に別anchorを持つ|
|[81の階段・Far・塀](#piloti)|実経路の頭上とライフサイクルを検査する|
|[写真4棟と旧版](#archive)|参照の特徴を修正し、保存済み資産を保護する|
|[配色・43のFar](#palettes)|保存seed、ゴースト、LODの材質を一致させる|
|[旧来街並み82/83](#older)|屋根方向・タイル・LODを実画像で確認する|
|[駅の表示と動線](#station)|案内の視認性と歩行の空間を一緒に設計する|
|[大型施設](#large-facility)|用途を広告だけでなく建物の構成へ反映する|
|[Colonnade Villa](#colonnade-villa)|正面偏重を排し、構造支持・防水陸屋根・枠体分解・設備ゾーンを全周整合させる|

<a id="roof-role"></a>
## house44：屋根の色を変えたつもりで小屋裏の外壁を変えていた

**症状:** 六つの壁・屋根テーマを求めても、最初の比較では見える金属屋根が同じだった。
**原因:** 旧 `Roof` slotは小屋裏の外壁。初期実装は実際の金属屋根を保護していた。
名前だけから屋根色の対象を判断すると、壁の一部しか変わらない。

**修正:** `Standing seam coated steel` を独立した塗装役割として、立平屋根、継ぎ目、破風側の金物、玄関庇へ割り当てた。
樋などの共通金物、ガラス、設備は保持した。明色の外壁には明色のsidingアルベドを使い、元の暗いテクスチャとの乗算で色が潰れる問題も避けた。

**確かめ方:** 上部の実頂点色と素材slotをfull/compactで検査し、同じカメラと光で六配色を再撮影する。
「壁色が変わった」「テストが通った」だけでは屋根の範囲を満たさない。
この試作の六系統等重みは、その棟の当時の仕様であり、全市向けの配色規則ではない。

根拠: [テーマ資料](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/townhouse_semantic_themes.md)、
[`two_tone_house_refinement.h`](../../engine/assets/two_tone_house_refinement.h)、
[`townhouse_theme_review.cpp`](../../tools/townhouse_theme_review.cpp)、
修正 [`b4cbb06`](https://github.com/C0A2518617/Metroplex/commit/b4cbb06)。

<a id="townhouse-lot"></a>
## house44：制作済みの家と、ゲームに置ける完成敷地が違った

**症状:** 本体を直接建設に接続しても、制作した自転車・物置を含む敷地と同じ結果にならなかった。
**原因:** 汎用の直接建設は最小10×12 mのlotにscale 1の本体を置く経路だった。
完成studyは8.2×8.2 m、本体4.6×7.4 m、offset=(-1.15,+0.4) mという別の契約だった。
本体の登録だけでは、その外構planner、占有範囲、世帯seedまでは接続されない。

**修正:** `direct_building_spec()` とプレビュー・確定・通常描画に完成敷地の仕様を渡し、保存seed45の自転車世帯を選んだ。
全敷地で価格、回転、衝突、保存、解体を検査した。既存の配置済み住宅は移動していない。
この直接建設は車両アクセスを有効にせず、studyの車、車止め、駐車経路の全再現も約束しない。

**再利用:** 「完成品に何が含まれるか」をブリーフで列挙し、本体とlotを同じ仕様で組む。
別の棟へhouse44のID・offset・seedを流用せず、適切な完成敷地の契約を作る。

根拠: [完成敷地の仕様](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/direct-construction.md#finished-two-tone-townhouse-property)、
[`direct_construction.h`](../../engine/building/direct_construction.h)、
[`direct_construction_tests.cpp`](../../tests/direct_construction_tests.cpp)、
[`b5fd4d4`](https://github.com/C0A2518617/Metroplex/commit/b5fd4d40ddf2d9d7ca78c8800e90c4d5084f408d)。

<a id="anchors"></a>
## house44：小物が浮いた原因は支持面の混同だった

**症状:** 平坦な撮影fixtureで正しくても、地形へ配置すると家財や取付具の高さが合わない。
**原因:** 家の基礎、物置、局所地面は同じ高さとは限らない。平面位置だけ合っていても支持は成立しない。

**修正:** 家の壁・玄関パッドの部品は実際の家の設置高、物置錠・クリップは物置の支持高、
園芸道具・リールは局所地面へ結び付けた。蛇口は壁に残し、別高さのリールへホースをつなぐ。
同期・非同期経路から同じanchorを渡し、支持高の変化をcacheへ反映した。

**検証と限界:** 四方向回転と異なる高さのfixtureで、実頂点、支持、cache無効化を確認した。
house44の固定剛体配置は平坦さ1 mmなどの保守的な判定を持ち、蛇口とリールの支持差100 mm超では組全体を省略する。
これらはこのplannerの制限であり、全地形の連続衝突保証でも全建物の施工基準でもない。

根拠: [支持高修正記録](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/visual-reviews/townhouse-lots-2026-10-07/HOUSEHOLDS.md#terrain-anchor-correction)、
[`townhouse_household.h`](../../engine/graphics/townhouse_household.h) の `plan()`、
[`townhouse_lot_review.cpp`](../../tools/townhouse_lot_review.cpp)、
[`4a58f22`](https://github.com/C0A2518617/Metroplex/commit/4a58f22fc6c0fbbef3e26731e2f07c6b6263e934)。

<a id="piloti"></a>
## Pilotiは81：階段の頭上、建設中のFar、設備と塀

対象は **house81 Charcoal Piloti House**。後から追加された83 Ochre Workshop Houseとは別の建物である。

**階段:** 旧形状は段を基準床まで埋まった箱として積み、上階段の底が下階の立位領域を塞いだ。
旧生成式では上側flightの箱底4.82 mと下側の経路上端3.30 mの差が **1.52 m** になる
（[`fc9a8f6`時点の生成器](https://github.com/C0A2518617/Metroplex/blob/fc9a8f6/engine/assets/piloti_house.h) からの寸法差。全経路の実測最小値として新たに測ったものではない）。

70 mmの薄い段板、傾斜した二本の側桁、歩行帯へ垂れない支持壁へ変更した。
36段と踊場・開口接続を含む **51領域** をproduction三角形へclipして検査し、修正後の対象経路の最小頭上は **2.78 m**。
回帰では旧方式のsolidな段を意図的に戻す負例を1.60 m未満として検出する。
これは中央の選定経路の検証で、全身体動作や法規上の有効幅の認証ではない。

**Far:** 専用の完成Farを無条件で上書きすると、建設開始・中間段階まで完成住宅に見えた。
`UnderConstruction` の間は完成シルエットへ置換しないguardを入れ、完成Farを先にcacheした状態からも検査した。
外観が距離で変わるだけでなく、建設状態の意味が変わらないことを保証する試験である。

**塀と設備:** 道路端0.55 m、中間0.725 m、奥・背面0.90 mの段状塀へ変えた際、室外機を0.90 m上げ、0.40 m横へ移し、
支持ブラケットと配管を付けた。これは機器や既存メーターの見え方・干渉を考えた個別設計。
日本一般の塀の高さ制限、メーカーの排気・保守寸法を認証する値ではない。

根拠: [81の設計と検証](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/piloti_house.md)、[寸法検証記録](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/visual-reviews/piloti-house-2026-10-08/validation-summary.json)、
[`piloti_house.h`](../../engine/assets/piloti_house.h)、[`piloti_house_review.cpp`](../../tools/piloti_house_review.cpp) の `inspect_stair_headroom()`、
[`growable_building_mesh.cpp`](../../engine/graphics/growable_building_mesh.cpp) のFar分岐、
[`9fa79ef`](https://github.com/C0A2518617/Metroplex/commit/9fa79ef091982a8a79e4023bc3bd4b3e4b8a2cf6)、
[`2e7cea8`](https://github.com/C0A2518617/Metroplex/commit/2e7cea8046b64e3c5fd823bc7afd8a0ccb542361)。

<a id="archive"></a>
## 写真4棟：窓・ロッジアの修正と保存互換性

対象は **1 / 37 / 38 / 43**。写真が示す特徴は、共通の狭小住宅生成器へ色を付けるだけでは表現できなかった。
37は幅広い二階建てとデッキ、1は上階の対になった縦窓と高い玄関、38は白く深いロッジア、43は切妻と天窓が主要特徴となる。

原画像との比較後、1の上窓は.64×1.65 m、下の大きな窓は2.12×1.93 mへ調整した。
38は窓を奥へ移し、レールから手摺まで1.466 mの床奥行きを確保、白い袖壁・天井と上部の後退を整えた。
これらは写真の実測値ではなく、特徴を反映した制作値。隠れた平面・背面・設備位置も制作上の仮定である。

|公開revision|内容|新規選択と旧保存|
|---|---|---|
|1|従来の4棟|archiveから旧形状・寸法を解決|
|2|写真基準の形状と完成敷地、チャコール主体|archiveからこの形状・単色を解決|
|3|同じ形状と敷地に棟別の配色|新規選択の現行版|

UUIDとslotを維持し、過去の4棟×2版を別の解決テーブルへ残した。
旧保存の敷地、縮尺、offset、appearanceを勝手に拡張しない。編集用 `AssetDocument.revision` は0で、公開revisionとは別の契約。
旧版を選択件数に重複登録しない。

**再利用:** 新規利用者の改善と既存都市の保存は別々に検証する。
保存済み建物を最新へ自動更新しない方針では、旧景観が残ることも仕様として説明する。

根拠: [4棟の設計資料](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/photo_detached_houses.md)、[実画像と検証](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/visual-reviews/photo-detached-2026-10-08/README.md)、
[`growable_buildings.cpp`](../../engine/assets/growable_buildings.cpp) の `GrowableBuildingCatalog::resolve()`、
[`photo_detached_review.cpp`](../../tools/photo_detached_review.cpp)、
[`4ecc94b`](https://github.com/C0A2518617/Metroplex/commit/4ecc94b)、
[`5e0f2e7`](https://github.com/C0A2518617/Metroplex/commit/5e0f2e7)。

<a id="palettes"></a>
## 配色：棟ごとの選択、固定ゴースト、43のFar屋根材

4棟はそれぞれ3〜4組の配色を持ち、元のチャコールの重みも52〜72%と異なる。
これは各資産の条件付き重みであり、街区の年代・所得・地区生成機能ではない。
窓枠と共用していた機器の黒slotを分離し、ガラス、設備、植栽、コンクリート、白いロッジアを保護した。

直接配置はカード選択時の非ゼロseedを固定する。プレビュー中に自然成長で次の建物IDが変わっても、確定後の配色は変えない。
支払失敗では配置も次のIDも消費せず、保存復元・undo/redoも同じseedを保つ。
検証は [`direct_construction_tests.cpp`](../../tests/direct_construction_tests.cpp) の途中成長・支払拒否・固定seedの比較にある。

**Farだけ色が戻る症状:** 43の天窓curbは、簡略化時に旧素材番号を固定していた。
Nearでは解決済みの屋根色、Farでは古い色となった。
`distant_document()` が元のcurbの `face_materials` を引き継ぐように直し、全配色のNear/Far素材slot・頂点色・フラグを検査した。
主要屋根材の一致をFarにも要求し、見た目だけを近づけた別slotで代用しない。

根拠: [配色資料](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/photo_detached_palettes.md)、[`photo_detached_palettes.h`](../../engine/assets/photo_detached_palettes.h)、
[`photo_house_43.h`](../../engine/assets/photo_house_43.h)、[`photo_palette_review.cpp`](../../tools/photo_palette_review.cpp)、
[`5f80259`](https://github.com/C0A2518617/Metroplex/commit/5f80259)、
[`6b07324`](https://github.com/C0A2518617/Metroplex/commit/6b07324a2301afc9d8e2c90f3526b3180f45e4e5)。

<a id="older"></a>
## 82/83：写真比較とLOD比較は別の欠陥を見つけた

82 Teal Tile Shutter Houseは商業、83 Ochre Workshop Houseは住宅として追加した。
店舗住宅や工房に見える部分があっても、複合用途のシミュレーションは導入していない。

**83の屋根:** 初期の棟方向が参照と違った。正面に三角の破風が見え、棟が前後へ延びる形へ修正した。
Near/Compact/Farを同時に直し、軒と主要窓の印象が同じ建物へ戻った。
窓や設備が精密でも屋根方向の違いは補えない。

**82の外装:** タイルが明るいミント色に寄りすぎ、側面の帯は正面と同じ目地になっていなかった。
暗い青緑の色調へ寄せ、左右のタイル側面へ平たい目地を回した。
古さは面全体の汚しではなく、退色した看板帯や少数の雨筋・瓦の差で表した。

**Compactの屋根:** Near画像の後にLODを描き、傾斜屋根の上面が選別で失われる欠陥を確認した。
屋根部品の `[face +Y]` 指定と `append_box()` の上面選別を直し、屋根三角形の検査を追加した。
単に頂点数が減ったことを合格にしない。

**反復部品:** 現行生成器は `array_count` / `array_spacing` で編集可能な反復をまとめる。
この実装から、オブジェクト上限に対して実物らしいタイルや格子を縮めず編集単位を整理する方法を学べる。
途中の上限超過ログはここでは根拠として収録していないため、超過件数や失敗時の全文は断定しない。
配列にも展開後のinstance上限とgeometry費用がある。

根拠: [2棟の設計資料](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/older_neighborhood_buildings.md)、[画像・mesh照合記録](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/visual-reviews/older-neighborhood-2026-10-08/README.md)、
[`older_neighborhood.cpp`](../../engine/assets/older_neighborhood.cpp)、[`asset_preview.cpp`](../../engine/graphics/asset_preview.cpp)、
[`older_neighborhood_review.cpp`](../../tools/older_neighborhood_review.cpp)、
[`0f92908`](https://github.com/C0A2518617/Metroplex/commit/0f92908062b3029a91da2ddda830175a7be7a7ad)、
[`4590b27`](https://github.com/C0A2518617/Metroplex/commit/4590b272c2292128e14c5503200f0004d8c01610)。

当時の最終Linux集計は180件中166成功・13失敗・1未実行。clean基準 `6b07324` と失敗名・未実行名が一致したことは
[比較JSON](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/visual-reviews/older-neighborhood-2026-10-08/test-comparison.json) にある。
全体成功でもWindows受け入れでもなく、以後の変更に対する失敗免除でもない。

<a id="station"></a>
## 駅：発車案内は通路の外にあり、全表示面が読める必要がある

旧案内の屋根端位置は階段側の案内と重なって見え、前景の柱が表示内容を遮った。
`rail_station_information_anchor()` は階段開口より先の完全な柱間を選び、静的筐体と動的文字が同じanchorを使う。
[`d587603`](https://github.com/C0A2518617/Metroplex/commit/d5876031382c4b3cb472f5d11b21f6e014ff5656) は
表示面全体への視線検査を拡張した。後続の [`6e379a0`](https://github.com/C0A2518617/Metroplex/commit/6e379a0) と
[`de6a1fa`](https://github.com/C0A2518617/Metroplex/commit/de6a1fa) はLED表示・階段案内・出口表示との見え方を扱う。

身体の衝突、案内同士の重なり、視線の遮蔽は別の問題である。階段へ入る立体領域と、読む位置から表示面を見る領域の両方を確認する。
屋根梁、柵、設備、自販機、列の待機領域も同じ歩行レビューに入れる。
`station_equipment_tests.cpp` は階段・lift wellを塞ぐ三角形を、`station_paid_access_tests.cpp` は実経路の通過を、
`station_polish_geometry_tests.cpp` は実際の階段方向と案内の対応を検査する。

住宅へ転用できるのは「実経路と表示を共通座標で検査する」原則であり、駅の寸法や有料領域をそのまま使うことではない。

根拠: [駅モジュール](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/STATION_MODULE_PROTOTYPE.md)、[駅設備](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/STATION_EQUIPMENT_PROTOTYPE.md)、[歩行](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/STATION_PEDESTRIAN_PROTOTYPE.md)、
[`rail_station_information_anchor.h`](../../engine/graphics/rail_station_information_anchor.h)、
[`station_information_tests.cpp`](../../tests/station_information_tests.cpp)、
[`station_equipment_tests.cpp`](../../tests/station_equipment_tests.cpp)、
[`station_paid_access_tests.cpp`](../../tests/station_paid_access_tests.cpp)、
[`station_polish_geometry_tests.cpp`](../../tests/station_polish_geometry_tests.cpp)。

<a id="large-facility"></a>
## 大型施設：看板を増やす前に建物の用途を変える

28のオフィスと33の商業棟の改修では、広告追加だけでは商業棟の入口や用途の魅力が弱かった。
33を百貨店として、連続したオフィス窓から石・陶板の広い売場壁、深い端部窓、中央の奥まった玄関、展示窓、
上層の飲食回廊と屋上庭園へ組み直した。背面には搬入口と設備を持たせた。
広告は入口や使用中の窓を避け、枠・取付金具まで含めて壁面へ置く。

夜は執務室の部屋点灯、公共ロビーの連続した室内表現、看板・庇照明を分ける。
柵や天窓へ無条件に部屋点灯模様を付けない。外観用の展示商品や室内形状は、歩行可能な店内や店舗営業機能の追加ではない。

根拠: [大型施設の制作記録（2026-09-26）](../../references/production_guides/JAPANESE_LARGE_FACILITIES.md)、
[`department_store.h`](../../engine/assets/department_store.h)、[`japan_large_facilities.h`](../../engine/assets/japan_large_facilities.h)、
[`facility_advertising.h`](../../engine/assets/facility_advertising.h)。
当時の資料にはWindows撮影・buildの記録があるが、ローカル `out/` の全画像をこの文書作業で再確認したわけではない。
その検証履歴や同一revision更新の方針を、現在の新規資産の受け入れ結果・保存互換性方針へ一般化しない。

<a id="colonnade-villa"></a>
## Colonnade Wave Villa：正面偏重が生んだ浮遊袖壁・のこぎり屋根・枠体埋殺し

対象は **slot 2 Colonnade Wave Villa**（旧 Canal Row House）。
夜景照明のネオクラシカル大邸宅の写真をもとに制作したが、正面デザインの再現を急ぐあまり、側面・背面・屋根に重大な建築的・幾何学的欠陥が集中した。先行する高品質基準住宅（ChatGPT制作の `Two Tone Townhouse` [slot 44]）との比較レビューにより、正面偏重に起因する多数の死角が明らかになった。

**症状:**
1. **中空に浮く組積造盲壁:** 1階が開放された列柱ポルティコであるにもかかわらず、2階両側面に厚さ0.2m、高さ2.8mの重厚な組積造盲壁が配置され、側面視点で空中に巨大な石壁が浮遊していた。
2. **のこぎり状の波状天蓋:** 正面を特徴づける波状キャノピーが建物奥行き全体（8.2m）に渡る18段スラブとして押し出されていたため、側面・屋根から見ると階段状・のこぎり刃状の異様なシルエットになり、陸屋根としての雨仕舞いが破綻していた。
3. **開口部埋め殺しブロック:** 勝手口（サービスドア）のドア枠が単一の直方体ボックス（開口部全体を占める箱）として生成されており、ソリッドな石材の中にガラスと框が完全に埋没・隠蔽されていた。
4. **生活設備の開口部干渉:** 給湯器が背面主寝室の装飾窓を横断するように配置され、生活空間の説得力と採光・美観を著しく損なっていた。
5. **パラペット出隅の欠落:** 側面の波状スライスと背面の平坦パラペットの突合せ部に角ブロックがなく、斜め上や上面から見た際に黒い角穴（溝）が抜けていた。
6. **オブジェクト上限の危機:** 開口部を抜くために壁を2D格子状に細分化した結果、1壁面あたり60個以上の小直方体が発生し、Metroplexのドキュメント上限（`maximum_objects = 512`）に迫っていた。

**原因:**
正面および斜め3/4からの見栄えだけで合格とし、全周の正投影（側面・背面・屋根）で建築としての成立性を検証していなかったこと。また、枠体を四周部材に分解せず一体ボックスで置くモデリングミスや、開口部スライスの幾何学的直積分割に起因する。

**修正:**
1. **浮遊壁の撤去と開放バルコニー化:** 2階両側面の盲壁を撤去し、正面と調和するロートアイアン（鍛鉄スクロール紋様）リターン手摺を設置。柱頭から壁付ピラスターへ石造エンタブラチュア梁・アーキトレーブ梁を架け渡し、側面からも列柱とテラスの美しい抜け感と構造的説得力を確保した。
2. **装飾天蓋の局所化と防水陸屋根化:** 波状キャノピーの押し出しを正面列柱上部（Z: 1.15〜2.45m）に限定し、左右両端をエンタブラチュア梁で受け止めて主屋コーニスへ接続。主屋上部は全周パラペットと笠木、マンホール点検口、通気管を備えた平坦な防水陸屋根へ刷新した。
3. **枠体の周縁分解:** ドア枠を単一ボックスから「左縦枠・右縦枠・上枠・沓脱石（敷居）」の四周部材へ分解し、内部のガラス窓と框ドアを露出させた。
4. **サービスゾーンへの設備集約:** 給湯器を背面窓から左側面サービス壁面（勝手口横、Z=-4.52m）へ移設。左側面に給湯器・電気メーター・雨水竪樋、右側面にガスメーター・マルチエアコン室外機をまとめ、採光窓との干渉を完全排除した。
5. **全周モールディングと出隅クオイン:** 腰壁台座帯（Foundation Plinth, Y=0.54m）、階間胴蛇腹（Belt Course, Y=3.60m）、屋根軒蛇腹（Crown Cornice, Y=6.60m）を4面全周にシームレスに周回させ、主屋4隅に古典主義的隅ピラスター（Quoins）と笠木角冠石を設置して隙間を解消した。
6. **帯状区間ソート分割:** 開口部周辺の壁生成を1D区間ソート（左右ピア＋上下スパンドレル）の帯状分割（`wall_with_openings`）に改め、壁1面あたり数個の直方体で効率的に開口を抜くようにした。

**確かめ方:**
- 正面・斜め3/4・背面・左側面・右側面・屋根上面・歩行者街路・夜間・LOD（Near/Compact/Far）の計10視点によるBlender Cycles CPUパストレーシング検証。
- Metroplex DX12実機による全方向キャプチャとラスタライザ描画（カリング・法線・SSAO・アルベド）の検証。
- CTest幾何テスト・回帰テスト100%成功。Near頂点数 14,020、Compact 6,708、Detail 7,312 で Complementary LOD（6,708 + 7,312 = 14,020）を満たす。
- 旧revision 1（Canal Row House）をアーカイブ保存し、既存セーブデータ互換性を100%維持。

**再利用・教訓:**
「正面一枚の絵」からモデリングを開始しても、建物は全4面と屋根が自立する三次元立体である。
(1) 上階の壁は下階の支持構造と力の流れが一致しているか、
(2) 開口枠は内部を埋め殺していないか、
(3) 生活設備は採光窓を塞がずサービス動線上に配置されているか、
(4) 装飾庇と防水屋根は適切に切り分けられているか、
を必ず全方向のオルソ画像で照合しなければならない。

根拠: [Slot 2 & 36 制作記録](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/photo_houses_colonnade_and_louver.md)、
[`engine/assets/photo_house_2.cpp`](../../engine/assets/photo_house_2.cpp)、
[`engine/assets/photo_house_2.h`](../../engine/assets/photo_house_2.h)、
`out/visual-reviews/villa-cycles/colonnade-wave-villa-review.jpg`（過去のローカル出力）、
`out/visual-reviews/villa-dx12/`（過去のローカル出力）。

<a id="estate-refinement"></a>
## 事例：ID3 / ID4 の屋根・建具・敷地を住宅としてつなぎ直す

2026-10-09。Modern Eaves Court Villa と Yamate Tile Gate Estate を revision 3 に更新。

**症状:** 和風の素材名や松・門を持つのに、ユーザーの目標である Two Tone Townhouse のような住宅としての実感が薄い。

**原因:** 水平板の積み重ねで作った瓦屋根、開口全体を覆う窓枠、高台の薄い庭床と浮いた側壁、つながらない玄関段。
補助レンダラーも使用テクスチャの欠損を単色で代替しており、素材の判断を難しくしていた。

**修正:** 勾配・棟・丸瓦・軒裏、四辺枠、奥まったガラス、接地する擁壁と連続階段を構成。
Modern の大きな不透明ガラスと発光板は、透過ガラス・細い木の建具・実際の階段へ変更した。
高台の支持を足しても、車庫と階段の空間は埋めない。

**証拠と限界:** 実メッシュの全方向 CPU 画像と DX12 キャプチャ、窓の抜け・階段の支持・頭上余裕の検査、
旧 revision 2 の hash 照合を [修正記録](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/estate_refinement.md)に収録。元写真の再確認や大量配置の GPU 性能測定は今回の範囲に含めない。

**教訓:** 「日本らしさ」を装飾の数に置き換えず、屋根・建具・外構・生活動線の関係を実寸で成立させる。
部材名と画像の印象だけで完了扱いにせず、使用した素材実体も検証する。

<a id="grocery-hybrid"></a>
## 制作事例追補：ID8の青果店を局所画像と実寸立体で更新する

2026-10-11。対象はID8 `Corner Grocery`（青葉青果）の新revisionだけ。他の商業28棟へこの更新を自動適用しない。下記は制作判断と再利用する確認方法であり、未完了の検査を合格とする記録ではない。

**問題と判断:** 小さな青果を同じ球で大量に作ると、品目の差がなく、箱や店舗に対して大きすぎる陳列に見える。一方、店全体を一枚の写真にすると、斜めから見た台の厚み、実際の入口、通路が失われる。商品を描く面積と輪郭を別々に設計する。

**採用する構成:** 支持された傾斜陳列台と箱の内側に品目別の不透明画像を置き、手前の輪郭に少量の実寸立体を使う。店内画像は実際の通路から退いた棚や壁の奥へ置く。客の入口から床をたどれる空間、カウンターや棚、背面のサービス経路は立体として成立させる。画像だけに写る商品や棚は実物の3D部品数へ含めない。

**確認方法:** revision 1の文書・本番Near meshのhashと元敷地を保持する。新revisionでは入口・通路の連続性、画像面の支持とUV、果実と箱の比率、ガラスと看板の材質、LOD間の同一性を検査する。旧版と新版を同条件で撮影し、商品拡大だけでなく低い入口視点、斜め、背面、夜、LODを実画素で確認する。指摘後の修正は最終形状で再撮影する。

**記録の分離:** 素材の出典と観測・推定、画像生成の有無、Linux CPUで確認した範囲、Windows/DX12で未確認の範囲を区別する。頂点数削減だけでGPU性能改善とは扱わない。最終SHA、最終画像、LOD別実測、関連・集約検査と残る失敗は当該更新の制作記録へ残す。

再利用する手順は[商店の原則](make_building.md#commercial-hybrid)と[実装追補](make_building_implementation.md#commercial-hybrid-implementation)。

### ID8 revision 3：営業中・片付け・閉店後

revision 2の夜景では奥の写真棚だけが明るく、店先の商品・入口の照明と営業状態が連動していなかった。revision 3では営業時間を作者設定として定義し、閉店作業、商品と移動台の撤去、シャッター、看板と照明を同じ時刻判定へ接続する。既存revision 1/2はその形状と常時陳列を保持する。

制作・実測・画像の結果は [営業状態の記録](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/grocery_operations.md)へ集約する。この機能は外観描画であり、商業経済の営業時間制限や来客シミュレーションを追加するものではない。

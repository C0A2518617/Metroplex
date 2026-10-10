# 工業13棟の写真室内と作業場の仕上げ

2026-10-09。[ID15町工場のrevision 4](workshop_polish.md)で採用した写真室内と立体家具の組合せを、残りの工業13棟へ展開した。**ID16–21はrevision 3、ID84–90はrevision 2**。承認済みのID15はrevision 4を維持する。建物の件数は14棟のまま。

本書は今回の実装と受け入れ状況を記録する。[14棟の初回制作記録](industrial_rebuilds.md)にある成功記録とは別に、今回も必須ビルド、関連8試験、DX12スモーク3試験が成功した。実機で検出した重工業棟の写真面の継ぎ目を修正し、13棟の見た目を独立レビューで受け入れた。**共有深度処理の最終修正を含む再撮影・証拠梱包まで完了**。完了確認は2026-10-10 JST、画像と文書のディレクトリ名は制作開始日の2026-10-09を保持する。

## 用途ごとの室内画像

内蔵ImageGenで、13棟それぞれに事務室と製造・保管室を作った。各PNGは1254×1254pxの2×2アトラスで、左列が事務室、右列が製造・保管室、上段が昼、下段が夜。合計は**26種類の部屋構成、昼夜52区画を収めた13画像ファイル**。26部屋すべてが各建物の外から見えるという意味ではなく、実際の窓・搬入口の用途に応じた区画を使う。

各画像と同名の `.prompt.txt` に生成指示を残した。昼夜で同じ家具・機械・照明器具とカメラを保ち、光と外の明るさを変える指示で生成した。実在工場の内部写真を転載したものではない。採用PNGは生成出力の画素を後加工せず保存している。

|建物ID／現在revision|画像番号|アトラス|事務室の主題|製造・保管室の主題|
|---|---:|---|---|---|
|16／3|131|[fabrication](../assets_source/textures/buildings/industrial_rooms_fabrication_v01.png)|板金図面、鋼製机、書類棚|プレスブレーキ、剪断機、板材ラック|
|17／3|132|[warehouse](../assets_source/textures/buildings/industrial_rooms_warehouse_v01.png)|配車・伝票整理|パレットラック、段ボール、梱包台|
|18／3|133|[assembly](../assets_source/textures/buildings/industrial_rooms_assembly_v01.png)|CAD、検査票|組立作業台、部品箱、ボール盤|
|19／3|134|[freight](../assets_source/textures/buildings/industrial_rooms_freight_v01.png)|配車端末、運送書類|仕分けコンベヤ、通い箱、荷物棚|
|20／3|135|[foundry](../assets_source/textures/buildings/industrial_rooms_foundry_v01.png)|工程監視、検査書類|造型設備、砂型、天井クレーン|
|21／3|136|[automation](../assets_source/textures/buildings/industrial_rooms_automation_v01.png)|品質管理、測定器ケース|橙色ロボット、保護された作業セル|
|84／2|137|[textile](../assets_source/textures/buildings/industrial_rooms_textile_v01.png)|布見本、生産予定|織機、反物、裁断台|
|85／2|138|[food](../assets_source/textures/buildings/industrial_rooms_food_v01.png)|衛生管理、製造記録|ステンレス設備、蓋付き容器、清潔な作業室|
|86／2|139|[coldstore](../assets_source/textures/buildings/industrial_rooms_coldstore_v01.png)|温度管理、出荷書類|断熱壁、青い容器、密封荷物、冷却設備|
|87／2|140|[timber](../assets_source/textures/buildings/industrial_rooms_timber_v01.png)|木材見本、注文票|帯鋸、かんな盤、桟積み材、木工作業台|
|88／2|141|[printing](../assets_source/textures/buildings/industrial_rooms_printing_v01.png)|製版、紙見本、校正|印刷機、断裁機、積み紙、仕上げ作業台|
|89／2|142|[coatings](../assets_source/textures/buildings/industrial_rooms_coatings_v01.png)|色見本、製造帳票|密閉混合槽、配管、充填設備|
|90／2|143|[recovery](../assets_source/textures/buildings/industrial_rooms_recovery_v01.png)|計量伝票、配車端末|分別金属箱、圧縮設備、天井クレーン|

画像番号は[テクスチャmanifest](../assets_source/textures/buildings/textures.manifest)の131–143。ID15用の127–130は保持する。写真室内専用の材質識別で8bit画像番号を読み、通常の窓の乱数・透明ガラス・alpha cutoffと区別する。

## 写真面と実際の立体

窓には事務室または製造室の区画を割り当てる。開放搬入口では写真面を車両・歩行の通過領域より奥へ置き、枠、袖壁、床、支持材と組み合わせた。18・19・85・86は既存の2.2m奥の閉じ壁を写真面へ変えた。87は開放木材棟の実際の背面壁に2面を置き、中央のフォークリフト通路を残す。

重工業棟の幅広い写真壁は、搬入口の正面に幅6mの連続区画を置き、残りを左右へ分ける。初回の均等分割では21・88・90などの開口中央に写真の境界が現れたため修正した。修正版の正面昼夜画像で、通路や機械が開口の途中で別の透視図へ切り替わらないことを確認した。

写真の手前には実際の形を持つ設備・家具を追加した。板金工場は万力と工具収納、物流は棚と荷箱、組立は部品作業台、食品は清潔な梱包台、冷蔵は密閉容器、木材は木工作業台、印刷は印刷機と紙、塗料は密閉混合設備、回収は分別棚と検査台を使う。脚・架台・棚柱・照明の吊り支持を持たせ、既存の実形状と合わせて斜め視点の奥行きを作る。関連する棟には既存の架空社名「旭製作所」「港倉庫」の小さな看板を使う。

閉じたシャッターや不透明な扉を窓へ置き換えてはいない。**鋳物工場の長い屋根モニターと織物工場の長い北向き採光面は通常のガラスを維持**する。細長い採光帯へ部屋全体を貼り、屋根上に机や機械があるように見せないためである。

写真室内は窓のUV方向に従う**浅い視差を持つ写真面**であり、完全な3D室内やレイ交差によるinterior mappingではない。極端な近接・斜め視点では平面性が残り、同じ棟の複数窓では同じ区画を再使用する。実際の側壁や家具に奥の写真が隠れる場合もある。

## 点灯と周囲へ落ちる光

昼夜の画像を時刻に応じて混ぜ、事務室と生産・物流で異なる点灯時間を使う。下表は点灯・消灯の切替の中心時刻。実装は前後30分で滑らかに変化するため、瞬時に切り替わる営業時間表示ではない。

|建物ID|製造・保管室の開始–終了|事務室の開始–終了|
|---:|---|---|
|16|07:00–22:00|07:30–20:30|
|17|06:00–23:00|06:00–22:30|
|18|07:00–22:00|07:30–20:30|
|19|05:00–23:00|06:00–22:30|
|20|06:00–23:00|07:30–20:30|
|21|07:00–23:00|07:30–20:30|
|84|07:00–21:00|07:30–20:30|
|85|05:00–21:30|07:30–20:30|
|86|05:00–23:00|06:00–22:30|
|87|07:00–20:30|07:30–20:30|
|88|06:00–23:30|07:30–20:30|
|89|07:00–22:00|07:30–20:30|
|90|07:00–22:00|07:30–20:30|

この13棟では**02:00に写真室内・作業灯・搬入口からの光が消灯状態**となる設定にした。環境光や月光による反射まで消えるわけではない。事務室区画が実際に割り当てられていない棟では、その事務室時間は外観に現れない。

搬入口から床・袖壁・前庭へ落ちる光は、棟内の座標と実際の開口幅・高さ・床高から範囲を限定して加算する。高床の物流ドックでは低い前庭へも弱く光を落とす。食品・冷蔵は冷たい白、鋳物は少し暖かい色に分けた。形状に結び付く近似照明であり、物理的な間接光の計算ではない。正本は[時刻と開口範囲](../shaders/industrial_interior_lighting.hlsli)。

## 保存互換と編集元

各棟のUUID、完成敷地、原寸配置の方針を保持し、新しいrevisionを発行する。最新の編集元は `assets_source/projects/buildings/*.massetproj`、過去の版は同ディレクトリの `archive/` に残す。今回の13棟について、写真室内を適用する前の生成器は `previous_document()` で再現し、旧文書の遠景には新しい仕上げを適用しない。

工業分の保存対象アーカイブは**計22版**。ID15のrevision 1・2・3が3版、ID16–21のrevision 1・2が12版、ID84–90のrevision 1が7版になる。新しい自然成長・直接配置は最新revisionを選び、既存セーブの配置済み建物は保存されたrevisionを解決する。

生成器は[小規模](../engine/assets/industrial_small.cpp)、[中規模](../engine/assets/industrial_medium.cpp)、[重工業](../engine/assets/industrial_heavy.cpp)。[共通の写真材質](../engine/assets/industrial_interiors.h)と[カタログ統合](../engine/assets/industrial_rebuilds.h)を通じて接続する。写真面接合を修正した後の工業技術レビューで22旧版のハッシュ、編集/runtime往復、4回転での保存復元が通った。

## 検証と証拠の状況

最終 `web-ui-release` ビルドは成功した（`out/dev-check/build-20261009T153050Z-6bcc3af3.log`）。写真面接合修正後の関連8試験もすべて成功（`out/dev-check/industrial-interiors-related-final.log`、8/8）。実際のDX12を用いるスモーク3試験も成功した（`out/dev-check/industrial-interiors-dx12-final.log`、3/3）。全体の214試験を再実行した結果ではない。編集元と再配置後のstaged assetsの `.massetproj` ハッシュ一致も確認した。

[共有描画監査](industrial-interiors-render-audit-2026-10-09.md)では工場番号と植生LODの共有欄の衝突を検出し、工場タグ・建築材質bit31を確認して深度処理から除外する修正を確認した。[小規模・中規模8棟の実機レビュー](industrial-interiors-independent-review-2026-10-09.md)と[重工業5棟の実機レビュー](industrial-interiors-heavy-visual-review-2026-10-09.md)はいずれも受け入れ可能と判定した。形状・材質を変えない最終深度修正後にも13棟を再撮影し、最終証拠を再梱包した。

|確認対象|現在の記録|
|---|---|
|必須 `web-ui-release` ビルド|最終深度処理修正を含む版で成功|
|工業技術レビュー、関連テスト|写真面接合修正後に8/8成功|
|実際のDX12スモーク検査|3/3成功|
|22旧版の不変性、保存復元、4回転|工業技術レビューで成功|
|Near/Farの搬入・歩行・保守経路、支持|実三角形による工業技術レビューで成功|
|編集元とstaged assets|再配置後の `.massetproj` ハッシュ一致|
|編集オブジェクト・頂点予算|写真面接合修正後の以下14棟すべて上限内|
|実機の昼夜・消灯・全周画像|13棟の独立レビューで受け入れ。最終深度修正版156画像の再撮影・証拠梱包も成功|
|多数棟のCPU/GPU時間、draw call、影コスト|未計測|

計測元は `build/web-ui-release/out/industrial-rebuild-review/factory-ID-metrics.txt`。上限は512オブジェクト、Near18,000頂点未満、Far10,000頂点未満。ID15は既存の承認版を含めた回帰確認である。

|ID|revision|編集オブジェクト|材質|Near頂点|Compact頂点|Detail頂点|Far頂点|
|---:|---:|---:|---:|---:|---:|---:|---:|
|15|4|222|24|6,412|2,612|3,800|5,236|
|16|3|124|18|3,928|1,508|2,420|2,728|
|17|3|153|18|5,684|2,044|3,640|3,092|
|18|3|193|20|5,552|2,972|2,580|3,680|
|19|3|197|20|5,580|3,120|2,460|4,068|
|20|3|213|17|7,248|3,648|3,600|5,272|
|21|3|226|17|7,824|4,004|3,820|5,376|
|84|2|325|18|9,356|2,716|6,640|6,948|
|85|2|102|19|3,532|1,372|2,160|2,236|
|86|2|148|20|4,568|2,168|2,400|3,224|
|87|2|121|19|4,664|2,404|2,260|2,456|
|88|2|169|17|5,864|3,024|2,840|3,952|
|89|2|382|17|14,280|7,520|6,760|9,448|
|90|2|416|17|13,128|5,388|7,740|9,744|

変更前52画像と変更後156画像、計208実機画像を保存した。今回の比較では12:00の昼、20:00の夕刻、21:00の夜、02:00の消灯を区別し、斜め・正面・街路・背面・左右・屋根を確認する。20:00は木材棟の消灯前を比較できるよう追加した。変更前後は同じ建物、カメラ、original配色、露出条件で比較する。[撮影スクリプト](../scripts/capture_industrial_interiors.ps1)は変更後の13棟×12視点を指定する。

原寸PNGと撮影ログの保存先は `out/visual-reviews/industrial-interiors`。最終梱包検査で208画像、52組の同条件比較、13枚の生成原画像、22旧版、36比較シートを照合して成功した。撮影バイナリ・全CSO・各PNGのSHAを検証し、専用画像13枚・現行編集元13件・旧版22件は配布先のstaged assetsとも一致する。正本は[証拠manifest](visual-reviews/industrial-interiors-2026-10-09/evidence-manifest.json)。写真面の接合を確認する回帰検査もNear/Far両方で通った。

## 昼夜の実機一覧

下記は同じ原寸PNGを等倍比率で縮小した比較画像。色・露出は加工していない。各棟の全12視点と変更前後比較は証拠manifestからたどれる。21:00の木材棟は営業終了後で、20:00の点灯中は同棟の全視点シートに収録する。

|対象|正面の昼夜|斜めの昼夜|
|---|---|---|
|16・17・18|[加工・倉庫・組立](visual-reviews/industrial-interiors-2026-10-09/front-overview-1.jpg)|[斜め](visual-reviews/industrial-interiors-2026-10-09/overview-1.jpg)|
|19・20・21|[物流・鋳物・ロボット](visual-reviews/industrial-interiors-2026-10-09/front-overview-2.jpg)|[斜め](visual-reviews/industrial-interiors-2026-10-09/overview-2.jpg)|
|84・85・86|[織物・食品・冷蔵](visual-reviews/industrial-interiors-2026-10-09/front-overview-3.jpg)|[斜め](visual-reviews/industrial-interiors-2026-10-09/overview-3.jpg)|
|87・88・89|[木材・印刷・塗料](visual-reviews/industrial-interiors-2026-10-09/front-overview-4.jpg)|[斜め](visual-reviews/industrial-interiors-2026-10-09/overview-4.jpg)|
|90|[金属回収](visual-reviews/industrial-interiors-2026-10-09/front-overview-5.jpg)|[斜め](visual-reviews/industrial-interiors-2026-10-09/overview-5.jpg)|

```powershell
python3 -B scripts/dev_check.py build
& scripts/capture_industrial_interiors.ps1 -Phase after -Output out/visual-reviews/industrial-interiors/after
```

上記は再現用コマンド。受け入れ対象のビルドはログと撮影manifestのSHAで識別する。

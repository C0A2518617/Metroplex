# 日本の中密度商業 — 第2便（11 / 39 / 73）

作業branch `codex/systems-visibility-review`。開始HEAD `14fcb23aca4c44e457f7a450e7cfb466571bca5a` とremoteの一致を確認して開始。今回は3棟、累計5/11棟の区切り。完成済み49/50 rev2および低密度の制作物を変更せず、残り6枠はまだ元のrevision1。

実装・65画像の公開commit: [`d6981b43006b39ff7552797566ed3b0aacf9a121`](https://github.com/C0A2518617/Metroplex/commit/d6981b43006b39ff7552797566ed3b0aacf9a121)。空のbare Gitへこのcommitを取得し、65 PNGのGit blobとSHA256が一致した（[公開画像検証](remote-image-verification.json)）。後続の証跡commitは画像を変更しない。ゲーム素材のLFSを維持し、確認PNGだけ65のexact-path例外を追加。新規LFS原本はない。

## 新revisionと寸法

|ID|新revision / 名称|旧revisionを保存|敷地 / 5階躯体|既存商業雇用枠|
|---|---|---|---|---:|
|11|2 / Aoba Seminar and Offices|1 / Central Shops|10×13m / 下部8×9m、上2階8×7.8mへセットバック。地上3.2m＋上階3m×4|11.171875|
|39|2 / Kohaku Showa Tenants|1 / Corner Passage|9×14m / 6.8×9m、地上3.1m＋上階2.7m×4。背面2便階段・袖看板|10.828125|
|73|2 / Yoimachi Dining Tower|1 / Neon Lane Tenants|12×14m / 9.6×9m、地上3.5m＋上階3.15m×4。屋上広告・厨房排気塔|14.4375|

雇用枠は既存式 `敷地面積×.55×5/32`。人数の同時収容・座席数を意味しない。実躯体床面積の目安は11が約341m²、39が306m²、73が432m²で、55%の敷地利用率を基にした推定357.5/346.5/462m²と比較可能な規模にした。共用・設備・外階段を売場面積へ二重加算しない。各枠は商業・中密度・level2・scale1を維持し、狭すぎる敷地への縮小選択は拒否する。

塾・事務所・飲食・時計修理等は外観と限定来店行動の表現。新たな教育サービス、オフィス雇用分類、飲食収益や都市全人口の室内探索を追加していない。旧セーブのID/revisionは旧敷地・旧文書に解決する。

## 見分けられる形状と使い方

- **11：1990年代風の塾・事務所。** 地上「青葉文具」、2F青葉ゼミ、3F個別指導、4F水城設計、5F事務所。細い独立共用入口、青い方立と窓広告。上2階のセットバックと防水床・正面/側面手摺、屋上水槽の支持架台で輪郭を変える。
- **39：昭和の狭小テナント。** こはく時計店、洋裁さくら、つばめ商事、貸事務所、ひより画室。小タイル、低い階高、細い袖看板、後付け室外機。背面階段は2便の踏段・荷重支持桁・踊場・手摺・柱・上階扉を持つ。階段の上階避難シミュレーションや実建築の法規認証はない。
- **73：駅前の飲食雑居。** 宵町食堂、焼肉七輪亭、居酒屋宵の花、食事処こみち、カラオケ月灯。階別横看板と縦看板、支持柱のある屋上看板、外壁ブラケット付き厨房排気塔、背面搬入庇。複数店の閉店を同一にしない。

開口は壁の帯・柱、見込み0.2mの建具、奥の不透明な部屋疑似面から作る。全階に家具を置かず、1階だけカウンター・壁側陳列・天井灯を配置。舗装から段差なしの1.24m店舗入口、別の共用入口、裏口、手荷物搬入の小さな床、入口と離れた2台の駐輪を設けた。トラック荷捌き場や車寄せがあるとは称していない。

各棟3つの決定論的外装配色。変更対象はWall/Accentのみ。看板、文字、ガラス、室内疑似面、設備は保護し、Farにも確定済み材質を引き継ぐ。日本語看板は架空名のNoto Sans CJKベクトルアウトライン。新規ビットマップ生成はない。既存テクスチャはLFSを維持、新規OBJはテキスト原本として通常Git管理。フォントOFL、原本hash、生成スクリプトを同梱する。

## 営業・点灯・歩行

既存4スケジュールをobjectごとに選ぶ。地上11/39は08:00–20:00、閉店作業20:00–20:30。11の上階広告/窓は08:00–22:30。73地上と2F/4Fは08:00–22:30、3F/5Fと屋上看板は20:00–02:00、縦看板は各階のテナントと同じ回路、各30分退店猶予。これは既存の限定スケジュールからの近似で、店舗ごとの現実の営業時間設定機能を追加したものではない。共用入口灯は全棟24時間。点灯疑似面は半数程度、非点灯窓と混在させる。03:00閉店画像では全店舗回路が閉じ、共用灯が残る。

旧低密度0–8と第1便9/10の照明ordinalを変更していない。新3棟には共通の**ordinal15＝中密度の地上限定照明領域**を割当てた。これは建物IDではなく、今後も同じ内部領域を予約する建物で共有する。HLSLの補助反射範囲はx(-2.8,1.2)、z(-2.5,3.8)、y(.15,2.90)m、照明中心(-1,2.85,0)。共用廊下・上階・外壁へ照明を漏らさない。異なる内部配置をこの番号へ無検証で追加しない。

来客は既存のカメラ100m周辺・全体最大12人・1棟1人試作を利用し、地上店舗のみへ進む。x=.65mの入口から閲覧・支払へ進み同じ通路で戻る。上階テナントへの人物移動は未実装。閉店時は新規入店を止め退出し、ガラス戸とブラインドを閉じる。歩道候補には前便の0.525m身体余裕を使い、実Near/Compact三角形と床支持を4回転で検査。禁止領域・道路接続不能・旧revision・距離外では人を出さない。

## LOD・負荷

|ID|Near 頂点 / 三角形|Compact 頂点 / 三角形|Far 頂点 / 三角形|
|---|---:|---:|---:|
|11 rev2|13749 / 6427|11805 / 5503|248 / 132|
|39 rev2|18396 / 8688|14388 / 6732|200 / 108|
|73 rev2|14559 / 6501|12711 / 5625|224 / 120|

基礎・敷地込み。予算はNear24000/12000、Compact15000/7500、Far360/180。Compactは自転車や陳列小物、細い窓縦桟等を除去し、開口・主要看板・昭和階段の踏段/桁/主要手摺は残す。NearはCompact＋Detailの正確な分割として検査。Farは不透明な躯体・屋根・セットバック・看板/階段の輪郭だけで、透明面・室内・家具・細設備・文字OBJは除く。

3種を各4棟、4×3に置く12棟・12seedの実メッシュ生成を計測する。Near186816頂点/86464三角形、Compact155616/71440、Far2688/1440。撮影終了後の3回の生成時間は中央値80.7/61.7/15.8ms、範囲49.3–155.9/55.9–64.3/15.7–16.3ms。Nearのばらつきが大きく、実機フレーム性能への外挿はしない。個別結果は各[metrics.txt](11/metrics.txt)に記録。計測はsteady_clockによるCPU側メッシュ生成処理の経過時間で、GPUフレーム時間とは別。DX12 GPU時間・draw call・影・VRAMは未測定。Windowsで同じ12棟配置とLOD遷移を確認する必要がある。

## 画像・修正履歴

[3棟昼夜一覧](batch2-day-night.png)。各棟21条件、計63枚と一覧、[12棟・4回転の配置参考](block12/block-day.png)の計65画像を納品する。12棟画像は各棟のpreview seedを4回転して配置したもの（`create_block.py`で再生成）。CPU計測は別途12seedで行う。

- [11 昼](11/near-day.png) / [夜](11/near-night.png) / [閉店](11/near-closed.png) / [正面](11/front-day.png)
- [39 昼](39/near-day.png) / [夜](39/near-night.png) / [閉店](39/near-closed.png) / [裏階段](39/rear-day.png)
- [73 昼](73/near-day.png) / [夜](73/near-night.png) / [閉店](73/near-closed.png) / [裏排気](73/rear-day.png)

production mesh/UV/材質・営業metadataを出力したBlender4.3.2 Cycles CPU参考レンダー。1280×720、32samples、seed71。3棟共通で昼12時、夜21時、閉店03時。ゲームのsanitize後カメラを使うが、実ゲーム/DX12撮影ではない。Far画像は輪郭比較のためmediumカメラに拡大した診断で、実際の自動LOD切替距離の画像ではない。route-dayだけ高さ2.10mの切断図。ガラス・間接光・反射・ノイズはネイティブ描画と異なる。

初回レビューで上部輪郭が似すぎたため、11の上2層をセットバックし、水槽を空調機と干渉しない位置に変更。昭和ビルは小タイルへ変更し、外階段へ支持桁を追加。11のセットバック手摺に文字が隠れないよう上階広告を上げた。73の縦看板は棟全体の深夜回路から各階テナントの回路へ合わせ、焼肉/食事処だけ閉店後も袖看板が点灯し続ける不整合を修正した。初回39の文書object数上限を超えた問題は、同じ踏段・手摺子を既存のarray機構で生成することで解消し、上限は緩めていない。

最終63条件を原寸中心切出しでも確認し、12棟配置と一覧を合わせた65画像を検証した。生成元64メッシュ記録と画像SHA256は[ローカル照合](local-image-verification.json)、公開後の再取得は[remote-image-verification.json](remote-image-verification.json)に保存した。ローカル検証時に64件の生成元メッシュも照合し、その後再生成可能な生メッシュをGit対象外へ移したため、remote記録のsource mesh検査数は0、画像65件の検査数は65となる。

## 検証と685/693行の基準差

正式 `web-ui-release` configure成功。正式buildはLinuxに `metroplex_web_ui_probe` がなく停止（[ログ](official-build.txt)）。関連ターゲットは個別build。[最終形状6件](final-geometry-tests.txt)は成功。後続の袖看板回路修正後も[同じ6件](final-circuit-tests.txt)が成功。旧分類のproduct geometryテストは新用途の現行版ではなく保存済みrevision1を対象に修正し、固定期待件数と旧hash定数を変えていない。[修正後結果](final-product-tests.txt)。

集約の単位を明確に分ける。

1. 先行低密度のbaseline `ba3a507529f65d9a2c2de74f77b1e4e755c27e22` は685 `FAIL:`行／12式。
2. 第1便のbaseline `14e6e6276ff8503107293da809c057ed11b214e5` と今回開始HEADは693行／13式。差は8つの既存道路/植生PNGがLFSポインタだったことによる `FAIL: requested`。
3. 今回、変更前の集約実行ファイルを保存・SHA256記録してから、その8原本だけを取得。ソースや期待値を変更せず再実行すると685行／12式になった。残る行の順序SHA256は先行と同じ `05992baa20b4ad50a64741e143b531790538176f9de6f417cb34970679ca17e7`。
4. 同じ原本・環境で今回変更後の集約を比較し、685行／12式、順序hashまで完全一致。詳細は[基準照合](baseline-reconciliation.json)、[変更前実行ファイル](baseline-binary.json)、[前後比較](failure-comparison.json)。これらは685件のテスト失敗という意味ではない。集約abort後の検査は未評価であり、全テスト成功とは扱わない。

94個の開始時現行文書とNearメッシュの固定hashを今回のfixtureへ保存したため、前便49/50 rev2も保護する。170個の歴史文書・メッシュも別検査。新旧revisionの直接配置、保存codec、復元、成長選択、敷地拒否、意味別配色、63seedのFar材質、LOD上限・分割、複数棟、歩行・閉店を専用検査する。旧版の期待hashは緩めない。最終選択23件は22PASS、集約1件だけ既知abort（[ログ](delivery-tests.txt)）。170個の歴史Nearメッシュも一致（[記録](legacy-170-mesh-parity.txt)）。

```sh
cmake --preset web-ui-release
cmake --build build/web-ui-release --target metroplex_medium_commercial_review metroplex_storefront_pedestrian_tests -j 4
ctest --test-dir build/web-ui-release -R 'metroplex_medium_commercial_|metroplex_storefront_pedestrian_tests' --output-on-failure
build/web-ui-release/bin/metroplex_medium_commercial_review assets_source /tmp/medium11 11
blender -b -t 4 --python docs/visual-reviews/medium-commercial-batch2-2026-10-12/render.py -- /tmp/medium11 11
```

今回CMake/Ninjaは一時ディレクトリ `/tmp/metroplex-build-tools` のPATH/PYTHONPATHで実行。禁止BATは使用していない。

## 残り6棟への続行

完了は11/39/49/50/73、全てrevision2。以下は下書きであり、未実装の用途へ保存済み建物を置換していない。

|ID / 現在revision1名称|次の業態|敷地・輪郭の下書き|
|---|---|---|
|53 Civic Terrace Block|地域スーパー|広い低層売場＋上階倉庫/事務。搬入口と買物客・駐輪を分離|
|68 Corner Retail Court|家電/家具専門店|奥行ある大売場、大型看板、別の荷捌き・サービスコア|
|58 Mitsuba Department Store|小型百貨店|重厚正面、ショーウィンドー、複数入口と機械室の強い屋上|
|12 Station Mall|駅前商業ビル|複数入口と公共通路、敷地内支持の連絡通路。隣地へ未接続の橋を延ばさない|
|41 Terrace Exchange|ビジネスホテル|反復客室窓、常時開放ロビー、車寄せ、給湯設備。宿泊経済は追加しない|
|75 Luna Corner|娯楽ビル|ゲームセンター/カラオケ、少ない外窓、夜間ロビー、設備塔|

次便53/68/58、最後12/41/75を想定。remoteHEADとclean statusを確認し、新94資産hashを固定してから着手。次便の専用reviewで12棟の混在配列も次の完成組へ更新する。新レイアウトを今回の共通地上照明領域へ割り当てる場合は、廊下と外壁へ漏れないか先に確認する。残りを今回と同じ5層の箱で量産しない。敷地・階高・実面積と既存商業容量を再照合する。

各便は新revision・旧版保存、3配色、営業時間、歩道接続・回転・禁止領域、LOD予算、画像実画素レビュー、通常pushと空cache取得hashを繰り返す。最終便で11棟の厳密集合、対応表、昼夜一覧、LODとテスト、Windows残課題を集約する。

次便fixtureの採取例（変更前に実行）:

```sh
g++ -std=c++20 -O2 -I. docs/visual-reviews/medium-commercial-batch2-2026-10-12/snapshot-baseline.cpp build/web-ui-release/lib/libmetroplex_engine.a -lpthread -o /tmp/medium-snapshot
/tmp/medium-snapshot > /tmp/next-batch-current-hashes.txt
```

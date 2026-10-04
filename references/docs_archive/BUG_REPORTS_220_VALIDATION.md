# 220件対応の検証記録

2026-09-29の追加スクリーンショット評価と修正は [日本の街並み・販売用画質のレビュー](VISUAL_REVIEW_20260929.md) を参照。以下は220件統合時の記録であり、追加修正後の画像・試験結果は同レビューに分けて記録する。

対象は `bug_reports_corrected.csv` の全220行。元CSVのSHA256は `563091B0D6EB21A5DC58D72BA962AE2F853884252EFDFF3B958A06BBC681667E`。実装経路は [対応台帳](BUG_REPORTS_220_COVERAGE.md)、見た目の調整方法は [Inspectorガイド](BUG_REPORTS_220_INSPECTOR.md) を参照。

## 自動検証

最終段階で `python3 scripts/dev_check.py test` を実行。Web UIは26ファイル・126テスト合格。CTestは143件を実行し、初回137件合格・6件失敗。初回ログは `out/dev-check/test-20260928T163834Z-2e03ff21.log`。初回失敗の記録は保存している。

修正後の必須 `web-ui-release` 全ビルドとステージ済みUI確認は合格。最終ビルドは `out/dev-check/build-20260928T174913Z-e666e377.log`。失敗箇所と関連部分を `retest-20260928T170020Z.log`、`retest-20260928T172445Z.log`、`terrain-final-20260928T175045Z.log` で再検証し、すべて合格した。途中で追加した道路高さの単独回帰を含む144件すべてに合格結果があり、未実行・未解決のテストは0件。全体一括実行を繰り返したという意味ではない。機械集計は `out/implementation-220/final-test-results.json`。

|修正した検証項目|原因と扱い|
|---|---|
|テクスチャ登録・寸法|追加4資産を含む122登録へ更新。各資産の名前・パス・寸法も検査|
|丸信号灯・道路補修面|形状変更に合わせて頂点数と高さを更新。速度表示の16頂点だけ1mm低い生成側の不具合も修正。道路横断勾配の誤差制限は維持|
|旧Building保存形式|旧PODレコード長でv3/v4データを構成。旧形式は読込後に現行ハッシュを再計算。切詰め・余分なバイトは拒否|
|混合用途の過剰供給|新しい工業・オフィス床を含む全雇用部門が過剰となる条件へ更新|
|記事の言語切替|発行順で変わる番号から、`journal.welcome` の固定キーによる対象選択へ変更|
|植生の段階転送|2ms予算の複数フレーム転送を考慮。全体公開前の実描画インスタンス増加、重複防止、転送量を検査|
|Shader文字列契約|Windowsの改行コードを正規化。意味上の検査は維持|

## 経済・都市シミュレーションの検証範囲

|CSV番号|主な回帰テストと検査内容|
|---|---|
|167–173|`economy_extensions_tests.cpp`：24か月の公共投資と有限労働・資材、48か月の投資終了後の減衰、需要倍率の範囲。`growth_economy_tests.cpp`：住宅・事業・建設の時間差|
|169|`business_cycle_news_tests.cpp`：5局面、Advisor導線、Feed変化|
|175|`economy_extensions_tests.cpp`：計画発表・取消と道路/鉄道完成による地価変化|
|178–185|同テスト：債券の満期延長・減免・金利・借入停止・回復と保存、市有空地の売買・現金・保存|
|186–202|同テスト：サービス物量、所得別購入、家庭/企業設備の資金・在庫・労働・工期、飲用水、井戸・スプリンクラー、産業用水・廃棄物|
|203–212|同テスト：Mixed床、私立医療・教育の利益と入退去、無建替転換・保存、Auto用途のヒステリシス。`interchange_access_tests.cpp`：実道路接続・一方通行。`tenant_appearance_tests.cpp`：看板・UV・復元|
|213–219|`economy_extensions_tests.cpp`：GPUの電力/水/資源制約、価格・投資・供給過剰、隣接chunkへの在庫移送|
|220|同テスト：20業種のGDP・雇用・税・輸出の帰属と総和|

これらは数量と保存・復元の回帰検査であり、全都市の長期プレイ感を一意に決めるものではない。

## 画像比較による模型感の確認（165）

同じ20万人都市・1080p High・100mのLOD復帰画像を比較した。比較元は `out/implementation-220/lod-return-fixed-20260929-0028/result.txt.lod-settled.bmp`、比較先は `out/implementation-220/lod-new-1080-20260929-0042/result.txt.lod-settled.bmp`。さらに最終全体テストの `build/web-ui-release/station_photo_test/neutral.bmp` を目視した。

- 復帰後の建物輪郭・道路標示・車両を維持した。近景の小物を中景の面へ置き換える処理だけで、建物の外形が欠落する状態は観察しなかった。
- 駅前の未舗装の三角形・帯状の地面が模型感を強めていた。比較先では一部改善したが残差があったため、中心市街地の残余セルにも管理地表を補う修正を追加した。`station-ready-20260929-023224/result.txt.scene.bmp` で草地の残差が舗装に置き換わり、道路標示・車両が揃うことを目視した。
- 同じ高さの屋上縁・窓列が規則的に並ぶ箇所は、なお模型的に見える。追加した用途別構成、屋上設備、敷地装飾に加え、`building_service_detail_density` / `parcel_detail_density` / `materialRoughness` / `decalStrength` で強弱を調整できる。
- 日陰の樹冠は小さい画角では黒い塊として読める。`vegetationDetail` / `vegetationColorVariation` / `shadowStrength` / `contactStrength` を同一カメラで調整する対象として残す。
- 1080pでは細い電線・柵・窓縁の点状の目立ち方が残る。LOD往復の最終復帰画像でも比較し、4Kでは読み取りやすいことを確認した。詳細半径・画面上サイズ・ヒステリシスはInspectorから変更できる。

「模型感が完全に消えた」という判定には置き換えず、確認した箇所と調整手段を記録する。

## 実機性能と撮影

RTX 3080 / Ryzen 9 3900Xで測定。人口、解像度、品質、画角ごとの値と元画像を `out/implementation-220/performance-checkpoint.md` に保存。4K Cinematic既定は28.73 FPS、GPU予算16.5ms適用時は57.70 FPSで、後者は影・詳細・後処理の品質削減を含む。1080p Highの100K・1M・10M近景と80M最大ズームアウトは約59 FPS（60制限）。別機種や任意の画角の性能保証にはしない。

|最終確認|成果物（`out/implementation-220/` 以下）|結果|
|---|---|---|
|実千葉DEM|`chiba-final-20260929-025149/`|切土200.39・盛土141.91、12006標高sample更新。Close/Blockで道路連続性を目視。画像5枚・正当性/資源上限検査合格。厳密な60FPS契約は不合格のためexit4を保持|
|駅前地表と道路|`station-ready-20260929-023224/`|中心市街地222セル、残余9セルの管理地表。近景道路LOD完了後に撮影、標示と車両を目視|
|新規都市90秒・100倍速|`new-city-final-20260929-0220/`|tick600で最初の転入。最終人口6、住宅condition1、保存/再読込成功|
|80M都市を見渡す8km|`city-fit-final-20260929-0251/paused-static/`|58.35 FPS、p95 17.19ms、GPU9.14ms。道路LODは容量上限によりMedium維持（requested Far、`road_lod_capacity_fallback=1`）。flowのみの表示を個別actor待機と混同する不具合を修正|
|基準4視点|`references-20260929-025352/`|street/rooftops/hero/night、都市セーブ、条件manifest。組込み撮影コマンドの1080p High固定値で撮影・目視。4Kと誤記しない|
|新LODの往復|`lod-new-1080-20260929-0042/`、`lod-new-1440-20260929-0046/`、`lod-new-4k-20260929-0049/`|各120枚・復帰静止画。各`lod-review.mp4`は保存した元BMPから20fpsで作成した比較用動画（実測フレームレートの動画ではない）|

実DEMの道路直近の埋没は解消したが、常駐地形と広域地形の遠方の外周に薄い幾何LODの継ぎ目が残る。これは美観の完全解消として扱わず、画像に残した制約である。また4K Cinematic既定で常時60FPSを達成したとはしていない。聴感バランス・全画角の美観・任意都市の長期プレイ感は、Inspectorと通常プレイで調整する範囲。

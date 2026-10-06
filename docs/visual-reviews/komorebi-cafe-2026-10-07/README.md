# 喫茶こもれび：窓・内装・昼夜の仕上げ

対象は builtin 9 `Neighborhood Cafe`。ID、5 × 6.5 m の敷地、商業・低密度の選択条件を維持。

![昼12時](day.png)

![営業中21時](night.png)

![閉店後02時](closed.png)

## 変更

- 実際のテーブル2卓・椅子4脚・カウンターを残し、Sol が ImageGen で作った控えめなウォールナットと市松Pタイルを適用。床は4 × 4枚 / 1.212 m リピート、1枚303 mm。文字やガラス反射を素材画像へ焼き込んでいない。
- ガラスを実際の店内描画の後に合成。昼は環境反射、斜めでは反射が強くなる Fresnel 応答、夜は店内の視認性を保つ。窓に住宅用カーテンや自己発光が誤適用されないようにした。
- 店内の3灯に対応した局所的な暖色照明で席・床・カウンターを照らす。外灯・看板下照明・玄関の踏み石にも夜の明かりを与える。壁を発光素材で代用する処理は撤去。
- 08時頃から営業、22:30–23:00に消灯する描画上の設定。外灯・看板照明は日中消灯し、店内は営業時間中に点灯。02時の消灯を実機確認した。営業時間は経済シミュレーションへの変更ではない。
- ガラス入りの木製入口ドア、欠けていた入口上壁、天井、見切り、勝手口の隙間、妻壁と屋根の干渉を修正。看板を窓・日除けの中心に合わせた。
- 軒樋は底・両側の立ち上がり・端蓋・落とし口を備えた形状。背面にも緑の腰壁を回し、換気フード・メーター箱・配管を追加。傾斜に合わせた脚の上に小型室外機を載せ、屋根から背面壁へ冷媒管カバーを接続。日除けは固定式の金属支持枠を持つ。

## 素材と参考資料

`assets_source/textures/buildings/cafe_refine_walnut_v01.png`（ID125）と `cafe_refine_floor_v01.png`（ID126）。各1254 × 1254 PNG、同名 `.prompt.txt` に生成条件を保存。メーカー写真の複製ではなく独自の素材表現。

床寸法と素材の参考：[東リ マチコV](https://www.toli.co.jp/product/search/floor_product/162)、[マチコVの歴史](https://www.toli.co.jp/product_floor/matico/)。内装素材の参考：[サンゲツのカフェ事例](https://www.sangetsu.co.jp/case/detail/0235.html)。

## 確認

- `build.bat build` による **web-ui-release** 全ターゲットビルドと staged Web UI 検証に成功。最終ログ：`out/visual_review/cafe-build-delivery.log`。
- 関連CTest **7/7成功**：staged_building_geometry、building_detail、building_base、kansa_building_rebuild、metropolitan_building、product_geometry、asset_preview。[ログ](tests.log)。
- 透明描画のCPU判定がローカル座標を詰めた頂点にも通ること、回転・拡縮後も照明座標がずれないこと、街路灯として誤検出されないこと、敷地・既存9000頂点予算内であることを検証。
- 昼・夜・背面・遠景・閉店後を実機PNGで確認。[撮影入力とハッシュ](capture-manifest.json)。`eye` は低角度の診断用で、通常の地形追従を停止する。
- 検証範囲を広げた際、先に改良した住宅の ImportedMesh 境界が旧屋根の寸法のままだった問題も修正。屋根と屋根裏壁を分けた現在の構成に形状テストを合わせた。住宅の昼再撮影は従来画像との差が最大1/255、3階調を超える変化は0画素で、形状・材質の見た目を維持。

## 実装の範囲

最終 `real_like_japan` 評価は **needs_attention**。[評価全文](final-review.json)。昼夜の佇まいは評価されているが、室外機の支持、メニュー板の用途、正面タイルと側面塗装の境界に指摘が残った。室外機には屋根勾配に合わせた高さの脚2本があり、直置きではないことを形状・画像で確認した。ただし全景では小さい支持部が読み取りにくい。メニュー板の文字省略と出隅の見切りの弱さは、今回の完成版に残る細部の限界として扱う。「気になる箇所なし」まで通過したとは主張しない。

店内の照明はこのモデルだけに適用する有界な拡散光近似。家具ごとの動的遮蔽を持つGIや全都市のポイントライト追加ではない。反射は既存の解析的な空・地面環境で、隣接建物を実際に映すレイトレーシングではない。明かりの対象はモデル自身の面までで、隣地や背景の芝生には投光しない。都市全体の性能測定と隣接建物を含む街路検証は行っていない。

外観は手入れされた小規模店舗を想定し、錆や雨だれの強い汚しは追加していない。日除けは敷地内の短い固定庇、メニュー板は従来の簡略化表現を残す。文字まで読む接写用途ではこの小看板の限界がある。

[変更前の昼](before-day.png) / [変更前の夜](before-night.png)。変更前の夜は22時・俯瞰、完成画像は21時・正面寄りなので、厳密な同一条件比較ではない。

## 再現

```powershell
build.bat build
scripts/capture_retro_cafe.ps1 -OutputRoot out/visual_review/cafe-new-check -Views street,night-street,rear,eye,night-eye,distance
scripts/capture_retro_cafe.ps1 -OutputRoot out/visual_review/cafe-new-closed -Views night-street -NightHour 2
tools/visual_review/check.bat -i out/visual_review/cafe-new-check/retro-cafe-street.png out/visual_review/cafe-new-check/retro-cafe-night-street.png -t real_like_japan
```

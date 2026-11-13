# 高層住宅14系統のカタログ更新

2026-11-13。`a2e231eb` を基点に高密度・レベル3の集合住宅14系統を更新した。既存の建物ID、seed、用途・密度・レベル、42形状の番号と各形状の配色枠を引き継ぐ。前リビジョンの各JSONは [archive](../../assets_source/buildings/specs/archive/) に元のバイト列で保存した。

幅・奥行・高さ・敷地はゲーム用の設計値。一次資料で確認した形や動線を基に、各IDの既存規模に合わせて設計した。正面はローカル+Z。

| モデル | 形状 / 配色 | 外観を分ける特徴と参照した実例 |
| --- | ---: | --- |
| [`arch-midrise-apartment`](../../assets_source/buildings/specs/arch-midrise-apartment.json) | 1 / 4 | 左のロッジア一列＋右の縦二連窓＋片側の低い屋根。[エイプラス・デザイン『ルドルフ』](https://www.aplus-design.jp/works/673/) |
| [`arch-pilotis-apartment`](../../assets_source/buildings/specs/arch-pilotis-apartment.json) | 1 / 4 | 右端の通り庭＋接地する左壁＋右の箱形バルコニー一列。[Field Design Architects『東上野３丁目共同住宅』](https://www.field-design-architects.com/works/ongoing/higashi-ueno-3-chome-residential-project/) |
| [`arch-slab-apartment`](../../assets_source/buildings/specs/arch-slab-apartment.json) | 1 / 5 | 接地する三連の外付け架構＋各階同じ高さで独立するバルコニー。[西松建設『東建マンション学芸大学』](https://www.nishimatsu.co.jp/solution/renewal/case/012.html) |
| [`res-high-compact-03`](../../assets_source/buildings/specs/res-high-compact-03.json) | 5 / 4 | 右前の隅切り＋二面を折れる積層庇＋角窓。[藤原・室建築設計事務所『七重』集合住宅兼民泊](https://aplan.jp/works/nanae1-3/) |
| [`res-high-gallery-02`](../../assets_source/buildings/specs/res-high-gallery-02.json) | 5 / 5 | 道路側の連続片廊下＋妻の折返し階段＋背面バルコニー。[大阪市住宅供給公社『桜島住宅1号館』外壁改修設計業務委託仕様書](https://www.osaka-jk.or.jp/wp/wp-content/uploads/2025/04/R7.4.22shiyousho2-sakurajima.pdf#page=2) |
| [`res-high-jp-danchi-slab-01`](../../assets_source/buildings/specs/res-high-jp-danchi-slab-01.json) | 3 / 3 | 離隔のある直交二棟＋道路に開く団地中庭＋縦スリット。[UR都市機構『醍醐石田 1号棟』住戸配置図](https://www.ur-net.go.jp/orders/west/pdf/order_42964_3.pdf) |
| [`res-high-large-jp-04`](../../assets_source/buildings/specs/res-high-large-jp-04.json) | 1 / 5 | 八階展望階の片端後退＋五群の深い掃出し窓。[岡建工事一級建築士事務所『BLEU CLAIR』](https://www.oka-ken.com/bleuclair) |
| [`res-high-large-jp-05`](../../assets_source/buildings/specs/res-high-large-jp-05.json) | 1 / 5 | 同じ高さの三つの雁行＋折れた手すり＋局所的なL形目隠し。[オー・アイ・ディーアーキテクツ『Zigzag apartment』](https://www.oid.co.jp/works/zigzag) |
| [`res-high-large-jp-06`](../../assets_source/buildings/specs/res-high-large-jp-06.json) | 1 / 5 | 連続した屋根線＋中層二箇所の大きな切込み＋住戸の窓対。[清水建設設計本部『ガーデニエール砧WEST』](https://www.shimz.co.jp/shimzdesign/works/2013kinuta.html) |
| [`res-high-lwing-05`](../../assets_source/buildings/specs/res-high-lwing-05.json) | 4 / 5 | つながるL字＋8階と6階の屋根差＋内隅の前庭玄関。[坂倉建築研究所『公務員宿舎堺住宅』](https://www.sakakura.co.jp/works/2011-2020/7550/) |
| [`res-high-pilotis-06`](../../assets_source/buildings/specs/res-high-pilotis-06.json) | 5 / 4 | 中央二層の開口＋左右二列のロッジア＋背面へ抜ける軸。[坂倉建築研究所『海岸三丁目計画 ザ・ケンジントンレジデンス芝浦』](https://www.sakakura.co.jp/works/housing-complex/23684/) |
| [`res-high-sand-slab-01`](../../assets_source/buildings/specs/res-high-sand-slab-01.json) | 5 / 5 | 陸屋根の通る輪郭＋盲壁の縦帯＋互い違いの深いロッジア。[hiro nakata atelier『世田谷区砧の集合住宅』](https://hnkt-a.com/portfolio/apartment/1681) |
| [`res-high-setback-07`](../../assets_source/buildings/specs/res-high-setback-07.json) | 4 / 5 | 連続背面＋道路側に二回後退する三段の輪郭。[三菱地所設計『パークハウス東中野リヴゴーシュ』](https://www.mjd.co.jp/projects/28248/) |
| [`res-high-wide-panel-04`](../../assets_source/buildings/specs/res-high-wide-panel-04.json) | 5 / 5 | 屋根まで通る中央の縦溝＋二層方立＋大小の窓対。[グラウンズウェル『企画開発実績』大井5丁目・緑2丁目](https://www.groundswell.co.jp/works3.html) |

## 検証

既存の `web-ui-release` の `metroplex_asset_cli spec` で、現行と旧版それぞれ14系統・42形状の読み込みと生成を確認した。現行42形状の生成ドキュメントを出力し、192配色枠と固有UUIDを確認した。回転と配列を反映したオブジェクト包絡は全形状が敷地内に収まった。12形状で予算により任意の生活小物の一部が省略された。製品ビルドと実画面の撮影は統合工程で行う。
## 現行スキーマでの近似

- `arch-midrise-apartment` の左のロッジアは突出バルコニーで表現した。`arch-pilotis-apartment` は左ロビーと右端の支持壁の間に幅2.4 mの一層の実開口を持つ。右の独立柱列は連続する支持壁に置き換えた。`arch-slab-apartment` は三スパンの外付け部材と分離板付き連続床を使い、外付け柱は2階床から始まる。`res-high-compact-03` は四隅共通の隅切りと面ごとの庇を使い、右前隅だけの庇の連続は未実装。
- `res-high-gallery-02` は道路側の連続廊下と各住戸扉、妻に出した階段室の外形を持つ。高密度住宅では `apartment_entries` を利用できず、これを前提とする `gallery_stairs` と `opposite_balcony` も指定できない。各階の折返し階段から廊下への接続と、背面の独立バルコニーは実装できていない。
- `res-high-jp-danchi-slab-01` は長棟の住戸群を密着した三つのマスに分け、離れた短棟と中庭をつくる。共用玄関は各マスの道路向きに生成される。短棟の庭向き玄関は未実装。`res-high-lwing-05` も主棟と翼の両方に道路向き玄関があり、内隅の一箇所に集約する計画は未実装。
- `res-high-large-jp-04` は片端が下がる展望階とテラス柵を持つ。背面両端の外階段と階段スリットは未実装。`res-high-large-jp-05` は三つの躯体の前後差と奥行の異なる手すりで折れを表現する。斜めに連続する手すりと室内の共用廊下は未実装。`res-high-large-jp-06` は左右二箇所の二層分の切込み、床と手すりを持つ。共用廊下からテラスへ出る専用扉、専用の梁・軒天、排水勾配は未実装。
- `res-high-pilotis-06` は地上の左右支承と上部の梁で中央の通り抜けを確保する。基準形の上階は箱形バルコニー三列で、設計の二列ロッジアを近似した。`res-high-sand-slab-01` は互い違いの窓割りを二〜三階ごとにまとめた。`res-high-setback-07` の上段テラスは掃出し窓で表現し、室内との接続は未表現。`res-high-wide-panel-04` は各階の方立を揃え、二階をまたぐ部材を近似した。
- 汎用ロビーの玄関位置と植栽・駐輪・設備の生成範囲には制約がある。設計にある背面の専用管理扉、個別の集積室、室内EV・階段・廊下の連続経路には共有生成機能が必要。

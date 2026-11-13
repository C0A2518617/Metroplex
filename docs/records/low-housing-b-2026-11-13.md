# 低層住宅B 22系統の実装記録

2026-11-13。共通基点 `a2e231eb` 上で、既存の低層住宅Bの22系統・69形状を更新した。全系統は住宅・低密度・レベル1。ID、seed、形状番号、配色設定、敷地・道路間口を引き継いだ。鉄骨アパートは既存の14×16 mの2形状と15×17 mの2形状を維持した。旧仕様は旧revision名のアーカイブに基点のGit blobと同じ内容で収録し、現行のrevisionを1進めた。

寸法はゲーム用の設計値。道路側はローカル +Z。下表は代表形状を通常のカタログ生成経路で出力し、`prepare_building_site` 適用後の主躯体基礎から測った幅・奥行と、回転を考慮した屋根部材の外接範囲から読んだ最高部の概算を示す。境界・機器・付属物は主躯体の寸法から除いた。基礎平面は隅切りを含む外接寸法。

## 参照資料と代表形状

| ID | 設計 幅×奥行×高さ（m） | 生成 幅×奥行×高さ（m） | 階 | 形状 | 実装の外観 | 一次資料 |
| --- | ---: | ---: | ---: | ---: | --- | --- |
| [`arch-dual-family`](../../assets_source/buildings/specs/arch-dual-family.json) | 11.20 × 8.60 × 7.55 | 11.20 × 8.60 × 7.55 | 2 | 1 | 左奥へ寄せた寄棟上階と右前テラス。 | [中川龍吾建築設計事務所「大泉の家」](https://www.atelier-n.com/works/oiz/) |
| [`arch-narrow-three`](../../assets_source/buildings/specs/arch-narrow-three.json) | 3.10 × 5.40 × 8.95 | 3.10 × 5.40 × 8.95 | 3 | 1 | 直角の陸屋根と階ごとに寸法を変えた開口。 | [齋藤和哉建築設計事務所「下馬のハウス」](https://kyst.jp/works/house-in-shimouma-setagaya) |
| [`arch-wood-kawara`](../../assets_source/buildings/specs/arch-wood-kawara.json) | 9.20 × 8.60 × 8.55 | 9.20 × 8.60 × 8.55 | 2 | 1 | 道路平行の瓦切妻と格子窓。 | [谷中幹工務店・一級建築士事務所「瓦と焼杉板の家」](https://taninakamiki.com/work_new/kawarayanetoyakisugi/) |
| [`res-low-bungalow-04`](../../assets_source/buildings/specs/res-low-bungalow-04.json) | 10.80 × 8.20 × 4.95 | 10.80 × 8.20 × 4.95 | 1 | 5 | 一層の寄棟、深い瓦軒と濃い板張り。 | [タケシタ「里の家⑮」](https://takeshitanoie.co.jp/works/8066.html) |
| [`res-low-hip-03`](../../assets_source/buildings/specs/res-low-hip-03.json) | 10.40 × 8.40 × 7.80 | 10.40 × 8.40 × 7.80 | 2 | 5 | 道路平行の横長寄棟と腰壁バルコニー。 | [ウィル・アイフルホーム神栖店「光と風が気持ちいい家」](https://www.all-eyefulhomenavi.com/will/kamisu/example/0003/) |
| [`res-low-jp-steel-apt-01`](../../assets_source/buildings/specs/res-low-jp-steel-apt-01.json) | 10.00 × 7.00 × 7.00 | 11.44 × 8.75 × 7.00 | 2 | 4 | 横長の金属寄棟、左外階段、前面の三戸分の片廊下。 | [国土交通省 PLATEAU 狛江市 2025・メッシュ53393446](https://api.plateauview.mlit.go.jp/citygml/attributes?url=https%3A%2F%2Fassets.cms.plateau.reearth.io%2Fassets%2F6c%2F9c8c10-16b2-4a21-b971-c9330d4c20f4%2F13219_komae-shi_pref_2025_citygml_1_op%2Fudx%2Fbldg%2F53393446_bldg_6697_op.gml&id=bldg_a31804a1-99f6-47b5-ad1d-752734523c36&skip_code_list_fetch=true) |
| [`res-low-ka-gable-galva-01`](../../assets_source/buildings/specs/res-low-ka-gable-galva-01.json) | 5.60 × 7.00 × 6.95 | 5.20 × 7.00 × 6.96 | 2 | 1 | 正面の低い切妻と上階の一枚FIX。 | [ノブワークス「切妻屋根のガルバリウムの家」](https://www.noveworks.jp/case-newly/case-newly-5-c1c467) |
| [`res-low-ka-gable-slate-01`](../../assets_source/buildings/specs/res-low-ka-gable-slate-01.json) | 6.00 × 7.20 × 7.35 | 5.70 × 7.20 × 7.35 | 2 | 1 | 平入りスレート切妻と上階横連窓。 | [三浦尚人建築設計工房「旗竿地のコートハウス」](https://www.miura-archi.com/koganei-house) |
| [`res-low-ka-hip-slate-01`](../../assets_source/buildings/specs/res-low-ka-hip-slate-01.json) | 6.80 × 7.10 × 7.15 | 6.70 × 7.10 × 7.19 | 2 | 1 | 道路直交の短い寄棟と中央玄関。 | [大原工務店「ベーシックかつ美しい寄棟屋根の注文住宅」](https://iiie-oohara.com/works/5578/) |
| [`res-low-ka-narrow3-shed-01`](../../assets_source/buildings/specs/res-low-ka-narrow3-shed-01.json) | 5.20 × 7.00 × 9.80 | 4.70 × 7.00 × 9.72 | 3 | 1 | 正面に斜線を出す片流れと階ごとに変えた窓幅。 | [匠陽「三階建て住宅 片流れ屋根のモダンデザイン住宅 M様邸」](https://www.show-yo.com/sekou/sekou202/) |
| [`res-low-ka-wood-apt-01`](../../assets_source/buildings/specs/res-low-ka-wood-apt-01.json) | 6.50 × 8.00 × 7.65 | 7.70 × 8.00 × 7.78 | 2 | 1 | 板張りの妻面と二戸分の前面片廊下。 | [川島秀介／アトリエ ヌッフ「天沼のアパート」](https://www.kentikusi.jp/dr/jirei/28060) |
| [`res-low-micro-10`](../../assets_source/buildings/specs/res-low-micro-10.json) | 3.00 × 5.20 × 8.95 | 3.00 × 5.20 × 8.95 | 3 | 4 | 極小の陸屋根と二階の隅切り窓。 | [荻原雅史建築設計事務所「板橋小茂根の家」](https://www.masashiogihara.com/portfolio/itabashi_komone_house/) |
| [`res-low-narrow-blue-gable-01`](../../assets_source/buildings/specs/res-low-narrow-blue-gable-01.json) | 5.00 × 6.80 × 7.75 | 5.50 × 6.80 × 7.80 | 2 | 4 | 急勾配の正面妻と縦長窓。 | [中川龍吾建築設計事務所「大泉の家」](https://www.atelier-n.com/works/oiz/) |
| [`res-low-narrow-concrete-step-01`](../../assets_source/buildings/specs/res-low-narrow-concrete-step-01.json) | 5.50 × 7.40 × 9.40 | 5.70 × 7.40 × 9.40 | 3 | 4 | 打放し二層、後退した金属の三階、手前のテラス。 | [山本卓郎建築設計事務所「h-orange」](https://takuroyama.jp/portfolio-item/h-orange) |
| [`res-low-narrow-graphite-terrace-01`](../../assets_source/buildings/specs/res-low-narrow-graphite-terrace-01.json) | 3.90 × 5.80 × 8.95 | 4.02 × 5.80 × 8.94 | 3 | 4 | 片隅を欠いた杉板の上階と二階横連窓。 | [光風舎「羽根木の家」](https://koufusha.com/work/%E7%BE%BD%E6%A0%B9%E6%9C%A8%E3%81%AE%E5%AE%B6/) |
| [`res-low-narrow-navy-shed-01`](../../assets_source/buildings/specs/res-low-narrow-navy-shed-01.json) | 3.70 × 5.55 × 9.65 | 3.70 × 5.55 × 9.65 | 3 | 4 | 正面の水平な屋根線、側面で読める片流れと縦横のFIX。 | [K⁺A「西東京市北原町の木造3階建て狭小住宅」](https://www.txw-kyoushou.com/works/2284/) |
| [`res-low-narrow-olive-hip-01`](../../assets_source/buildings/specs/res-low-narrow-olive-hip-01.json) | 3.65 × 5.30 × 6.85 | 3.70 × 5.35 × 6.85 | 2 | 4 | 細幅の四方寄棟と上下の水平窓。 | [藤井建設「施工例」笠岡F様邸](https://www.fujiik-1.com/sekourei/sekourei.html) |
| [`res-low-narrow-teal-corner-01`](../../assets_source/buildings/specs/res-low-narrow-teal-corner-01.json) | 6.35 × 8.10 × 8.95 | 7.70 × 8.10 × 8.94 | 3 | 5 | 広い隅切り箱と二・三階の角窓。 | [tyfa「出窓の塔居」・設計協力POのプロジェクト記録](https://web.p-o.co.jp/WOKS/BWTHouse) |
| [`res-low-narrow-vermilion-gable-01`](../../assets_source/buildings/specs/res-low-narrow-vermilion-gable-01.json) | 3.40 × 5.40 × 7.45 | 3.40 × 5.40 × 7.45 | 2 | 4 | 平入り瓦切妻と通りの格子窓。 | [奈良屋記念杉本家保存会「杉本家住宅」](https://www.sugimotoke.or.jp/about/) |
| [`res-low-shed-06`](../../assets_source/buildings/specs/res-low-shed-06.json) | 6.50 × 8.35 × 7.95 | 7.90 × 8.35 × 7.94 | 2 | 5 | 幅方向の片流れと二階の有孔手すり付きバルコニー。 | [しましま設計室・石牧建築「緑風の家」](https://www.ishimaki.com/galleries/?article=8&mode=detail) |
| [`res-low-slim-metal-09`](../../assets_source/buildings/specs/res-low-slim-metal-09.json) | 3.55 × 6.40 × 10.00 | 4.10 × 6.40 × 10.01 | 3 | 4 | 幅の細い片流れ、二階の三連窓と三階の一枚窓。 | [K⁺A「文京区白山の都市型木造3階建て住宅」](https://www.txw-kyoushou.com/works/1755/) |
| [`res-low-two-tone-05`](../../assets_source/buildings/specs/res-low-two-tone-05.json) | 8.40 × 8.00 × 8.35 | 8.40 × 8.00 × 8.36 | 2 | 5 | 四周の腰折れ屋根と煉瓦基壇。 | [江戸東京たてもの園「デ・ラランデ邸」](https://www.tatemonoen.jp/event/info/2013/04.php) |

鉄骨アパートの比較棟は狛江市の `bldg_a31804a1-99f6-47b5-ad1d-752734523c36`（`13219-bldg-6283`）。共同住宅、地上2階、計測高6.1 m、屋根外周の最小面積外接矩形約9.94×7.45 m。モデルの左外階段、住戸数、前面廊下は参照棟の属性からは決まらない。

## 共通部材での近似

- 共通住宅の窓割りは面ごとのベイ数、高窓、無窓の側面、窓幅・高さで表現した。個々の窓の左右位置、玄関の掘込みや勝手口、設備台と樋の接続には共通生成の近似が残る。道路側からの入口は全形状で生成済み。
- 二世帯住宅は街路からの右玄関1つと屋上テラス。狭小三階住宅は右玄関と二階の横連窓・三階の小窓。平入り木造・板張り平屋の濡れ縁とデッキ、横長寄棟の個別袖壁は共通の庇と窓割りで表現した。横長寄棟の腰壁バルコニーは中央寄り。
- キーアートの金属切妻は浅い右ポーチと一枚FIX。スレート切妻は右ポーチと背面窓を採用し、設計上の左入口庭・背面バルコニーは実装していない。スレート寄棟は共用入口用の形状を利用した中央玄関。三階片流れは正面から右上がりになり、階ごとの窓幅で同方向の紺鼠金属棟と見分ける。
- 鉄骨アパートは地上に共用玄関1つ、上階に前面片廊下と住戸扉3つ。左外階段の踊り場は既存の生成部材で、片廊下まで奥行方向に約3.62 m、横に約0.23 m離れ、床高は約0.40 m違う。連続した共用動線には階段と廊下の接続部材が必要。後半2形状の生成幅は12.44 m。木造アパートは共用玄関と上階住戸扉2つを残し、屋内階段を想定する外観とした。
- 極小三階と青緑タイルは四隅を面取りし、前者は二階だけ、後者は二・三階に隅切り窓を付けた。青緑タイルの引込側面バルコニーは正面の張出し。杉板の角テラスは段違いの上階と窓格子、打放しの段状棟は全幅後退と金属手すりで分けた。
- 紺の三階と打放しの上階は、奥行方向の片流れを前低・後高で実装した。紺の低い前縁から竪樋への接続は未表現。二階片流れは上階の後退と正面の張出しバルコニー、紺鼠金属の通しフィンは金属の縦目地で表現した。
- オリーブ寄棟・弁柄の平入りは、共通の玄関位置と階別の窓割りで構成した。腰折れ屋根は共通マンサードの勾配に合わせ、ドーマーを省略して右玄関とした。

## 検証

- `web-ui-release` の既存 `metroplex_asset_cli.exe spec --site-report=…` を作業ツリーのspecディレクトリ指定で実行。現行22系統・69形状と旧版22系統・69形状が生成・検証を通過した。現行形状の敷地と道路間口は旧版の各番号と一致した。
- 現行69形状の生成済みドキュメントを出力し、配色数、基礎の外接範囲、前面のドア、屋根の高さと敷地内の張り出しを確認した。形状あたりの生成オブジェクトは213〜424個。敷地の早期終了と予算による省略は0件。
- 実機ビルド、撮影、LODの比較、設備・建具・歩行の詳細な干渉検査は統合側の確認項目。

# 高層オフィス15系統の実装記録

2026-11-13。基点は `a2e231eb`。高層オフィス15系統・70形状を更新した。既存のID、用途・密度・レベル、seed、敷地と間口、形状番号ごとの階数、外観IDを維持した。現行版のrevisionを1進め、更新前の仕様を [旧版アーカイブ](../../assets_source/buildings/specs/archive/) にGit上の元ファイルと同じバイト列で保存した。

道路側はローカル +Z、正面に向かって右は +X。各敷地は灰色の舗装と必要箇所の植栽を使う。道路側の既定ロビー入口と、台車用の側面・背面扉を分けた。搬入扉は統合側で追加した `loading_entrances` の `height` と `personnel` を使用する。入口の偏心・奥行き、テラスや機器の細かな動線は棟別の設計から下記のように近似した。

| ID | 形状0の高さ（m） 設計 → 生成 | 実装と設計との差 | 搬入扉の位置・開口 幅 × 高さ |
|---|---:|---|---|
| [`arch-podium-office`](../../assets_source/buildings/specs/arch-podium-office.json) | 49.3 → 50.67 | 石張りの基壇、単一のアーチ庇と左右の角窓、後退した塔の縦長ペア窓。壁面の三連アーチは専用開口が必要。 | 背面 X+9 m、1.5 × 2.2 m |
| [`off-high-blue-crown-10`](../../assets_source/buildings/specs/off-high-blue-crown-10.json) | 43.2 → 43.19 | 青い幅14 mの片流れ冠を独立した最上層で組み、形状0で勾配8.9度。基壇と塔を右奥へ段違いに置く。設備専用の斜めスクリーンは片流れ屋根で近似。 | 背面 X+8.4 m、1.4 × 2.2 m |
| [`off-high-broad-silver-03`](../../assets_source/buildings/specs/off-high-broad-silver-03.json) | 49.5 → 50.80 | 薄い板状棟、2.2 mの隅切り、連窓上の出庇と正面の腰壁。庇と腰壁は隅切り面で途切れる。 | 背面 X−8.4 m、1.6 × 2.3 m |
| [`off-high-charcoal-ribbon-07`](../../assets_source/buildings/specs/off-high-charcoal-ribbon-07.json) | 57.5 → 58.67 | 左へ回る連窓と右背面の独立コアを積層。正面左の浅い単独面取りは背面コアの輪郭を優先して省略。 | 背面 X−7.2 m、1.5 × 2.2 m |
| [`off-high-glass-podium-01`](../../assets_source/buildings/specs/off-high-glass-podium-01.json) | 49.2 → 50.13 | ガラス基壇と塔を隅切りし、塔を左奥に配置。ロビー入口は前面中央、低層のガラスは各階ごと。斜め入口と二層の吹抜けは専用形状が必要。 | 背面 X−8 m、1.5 × 2.2 m |
| [`off-high-ivory-shoulder-02`](../../assets_source/buildings/specs/off-high-ivory-shoulder-02.json) | 42.2 → 42.82 | 赤茶の3階基壇、非対称の肩とPCペア窓。ルーバーと既存の屋上設備で上端を構成。 | 背面 X+7.8 m、1.4 × 2.2 m（形状2はX−7.8 m） |
| [`off-high-large-jp-04`](../../assets_source/buildings/specs/off-high-large-jp-04.json) | 38.4 → 37.37 | 幅1.4 mの中央溝と前後1 m差の二面、二つのルーバー冠。上端を貫通する門形フレームは専用部材が必要。 | 背面 X−17 m、1.6 × 2.3 m |
| [`off-high-large-jp-05`](../../assets_source/buildings/specs/off-high-large-jp-05.json) | 42.6 → 43.03 | 右上角に二段の欠き。下段6 × 7 m、上段10 × 7 m。9階までをガラス格子、上の段は連窓で表現。 | 背面 X+18 m、1.6 × 2.3 m |
| [`off-high-large-jp-06`](../../assets_source/buildings/specs/off-high-large-jp-06.json) | 49.6 → 50.17 | 3列の正面を奥行方向に1.2 m・0.8 mずらし、陶板色の窓間と枠で縦分割。斜めの折面と独立したフィン対は専用形状が必要。 | 背面 X−19 m、1.8 × 2.4 m |
| [`off-high-narrow-glass-05`](../../assets_source/buildings/specs/off-high-narrow-glass-05.json) | 31.2 → 31.82 | 三面のカーテンウォールと片側の閉じたサービス壁。片隅の隅切りは側面コアとの併用に制約があり、直角を採用。 | 背面 X+4.8 m、1.3 × 2.2 m（形状3はX−4.8 m） |
| [`off-high-sand-terrace-06`](../../assets_source/buildings/specs/off-high-sand-terrace-06.json) | 45.6 → 45.53 | 右奥へ重なる3段の躯体、左の手すり付きテラス、横長窓3列と最上段の連窓。中段の二層単位の窓束ねとテラス扉は未実装。 | 背面 X+9.5 m、1.6 × 2.2 m |
| [`off-high-shallow-office-01`](../../assets_source/buildings/specs/off-high-shallow-office-01.json) | 31.6 → 32.03 | 浅い矩形と独立窓3列、閉じた右妻。前面の右端コア帯は右妻に集約し、ロビーの引込みは未実装。 | 右側面 Z−2.35 m、1.2 × 2.1 m |
| [`off-high-slim-setback-08`](../../assets_source/buildings/specs/off-high-slim-setback-08.json) | 37.6 → 37.93 | 左奥へずらした躯体で右肩を二段後退。中段は縦窓と方立で二対を表現。テラス扉は未実装。 | 背面 X+4.7 m、1.4 × 2.2 m |
| [`off-high-warm-precast-09`](../../assets_source/buildings/specs/off-high-warm-precast-09.json) | 41.2 → 42.33 | 隅切りの外周と四列の独立井桁窓。窓の引込みは最大0.20 m程度、設計値は0.4 m。 | 背面 X+6.25 m、1.5 × 2.2 m |
| [`off-high-wide-tile-04`](../../assets_source/buildings/specs/off-high-wide-tile-04.json) | 41 → 42.63 | 6列単窓の主棟、L字の低翼と水平連窓。左側車路と背面に必要な空地を確保。荷捌き枠の標示と車両の軌跡は未検証。 | 背面 X−6.8 m、1.6 × 2.2 m |

高さは `export-builtin` で得た形状0の部材から回転・配列を含めて算出し、避雷針・アンテナを除いた。搬入扉のX・Zは対象の地上躯体の中心から測った。屋上機器と点検扉は共通部材を使用する。

統合側の `web-ui-release` にある開口対応版の `metroplex_asset_cli spec` で、現行と旧版の計30ファイル・140形状が通過した。現行70形状は `export-builtin` の出力を使い、部材の回転と配列を含めた敷地の収まり、外観ID、各形状に1つの搬入扉、看板の不在を確認した。1形状あたり最大509オブジェクト・3,643インスタンス。製品ビルドでの旧セーブ解決、ゲーム内の撮影・LOD確認、車両軌跡は統合時の確認項目。

設計で参照した主な一次資料は [旬建築総合計画のSビル](https://syun-ap.co.jp/page_office/works_sd_buil.html)、[大成建設のみなとみらいセンタービル](https://www.taisei-design.jp/de/works/2010/mmcb.html)、[日本設計のJPタワー名古屋](https://www.nihonsekkei.co.jp/projects/1215/?lang=jp)、[福岡地所の天神ビジネスセンター](https://fukuokajisho.com/projects/tenjinbc/)、[清水建設の渋谷ソラスタ](https://www.shimz.co.jp/shimzdesign/topics/solasta.html)。各棟の一次資料と設計値は設計成果物の `out/catalog-round/high-office/DESIGN.md` と `DESIGN.json` に記録した。

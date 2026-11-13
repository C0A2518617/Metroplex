# 低層住宅 A の実装記録

2026-11-13。低層住宅21系統を `a2e231eb` から更新した。既存のID、seed、用途・密度・レベル、形状と追加外観のバリエーション数を維持した。旧版は [archive](../../assets_source/buildings/specs/archive/) に元のJSONのバイトを保存し、現行版を revision + 1 とした。神社は境内の専用描画・spec・アーカイブをコーディネーターが別コミットで扱う。

表は代表形状の**設計値**。幅は道路方向、奥行は道路と直交、高さは基準面から屋根等の最高部まで。実例は屋根、窓割り、玄関や屋外動線の根拠に使い、見えない立面と敷地はゲーム用に設計した。PLATEAUを併記した行では、実在棟の `lod0RoofEdge` を局所平面で囲う回転外接矩形と高さ・階数の属性を参照した。現行ジェネレーターによる生成寸法の差は下記に記録する。

| ID | 外観 | 設計 幅 × 奥行 × 高さ（m） | 階 | 敷地（m） | 形状 / 外観 | 一次資料 |
| --- | --- | ---: | ---: | ---: | ---: | --- |
| [arch-bungalow](../../assets_source/buildings/specs/arch-bungalow.json) | 柱列のある横長寄棟平屋 | 13 × 10.2 × 4.9 | 1 | 15 × 13 | 1 / 3 | [太陽住宅｜木目の軒天井が美しい平屋](https://www.taiyojuutaku.co.jp/case_newly/slug-8b41a17556f66142d6cb602a77c8f04d) · [PLATEAU 13112-bldg-58863](https://api.plateauview.mlit.go.jp/citygml/attributes?url=https%3A%2F%2Fassets.cms.plateau.reearth.io%2Fassets%2Fb4%2F38c131-2e1e-4226-95f7-44f2b12debd7%2F13112_setagaya-ku_pref_2025_citygml_1_op%2Fudx%2Fbldg%2F53393561_bldg_6697_op.gml&id=bldg_b337972a-2705-43f8-85ee-5406aa033b95&skip_code_list_fetch=true) |
| arch-ka-shrine | 向拝と手水舎のある小社 | 20.7 × 17.4 × 5.78 | 1 | 25 × 30 | 1 / 0 | [田園調布八幡神社｜公式境内案内](https://www.dencho8.com/home) |
| [arch-siding-house](../../assets_source/buildings/specs/arch-siding-house.json) | 角を引き込んだ切妻サイディング住宅 | 8.3 × 10 × 8.7 | 2 | 10 × 15 | 1 / 3 | [ミシマホーム｜切妻屋根が映える家](https://mishima-home.co.jp/works/kirizuma-yane-ga-haeru-ie/) |
| [res-low-board-12](../../assets_source/buildings/specs/res-low-board-12.json) | 飴色板張りとバタフライ屋根の横長住宅 | 8.6 × 6.35 × 6.8 | 2 | 10.4 × 8.6 | 5 / 4 | [T-Square Design Associates｜Flying House](https://t2designassociates.com/works/detail/flying-house) |
| [res-low-dual-family-08](../../assets_source/buildings/specs/res-low-dual-family-08.json) | 焦茶タイルと淡砂壁のテラス付き二世帯住宅 | 11.6 × 9 × 7.1 | 2 | 14.6 × 13 | 4 / 5 | [中川龍吾建築設計事務所｜大泉の家](https://www.atelier-n.com/works/oiz/) |
| [res-low-jp-house-gable-01](../../assets_source/buildings/specs/res-low-jp-house-gable-01.json) | 横軒と隅のロッジアの家 | 9.8 × 7.8 × 7.4 | 2 | 12 × 15 | 4 / 0 | [大成住宅｜切妻屋根×木で囲った玄関](https://taiseijyutaku.com/works/style-kiribuma-genkan) |
| [res-low-jp-wood-apt-01](../../assets_source/buildings/specs/res-low-jp-wood-apt-01.json) | 横長切妻の木造二階アパート | 16.6 × 8.6 × 7.2 | 2 | 19 × 14 | 4 / 3 | [川島秀介／アトリエ ヌッフ｜天沼のアパート](https://www.kentikusi.jp/dr/jirei/28060) · [PLATEAU 13112-bldg-58880](https://api.plateauview.mlit.go.jp/citygml/attributes?url=https%3A%2F%2Fassets.cms.plateau.reearth.io%2Fassets%2Fb4%2F38c131-2e1e-4226-95f7-44f2b12debd7%2F13112_setagaya-ku_pref_2025_citygml_1_op%2Fudx%2Fbldg%2F53393561_bldg_6697_op.gml&id=bldg_b7a30826-6bc1-425d-91ec-1b167b009bdc&skip_code_list_fetch=true) |
| [res-low-ka-gable-kawara-01](../../assets_source/buildings/specs/res-low-ka-gable-kawara-01.json) | 妻面に格子一間の瓦切妻住宅 | 6.8 × 7.9 × 7.4 | 2 | 7 × 11 | 1 / 0 | [青井俊季建築設計事務所｜小浜の家](https://aoitoshiki.com/works/obamanoie-renovation/) |
| [res-low-ka-hip-kawara-old-01](../../assets_source/buildings/specs/res-low-ka-hip-kawara-old-01.json) | 下屋と木戸袋の古い寄棟住宅 | 8.7 × 8.7 × 7.6 | 2 | 9 × 12 | 1 / 0 | [綜合建設｜H様邸](https://www.nihonnoki.com/project/househ/) |
| [res-low-ka-hiraya-kawara-01](../../assets_source/buildings/specs/res-low-ka-hiraya-kawara-01.json) | 角玄関と裏縁側の瓦平屋 | 8.6 × 8.2 × 4.7 | 1 | 9 × 11.5 | 1 / 0 | [タケシタ｜里の家⑮](https://takeshitanoie.co.jp/works/8066.html) |
| [res-low-ka-steel-apt-01](../../assets_source/buildings/specs/res-low-ka-steel-apt-01.json) | 片流れと鉄骨外階段の二階アパート | 7.5 × 10.3 × 7.1 | 2 | 9 × 13 | 1 / 0 | [TOKAI WiLLリフォーム｜賃貸アパートの改修事例](https://www.t-rehome.jp/works/detail.php?w=98) · [PLATEAU 13112-bldg-59012](https://api.plateauview.mlit.go.jp/citygml/attributes?url=https%3A%2F%2Fassets.cms.plateau.reearth.io%2Fassets%2Fb4%2F38c131-2e1e-4226-95f7-44f2b12debd7%2F13112_setagaya-ku_pref_2025_citygml_1_op%2Fudx%2Fbldg%2F53393561_bldg_6697_op.gml&id=bldg_4d4f4b0a-aad9-4e0f-8d4d-54f2d6124df3&skip_code_list_fetch=true) |
| [res-low-kawara-01](../../assets_source/buildings/specs/res-low-kawara-01.json) | 黄土壁と焦茶腰板の瓦屋根住宅 | 10.1 × 9.7 × 8 | 2 | 12.6 × 13.8 | 5 / 4 | [アラキ工務店一級建築士事務所｜京町家の新築III](https://www.kyoto-araki.jp/sekou/konnaie/ippan/ippan_mototo.html) |
| [res-low-mortar-01](../../assets_source/buildings/specs/res-low-mortar-01.json) | 赤土モルタルと板張り下屋の家 | 8.6 × 9.6 × 7.5 | 2 | 10 × 15 | 4 / 3 | [丹羽明人アトリエ｜後飛保の家](https://www.niwa-atelier.jp/gallery/031/) |
| [res-low-narrow-cedar-shed-01](../../assets_source/buildings/specs/res-low-narrow-cedar-shed-01.json) | 赤杉板張りと片流れ屋根の二階家 | 4.75 × 6.55 × 6.8 | 2 | 5.9 × 8.8 | 4 / 4 | [加藤毅建築設計事務所｜神田の家](https://www.katoarch.com/works/kanda/) |
| [res-low-narrow-gable-07](../../assets_source/buildings/specs/res-low-narrow-gable-07.json) | 赤茶レンガと急勾配切妻の狭小住宅 | 4.5 × 6.95 × 7.5 | 2 | 5.8 × 9.4 | 4 / 4 | [秦野浩司建築設計事務所｜大岡山の家](https://hatano4.wixsite.com/hatano-archi/ookayama) |
| [res-low-narrow-moss-hip-01](../../assets_source/buildings/specs/res-low-narrow-moss-hip-01.json) | 苔色塗壁と瓦寄棟の二階家 | 6.5 × 8.5 × 7.4 | 2 | 7.8 × 11.8 | 4 / 4 | [フリーダムアーキテクツ｜CASE541 寄棟天井のある家](https://freedom.co.jp/architects/case541/) |
| [res-low-narrow-ochre-shed-01](../../assets_source/buildings/specs/res-low-narrow-ochre-shed-01.json) | 黄土色サイディングの三階家 | 6.45 × 9 × 9.75 | 3 | 8 × 12 | 4 / 4 | [匠陽｜M様邸](https://www.show-yo.com/sekou/sekou202/) |
| [res-low-narrow-plum-box-01](../../assets_source/buildings/specs/res-low-narrow-plum-box-01.json) | 葡萄色タイルと陸屋根の三階家 | 4.9 × 6.8 × 8.75 | 3 | 6 × 9 | 4 / 4 | [齋藤和哉建築設計事務所｜下馬のハウス](https://kyst.jp/works/house-in-shimouma-setagaya) |
| [res-low-narrow-timber-wing-01](../../assets_source/buildings/specs/res-low-narrow-timber-wing-01.json) | 茶色板張りと低い玄関棟の二階家 | 6.35 × 10.45 × 7.1 | 2 | 9.4 × 14.8 | 4 / 4 | [木々設計室｜東久留米の家 II](https://www.kigisekkei.com/higashikurume02) |
| [res-low-setback-11](../../assets_source/buildings/specs/res-low-setback-11.json) | 墨色の下階と木色の上階の狭小テラス住宅 | 4.8 × 7.45 × 9.2 | 3 | 6.2 × 10.4 | 4 / 4 | [KOB建築設計事務所｜Skip Roof](https://kobhp.com/works/skiproof/) · [PLATEAU 13112-bldg-85390](https://api.plateauview.mlit.go.jp/citygml/attributes?url=https%3A%2F%2Fassets.cms.plateau.reearth.io%2Fassets%2Fb4%2F38c131-2e1e-4226-95f7-44f2b12debd7%2F13112_setagaya-ku_pref_2025_citygml_1_op%2Fudx%2Fbldg%2F53393561_bldg_6697_op.gml&id=bldg_ab8cfca2-01a5-43d4-a2c4-bf6b3e09014a&skip_code_list_fetch=true) |
| [res-low-siding-01](../../assets_source/buildings/specs/res-low-siding-01.json) | 苔色サイディングと格子バルコニーの家 | 8.3 × 9.8 × 7.8 | 2 | 10 × 15 | 5 / 3 | [TENアーキテクツ一級建築士事務所｜縦格子の内側にひらく家](https://tenarc.com/works/post-8431/) |
| [res-low-slim-slate-02](../../assets_source/buildings/specs/res-low-slim-slate-02.json) | 淡灰外壁と青灰ガラス手すりの細間口住宅 | 5.25 × 7.7 × 7.75 | 2 | 6.4 × 10.2 | 4 / 4 | [Aaat｜二心柱の浮き屋](https://aaat.jp/35478987) |

## 生成上の制約と確認項目

- 低密度住宅の共通処理は敷地に合わせて躯体を拡幅し、単棟は奥行きと道路からの距離も調整する。各棟の設計値は設計書のまま記録し、生成後の寸法は別に確認した。
- `res-low-narrow-timber-wing-01` は敷地を8.8 × 12.8 mから9.4 × 14.8 mへ広げた。生成後の建物外接は玄関段を含め約8.53 × 11.83 × 7.10 m。正面に幅1.1 mのアプローチと2.4 m幅の玄関踊場を確保した。右側は最狭0.65 mで、設備でさらに狭まるため室外機・給湯器・メーターの自動配置を省いた。接合部の内部通路と背面勝手口は既存JSONで指定できない。
- 個別玄関・勝手口、窓割り、設備位置には既存の外壁生成を使用した。狭小切妻のアーチは庇、葡萄色と板張り横長の家のロッジアは張り出すバルコニー、苔色サイディングの折返しは正面格子と端部手すりで表現した。古い寄棟の戸袋は雨戸で表現した。横長平屋の3本柱・濡れ縁と瓦平屋の裏縁側は未実装。二世帯住宅には地上の入口2つと上階テラス手すりが生成される。玄関庇は1つ。
- 墨色の3階家は道路側のテラスを設け、上棟は現行の奥上がり片流れを採用した。鉄骨アパートの片流れは道路から右上がり。苔色サイディング住宅の主棟は対称切妻。
- 木造アパートは4形状で上階踊場と廊下床を3.66 m、鉄骨は3.20 mで接続した。部材外接では踊場と廊下床が重なり、接合部の横断手すりもない。既存の外階段生成では最初の踏板の上面が敷地基準面から木造約0.63 m、鉄骨約0.63 mに残る。地面から階段までの連続動線、木造の折返し、鉄骨の階段下にある地上玄関の頭上を共通コード側で調整・再確認する。低密度では `apartment_entries` と `gallery_stairs` を使用できない。

## 神社の専用描画への引き継ぎ

拝殿の銅板入母屋と中央向拝、参道・鳥居、背面本殿、右手水舎、左社務所は既存の境内配置を基準とする。追加する形状は拝殿側面の格子欄間、社務所の授与窓、本殿周りの木柵と管理通路。設計敷地は25 × 30 m。Key Artの18 × 20 m区画への約2/3倍配置で、参道と道路の接続を確認する。

## PLATEAUの参照寸法

| モデル | 世田谷区 53393561 の GML ID | 屋根外周の概算幅 × 奥行 × 属性高さ（m） | 地上階 |
| --- | --- | ---: | ---: |
| `arch-bungalow` | `bldg_b337972a-2705-43f8-85ee-5406aa033b95` | 13.31 × 10.71 × 4.7 | 1 |
| `res-low-jp-wood-apt-01` | `bldg_b7a30826-6bc1-425d-91ec-1b167b009bdc` | 15.46 × 8.88 × 7.6 | 2 |
| `res-low-ka-steel-apt-01` | `bldg_4d4f4b0a-aad9-4e0f-8d4d-54f2d6124df3` | 7.65 × 9.89 × 6.4 | 2 |
| `res-low-setback-11` | `bldg_ab8cfca2-01a5-43d4-a2c4-bf6b3e09014a` | 5.1 × 7.61 × 9.5 | 3 |

## 生成寸法

既存CLIで形状ごとの部材を出力し、回転と配列を反映した外接を調べた。対象は基礎・屋根・バルコニー・固定の庇と段・外階段。表は形状0の概算で、設備や敷地小物は別扱い。全69形状の集計対象が敷地境界内に収まった。

| ID | 生成外接 幅 × 奥行 × 高さ（m） |
| --- | ---: |
| `arch-bungalow` | 13.69 × 10.54 × 4.91 |
| `arch-siding-house` | 8.12 × 10.44 × 8.68 |
| `res-low-board-12` | 9.92 × 7.10 × 6.83 |
| `res-low-dual-family-08` | 13.56 × 9.58 × 6.98 |
| `res-low-jp-house-gable-01` | 9.39 × 8.20 × 7.43 |
| `res-low-jp-wood-apt-01` | 16.53 × 9.56 × 7.66 |
| `res-low-ka-gable-kawara-01` | 6.86 × 8.33 × 7.37 |
| `res-low-ka-hip-kawara-old-01` | 9.00 × 9.21 × 7.60 |
| `res-low-ka-hiraya-kawara-01` | 9.00 × 8.81 × 4.70 |
| `res-low-ka-steel-apt-01` | 7.96 × 9.96 × 7.00 |
| `res-low-kawara-01` | 12.14 × 9.77 × 7.89 |
| `res-low-mortar-01` | 9.36 × 10.90 × 7.71 |
| `res-low-narrow-cedar-shed-01` | 5.26 × 8.43 × 6.81 |
| `res-low-narrow-gable-07` | 5.20 × 8.30 × 7.50 |
| `res-low-narrow-moss-hip-01` | 7.61 × 10.95 × 7.42 |
| `res-low-narrow-ochre-shed-01` | 6.80 × 9.15 × 9.74 |
| `res-low-narrow-plum-box-01` | 5.00 × 7.75 × 8.75 |
| `res-low-narrow-timber-wing-01` | 8.53 × 11.82 × 7.10 |
| `res-low-setback-11` | 5.10 × 8.85 × 8.93 |
| `res-low-siding-01` | 9.60 × 12.80 × 8.22 |
| `res-low-slim-slate-02` | 5.28 × 8.15 × 7.75 |

## 検証

指定の `build/web-ui-release/bin/metroplex_asset_cli.exe spec` で現行21系統・69形状と、旧版21系統・69形状のパースと生成に成功した。旧版はベースコミットのバイト列と一致した。現行の外観バリエーションは形状ごとに集計して233件。敷地レポートの早期終了と予算省略は0件で、最大は512オブジェクト。製品ビルド、撮影、LOD比較、保存の往復検証は統合側で行う。

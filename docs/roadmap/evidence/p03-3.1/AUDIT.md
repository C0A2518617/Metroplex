# P03-3.1 既存Propシステム監査

監査時刻: 2026-10-20T05:57:42.862521+00:00。対象は正本42項目の **P03-3.1全4要求**。現行sourceの34ファミリーと生成・cache・転送・描画の条件を照合した。今回の記録は監査資料の独立追加候補であり、実装変更ではない。

**判定: P03-3.1の原文4要求すべての監査が完了したため、監査項目として受入を推奨する。** 現行source照合34/34、親が実行した現行CPU生成34/34、代表8site×6条件=48回のcache/direct oracle一致、実際に選択された住宅bindingと地表所有を確認した。既存不具合を特定する監査と、その不具合の修復・全Propの外観品質合格は別である。正本の受入数変更は親の独立レビュー・公開後に行う。

## 原要求の全件対応

| 要求ID | 調査結果 | 残る証拠 |
| --- | --- | --- |
| P03-3.1-C001 | 旧33全件＋追加SideCycleCourtの全表。現行CPU34specimen全件生成・exact oracle一致 | 監査充足 |
| P03-3.1-C002 | 全familyの用途、gate、領域、surface-only、密度、Mid、距離fade、tile/render経路を照合。現行CPUで抑制規則も観測 | 監査充足。family別GPU画素合格は別範囲 |
| P03-3.1-C003 | generic/authored/fallback/photo/piloti/townhouseの4領域所有、利用可能領域と除外を整理。現行8siteと実bindingのbodyground確認 | 監査充足。任意傾斜地の修復は別要求 |
| P03-3.1-C004 | 宣言34種が実際に生成可能。専用所有、意図したLOD抑制、実bindingの111部品、groundbody、未解決材質/fixtureを分類 | 監査充足。不具合修復済みとはしない |

元仕様のPhase3末尾5完了条件は対応表でP03-3.4-A001〜A005に属する。P03-3.1の監査受入からSemantic Spawner、全Prop追加、不整列配置、Phase3全体へ昇格させない。

## 共通生成と表示条件

すべてのgeneric familyはbuilding meshの存在、lifecycle、有限座標、用途/seed選択、物体の領域適合、budgetに依存する。local +Zが正面、−Zが裏面。実建物占有・入口通路・先に確保したfrontage/cyclecourt・道路等でclipしたpropertyを避ける。地表面は各頂点で地形をサンプルするが、rigid propは重心の高さへ平行移動する。後者は非平面地形で全脚が接地する証明ではない。

Genericの耐久地表4familyはsurface_onlyや密度0でも残す。30非地表familyは抑制される。明示markerが付く15小物はNearで160〜320m×drawDistance（下限0.5）でdither fade。Midはoptional geometryをカード/面へ置換してNear fade markerを外す。その他19familyに同じ距離fadeを一律に当てはめない。全体qualityは0.35mの投影pixelとFOV/画面高/距離から判定し、Far/Metroではdetail density0になる。

Near/Midの既定密度はUltraNear1.3、Near0.7、Mid0.35。focus半径は既定260m、128棟以上でenabled。遠方surface-onlyはmegaregion条件付きであり、全ワールドで一律260m打切りではない。

## 34ファミリー全表

R=住宅、C=商業、I=工業、O=オフィス、M=Mixed。全行に共通gateが追加される。詳細source抜粋・行番号・hash・stage別確度はMATRIX.json。

| # | Family | 用途 | 領域 | 固有選択条件 |
| --- | --- | --- | --- | --- |
| 1 | BlockWall | R/M | front boundary right segment; leave central/left entrance | selected(seed,11,density*.94); segment>=1.2; fits |
| 2 | MeshFence | R/M | side/rear boundary; heading pi/2 | selected(seed,21,density*.72); fits |
| 3 | Carport | R/M | front; 4m depth if it fits else shallow option | selected(seed,31,density*.38); fits with yaw±.08 |
| 4 | Bicycle | R/M | frontage_position reserves corner/jamb slot | selected(seed,41,density*.60); frontage fits yaw±.15 |
| 5 | Scooter | R | front narrow edge | selected(seed,51,density*.25); fits yaw±.25 |
| 6 | Mailbox | R/M | frontage_position | selected(seed,61,.35+density*.45); frontage fits yaw±.12 |
| 7 | GarbageNet | R/M | frontage_position | selected(seed,71,density*.64); frontage fits yaw±.08 |
| 8 | VendingMachine | C/M | frontage_position; stable yaw0 | selected(seed,101,density*.95); frontage fits |
| 9 | BannerFlag | C/M | frontage_position | selected(seed,111,density*.72); frontage fits yaw±.10 |
| 10 | SandwichBoard | C/M | frontage_position | selected(seed,121,density*.78); frontage fits |
| 11 | TrafficCone | C/M | frontage_position | selected(seed,131,density*.52); frontage fits |
| 12 | BikeParking | C/M | frontage_position 1.90x1.90 | selected(seed,141,density*.58); frontage fits |
| 13 | SmallBin | C/M | frontage_position | selected(seed,151,density*.65); frontage fits |
| 14 | Pallet | I | rear loading yard | selected(seed,201,density*.63); fits yaw±.16 |
| 15 | Container | I | rear loading yard | selected(seed,211,density*.52); fits widthclamp2..4.2 yaw±.07 |
| 16 | Drum | I | rear yard | selected(seed,221,density*.48); fits .68x.68 |
| 17 | YardFence | I | rear boundary | selected(seed,231,density*.95); fits lengthclamp2..7 |
| 18 | Bollard | O/M | frontage row up to3 checked independently | selected(seed,301,density*.70); each fits |
| 19 | Planter | R/C or O/M | front corners for R/C; front sample O/M | R/C selected(seed,309,density*.38), frontage fits; O/M selected(seed,311,density*.63), fits |
| 20 | BikeRack | O/M | front | selected(seed,321,density*.44); fits1.30x.54 |
| 21 | ParkedKei | R/C/M; extra non-I | front then real side bay alternatives | parking salt401; type R<.46/C-M<.30; or salt421 extra non-I; full model footprint fits |
| 22 | ParkedSedan | R/C/M/O | front then side alternatives | salt401; R type .46.. .86/C-M>=.66/O else; full footprint fits |
| 23 | ParkedVan | I/R/C/M | I rear, other front then side alternatives | salt401; I type<.48/R>=.86/C-M .30.. .66; full footprint fits |
| 24 | ParkedTruck | I | rear, real side alternatives | salt401; I type>=.48; full footprint fits |
| 25 | Pedestrian | R/C/I/O/M | front | salt461 chance by use xactivity; salt471 second*.24; person helper fit |
| 26 | Cyclist | C/M/O | front | salt481,density*.16; fits1.50x.55 yaw±.18 |
| 27 | ResidentialGravel | R generic | door-to-street entrance ground | unit_random(seed,506)<.58; ground_patch uses surface fit |
| 28 | ResidentialDriveway | R generic OR owned special route | generic entrance ground; special entire accessory route | generic random506>=.58; OR early special branch654..674 |
| 29 | PavedForecourt | C/O/M | door-to-street entrance ground | use gate, ground_patch surface fit; not randomized |
| 30 | IndustrialYard | I | rear yard ground | use gate, widths/depths limited by parcel; yaw±.16 |
| 31 | Tree | R/M/O/C | rear quiet edge | salt601,density*(R .42/O .28/M .34/C .16); fits canopy footprint |
| 32 | Shrub | R/M/C/I | front/urban residential border | salt611,density*(R .56/I .44/others .32); fits |
| 33 | AirConditioner | R/M/C/O | side/rear: try4 service positions | salt621,density*(R .68/others .46); first fits .86x.55 |
| 34 | SideCycleCourt | C/O/M or R density!=Low | side strip before other placement | salt701,density*.72; depth>=4.4,width>=4.5; fits1.92x4.12 |

## 領域と所有権

Genericの正面は実landingから道路までのgroundとcorner/jambの小物。側面はcycle court、室外機、実車幅に基づく代替駐車。裏面は植生と工業保管・フェンス・yard。屋上HVAC・tank・copingはgrowable_building_meshの屋根bounds/flatnessで管理し、parcel AirConditionerとは別物。

Photo/piloti/townhouseでは通常のランダム家具生成より前に専用builderへ分岐し、競合するgeneric家具を作らない。**ResidentialDrivewayのcountはここでは付属部品数**。Photo/pilotiはsurface_onlyや密度0で付属品を出さない。地表本体は建物側が持つため0部品だけでground欠落とは断定できない。Townhouseの永久pavingはsurface-onlyでも残る。

Photo等にはDelivery、Water、Outlet、Laundryなど、独立34family enumにない生活用品も存在する。旧報告の「delivery未確立」を現行全域の不足と解釈して重複実装しない。Pilotiは両境界内・support差3.5cm以内の固定slabを確認し、傾斜のengineered rampは作らない。Townhouseの車両bayは実curb accessを明示的に許可した時だけで、歩行通路とservice zoneを保護する。

## declared → generated → cache → transferred → drawn

1. 宣言: enum34を照合した。宣言があることと、任意の敷地で生成されることは別。
2. 生成: append_parcel_life_dressing→各family branch。public specimenはfamily_filter付きseed1〜8192から最初の有効形状を返す。現在のprobeは全34でこの経路をexact field oracleと照合する。
3. Cache: legacyはbuilding IDごとのrevisionとcontextをhash。clearance bits追加済み。asyncは128m tileでimmutable snapshot、terrain/support/neighbor/assetrevision/optionsをhash、古いsequence結果を捨てる。asyncはlegacy Cache::getを通さず直接appendする。
4. 転送: legacy merged authored stream、またはasync lot tile。後者はconstruction layer1→stage_authored_building_tile→全desired ready確認→commit→visible。CPU familycountsだけではcommit成功を証明しない。
5. 描画: published/count>0、draw_buildings、visible、frustum条件でauthored draw。DrawIndexedInstancedのinstance countは1で、共通vehicle model利用はこのfamilyのGPU instancingを意味しない。depth/occlusion/shader clip後に画素が出るかは実画像の同定が必要。

## 既存証拠と不具合の分類

旧isolated workerの実測はWhite Loggia r5/photo38が83parts、Ochre r2/photo83が28parts、遠方同siteは0、計111。generic3枚という旧fixture想定と異なる。完全geometry parityとworker tail到達の旧記録はあるが、現行asset/workerの全件合格へ代用しない。旧natural sampleは2560件、34family、平均5.42props、最大14、budget rejection0。この旧記録とは別に今回の現行probeを実行し、34全件の生成を確認した。

4既存失敗は未解決として残す。coreのcatalog/寸法/revisionは独立fixture修正対象。building_detailのcontrastは元からの材質/fixture問題。parcel_lifeのmosaic0.90対latest1.2はart契約との衝突であり意図未確定。parcel_workerの3対parts集計は強い契約不一致の証拠があるが、今回の現行診断でもWhite Loggia r5とOchre r2、合計111部品と実body内のsupport/apronを確認した。元の期待値を単に111へ置換する修正は行わず、失敗は元のまま残している。これらをcache1行修正の無回帰結果から修復済みにはしない。

既存normal-city.pngを目視確認した。人口3、道路・公共施設・zone overlay中心の疎な画像であり、住宅/商業/工業34familyの識別証拠として使えない。props/WebView selftestは手動置物とcamera操作の証拠で、自動parcel-lifeへ読み替えない。

## 今回の現行native診断と受入判定

親がcompiler lock下でCMake target `metroplex_p03_audit_probe` を現在のengineへリンクして実行した。build-baseline exit0、probe exit0。JSONLはscope1、family34、site8、result1の44行。全34で非空/有限座標/三角形index/cardinalityとfamily-filter exact mesh oracleが成功した。代表8siteのnear、surface-only、密度0、budget0、building無し、clearance10000の計48条件すべてでcache/directのmeshとmetricsが一致し、初回rebuild1/同値reuse1を確認した。synthetic generic5用途とcatalog明示専用site3件を混同しない。

Generic各用途はnearで2〜12 props、surface-onlyと密度0で各1 durable ground、building無しで0。Photo-owned Shirakabe r4はnear11/遠方0、Piloti r2はnear41/遠方0。Townhouse r2はnear303parts、surface-only43parts、密度0でも213partsで、通常genericと異なる永久paving/専用detail構成が観測された。これは1parcel=1surfaceの集計ではない。

別の現行worker-binding診断は実シミュレーション選択されたWhite Loggia Charcoal House r5とOchre Workshop House r2を記録し、合計111partsを再現。body documentにLoggia complete site support、front/side/rear gravel、Ochre swept concrete apronとfloor/slabが存在する。診断後は元のground_count==3 assertionでexit1となった。**この失敗をPASSに書き換えず、指標意味/最新asset所有と旧fixtureの不一致として分類する。**

証拠は `fixture-validation/current-build-055605/{RESULTS.json,p03-audit-probe.log,worker-binding-diagnostic.log}`。原本hash、probe source hash、共有/分離source照合と数値全件をMATRIX.jsonへ保存した。親が診断中のoptional<float>初期化を0.Fへ型修正したため、実行source SHAは87aafc1c1f0239524a05e6b2ecd17eb940294329ad539051de769b6a66636d6f。描画やゲームの実装変更はない。全体CTest集計は既存失敗を含みFAILEDなので、全CTest成功とは表記しない。

原文P03-3.1の4要求は監査・確認・調査・切り分けであり、監査で見つかった全機能の修復や全34種のGPU画素品質認定を追加条件にはしない。宣言→生成→cache→転送→drawのsource条件は全件照合し、CPU生成は現行実測、family単位のGPU実表示は未観測と明確に区分した。具体的な描画欠落を直す際はselected revision、geometry、committed tile、camera/LODと同条件画像を結んで後続検証する。

**P03-3.1の監査受入を推奨する。** 親が独立レビューして正本に反映した時点で1/42とする。P03-3.2〜3.4とPhase3全体、接地・外観・GPU instancing/性能の受入は未完了。既存4スイートは未解決または別途修正中として残す。地形v3HOLD、8%再校正とnormal/hard設計TODOは変更しない。

監査担当は共有repo/current-source/asset/save/indexの書込、コンパイル、GPU実行を行っていない。親のnative診断結果を読み取りで検証した。

source照合は17ファイルのうち16がbyte一致、main.cppのみ共有LF／分離CRLFの差で、改行正規化後は全17の内容が一致する。

## 統合担当の受入決定

P03-3.1の原4要件を監査成果として受け入れ、1/42とする。監査対象は未コミットのユーザー変更を含む現行checkoutのhash固定sourceであり、調査した実装すべての公開commit・本体配備を保証しない。現行34familyのCPU生成、8site×6変種、地表12正例・12削除負例を実行した。公開HEADでも別途34familyと関連15suiteが通過したが、両sourceを同一と扱わない。全PropのGPU画素・任意傾斜地の接地品質やSemantic Spawner全体の受入は残る。独立reviewはowner受入以前の原報告を対象とし、本追記はownerの判断を記録する。

同梱probeはisolated CMake overlayに明示includeする診断専用であり、通常ゲームbuildへ登録していない。native-results.jsonおよびログが実行結果、MATRIX.jsonの過去FAILは当時の記録として保持する。

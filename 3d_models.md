# Metroplex 建物品質監査

## ベランダの生活感と開口比率（2026-09-09、最新）

対象は既存集合住宅8種（#4〜8、31〜32、41）。`engine/assets/urban_building_details.h` の既存AssetDocument共通詳細へ反映し、登録区分・密度・レベル・敷地・全高・窓の個数・連続ベランダ形状は維持。基準住宅の複製や別runtimeの小物重複は追加しない。

- 正面の掃き出し窓を最大幅2.5 m・高さ2.1 mへ拡大し、ベランダに対して窓が小さすぎる比率を修正。側背面の小窓は維持。
- 物干し金具・竿・タオル／布、支持足付き室外機、鉢と低ポリ植栽を追加。3階分の配置パターンに一つ空の階を残し、型ごとに配置側・開始階を変える。植栽は角柱でなく7分割の丸い断面に調整。
- 複数の窓割がある幅広いベランダだけ戸境スクリーンを配置。一部の型に小型パラボラ1個と支持金具を追加し、全住戸への反復を避ける。
- 無発光の陶器・葉・布の共通材質3種を追加（対象住宅は11材質）。新規ビットマップは不要。洗濯物は竿へ接触し、鉢と室外機の足はバルコニー床面へ接地する。

検証: `build.bat test` の必須web-ui-release全target・配置済みWeb UI検査・CTest44/44成功。`tests/asset_preview_tests.cpp` に掃き出し窓寸法、小物の存在・無発光・疎な配列間隔を追加。既存native validationとメッシュ予算検査を維持し、全8種46〜49 objects / 1,108〜6,652 triangles。昼夜・前後の全8種32枚、12棟反復3種12枚、近接2種の昼夜4枚を `build/balcony-life-final/` に撮影し、接触・見え方・夜間表示を確認した。生成画像はコミット対象外。

制約: 小物は静的な型別配置で、同じ建物型の別個体では配置が共通。洗濯物の風揺れ、天候や時間による出し入れ、居住者simulation、専用小物LODは追加していない。低密度戸建てとfallbackは今回の対象外。集合住宅の部屋数や人口容量は変更しない。

## 日本の街路・鉄道・余白の追加（2026-09-08、最新）

建物をさらに複雑化するのではなく、文字、電柱・電線、小公園、線路境界、狭路、鉄道の縦曲線を既存runtimeへ追加した。以下は街並み要素の最新評価であり、後続の建物別監査は履歴として保持する。

| 要素 | 実装・採用経路 | 確認結果 |
|---|---|---|
| 日本語看板 | 商業#9〜11「さくら商店」、オフィス#23〜25「事務所」、工業#16〜22「中央工業」。既存AssetDocumentの正面看板へ割当 | 正面UVの鏡文字、距離処理による文字消失を修正。背面まで文字を繰り返さず、夜は印刷面として暗くなる |
| 外構の文字 | 既存月極駐車場、parcel-life駐輪場、公園、駅前広場、Landfillへ「月極駐車場」「駐輪場」「児童公園」「入口」「徐行」 | 支柱・背板を持ち、通路を塞がない配置。既存runtimeから採用し、別published/project実装を増やさない |
| 電柱・電線 | road_renderの既存沿道配置を増強。生活道路30 m、集散道路38 m間隔の候補、同じ側に配置、支持された隣接柱間へ3本の弛み付き電線 | 近接昼夜で柱・腕金・線と影を確認。電線のalpha=0による「影だけ」不具合を修正。幹線全域に一律配置しない |
| 公園・余白 | 既存18×18 m PocketParkに土の遊び場、砂場、鉄棒、園名。既存の中央通路、ベンチ、水飲み、植栽を保持 | 前後・昼夜で接地と配置を確認。StationPlaza 24×16 mも既存経路を維持 |
| 線路フェンス | rail_renderで地上線の外周のみ生成。並行線間を除外し、道路交差部・駅アクセスに開口 | 複線と道路の交差標本、および50k実都市で確認。密な網目テクスチャは使わず疎な縦桟で表現 |
| 狭路 | Corridor builtin末尾にJapaneseOneLaneを追加。道路→生活道路→「一方通行・生活路」 | 全幅4.2 m（3.0 m車道＋両側0.6 m路側帯）、一方通行1車線20 km/h、両側接道・区画対応。保存復元後の方向・車線・速度をテスト |
| 滑らかな鉄道高度 | 線路ツールで始点選択後「終点高さ」±1 m。地表から0〜30 m、既存線・駅へのスナップ時は実高さを優先 | cubic smoothstepを約4 m刻みの既存RailNode/Edgeへ変換。プレビュー・勾配検査・建設が同じ高度列を使用。桁も傾斜し、橋脚は短いedgeごとではなく約20 mの配置基準へ |

共通資産: `assets_source/textures/buildings/sign_*.png` 8枚、1024×256、manifest ID46〜53（既存ID不変）。汎用用途表示で、特定建物形状を焼き込まない。`scripts/generate_japanese_signs.ps1` はWindowsのYu Gothicで組版する再生成スクリプト。配布物はPNGのみ、フォントファイルは含めない。`engine/graphics/japanese_signs.h` は支持物を呼出側が所有する一枚の表示面を共通化する。`asset_preview.cpp` と `shaders/basic.hlsl` で文字用UV・LODを扱い、道路用の別テクスチャ配列には混在させない。

二重実装防止: 道路はCorridorRegistry→binding→既存道路描画・routing、鉄道は既存RailNetwork→rail_render、公園はUtilityFacility、月極はpopulation_city_fixture、駐輪場はparcel-lifeを使用。既存の側溝、カーブミラー、駐車・駐輪、擁壁、ごみ置場、自販機、室外機の採用経路は維持した。基準日本瓦住宅を複製せず、建物の区分・密度・レベル・敷地を変更していない。駐輪場表示面の追加に伴いparcel-life上限は27 props / 1,766 vertices / 8,358 indices（旧1,754 / 8,316から必要分のみ増加）。

検証: 必須 `./build.bat test` がweb-ui-release全target・配置済みWeb UI検査・CTest44/44成功。`workplace/ui` の `npm.cmd run check` はTypeScript/JS構文検査とVitest61/61成功。狭路保存復元・1方向routing・電線の不透明性、200 m/6 m縦曲線、急勾配の拒否とatomic rollback、同一平面位置の上下線分離、地上／高架駅間経路、地上線途中からの分岐接続を回帰テストした。

描画証跡は `build/japan-streetscape-final/`（生成物、コミット対象外）。商業・オフィス6、工業7、utility3、街路標本3の前後×昼夜76画像、街路近接6画像、50k実都市の住宅・鉄道ビュー昼夜4画像、合計86 BMP。各系列のcontact PNGも保存。看板の読める向き、屋根設備の支持、夜間の大面積発光不在、電線の実体、柵の交差開口、傾斜する桁を確認した。再現: `./scripts/capture_japan_streetscape.ps1`、続いて `./scripts/contact_model_quality.ps1`。静止画・APIテストの確認であり、全UIクリック操作や移動中LOD遷移を網羅したという意味ではない。

残る制約:

- 看板は8種の定型表示。任意入力の店名、住所、路面の「止まれ」、動的な文字レイアウトは未実装。
- 電線はNearの同一道路・連続する電柱間のみ。交差点をまたぐ配線網や電力シミュレーションとの柱単位の対応はない。
- フェンスの道路開口は既存道路クラスに基づく保守的な余裕幅であり、カスタム道路の実幅までは参照しない。全地形・分岐・曲線の組合せは未網羅。
- 鉄道高度操作は地上／高架向け0〜30 m。地下の縦曲線は対象外。保存は解析曲線でなく既存node列、各元区間の分割上限256、プレビュー上限4,096点。両端水平の縦曲線なので高さに見合う十分な延長が必要。既存の敷設済み線路を自動で作り替えない。
- 公園等の生成頻度や街区構成は既存仕様を維持。ユーザーの既存セーブに狭路や公園を勝手に敷設する移行処理は追加していない。

監査日: 2026-09-08 / 対象ソース: `8ba5412` / 基準: 日本瓦住宅 published revision 7。

## 工業全件の再監査と修正（2026-09-08）

直前の工業監査で見つけた問題を、growable #16〜22の7件と既存fallbackの工業系5件へ反映した。以下を工業の最新評価とし、後続の初回P2評価は履歴として残す。utility発電所・公共施設・住宅・商業は今回の変更対象外。

| growable / 工業登録（維持） | 今回の主な修正 | objects / preview triangles |
|---|---|---|
| #16 Repair Workshop / 低密度L1 | 白いシャッター縞を細い暗溝へ。職員入口と搬入口を分離、庇へ接地柱 | 22 / 796 |
| #17 Light Fabrication / 低密度L1 | タンクを壁の内側へ移し、煙突との交差を解消。折板と管理室の材質を分離 | 22 / 796 |
| #18 Local Warehouse / 低密度L1 | 抽象的なruntime屋上枠・板を除外。コンクリート壁、ドック緩衝材、職員入口 | 24 / 832 |
| #19 Assembly Works / 中密度L2 | 上部の黒い壁を不透明コンクリートへ。支持基壇つき排気設備とルーバー | 29 / 1,072 |
| #20 Freight Processing / 中密度L2 | 上部屋根から外れる灰色箱を撤去し屋根内へ設備を設計。管理棟と搬入口の干渉を解消 | 29 / 1,048 |
| #21 Metro Foundry / 高密度L3 | 浮遊ソーラーパネル3枚・柵等の追加を停止。屋根内の支持設備へ置換、側背面ルーバー | 29 / 1,036 |
| #22 Automated Plant / 高密度L3 | 共通工業詳細へ合流。上部黒壁・背面の無情報面を改善。大面積発光を再導入せず既存高窓を維持 | 33 / 1,216 |

全7件8材質、2,000 triangles未満。日本らしさは折板、経年コンクリート、実用的なシャッター、人用扉、小さな管理室窓、雨樋・換気から表現し、住宅の複製や造形の過剰な分節は行わない。既存の3屋根形状・屋根色系統・用途・密度・レベル・登録ID・敷地寸法を維持。新規テクスチャは不要で、既存の汎用素材を使用。

根因と採用経路: `growable_building_mesh.cpp::append_lot_dressing` の最高屋根高と敷地全幅を組み合わせる汎用屋上配置が、小さい上部棟の横へ設備を浮かせていた。工業7件は既存AssetDocument内で設備を所有し、`Factory rear service door` を所有判定として汎用屋上追加を抑止する。上部設備の基壇幅はProcessing blockの実幅から計算する。ground dressingと別経路のparcel-life外構は維持。別の建物カタログ・published複製・proceduralへの同モデル再実装は追加しない。

fallbackはindex 15/16/17/18/22（ID 20/21/22/23/33）。既存の正規化メッシュへ側面高窓と背面サービス扉・換気を追加。TwinBlockは中庭の空隙をまたがず翼に付ける。Near/Mediumへ側背面を実装しFarは既存の簡略形状を維持。屋根妻の三角面がWindow材質になっていた点もWallへ修正し、三角面の黒潰れ／夜間発光を解消した。

検証:

- 必須 `build.bat test`: web-ui-release全targetビルド、Web UI配置検査、CTest **44/44成功**。`asset_preview_tests`で7件native validation、材質、屋根基壇／機器の接触と支持範囲、タンクの平面収まり、既存形状／予算を確認。
- `core_simulation_tests`: 7件×32seed、実際の保存binding→runtime描画経路で各1件描画、missing revisionなし、汎用solar／roof fence／emergency stair／copingの追加0を検査。
- `fallback_building_mesh_tests`: Near/Medium両側と背面の存在、敷地内頂点、妻面の窓化防止、Near > Medium > Farの予算を確認。
- `scripts/capture_model_quality.ps1 -OutputDirectory build/industrial-fixed-final -Kinds industrial,industrial-street -Hours 12,0`: 単体28枚＋各12棟反復28枚。fallbackは同出力先へ `-Kinds fallback -Indices 15,16,17,18,22 -Hours 12,0` で20枚。全76枚を正面／反対方向・昼夜で目視比較。従来のindustrial上限6を7へ修正し、Automated Plantの撮影漏れを防止。
- 50k playable cityの工業ビューを昼夜追加撮影（`city-day.bmp` / `city-night.bmp`）。道路側の搬入口、接地、支持設備、周辺外構、窓だけの夜間点灯を実シーンで確認。画像とmanifestはローカル生成物 `build/industrial-fixed-final/`。

結果: 監査で指摘した浮遊・交差・黒い上部壁・強いシャッター縞・片面だけのfallback・妻面発光は修正済み。growableはB、工業fallbackはC→B−（用途と側背面は改善、近接品質はgrowableより簡略）。これは全条件でのA評価ではない。可読な社名・ドック番号、新規normal map、growable専用LOD、移動中の全LOD遷移／全傾斜／自然成長での全件出現は未追加・未網羅。反復fixtureは診断用配置で自然成長ではなく、端の一部は画角にかかるため単体画像を併用した。設備所有のname判定のsemantic field化も残課題。

関連: `engine/assets/growable_buildings.cpp`、`engine/assets/urban_building_details.h`、`engine/graphics/growable_building_mesh.cpp`、`engine/graphics/fallback_building_mesh.cpp`、`engine/app/main.cpp`、`scripts/capture_model_quality.ps1`、上記3テスト。

## 集合住宅の過密な反復を修正（2026-09-08）

前回の単体重視の評価を訂正する。段状の棟へ小窓・独立バルコニーを全面配列すると、街路で連続した際に黒い穴と白い縁が密集して見えた。対象は中高密度住宅8件（#4〜8、31〜32、41）。基準住宅・戸建て・商業・officeの形状は変更しない。

- 住宅の段状・双塔・丸階段室・crownを廃し、低い基壇と一つの直方体へ整理。既存ID、用途・密度・レベル、敷地、全高は維持。上部の幅と奥行きに余白を確保。
- 前面バルコニーは窓ごとの小箱から階ごとに連続する床・腰壁・端壁へ変更。側面窓は幅0.75m、間隔約4.8m以上の控えめな配列とし、壁の余白を残す。サッシを濃い灰色、外壁を細かな左官／微細タイルへ変更。
- 窓の反射率を0.48に設定。`basic.hlsl` の既存window材質処理で反射率に応じた昼の空色寄与を加え、黒潰れを緩和。夜間はこの寄与が消える。共通shaderなので他の高反射window材質にも適用されるが、大壁面を発光させる変更ではない。
- 住宅のruntime色選択を地区一色優先から棟seedごとの4色へ変更。戸建てもこの共通住宅色調整の対象。既存の4段階の高さ変動を維持。選択可能なモデルは敷地寸法・密度・レベルによって制約されるため、同じモデルの連続を禁止する選択ロジックは追加していない。
- 各モデル36 objects / 8 materials。preview trianglesはSakura 972、Riverside 972、Garden 1,452、Metro Residence 3,432、Skyline 5,316、Terrace Residence 3,672、Twin Court 5,700、Alley Court 972。native validation、材質、連続腰壁、凹凸の再導入防止をテスト。
- 必須web-ui-release全targetビルド・Web UI配置検査・CTest44/44成功。`scripts/capture_model_quality.ps1 -OutputDirectory build/apartment-calm-final -Kinds apartment,apartment-street -Hours 12,0` で単体32画像＋各12棟反復32画像を生成。index 0〜7は上記8モデル順。`city-residential.bmp` は50k playable cityの住宅街、昼の実シーン追加確認。画像はローカル生成物。
- 反復fixtureは本体の変形・色seed・外構生成を使う診断用二列配置で、自然成長・道路ネットワークの再現ではない。一部外周の屋根が画角端へかかるため全体形状は単体画像でも確認。住棟ごとの窓明かり、接地、腰壁の連続性を比較し、単体だけの合格判定を避けた。

関連: `engine/assets/growable_buildings.cpp`、`engine/assets/urban_building_details.h`、`engine/graphics/growable_building_mesh.cpp/.h`、`shaders/basic.hlsl`、`engine/app/main.cpp`、`tests/asset_preview_tests.cpp`。残る制約は専用LOD、住戸仕切り・室外機・生活小物、隣棟間隔の都市計画上の調整、同型連続を制御する選択方針。今回は落ち着いた普通の住棟へ寄せる修正で、全8件を個性的な高級物件へ作り替えたものではない。

## P2実装: 工業・公共・utilityと残りの描画経路（2026-09-08）

以下は初回監査後の更新。元の全件表は当時の評価として残す。日本らしさは工業の折板・シャッター・管理用開口、公共の細いサッシと日本式の赤色警光灯、外構の歩行軸・植栽・水飲みで補強する。基準住宅の複製や別カタログへの重複登録はない。

### 採用経路を先に固定

| 対象 | 製品で採用される正本 | 今回の扱い |
|---|---|---|
| 工業 #16〜21 | builtin AssetDocument → growable runtime mesh | 既存6件の材質・シャッター・換気・人用扉を改善 |
| 公共4種 | `civic_facility_render.cpp`（設置／preview共通） | 同一生成内に軽量サッシを共通追加。警察の青色警光灯を赤へ |
| utility 7種 | `UtilityFacilityKind` → `utility_facility_render.cpp` | この実表示経路を改善。寸法・配置・preview契約を維持 |
| utility project 12種 | `.massetproj` → Asset Builder／gallery／採用施設 | 編集用原稿。メガソーラー、風力、大型風力はprojectを正本としてruntimeへ採用し、残る同名projectはprocedural runtimeと別物として扱う |
| local／central駅 | RailNetwork → `build_rail_mesh` | runtime経路そのものを撮影 |
| 組立駅preset | StationDocument → compile → `build_station_preset_visual` | 診断fixtureとして別撮影。local／centralの代用品とは数えない |
| fallback 23種 | BuildingAssetCatalog → instance → `building.hlsl` | 通常growableとは別に、実際のinstancingで単体撮影 |

詳細なutility採用方針は `assets_source/projects/utilities/README.md`。WaterPlantは現行製品では高架配水槽であり、projectのwater_pump_stationへ自動的には差し替わらない。今後projectを採用する場合は、旧runtime形状を同時に退役させる明示的な統合が必要。

### 実装内容

- 工業6種: `urban_building_details.h::detail_industrial_building` に折板の実寸材質、配列シャッター溝・両枠、高窓のサッシとガラス、背面人用扉、換気ルーバーを追加。既存屋根・煙突・用途・密度・レベル・敷地は維持。各8材質。前回のAutomated Plantは変更しない。
- 公共4種: 既存の建物用ガラスに共通サッシを追加。小さい車両灯・警光灯は対象外。面の細帯を用い、最初の箱形枠案で超過した既存頂点予算内へ収めた。警察の警光灯は赤に統一。
- Landfill: 土の法面、草地の閉鎖区画、砂礫の作業面と転圧列、排水路、搬入路・計量台を分離。既存段状地形を活かし、ガス管を各区画の実際の高さへ接地。搬入口のフェンスを切り、地上の送水管が搬入路を横切らない配置にした。管理小屋の窓と扉の重なりも解消。
- utility共通: boxの側面／天面UVが幅だけで計算される問題を修正し、奥行きに対応。`basic.hlsl` で土・草地の近景模様を保持し、遠景は画面微分に応じた平滑化を維持。焼却場の搬入面は発光ガラスから非発光シャッターへ変更。公園に水飲み、駅前広場に植栽の樹冠と灯具下面の発光面を追加。
- `scripts/capture_model_quality.ps1` とmainの診断引数で、種別・index・正背面・時刻を指定できる。project画像とruntime画像を混同しない。写真のファイル名は旧captureの互換名を維持し、実際の時刻・単体indexは親ディレクトリとmanifestへ記録。

残る共通制約: 専用LOD・新規画像・normal mapは追加していない。窓枠やシャッターの細線は静止画だけでは移動時安定性を保証できない。広場は汎用の独立施設で、任意の駅入口との自動接続は今回の変更ではない。未採用projectの存在を新しいゲーム内施設として数えない。

### 追加撮影の判定（この節を最新とする）

DX12本体、1920×1080、High、正投影45度、yaw 45／225度、12:00／18:00／00:00で単体撮影。サイズに応じて全体が収まる画角へ調整するため、全件同一のpixels/mではない。front/rearはカメラ方向ラベルで、fallback等の実際の入口側を意味しない。保存先は `build/model-quality-p2-final/`。54モデル×6条件=324画像にlocal／central駅舎寄り12画像を加え、計336画像。画像はローカル生成物でGit対象外、再現スクリプトは追跡する。

| 対象 / capture index | 最新判定 | 確認できた点・残る改善 |
|---|---|---|
| 工業 #16〜21 / industrial 0〜5 | B（改善済） | 折板、搬入口、シャッター溝、側面高窓・背面管理扉を識別。夜間は外壁が発光しない。小物・看板・屋根の使用感はまだ控えめ |
| Fire / Police / Healthcare / School / civic 0〜3 | B（改善済） | 細いサッシで開口が分節。車庫・救急庇・学校の用途差を保持。夜間の窓と外壁を分離。日本語案内や室内までは未実装 |
| Water / Sewage / Oil / utility 0〜2 | B | タンク、配管、処理槽の識別と実寸UVを確認。外構の搬入口整理はLandfill以外に残る |
| Landfill / utility 3 | C→B | 砂礫作業面、草地、土法面、排水、搬入路を分離。ガス管の接地を修正。矩形で規則的な区画・土色の均一さは残る |
| Incinerator / utility 4 | B（改善済） | 搬入シャッターの溝を追加し、大面積発光を解消。煙突・管理棟・配管を保持 |
| PocketPark / utility 5 | 未判定→B | 通路、ベンチ、樹木、水飲みを確認。夜間照明はない。樹冠は簡略形状 |
| StationPlaza / utility 6 | 未判定→B | 点字誘導帯、植栽枠と樹冠、灯具を確認。灯具下面の発光は控えめで、地面を照らす光源ではない。駅併設の動線は未検証 |
| local / station 0・3 | 未判定→B | 細長いホーム、上屋支持、駅舎入口と窓、ホームの局所照明を確認。駅舎側壁が簡素で駅名の可読性は不足 |
| central / station 1・4 | 未判定→B | 橋上接続、両側入口、前庭と誘導帯、上屋・照明を確認。入口の細部や夜の前庭照明は改善余地 |
| 組立preset / station 2 | 未判定→C | 白い大箱と小箱が主体で開口・屋根支持の視覚情報が不足。診断用default presetであり通常駅の品質とは別 |
| fallback 0〜14・19〜21（住宅・商業・office） | 未判定→C | 主な開口が一面に偏り、反対側・側面は巨大な無開口壁。住宅屋根の模様が粗大。夕夜の窓点灯は確認したが近景基準未達 |
| fallback 15〜18・22（工業系） | 未判定→C | 折板・鋸屋根・換気設備で用途は読めるが、開口と搬入口が一面へ偏る。側背面の設備と敷地情報が不足 |

fallbackは23種全件を実instancingで確認した結果であり、今回23種を作り直したという意味ではない。通常growable側の改善をfallbackへ複製しない。駅も本項では未判定の解消が目的で、駅の形状を新規実装していない。撮影経路は駅だけ `set_rail_mesh` を使い、鉄道の材質semanticを保持する（Asset uploaderを使った初回画像は夜間評価から除外）。

utility projectは現在12件。従来の11件合同撮影に加え、大型風力を単体の昼夜DX12 captureで確認した。index順: coal=B、nuclear=B、mega_solar=B、wind=B、water_pump=C、sewage_pump=C、oil=C、water_tower=B、sewage_treatment=C、landfill=C、incinerator=C、large_wind=B。Bは用途の輪郭が読めるという意味で基準達成ではない。Cは白い無開口壁、乏しい作業面、境界の細線反復が目立つ。特にproject版Landfillの積層箱は今回改善したruntime版とは異なる。メガソーラー、風力、大型風力はprojectを正本のまま通常プレイへ採用し、残る未採用projectは原稿の形状を二重改修しない。

### 検証結果と再現

- 必須 `build.bat test`：web-ui-release全targetビルド、Web UI配置検査、CTest **44/44成功**。DX12、鉄道、fallback、公共、utility、地形・preview・保存の既存テストを含む。
- 工業6件のnative validationと予算検査成功。#16〜21の objects / preview triangles は順に14/568、14/568、15/580、16/628、15/580、16/736。各8材質、2,000 triangles未満（runtime敷地装飾は別）。
- 公共はFire 3,920、Police 4,920、Healthcare 7,156、School 5,336 verticesで既存予算内。utilityは順に1,922 / 2,762 / 2,664 / 2,115 / 3,051 / 442 / 588 verticesで全件4,000以下。Landfillの搬入口・低区画ガス管・作業面・排水を回帰検査。
- utility原稿12件の `metroplex_asset_cli validate <project> --asset-root assets_source` は全件 `ok=true`。風力2件はportable validationもerror／warningとも0で、通常風力は18 objects・21 instances・584 triangles、大型風力は22 objects・28 instances・878 triangles。
- 再現：`scripts/capture_model_quality.ps1 -OutputDirectory build/model-quality-p2-final`。`-Kinds station` 等で限定、`-Indices 2` で単体指定できる。`-Resume` は同じビルド・同じモデルでの中断再開専用で、変更後の画像更新には使わない。各フォルダに実時刻・index・pixel hashのmanifestを保存。
- 関連テストは `tests/asset_preview_tests.cpp`、`tests/utility_facility_render_tests.cpp`。全回転・全斜面・自然成長での全種類出現・移動中LOD遷移までの網羅保証はしない。

## P1実装結果: 小規模商業・オフィス／中高層24種／Automated Plant（2026-09-08）

今回の31種について本節を最新状態とする。後段の初回評価・未修正という記述、および前回住宅実装時点の「他の37種は未変更」は履歴。既存の形態・ID・順序・用途・密度・レベル・敷地寸法・+Z道路正面を維持し、themeをjapanとした。基準住宅も前回改善した住宅6種も複製・変更していない。既存builtinのAssetDocument生成を更新し、publishedへの二重登録、新規画像・ローダーは追加しない。

### 間口と用途

| # | 建物 | 追加した用途表現 | objects / triangles |
|---|---|---|---|
| 9 | Corner Grocery | 店頭の商品箱・陳列トレー、看板帯、ガラス入口 | 24 / 456 |
| 10 | Neighborhood Cafe | メニューボード、ベンチ、分節した店先 | 38 / 828 |
| 11 | Market Arcade | 連続庇の支持柱、店区画の看板割り | 36 / 840 |
| 23 | Startup Studio | 木調の玄関フィン、テナント案内板 | 33 / 792 |
| 24 | Civic Accountants | 石調の入口門型、落ち着いた事務所間口 | 33 / 756 |
| 25 | Design House | 入口の日除けルーバー、分節した開口 | 33 / 804 |

日本の小店舗・小規模事務所を意識し、木・微細タイル、細いサッシ、庇、案内板を使用。全種に側面開口・裏口を設けた。看板は形状・色帯による表現で、可読な日本語店名や商品ラベルはまだない。

### 共通部品と発光修正

中高層対象は #4〜8、12〜15、26〜36、40〜43 の24種。`engine/assets/urban_building_details.h` にサッシ・ガラス・召合せ、住宅のバルコニー、一階の柱・欄間・窓台・入口・案内板、屋上台座・設備ルーバー・笠木を集約した。各棟の高さ・幅から配列し、巨大な黒いガラス面を不透明な外壁と独立した窓へ変更。既存の汎用壁・木・窓画像を実寸UVで再利用する。

屋上設備は実在する最上部の建物塊へ載せ、台座との接触を検査。crownも直下の支持部へ寄せて寸法を制限した。runtime側はモデルが設備を持つ場合、旧汎用の庇・設備・外壁線材を二重追加しない。これに伴い、回帰テストも「汎用部品数が正」ではなく「モデル側の部品が存在し、汎用追加がゼロ」を検証する。

優先対象 #22 Automated Plant は外壁を非発光の青灰色折板へ変更。生産棟の高窓5枚と管理室窓へ発光を限定した（13 objects / 388 triangles）。実際に使われる大きな壁面のemissionが0であることをテストする。

### 検証・関連ファイル

- 必須 `build.bat test` によるweb-ui-releaseビルド、Web UI配置検査、CTest **44/44成功**。native previewテスト単独実行も成功。
- 全31種のnative validate、材質・部品・予算・屋上支持を検査。全種8材質。中高層24種は33〜71 objects、984〜8,364 triangles（runtime敷地装飾を除いたpreview mesh）。回帰上限16,000 triangles。
- DX12本体のgalleryで31種×正面／背面×12:00／00:00の**124画像**を確認。最終撮影 `build/urban-p1-final/`。detail page 22〜52が正面、53〜83が対応する背面。順序はPlant、小規模商業3、低密度office3、残り24種のカタログ順。高層全体が切れない単体カメラへ調整。
- 実際のgrowable再開発・メッシュ生成・保存関連の既存テストを維持し、32 variation seedで重複部品抑止を確認。
- 実装: `engine/assets/urban_building_details.h`、`engine/assets/growable_buildings.cpp`、`engine/graphics/growable_building_mesh.cpp`。
- 回帰: `tests/asset_preview_tests.cpp`、`tests/core_simulation_tests.cpp`。撮影: `engine/app/main.cpp`、`scripts/capture_building_visuals.bat`。

制約: 多くが32 objectsのsoft targetを超える。専用LODは新設せず既存遠景方式を維持し、全傾斜・道路全回転・全seed・LOD遷移・自然成長で31種すべてが出現するまでの網羅確認は未実施。目視時刻は正午／真夜中であり18時／21時は未確認。重なった棟の内部に隠れる窓のgeometry除去は未実装。設備の所有判定はオブジェクト名で、semantic field化は今後の課題。看板文字、専用内装、normal mapは追加していない。

## P1実装結果: 狭小低密度住宅6種（2026-09-08）

下記6種は初回監査後に改善済み。後段の初回評価表・「修正していない」という記述は `8ba5412` 時点の記録であり、本節を最新状態とする。他の建物の監査結果は据え置き。

| # | 登録名 | 狭小敷地向けの設計 | 敷地 m | objects / instances / triangles |
|---|---|---|---|---|
| 1 | Maple Detached | 切妻瓦屋根の平屋、モルタル壁、小さな玄関庇 | 4×6 | 29 / 51 / 614 |
| 2 | Cedar Cottage | 寄棟板金屋根の平屋、横張り外壁 | 4.5×6.5 | 28 / 50 / 604 |
| 3 | Canal Row House | 二階建ての二戸長屋、二つの玄関、戸境の見付け | 5×7 | 38 / 80 / 962 |
| 37 | Machiya Shop House | 格子・木柱・連続庇を持つ町家風二階建て | 4.6×7.8 | 44 / 91 / 1,094 |
| 38 | Compact Hipped House | 寄棟瓦屋根、浅い物干しバルコニーの二階建て | 5.4×6.8 | 43 / 93 / 1,120 |
| 39 | Narrow Mono House | 片流れ板金屋根、縦木部アクセントの現代狭小住宅 | 4.2×7.4 | 41 / 79 / 948 |

共通改善: 独立したサッシ・召合せ・窓台、側面と背面の開口、玄関取手、郵便受け、雨樋、メーター、室外機格子、基礎水切り、砂利。既存の汎用瓦・板金・木・壁・窓・砂利画像を実寸UVで使用し、新規専用テクスチャは追加していない。各8材質。基準の日本瓦住宅のcommands／published assetは複製も変更もしていない。

登録は既存ID・順序・敷地・residential／low／level 1を維持し、themeを `japan` とした。+Z道路正面、Y=0接地。既存builtinの6件を更新し、別カタログへの重複登録はない。ほかの37 builtinは従来の生成を維持する。

関連ファイル:

- `engine/assets/growable_buildings.cpp`: 6種のAssetDocument生成。旧低密度住宅の形状生成を置換。
- `assets_source/models/houses/{maple,cedar,canal,machiya,compact,narrow}_roof.obj`: 各敷地に合うオリジナル屋根。既存Asset Builder OBJ読込・モデル配置経路を使用。
- `engine/graphics/growable_building_mesh.cpp`: 設備を持つ住宅への汎用設備の重複追加を抑止。
- `tests/asset_preview_tests.cpp`: native validate、材質、予算、屋根種類、開口・設備、接地、敷地内頂点を回帰検査。
- `engine/app/main.cpp` / `scripts/capture_building_visuals.bat`: 単体正面page 10〜15、背面page 16〜21の昼夜撮影。

検証: 必須 `web-ui-release` ビルド・Web UI配置検査成功、`build.bat test` **44/44成功**。DX12実レンダリングの正面・背面（各側面も映る）×昼12:00・夜00:00を6種とも目視確認。屋根下地のZ-fightingを下地の6 cm内側への移動で解消し、寄棟のUV方向を各軒に整列。浮いた汎用雨樋を除去。全6種で夜間の窓点灯を確認（町家・Compactはこのseedの真夜中は背面のみ点灯）。最終撮影は `build/narrow-houses-accepted-uv/`。数値はAsset Builder preview meshの集計であり、runtimeの敷地装飾分は含まない。

残る制約: 4種は32 objectsのsoft targetを超えるが、全種1,120 triangles以下。瓦の凹凸はカラー画像で、normal map・瓦一枚単位の形状はない。屋根OBJは定義の寸法・高さと対になり、寸法変更時は両方更新が必要。OBJは既存読込仕様の材質slot 0（Roof）を使用。設備抑止はオブジェクト名判定で、semantic field化は未実装。専用LODは追加せず既存遠景方式を維持。今回は平坦なgalleryによる近景確認であり、全傾斜・全道路回転・全seed・LOD遷移を網羅した合格ではない。自然成長待ちによる6種全件の出現検証も未実施（既存登録IDの更新）。

## 初回監査の結論（実装前）

日本瓦住宅の「ローポリだが近くでも寂しくない」を全建物共通の目標とする。現状、一般growable 43種は輪郭のバリエーションに対し、窓割り・入口・用途固有の細部が不足しており、基準と同等の近景品質には達していない。素材画像を増やすだけでは解決しない。まず面への割当、実寸UV、窓の配置、道路に接する一階を改善する。

公共4施設は一般growableより情報量が多く、特に学校は日本的な用途表現のお手本にもなる。インフラは用途の輪郭を識別できるが、素材・細部・敷地の見え方には差がある。fallbackは別の描画経路であり、通常建物の品質達成件数へ二重計上しない。

本書は調査・評価・改善提案であり、モデルの修正や置換は行っていない。「全種を棚卸しした」と「全種の全方向・全LODを近景合格にした」は別。本監査で未確認の条件は以下に明示する。

## 品質基準と日本らしさ

基準住宅は40 objects / 109 instances / 8 materials / 1,328 triangles、敷地10×11 m、+Z道路正面、Y=0。これは全建物に同じ個数を要求する規格ではなく、少ない形状に意味を持たせた比較対象である。

| 軸 | 合格条件 | 不合格の例 |
|---|---|---|
| 輪郭・構造 | 屋根、軒、棟、階高、支持関係が自然 | 交差屋根、浮遊設備、支えの読めない巨大張出し |
| 近景の情報量 | 窓枠、窓台、入口、設備など大中小の要素が読める | 大箱に黒い長方形を貼っただけ |
| 素材 | 壁・屋根・金属・ガラス・舗装が区別でき、反復が実寸に合う | 平均色への消失、全面の強い汚れ、写真の窓が数階分に伸びる |
| 日本の街並み | 用途・年代・地域に合う間口、屋根、窓割り、外構 | 英語名だけで町家・集合住宅・商店と判定する |
| 道路・接地 | 玄関、搬入口、歩行経路が道路へつながり、敷地境界が自然 | 庭の重複玄関、門前の障害物、基礎の浮き |
| 夜間 | 開口部単位の灯り、用途に合う点灯、過剰発光なし | 壁全体が室内写真として光る、意味のない巨大発光パネル |
| 遠景・性能 | 窓や手摺がちらつかず、LOD切替で輪郭や高さが破綻しない | 近景の細部を無条件に全距離描画 |

日本らしさは「全部を瓦屋根にする」ことではない。次を用途別の制作要件にする。

- 戸建て: 切妻・寄棟・片流れを使い分け、引違い窓、雨樋、玄関庇、室外機、メーター、境界塀・小さな駐車／駐輪余地を選択的に配置。
- 集合住宅: 住戸ごとのバルコニー、隔て板、手摺、共用廊下・階段、集合玄関、駐輪場、ゴミ置場。住宅をオフィスタワーの色違いにしない。
- 商店: 狭い間口、透明な店舗正面、シャッター、庇、袖看板、テナントの縦積み。実在商標に頼らず、看板文字は読める大きさで別管理し、生成画像へ崩れた文字を焼き込まない。
- オフィス: 規則的なサッシ／カーテンウォール、入口、テナント案内、設備架台、外壁目地。現代日本の駅前に合う密度感を優先。
- 工場・物流: 折板屋根、シャッター、荷捌き、庇、換気、配管、構内区画。用途の説明に不要な住宅風窓は避ける。
- 公共・インフラ: 校門・体育館・車庫・来庁者入口・搬入経路など、使われ方と道路側の関係を重視。日本向けの敷地設計を行い、海外の象徴的シルエットを無条件に流用しない。
- 地域差・新旧差を残す。全棟へ同じ室外機・同じ塀・同じ看板を付けることも単調さを作る。

## 対象と証拠の範囲

| 系統 | 件数・範囲 | 今回の確認 |
|---|---|---|
| 通常growable | builtin 43 + published住宅1 = 44 | 登録ソース、全8 detail pagesの昼夜画像、住宅単体近景。既存43種の同倍率単体撮影・裏面は未実施 |
| fallback archetypes | 23 | 現行DX12経路で新規昼画像、メッシュ検査。俯瞰が強く正面近景／夜間は未判定 |
| 公共施設 | 消防・警察・医療・教育4 | 現行DX12単体画像を新規取得、生成コード・関連テスト。夜間は未撮影 |
| utility runtime | procedural建築5 + 公園・駅前広場2 + Asset Builder採用3 | 全10種を配置・preview・保存の同一経路で管理。メガソーラー・風力・大型風力はproject正本の製品DX12昼夜画像あり |
| utility Asset Builder project | 12 | 全12 native validate。うちメガソーラー・風力・大型風力はproject正本をruntimeへ採用。未採用の同名施設はprocedural runtimeと同一モデルだとは扱わない |
| 駅舎 | local / central、組立station document経路 | 登録・描画コード、関連テストのみ。今回の単体画像はなく視覚合格は保留 |
| その他 | generalized / residential / parcel描画、demo OBJ、Workbench原稿 | 独立した製品建物と混同せず、後述の経路・未採用資料として整理 |

画像はローカルのbuild成果物（Git管理外）。既存growable画像は直前の基準住宅改善で生成された、同じソース状態の`build/kawara-near-detail/`を再使用した。古い`docs/model_catalog/images/`だけで現状判定していない。

- [基準住宅・昼近景](build/kawara-near-detail/buildings_page_09_1200.bmp) / [夜近景](build/kawara-near-detail/buildings_page_09_0000.bmp)
- [全44件の画像索引](build/kawara-near-detail/building_visual_capture.txt)
- [fallback新規画像](build/model-quality-audit/fallback/fallback_buildings_23_noon.bmp) / [索引](build/model-quality-audit/fallback/fallback_building_capture.txt)
- [utility projects新規画像](build/model-quality-audit/utilities/asset_utilities_6_noon.bmp) / [索引](build/model-quality-audit/utilities/asset_utility_capture.txt)
- 公共・utility単体画像: `build/model-quality-audit/{civic-fire,civic-police,civic-healthcare,civic-education,utility-power,utility-water,utility-sewage,utility-landfill,utility-incinerator}.bmp`。

判定: **A**=基準例、**B**=用途・輪郭は読めるが近景改善対象、**C**=情報不足が目立ち優先改善、**未判定**=視覚証拠不足。B/Cは芸術品質の判断であり、プログラムの不具合認定ではない。P1=優先、P2=次段階。表示されていない面や時間帯を推測で合格にしない。

## 通常growable全44件

登録正本: `engine/assets/growable_buildings.cpp`。44番のみ`assets_source/published/`の住宅。表の番号は画像索引の1始まり。画像pageは01〜08、各page左から登録順。住宅はpage09にもある。

| # / page | 名前 | 判定・優先 | 画像で読める特徴／不足 | 日本らしさを含む次の改善 |
|---|---|---|---|---|
| 1 / 01 | Maple Detached | C / P1 | 切妻は読めるが入口以外の生活情報が少ない | 小間口を維持し引違い窓、軒先、樋、室外機、玄関まわり |
| 2 / 01 | Cedar Cottage | C / P1 | 屋根の差はあるが窓・壁の情報が弱い | 薄い金属屋根の継目、サイディング実寸、窓台。屋根接合を単体確認 |
| 3 / 01 | Canal Row House | C / P1 | 付属ボリュームはあるが連棟の住戸割が不明瞭 | 住戸別入口と窓、隣棟境界、庇を反復 |
| 4 / 01 | Sakura Walkup | C / P1 | 縦長の壁と細い横窓が主体 | 共用階段・廊下、住戸バルコニー、集合玄関 |
| 5 / 01 | Riverside Flats | C / P1 | 凹凸はあるが住宅より設備塔に見えやすい | 各階の窓とベランダ、屋上設備の支持・位置確認 |
| 6 / 01 | Garden Court | C / P1 | 段状の輪郭に対し開口部・庭が読めない | 中庭／植栽と出入口、住戸割り、手摺 |
| 7 / 02 | Metro Residence | C / P1 | 高層シルエットは明確、無窓壁が広い | バルコニー列、共用部、屋上パネルの張出し再確認 |
| 8 / 02 | Skyline Apartments | C / P1 | 大きい黒い面と縦帯、住宅性が薄い | 住戸単位の窓割・発光、頂部と設備の実寸化 |
| 9 / 02 | Corner Grocery | C / P1 | 小箱＋入口、商品・店舗間口が読めない | 店頭庇、窓と腰壁、控えめな看板、搬入扉 |
| 10 / 02 | Neighborhood Cafe | C / P1 | 帯色はあるが喫茶店の正面が弱い | ガラス入口、庇、メニュー板、少数の椅子等 |
| 11 / 02 | Market Arcade | C / P1 | 箱形でアーケードとしての奥行きがない | 店舗列、連続庇、柱と通路。名前と実形状を一致 |
| 12 / 02 | Central Shops | C / P1 | 上部壁の模様に対し店舗階が黒く単調 | 階ごとのテナント窓と入口、看板取付帯 |
| 13 / 03 | Station Mall | C / P1 | 段形状はあるが駅前商業の歩行空間が弱い | 複数入口、ショーウィンドウ、庇、テナント階割 |
| 14 / 03 | Commerce Plaza | C / P1 | 暗い大面積の窓面と強い壁模様 | サッシグリッド、素材コントラスト抑制、基壇の入口 |
| 15 / 03 | Grand Department | C / P1 | 高い壁＋小窓、百貨店の基壇情報が少ない | 大きい主入口、展示窓、屋上設備と頂部の納まり |
| 16 / 03 | Repair Workshop | B / P2 | 折板と搬入口で工房を識別可能 | シャッター溝、作業庇、換気、材料置場 |
| 17 / 03 | Light Fabrication | B / P2 | 煙突・屋根設備に用途の差がある | 金属壁の実寸、換気ガラリ、人用扉、配管支持 |
| 18 / 03 | Local Warehouse | B / P2 | 荷捌き側は読める、側壁が単調 | ドック区画、シャッター枠、保護柱、構内表示 |
| 19 / 04 | Assembly Works | B / P2 | 段差屋根・設備・庇で工場を識別 | 屋根排水、ハイサイドライト、荷捌きと管理部の区別 |
| 20 / 04 | Freight Processing | B / P2 | 工業の輪郭は良いが外壁模様が強い | 汚れを抑え、ドック番号／構内区画と搬入口反復 |
| 21 / 04 | Metro Foundry | B / P2 | 煙突・大きな主棟があるが壁面が広い | 排気設備、梁下換気、屋根と壁の材質分離 |
| 22 / 04 | Automated Plant | C / P1 | 工場全体が黒い窓面、夜は室内写真の発光が大きい | 不透明な工場壁を主にし、窓・管理棟・発光を限定 |
| 23 / 04 | Startup Studio | C / P1 | 小箱＋屋上設備で用途差が薄い | 駅前小規模事務所の窓割り、入口、表札・庇 |
| 24 / 04 | Civic Accountants | C / P1 | 壁面の情報が少なく23との区別が弱い | 小テナント入口、サッシ、壁目地、室外機 |
| 25 / 05 | Design House | C / P1 | シンプルな輪郭、正面・側面が乏しい | 設計事務所らしい窓、入口、素材を絞ったアクセント |
| 26 / 05 | Metro Business Center | C / P1 | 縦帯はあるが窓単位が読めない | サッシ反復、一階テナント、機械室の納まり |
| 27 / 05 | Harbor Offices | C / P1 | 凹凸と黒い側面、細い外部線材が目立つ | サッシ、線材の役割・支持、屋上設備架台 |
| 28 / 05 | Crescent Tech | C / P1 | 段状輪郭は良いがほぼ無窓壁 | 各階の窓割、セットバック手摺、入口の階高 |
| 29 / 05 | Metroplex Tower | C / P1 | 高さに対して開口部が少ない | カーテンウォール／窓帯、基壇・頂部、外部線材を整理 |
| 30 / 05 | Aurora Corporate | C / P1 | 塔の量感はあるが白い壁面が支配的 | 規則的な窓、縦線材の建築的意味、頂部詳細 |
| 31 / 06 | Terrace Residence | C / P1 | 張出す上部に対し住宅のバルコニー感が弱い | テラス手摺、住戸隔て板、支持・屋上装飾を再確認 |
| 32 / 06 | Twin Court | C / P1 | 対ボリュームの差はあるが黒い窓面が巨大 | 両棟の住戸割と共用部、中庭につながる入口 |
| 33 / 06 | Railway Galleria | C / P1 | 塔の外形に対し商業通路が読めない | 基壇の通路・庇・店舗、上階のテナント窓 |
| 34 / 06 | Civic Market Tower | C / P1 | 壁の汚れと黒い面が用途より先に目立つ | 市場の開放的な一階、庇、素材強度の整理 |
| 35 / 06 | Civic Step Offices | C / P1 | 段形状は明瞭、面が空白に見える | オフィス窓グリッド、テラスの納まり、入口 |
| 36 / 06 | Gateway Twin Offices | C / P1 | 黒い面と外部の細長い線材が支配的 | サッシ反復、支持を伴う庇・設備、基壇 |
| 37 / 07 | Machiya Shop House | C / P1 | 小間口は良いが町家の正面が読めない | 格子・軒・店舗間口・引戸。町家の名称に見合う形へ |
| 38 / 07 | Compact Hipped House | C / P1 | 寄棟系の輪郭差はあるが住生活情報が少ない | 屋根接合、窓枠、樋、玄関庇、外構 |
| 39 / 07 | Narrow Mono House | C / P1 | 狭小片流れは日本住宅として有用 | 縦長窓、金属屋根継目、樋、設備と玄関を実寸で |
| 40 / 07 | Corner Passage | C / P1 | 高い箱＋庇、角の通路性が弱い | 角地入口、通り抜け／ピロティ、二面の店舗窓 |
| 41 / 07 | Alley Court Flats | C / P1 | 段差はあるが住戸・路地の情報がない | 共用階段、路地側玄関、ベランダ、駐輪余地 |
| 42 / 07 | Terrace Exchange | C / P1 | 細い塔と強い壁模様、テラスが読みにくい | 入口、テラス手摺、テナント階割、屋上支持 |
| 43 / 08 | Split Atrium Offices | C / P1 | 分節は明確だが黒い窓面が巨大 | アトリウムのサッシ、階割、入口、外部線材の整理 |
| 44 / 08・09 | 瓦屋根の二階建て民家 | A / 維持 | 瓦・壁・サッシ・設備・砂利、昼夜が読める | 全方向と道路接続の追加撮影、遠景の細線安定性を継続確認 |

集計: A 1 / B 6 / C 37。Aは今回の比較基準であり、全条件完全合格を意味しない。工場6種のBも近景改善不要という意味ではない。

### 共通して先に直すべき点

1. **窓を壁に対して適切な大きさ・数で配置する。** `growable_buildings.cpp`には7材質の共通構成があり、Daytime glazingはtexture-free。窓画像を追加しても、そのままでは広い壁や開口部不足は解決しない。
2. **夜間の発光単位を建築の窓割に合わせる。** 暗い00:00画像だけを不具合扱いしない一方、Automated Plant等の巨大な室内写真状の面は優先して見直す。18:00／21:00／00:00でも用途別に確認する。
3. **屋上パネル・手摺・縦線材の支持関係を確認する。** 複数棟で屋上端を越える青い板や離れた線材が見える。画像上の疑義であり、浮遊と断定する前に回転・裏面・位置を調べる。以前の住宅浮遊box修正で全モデルが解決したとは扱わない。
4. **一階と道路正面に情報を集中する。** 玄関と搬入口が共通の黒い板に見える。用途別の枠、庇、ガラス、シャッターを用意する。
5. **汎用素材の再利用を優先する。** 壁・瓦・折板・舗装を適切な倍率へ。足りないときだけタイル可能な汎用素材を作り、特定の建物形状や文字を焼き込まない。

## 公共施設4種

実装: `engine/graphics/civic_facility_render.cpp`。今回の単体画像では接地・正面・設備の大きな破綻は見られない。全方向・傾斜地・夜間の視覚検証は別途必要。

| 種別 / 画像 | 判定 | 良い点 | 次の改善・日本らしさ |
|---|---|---|---|
| Fire / `civic-fire.bmp` | B / P2 | 車庫の区分、訓練塔、庇、屋上室外機、前面の区画 | 赤い帯が強いため落ち着いた庁舎壁へ調整余地。窓枠・車庫シャッター・出動動線を磨く |
| Police / `civic-police.bmp` | B / P2 | 窓列、来庁入口、駐輪、車両、設備 | 青い屋上灯と車の赤青灯は日本向け意匠として要再検討。窓が黒く平坦、案内・庁舎正面を改善 |
| Healthcare / `civic-healthcare.bmp` | B / P2 | 病棟窓列、車寄せ、庇、設備が明瞭 | 壁の模様とサッシ、外来／救急入口の区別、車椅子動線。一般病院の意匠として記号に頼りすぎない |
| Education / `civic-education.bmp` | B / P2 | 校舎、時計、体育館、玄関、校門、運動面で学校と分かる | 最も日本的な用途情報がある。黒い窓へサッシとガラス感、校庭・外壁の素材差、窓実寸を磨く |

実測テスト出力はFire 3,696 vertices / School 4,616 / Police 4,296 / Healthcare 5,764。住宅より多い頂点数でも必ずしも素材感が豊かとは限らない。用途を説明するgeometryを残し、窓・材質を先に改善する。

## Utility runtime 10種

実装: `engine/graphics/utility_facility_render.cpp`。WaterPlantはこの経路では`water_tower_mesh`を描く。UIの呼称と形状の意味を合わせることも品質課題。

| 種別 | 判定 | 現状と次の改善 |
|---|---|---|
| OilPowerPlant | B / P2 | タンク、煙突、配管、折板で用途を識別。全体が暗く、構内の舗装が黒一色。梯子・架台・管理棟・車両入口、金属の明度差を整える |
| WaterPlant | B / P2 | 高架水槽、梯子、管理小屋が読める。日本の対象地域に合う配水施設型を選択し、機能名との対応を明示。水槽の継目・配管支持・床仕上げを改善 |
| SewagePlant | B / P2 | 円形処理池・矩形槽・建屋が区別できる。水面が単色、広い砂利面。歩廊、手摺、管理動線、蓋・管の納まりを改善 |
| Landfill | C / P1 | 区画と水槽はあるが巨大な暗い矩形面が主体。覆土・作業面・搬入路・排水の素材差と地形を追加し、畑や空地との差を出す |
| WasteIncinerator | B / P2 | 段差建屋と煙突で用途は読める。無窓の大壁と暗い搬入面に、シャッター・ルーバー・車両誘導・設備詳細を追加 |
| PocketPark | 未判定 / P2 | コードは通路・4本の樹木・ベンチ。376 vertices。建物ではないが外構品質として管理。遊具・水飲み・境界等は場所に応じて検討、実機単体画像が必要 |
| StationPlaza | 未判定 / P2 | コードは歩行軸・点字誘導帯・植栽枠・灯具。432 vertices。駅入口との連続性、舗装割、駐輪／歩行の整理を単体・駅併設で確認 |
| MegaSolar | B / 採用済 | Asset Builder project正本。64×52 m、発電300。パネル列、架台、柵、保守路、変電設備を昼夜確認 |
| WindTurbine | B / 採用済 | Asset Builder project正本。24×70 m、43.5 m高、発電160。道路側保守路、接地、三枚翼、赤色航空障害灯を昼夜確認 |
| LargeWindTurbine | B / 採用済 | Asset Builder project正本。72×70 m、124 m高、発電600。三段塔体、40 m級三枚翼、変電・開閉設備、赤色航空障害灯を昼夜確認 |

今回のutility単体撮影は暗めの照明条件。正午の明度不足と決めつけず、固定時刻の比較撮影を追加してから色を調整する。

## Utility Asset Builder projects全12件

場所: `assets_source/projects/utilities/`。全件native validate成功。従来10件とメガソーラーは6 materials、風力2件は夜間の赤色航空障害灯を分離して7 materials。下表の数値は**projectの値**で、前節のprocedural runtimeメッシュの値ではない。メガソーラー・風力・大型風力だけは、このprojectを起動時に一度コンパイルしpreviewと確定施設で共有する正式な採用経路へ接続した。

| ファイル（.massetproj） | objects / instances / triangles | 視覚判定・課題 |
|---|---:|---|
| coal_power_plant | 20 / 29 / 774 | B、合同昼画像。煙突・タンクは分かるが白い大面が多い。搬入・配管・壁と屋根の質感 |
| nuclear_power_plant | 20 / 25 / 950 | B、合同昼画像。円筒群が主体。日本向け施設構成・スケールの資料照合、管理棟と設備表面 |
| mega_solar | 18 / 141 / 2,292 | B、合同昼画像。列配置は明瞭。セル割・架台・配線・保守通路。通常プレイ採用済み。141 instancesは住宅用目安128を超えるが、5,544頂点・2,292三角形の施設専用予算内 |
| wind_turbine | 18 / 21 / 584 | B、通常プレイ採用済み。43.5 m、発電160。道路側保守路、接地、支柱継目、羽根根元、保守扉、夜間の赤色航空障害灯を確認 |
| water_pump_station | 19 / 25 / 548 | B、合同昼画像。建屋と配管はあるがほぼ白色。ポンプ設備・換気・扉・管の塗分け |
| sewage_pump_station | 20 / 25 / 778 | B、合同昼画像。円形槽と建屋は識別。処理面・蓋・配管・点検動線 |
| oil_power_plant | 13 / 18 / 524 | 未判定。native検証のみ。runtime同名モデルの画像を流用して合格にしない |
| water_tower | 13 / 17 / 420 | 未判定。同上。支柱・梯子・タンクUVをproject自身で撮影する |
| sewage_treatment_plant | 14 / 25 / 1,060 | 未判定。同上。水面、歩廊、処理槽の納まりをproject自身で撮影する |
| landfill | 12 / 18 / 268 | 未判定。同上。地表素材・搬入経路をproject自身で撮影する |
| waste_incinerator | 14 / 14 / 200 | 未判定。同上。近景に対する極端な簡略化がないかproject自身で撮影する |
| large_wind_turbine | 22 / 28 / 878 | B、通常プレイ採用済み。124 m、発電600。三段塔体、40 m級三枚翼、ナセル、開閉器、作業床、道路側保守路、夜間の赤色航空障害灯を確認 |

合同画像では敷地周囲に細かい点状・線状の描画が見える。フェンスの細線／地面との干渉等が候補だが原因は未確定。画像の生成成功と見栄えの合格は分け、単体近景とカメラ移動で判定する。

## Fallback全23 archetypes

実装: `engine/graphics/fallback_building_mesh.cpp`、`shaders/building.hlsl`。23種合計22,918 vertices / 11,378 triangles（テスト出力）。新規キャプチャは俯瞰が強く、表の判定は形の読み分けと今後の確認項目まで。**全件、基準住宅と同等の正面近景・夜間は未判定**。通常growableと同じ名前・用途でも同一モデルではない。

| ID | 名称 | 近景品質へ必要な確認・改善 |
|---|---|---|
| 1 | detached | 戸建ての窓、軒、玄関、敷地。屋根上設備の必然性 |
| 2 | row_house | 連棟の戸境・入口反復、共通屋根と住戸の対応 |
| 3 | walkup | 外階段、共用廊下、住戸窓と手摺 |
| 4 | apartment_tower | 住戸グリッド、基壇、頂部。単純な段状塔から脱却 |
| 5 | low_residential_pitched | 屋根UVと窓、樋、玄関。日本向け屋根色と素材 |
| 6 | mid_residential_balcony | バルコニーと開口部の位置一致、隔て板 |
| 7 | high_residential_podium | 基壇と住戸塔の用途差、夜間の窓単位 |
| 10 | small_shop | シャッター、店頭ガラス、庇、看板面 |
| 11 | small_office | 入口、サッシ、外壁目地、室外機 |
| 12 | commercial_block | テナントごとの正面、通路と角地の扱い |
| 13 | office_tower | 階割、カーテンウォール、頂部設備 |
| 14 | mixed_street_retail | 一階店舗と上階住戸、独立玄関 |
| 40 | office_lowrise | 小規模事務所の開口部と道路正面 |
| 41 | office_midrise | 反復窓、階段室、入口、設備 |
| 42 | office_tower_grid | グリッドの実寸・夜間・遠距離モアレ |
| 20 | workshop | 搬入口、換気、屋根材と壁材の区別 |
| 21 | warehouse | 大箱に対するドック、シャッター、人用扉 |
| 22 | factory_shed | 工業らしい屋根、構造ピッチ、採光と排気 |
| 23 | logistics_facility | 荷捌き反復とトラック動線、外構 |
| 30 | mixed_shop_house | 小間口店舗＋住居、軒、格子／サッシ |
| 31 | mixed_midrise | 店舗・住宅の階ごとの材質と入口 |
| 32 | mixed_podium_tower | 基壇商業・住戸塔の明確な差 |
| 33 | civic_market_hall | 市場の開口・柱・庇、入口と搬入面 |

昼画像では素材反復と屋根の差はあるが、上からの輪郭だけで「日本らしい」「近くでも寂しくない」とは判定できない。fallbackが近景で出る条件も`parcel_buildings.cpp`で別途管理する。

## 駅・その他の描画経路

- `engine/graphics/rail_render.cpp`: local / central駅舎、ホーム・上屋、駅前・通路、組立station documentがある。コード上は窓、庇、ベンチ、照明、歩行者等の情報を持つ。今回の駅単体視覚判定は保留。日本の駅として改札入口・自由通路・点字誘導帯・ホームと駅舎の動線、駅名表示の正立、上屋支持を確認する。車両は本書の建物件数に含めない。
- `engine/graphics/generalized_buildings.cpp` / `residential_buildings.cpp` / `parcel_buildings.cpp`: 生成・配置・LOD関連の経路。43件へさらに別の製品建物件数として加算しない。遠景代理と近景の高さ・輪郭・色の整合は横断課題。
- `assets_source/models/asset_builder_demo.obj`: デモ素材。通常growableの完成品質件数には含めない。
- `tools-external/model-workbench/commands/omachi-ekimae-building.commands.json`等の未同梱原稿: 原稿の存在をゲーム内採用とみなさない。今回の44件には含めず、採用時にportable→native→実機の審査を別途行う。

## 改善順と受入手順

1. P1: 既存低密度住宅6種（1〜3、37〜39）。基準住宅を複製せず、狭い敷地に合う別の日本住宅として改善。
2. P1: 小規模商業・オフィス（9〜11、23〜25）。間口と用途の情報を足し、住宅街・駅前の単調さを減らす。
3. P1: 中高層住宅、商業、オフィス。窓割・一階・屋上支持を共通部品化し、巨大な黒い面を解消。Automated Plantの発光面はこの段階を待たず優先確認。
4. P2: 工業6種と公共4種の材質・設備を磨く。LandfillはP1で表面表現を再設計。
5. P2: utility projectとruntimeの採用経路を整理してから改善。二重実装を増やさない。
6. P2: 駅・fallback・外構を同条件で追加撮影し、未判定を解消する。

各モデルの完了条件:

- 同一照明・同一画面占有率で基準と比較（建物高さ約500〜800pxの近景、約100〜200pxの通常距離、遠景）。6棟合同だけで最終近景合格にしない。
- 正面・背面・左右、斜め上、必要なら屋根裏側を確認。道路接続、平地／傾斜地、4方向回転、複数seedも確認。
- 昼・夕方・深夜、カメラ移動時の細線・UV・LOD遷移を確認。単一静止画だけではちらつき不在を証明しない。
- object／instance／material／triangle数とテクスチャ出典を記録。基準住宅の40 objectsを全建物の固定目標にせず、用途と性能で配分。
- Asset Builder資産は原稿を正本にしnativeで再生成、既存の正式登録経路で一度だけ採用。procedural側へ同形状を複製しない。
- 実装変更時は必須`web-ui-release`ビルドと関連テスト、最終的には全CTest。画像比較と数値テストの両方を満たす。

## 今回実行した検証・残る制約

- 使用バイナリは直前の`web-ui-release`全ビルド／44 CTest成功済みのもの。今回の変更は本書だけで、エンジン・モデルを変更していないため再ビルドはしていない。
- 今回再実行したCTest: asset_preview、fallback_building_mesh、civic_facility_render、utility_facility_render、asset_station_trainの **5/5成功**。
- asset_previewをrepo rootから直接起動した初回は相対assetsパス前提で失敗。正規CTestの作業ディレクトリで再実行し成功。モデル不正とは判定しない。
- utility project12件のnative validateはすべて成功。風力2件はportable validation、native inspect/build、通常プレイの昼夜DX12 captureも成功。
- 新規DX12キャプチャ: fallback23、utility projects6、公共4、runtime utility5。公共／utility単体9実行は全てexit 0。
- 既存growable44の昼夜画像を全件レビュー。43 builtinの同倍率単体近景、全方向、複数seed、全LOD、駅、公園・広場の単体視覚確認は未完了。
- 未採用projectはruntime同名施設の見栄えをそのprojectの検証として代用しない。メガソーラー・風力・大型風力はproject自身をruntimeがコンパイルして使うため同一形状である。
- 本書は全件棚卸しを伴う一次品質監査。未確認条件を含めて「全建物の品質保証完了」とはしていない。

# 高密度商業 最終便 — 全10棟

開始HEAD `2f8423f8796579fb31b93f4a9093e085562b1dad`、branch `codex/systems-visibility-review`のみ。33/45は同UUIDのrev2、32は公開rev2を保持してrev3を追加。前便のcurrent-all-layers.txtを固定baselineへコピーし、公開198revision・1,782組のdocument/LOD/配色hashを保護する。旧用途と保存形式、低中密度完成資産を変更しない。

## 最後の2棟

33「市庭マーケット」は旧Civic Market Towerの市場商業を継承。完成敷地48×44m、低層主屋40×22m、屋根17.4mの市場低層部と、34.2m・46.8mへ段状に積む上層を組み合わせた。前庭には柱で支持した市場庇、限られた販売台、植栽とベンチ。地上入口はx=-5mに予約し、広場の店舗什器と分離する。中間屋根の上層建物と重なる設備は除き、露出テラスだけに植栽・階段室を置く。背面の低層避難コアは搬入口とスタッフ扉から離し、低層部へ差し込んだ。

45「駅前小路」は旧Ekimae Tenant Buildingの縦長テナント商業を継承。完成敷地14×20m、主屋8×12m、屋根43.2mの12階相当。入口幅1.8m、高さ2.65m、入口中心x=-1m、床0.15m。共用の大型店レイアウトを縮小せず専用制作した。片側の2折れ外階段は連続支持柱、段板、斜め桁、各階踊り場・扉と手すりを持ち、踊り場は壁まで接続する。袖看板の日本語は両側面にあり、地上には小さな受付、展示窓、駐輪を限定配置。後方に0.9×2.2mのスタッフ扉と2×2.3mの手荷物搬入口を確保する。入口までの幅2.1mの前庭通路を什器で塞がない。

[45の隣棟間隔診断](context45/block-day.png)は、敷地外のx=±7.2mから仮の灰色隣棟を置いた図。外階段の外端x=6.37mから隣棟まで0.83mを残す。隣棟はカタログ・保存データに含まず、実際の市街地や道路接続のキャプチャでもない。[入力と寸法](context45/sources.json)。裏の外階段は[側面](45/left-day.png)と[背面](45/rear-day.png)で確認できる。

両棟ともガラス超高層への置換を避け、閉じた上階ボリュームと浅い窓奥を使う。屋上設備には支持台、看板にはケースと支持材がある。日本語はNoto Sans CJK/OFLのベクター文字で、架空店名のみ。新bitmap・LFS素材は0件。

## ID32の最小修正

[修正根拠・同条件比較](ID32.md)。公開rev2の柱24オブジェクトだけを各外壁の法線方向へ3cm後退させたrev3。寸法、材質、配列、オブジェクト数、看板、室内、配色、敷地、経路は維持する。provenanceのrevision識別記録を除き、24位置を戻したdocument hashは旧版と一致する。

帯/柱の外向き同一平面の正面重なりはrev2の468組からrev3の0組へ。比較対象46 rev2も0組のまま。CPU画像の黒斑が消えることを同条件で確認するが、468組を個別のGPU不具合件数とは扱わない。DX12実画面の修正確認ではない。

## 成長・保存・照明・限定来客

商業/高密度/level3の既存モデルのみ。成長選択と直接建築は同じ完成敷地、scale1、既存floor_count12・容量=敷地面積×0.55×12/32。外観階数は容量モデルとは別。33の容量435.6、45は57.75。幅13×奥行11mへ高密度完成品を縮小選択しないことを専用検査でも確認する。旧revisionの旧敷地は保存復元でそのまま解決する。

33の市場窓・展示・屋外販売は08–20時、上層飲食と地上共用入口は08–22:30。45の地上と下層テナントは08–22:30、上層夜間テナントは20–02時。各々退出猶予30分、共用防犯は既存回路3。一部の窓を非発光にし、全窓同時点灯を避ける。ホテル・小売・飲食の先行8棟の回路は保護。壁とアクセントだけの決定論的3配色で、ガラス・看板・設備・植栽・窓奥を保護する。

45は既存の中央照明領域15を再利用し、固定x=-5の領域14を誤用しない。33/32は領域14。新しい照明領域ビットやHLSL契約を追加しない。CPU画像の面光源は既存領域の位置の参考であり、ゲームの限定照明計算や影と完全一致しない。

限定歩行は既存最大12人・近距離100m・20Hzの地上店舗経路だけ。33はx=-5、45はx=-1を使う。4回転、Near/Compact実三角形と歩行包絡、営業/退出/閉店、未接続・禁止敷地fallbackを検査。33の実道路家具phase0は接続拒否、phase3は接続、45は専用の細い入口でphase0接続。32は保存済みrev2と新rev3の両方で既存経路をサポートし、同期cacheも両版を含む。全人口の屋内探索・上階経路・駅接続・連絡橋通行・ホテル宿泊経済は追加しない。

## LODと撮影

33の上限はNear36,000 / Compact11,000 / Far280頂点、45は24,000 / 6,000 / 200。三角形上限は各半分。32は既存予算のまま。Near=Compact+Detailの実三角形/属性multisetを検査する。Compactでは室内、文字、駐輪、細い階段部材・設備を省略し、窓を投影面へ集約。Farは不透明な閉じた箱主体で、家具・内部・細かな設備・文字・透明重複面なし。Farのdressed_props=1は完成敷地の支持形状を含む指標。

Blender4.3.2 Cycles CPU、1280×720、16samples、seed71、denoiseなし。生産メッシュ/UV/営業metadataとサニタイズ済みゲームカメラ値から描く参考画像。各棟26条件：昼12時、19:30、夜21時、閉店03時、正面/背面/左右/屋根/歩道、3配色、地上経路cutaway、Near/Compact/Far、実距離。mediumは全10棟135mの同条件、実距離Compactはworld_height1400m、Far4000m。拡大Far検査画像と実距離画像を区別する。

[全10棟・昼](all10-day.png) / [全10棟・21時](all10-night.png)。既存7棟は過去のmedium画像をそのまま用い、32は新rev3、33/45は新rev2。全棟共通の矩形を無拡縮で切り出す。[合成元hash](composite-sources.json)。[最終3棟・昼](final3-day.png) / [夜](final3-night.png)、[新2種類×6棟・4回転](block12/block-day.png)。配置診断の間隔56×54mで回転した48×44mの33も重ならない。CPU生成ベンチは別途無回転・12seedの配置を測る。

## 全10棟の最終量

頂点 / 三角形。IDとUUIDは旧カタログを継承。詳細は[機械可読値](all10-metrics.json)。

|ID / revision|建築|完成敷地m|Near|Compact|Far|
|---|---|---:|---:|---:|---:|
|14 / 2|Grand Terminal Department|44×36|9,136 / 4,280|4,112 / 1,948|224 / 120|
|32 / 3|Railway Galleria|32×32|29,688 / 14,620|9,154 / 4,498|176 / 96|
|60 / 2|Hikari Camera & Electronics|32×30|11,916 / 5,436|3,360 / 1,528|152 / 84|
|13 / 2|Commerce Plaza Hotel|44×38|26,418 / 12,998|5,988 / 2,914|176 / 96|
|46 / 2|Shopping Street Fashion Block|40×32|10,398 / 4,866|3,843 / 1,815|224 / 120|
|76 / 2|Hoshi Department & Cinema|42×36|7,011 / 3,101|3,509 / 1,603|200 / 108|
|69 / 2|Showa Department Court|44×38|9,474 / 4,390|4,406 / 2,060|224 / 120|
|74 / 2|Koyo Dining & Entertainment Tower|32×32|14,886 / 6,226|4,119 / 1,817|176 / 96|
|33 / 2|Civic Market Terraces|48×44|21,873 / 10,607|7,456 / 3,564|248 / 132|
|45 / 2|Ekimae Narrow Tenant Tower|14×20|18,917 / 8,405|3,579 / 1,711|176 / 96|

## 再現と未検証事項

`metroplex_high_commercial_review assets_source <output>/<slot> <slot>`で生産メッシュ、3配色、限定経路、ゲームカメラを出力。`blender -b -t 2 --python render.py -- <output>/<slot> <slot>`で26条件。render.pyは出力先を排他lockし、読み込んだ入力bytesと描画後のhashを照合する。描画中に入力を再生成しない。全revisionのhashはsnapshot.cppを現在のengineへリンクして出し、固定baselineを再生成せずverify_preservation.pyで比較する。生メッシュの保管先は`/workspace/high-commercial-batch4-raw`。

正式`web-ui-release`はconfigure成功、buildはLinuxで既知の`metroplex_web_ui_probe`未定義により停止。[正式ログ](official-build.txt)。関連targetを個別buildする。evaluate BAT、Gemini API、外部課金、認証変更、force、master/main更新を使わない。既存ゲームLFS設定を維持し、確認PNGのexact-pathだけ普通Gitにする。

Windows/DX12実画面、GPU/VRAM/drawcall・影パス性能、実市街地と道路を含むライブ画面は未確認。CPUメッシュ生成時間はGPU速度ではない。経路cutawayは診断図。16samplesのCycles透明面・夜景にはノイズが残る。外階段や駅連絡デッキの外観は歩行機能の実装を意味しない。

## 検査中に発見した回帰と対応

最初の40 CTestでは物理境界テストに新しい失敗が出た（[初回ログ](initial-delivery-tests.txt)）。旧保存のfixtureが固定ID33の**現在版**をコピーしており、新rev2の文字OBJを一時素材ディレクトリで読もうとして`OBJ input limit exceeded`になった。失敗を既知基準に混ぜず、旧保存の検査を明示的なID33 rev1解決に変更した。旧版の高さ上限・縮尺・境界・描画との一致条件は緩めていない。新しい全10棟のcurrent picking境界は、実素材rootで完成敷地と一致する検査をhigh_commercial_reviewへ追加した。[対象再検査](physical-bounds-rerun.txt)。

FAIL行比較だけでは例外メッセージの検査を見落とすため、verify_test_failures.pyはCTestの失敗target一覧も確認する。初回ログを残し、修正後に全40件を再実行する。追加asset_commandの旧93件前提による早期終了とは別に、13×11mへ完成敷地を縮めない検査は高密度専用targetで実行する。

33のFar拡大レビューで最上段がNearと異なるアクセント材だったため、同じ壁材へ修正した。頂点・三角形数は不変。Near/Compactの入力hashは保持し、Farの昼/夜/閉店/実距離4枚を更新する。公開旧版への変更はない。

## 最終検査結果

[全40 CTest](delivery-tests.txt)は39成功、集約metroplex_testsのみ既知abort。全10高密度レビュー、低中密度回帰、成長・直接建築・保存・限定歩行・物理境界・LOD予算を含む。33のFar壁材修正後には[専用targetを再検査](post-far-material-test.txt)し成功した。初回に発見した物理境界fixtureの失敗は上記の通り解消済みで、非FAIL形式の失敗も[CTest status](ctest-failure-status.json)で検出する。

[変更前後の失敗比較](failure-comparison.json)：集約は685 FAIL出力行/12式、順序SHA256 `8c71a1b274fa9fd4841b73e3ef092c61113f0035cc45af64fa022baf1d7cf6a7`まで一致。asset_preview/asset_commandは各1式の旧93件前提で早期終了、core_simulationは7行/4式の既存期待差分のまま。追加3検査を成功件数に混ぜず、685行をテストケース数と数えない。UI atlas配置と旧テクスチャ件数期待は本便の範囲外。

[公開旧版保護](preservation-verification.json)は198revision・1,782組すべて一致。低中密度405組、公開8棟rev2の72組を含む。増分は33/45 rev2と32 rev3の27組だけ。現在201revision・1,809組。固定baselineは書き換えていない。

新2種類×6の12棟メッシュはNear244,740頂点/114,072三角形、Compact66,210/31,650、Far2,544/1,368。後述のCPU生成値とともに、GPUフレーム時間を意味しない。

80枚の最終レンダー（3棟×26、12棟配置、狭小隣棟診断）は[入力メッシュ・画像hash検証](image-verification.json)を通過。一覧4枚とID32比較4枚を加え、[88 PNGのmanifest](image-hashes.json)を記録した。歩道の日本語と入口、昼夜閉店、3配色、屋根・背面・外階段、限定経路、LODの実画素を確認した。33のFar色を修正し、32の黒斑解消を無補正の同条件比較で確認した。

[実距離投影値](projection.csv)： ID33 actual-mid=32.6×33.2px。 ID33 actual-far=11.5×11.5px。 ID45 actual-mid=11.4×25.2px。 ID45 actual-far=4.0×8.8px。 ID32 actual-mid=22.5×38.0px。 ID32 actual-far=7.9×13.2px。 焦点距離は1,823.56m/5,210.18m、0.08m部材は焦点面0.041px/0.014px。

[12棟CPU生成3回](quiet-cpu-generation.json)： Near 98.86–134.75ms（中央値100.63）。 Compact 57.19–65.63ms（中央値60.73）。 Far 20.67–21.59ms（中央値21.21）。 自分の撮影・コンパイラ・CTest終了後、同一プロセス内の素材cacheが暖まった段階の12棟メッシュ生成壁時計時間。共有host負荷は固定していない。GPU速度やフレーム時間の比較ではない。

公開実装・画像commit: [`0727b0686a99d0605b0d596a067899869c2ecded`](https://github.com/C0A2518617/Metroplex/commit/0727b0686a99d0605b0d596a067899869c2ecded)。通常push後、空Git object storeへ対象branchを取得し、88 PNGと11モデルソースの実体hashを照合した。[remote検証](remote-verification.json)。新LFS素材0件、旧ゲームLFSの設定を維持。全10棟の制作待ちは0棟。

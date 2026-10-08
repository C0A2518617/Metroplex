# Charcoal Piloti House

組み込み **81**、UUID `41424c96-47524f57-87563e66-820e0504`、revision 1。
新しい戸建住宅として末尾追加した。58–80も既に使用済みなので既存IDを再利用しない。
house44を含む既存81棟のAssetDocumentは変更していない。

## 参照と設計範囲

親エージェントが原画像 `IMG_3403.webp` を目視し、その確認済み指示から制作した。
制作環境では画像転送に失敗しており、この環境で原画像を見たとは扱わない。
濃いチャコールの3階建て、1階の開放駐車場と左の独立通路、2階の淡い横板スクリーン、
3階の深いロッジア・銀色横桟・引違い窓、薄い屋上笠木を反映した。
寸法、裏面、隠れたU字階段、設備配置は制作上の仮定であり、写真の実測ではない。
構造計算・建築法規への適合を認証するものではない。

|項目|制作値|
|---|---|
|敷地／growable footprint|6.2 × 10.4 m、64.48 m²|
|主躯体|約5.6 × 8.5 m|
|笠木上端|9.51 m（配置時の地面高を除く）|
|階構成|1階駐車＋通路・階段、2・3階住居|
|駐車進入の検証空間|X=-.98〜2.30、Z=-1.50〜5.18、Y=.16〜2.68 m|
|梁下／床上|梁下2.71、床上.13 m、約2.58 mの有効高さ|
|歩行通路の検証空間|X=-2.37〜-1.39、Z=-1.50〜5.18、Y=.16〜2.20 m|
|階段|2つのU字階段、各18段、踏面250 mm、幅950 mm、蹴上169〜176 mm|
|階段の頭上空間|実三角形に対する51領域のsweepで最小2.78 m（対象の歩行領域内）|
|3階ロッジア|戸のレール前端〜手摺内側1.7175 m、シャッター箱上の暗い余白375 mm|
|住居床高|3.30 / 6.34 m|
|境界塀の高さ（敷地床上）|道路端0.55 m → 中間0.725 m → 奥側・背面0.90 m、笠木込み|
|既存メタデータ|Residential / Low / level 1 / theme japan / scale 1のみ|

座標はm、Y上、+Zが道路。玄関扉は左通路の奥にあり、車路と重ならない。
境界塀は敷地床Y=.08 mを基準とし、道路端Z=2.30〜3.56は上端Y=.63、
中間Z=1.20〜2.30はY=.805、奥Z=-5.16〜1.20と背面はY=.98 m。
側塀のX位置・厚さ・端部、車路と歩行通路の検証空間は維持する。
側塀と背面笠木は角で突き合わせ、敷地境界内に収める。
背面塀の増高で旧位置の室外機が隠れるため、この機器だけを0.90 m上げ、既存メーターを隠さないよう0.40 m左へ移し、
壁付けの三角ブラケットと配管接続を設けた。機器底Y=1.065、グリル下端Y=1.135 mで、
背面塀上端からグリル下端まで155 mm。グリル前方の視認空間を三角形で検証する。
既存給湯器・メーターの位置は維持し、筐体下端が塀より上にあることを検査する。
メーカー指定の施工・保守寸法を認証するものではない。
開口、柱、梁、段床、手摺、屋根勾配・笠木、雨樋、郵便・インターホン、照明、
室外機・給湯器・配管は編集可能なAssetDocumentの部品。
既存のチャコール外壁・オーク・モルタル画像を利用し、新規テクスチャ／シェーダは追加していない。

## 実装と配置

- `engine/assets/piloti_house.h`: 独立したAssetDocument生成器と識別条件。
- `engine/graphics/piloti_lot.h`: この棟専用の原寸配置。共通 `residential_props` の
  Pot / Delivery / Outlet / Laundryを利用し、小物の形状を複製しない。
- カタログの自然選択へ登録。scaleを1固定として車庫・階段を小さい敷地へ縮めない。
- 直接建設は64.48 m²の完成敷地、offset 0、保存seed81。
  `completed_piloti` は保存しない派生値。既存の有償配置bindingで小区画の保存・復元・解体を検証する。
- 経済上のfloor_countは既存Low住宅と同じ2。住居2層の既定モデルを維持し、
  駐車層用の経済変数、豪華さ、セーブ項目、重み付き高級住宅選択を導入していない。
- 通常描画、非同期の区画小物、直接建設ゴーストを接続。既存のhouse44フラグを流用しない。
  既存の高さ揺らぎをこの棟では打ち消し、床・窓と壁付き小物の高さを一致させる。
  bounds／情報表示にも同じ補正を適用する。
- 固有敷地では汎用のランダムな塀・庭・駐車物を追加しない。敷地支持面は元の区画内に収める。
  小物は地形・実敷地・道路等で切られた境界・支持高を検査してからまとめて予算判定する。
  支持高不明、不一致のscale、敷地外、非有限値、過大な地形差では小物を省略する。
  この固定の平坦敷地は斜面用の設計されたランプではない。
- キャッシュはpilotiの識別と支持高も含む。毎フレームの再生成や乱数変更を行わない。

レビューの車両は既存production style 4の背の高いバンを原寸で追加した**撮影用**のもの。
全頂点が予約した車庫空間に入ることを検査する。ゲームの建物には車両を追加せず、
この資産単体で歩道の切下げや交通シミュレーションの車路が開通したとは扱わない。

## LODと予算

|実際のproduction出力|頂点|三角形|
|---|---:|---:|
|Near（基礎＋共通小物込み、車両なし）|11,274|6,048|
|Compact（小物なし）|3,288|1,652|
|Far（専用シルエット＋基礎）|776|396|

本体のfull / compact / detailは10,896 / 3,280 / 7,616頂点。
薄い外装面のcompact/detailは相補で、Nearだけのサービス部品は既存 `Domestic ` 分類を使う。
小物はdetail_density .75未満で簡略化し、Farのsurface_onlyでは省略する。
Farは細かいサッシ・家財・内部階段を省略し、開放車庫と濃色の躯体、淡いバルコニーを保持する。
銀色の笠木を壁へ引き延ばさない専用形状を既存のrevision／appearanceキャッシュに保存する。
建設中はこの完成シルエットを使用せず、既存の段階別construction proxyをFarでも維持する。
回帰上限は本体20,000頂点・compact 10,000頂点、世帯小物6,000頂点／30,000indices、Far 1,000頂点。
既存の `ParcelLifeDressingBudget` も適用し、超過時は小物を一括不採用とする。
GPU時間・大量配置時のDX12性能は未計測。

## 再現と検証

Windowsの受け入れ構成は **web-ui-release**。今回Windows/MSVC、WebView2、DXC、DX12は未実行。
Linuxで同じconfigure presetを使いCPU側を検証した。`evaluate*.bat`、`check.bat`、Gemini APIは実行していない。

```sh
cmake --preset web-ui-release
cmake --build build/web-ui-release --target metroplex_piloti_house_review -j 4
ctest --test-dir build/web-ui-release --output-on-failure -R '^metroplex_piloti_house_review$'
python3 scripts/review_piloti_house.py --output out/piloti-house
```

レビュー用PythonはPillowとBlenderを必要とする。3種類のLFS実画像を先にcheckoutする。
出力には編集用 `charcoal-piloti-house.massetproj`、production mesh、front / three-quarter /
rear / garage / compact / far / stair-cutaway / wall-profile / rear-servicesのPNG、比較JPEGと境界寸法JPEGとハッシュ入り証拠JSONを含む。
Blender Cycles **CPU**で実メッシュ・UV・既存アルベドを描画し、DX12の反射・発光・ポスト処理は再現しない。
stair-cutawayは実モデルから外壁・屋根・住居前半の床などを非表示にした透視用切出しであり、
階段の形状や階高を別途作り替えた図ではない。原画像自体はリポジトリへ複製しない。

専用検証はカタログ到達性、小敷地への縮小拒否、編集データroundtrip、三角形の非退化と境界、
車路・通路、床・踊場・端梁の重複面拒否、4方向の配置、有償配置と二重課金拒否、セーブ／解体、支持・クリップ・予算、
小物seedとLOD、支持高キャッシュ、production workerと直接小物生成の一致を扱う。

階段は70 mmの薄い段板と傾斜した2本の側桁を各flightに持ち、上階の段板を基準床まで
埋めた旧形状を廃止した。支持壁は折返し踊場の東側へ置き、下階の頭上に垂らさない。
36段・折返し・西側の床開口接続に計51個の歩行矩形を定義し、実メッシュの三角形を
矩形へclipした全領域の最低高さを検査する。内側手摺の端を避けた折返し経路も接続する。
中央の歩行帯を検証するもので、法規上の有効幅や全ての身体動作の認証ではない。
旧式の上階段板を意図的に床まで埋める負例が1.60 m未満で検出されることも回帰検査する。
3階の物干しは窓より前・天井と手摺の内側、ロッジア中央の立位空間は非干渉と検証する。
完成Farキャッシュ作成後の建設開始／中間段階でも高さが段階的に変わることを検証する。

境界変更前の重点11件中10件成功。成功: piloti_house_review、townhouse_lot_review、townhouse_theme_review、
residential_props_tests、direct_construction_tests、parcel_life_dressing_tests、asset_command_tests、
asset_preview_tests、kansa_building_rebuild_tests、core_simulation_tests。
parcel_dressing_worker_testsは既知の `completed residential parcels lost durable ground surfaces` で失敗。
比較ではfd0fd6cのgrowable_buildings.cpp／parcel_life_dressing.cpp／async_parcel_dressing.cppを取り出して
同じライブラリへリンクした実行ファイルでも同じ失敗を再現した。clean checkout全スイートの比較ではない。
変更前growable生成器と現行生成器の全既存81棟のdeterministic_hashは一致（house44も一致）。

境界変更の重点検証4件はすべて成功: piloti_house_review、direct_construction_tests、
asset_preview_tests、residential_props_tests。前記11件の結果は境界変更前の検証履歴。
境界更新後もFar・stair-cutawayのproduction meshは変更前とbyte単位で同一であり、
その2枚は既存CPUレンダーを維持する。他の画像と編集プロジェクトは再生成する。

# Shirakabe Kawara House — slot 0

2026-10-08。`docs/make_building.md`に沿って、未更新の低層住宅
`Maple Detached`（slot 0）をユーザー提供の写真に基づく和風戸建へ変更する。
基準HEAD: `31a01c9f029f06d39b208281b7a2f1c79fb88a3f`。

## 制作ブリーフ

|項目|設計|
|---|---|
|ゲーム用途|Residential / Low / level 1。新しい経済機能は追加しない|
|原画像|会話添付の正面写真を直接確認。原写真はリポジトリへ複製しない|
|観測|白い漆喰、濃茶の木組みと腰板、幅広い下屋、左の低い上屋と右の高い上屋、横方向の棟、木製手摺、格子、丸窓、右玄関、前庭と駐車舗装|
|推定|寸法・屋根勾配。写真の建具比率を基準にゲーム用のメートル寸法を設定|
|制作上の仮定|背面・側面の窓、サービス機器、右側面に後退した玄関。室内の歩行シミュレーションは持たない|
|座標|Y上、+Z道路、中心X/Z=0、地表Y=0。敷地12.6×13.8m、本体10×6.9m|
|特徴|3段の瓦屋根、白壁と木組み、右上の手摺、格子、丸窓|
|敷地|前の駐車舗装と右の歩行アプローチ、2段の階段と玄関踊場、側面境界、砂利、庭木|
|縮尺|1固定。敷地に入らない場合は選択対象外。車・小物の縮小なし|

## 編集元と接続

- `engine/assets/photo_house_0.cpp`が編集可能な形状・素材の正本、同名headerが識別と敷地契約。
- `growable_buildings.cpp`は同じUUIDの公開revision 2をslot 0に登録し、revision 1の旧`Maple Detached`をarchiveに保持する。
- `photo_building_sites.h`で完成敷地・LOD・直接建設・通常/非同期描画に既存の共通経路を使う。
- `photo_detached_lot.h`が共通Potを支持済みの玄関外側へ配置する。完成敷地へ汎用塀・駐車小物を重ねない。
- 旧保存のrevision 1は元の寸法・形状のまま解決される。新形状へ自動移行しない。

|素材slot|役割と面|
|---|---|
|0|温白色の漆喰。既存明色モルタルテクスチャ、実寸UV 2m|
|1 / 2|濃茶の梁・柱・建具 / 木の腰板。木目は既存のoakテクスチャ|
|3 / 12|灰色の瓦の山・棟と段継ぎ / 既存の和瓦テクスチャを使う連続屋根床。実寸UV 1.68m|
|4 / 5|後退した灰青色ガラス / 室内カーテン。外壁色の一括乗算なし|
|6 / 7|基礎・舗装 / 砂利。敷地と玄関段差を支持する|
|8 / 9|雨樋・配管・金物 / 室外機と給湯器|
|10 / 11|庭木 / 玄関灯。保護素材|

配色は写真に近い1組。瓦山・細い格子・配管・柵などの小部材は既存の
`Domestic `分類でCompactの本体から除外し、NearDetailsに分離する。
Farは同じ屋根、主要開口、丸窓のガラス、木組み、玄関段差を維持する。

## 再現

```powershell
.\build.bat build
ctest --test-dir build/web-ui-release -C Release --output-on-failure -R 'kawara_house|photo_detached_review|photo_palette_review|older_neighborhood_review|direct_construction'
.\build\web-ui-release\bin\metroplex_kawara_house_review.exe assets_source out/kawara-house
python3 scripts/review_photo_detached.py --output out/kawara-house --prepare-only
blender -b -t 4 --python scripts/render_photo_detached.py -- out/kawara-house --ids 0 --views front,three-quarter,rear,compact,far --samples 24
powershell -ExecutionPolicy Bypass -File scripts/capture_kawara_house.ps1
python3 scripts/save_kawara_house_review.py
```

## レビュー記録

制作2026-10-08、最終検証2026-10-09（日本時間）。記録・画像確認はCodex。
独立した別レビュアー・CIによる確認は実施していない。
UUID `41424c45-47524f57-77c8badd-820e0504`、公開revision 2、編集revision 0。
検査seed 17、配色variantなし。旧revision 1の完全hashは
`11989062824352436400`で一致し、旧`Maple Detached`の4×6mの資産寸法を保持する。

完成敷地の三角形を矩形領域で切り出し、道路→90cm幅の歩行路→各踏面→玄関踊場で
頭上2m以上を検査する。初回に角柱と階段経路の重なりを検出し、右側へ階段・通路を広げ、
前右の竪樋を省いて前樋を左の排水口へ接続する設計に修正した。
2つの駐車進入領域は各2.1m幅を検査。車体を配置した転回・乗降検査は行っていない。
側面・背面に仮定した開口は実際の壁分割で空け、床・屋根・設備台を接続した。
木組みの同一平面の重複を避け、妻壁の積層を重ねず、上屋の壁を下屋内まで連続させた。

|最終production mesh（敷地含む）|頂点|三角形|仮予算|
|---|---:|---:|---|
|Near + 共通Pot|29,372|13,404|50,000頂点未満|
|Compact + 共通Pot|3,728|1,886|50,000頂点未満（Nearと同じ安全上限）|
|Far（小物なし）|6,528|3,088|9,000頂点未満|

編集オブジェクト509 / 上限512。反復する瓦山・格子・柵はarrayで編集する。
Compactは薄い外装の外向き面のみを残し、Farは専用の閉じた内部シルエットを使うため、
Farの頂点数がCompactより多い。主要開口・丸窓・屋根3段・手摺・玄関段差は全LODに残す。
新規テクスチャ・シェーダ・draw passは追加していない。葉とガラスは既存の不透明描画。
draw call、影のコスト、VRAM、GPU時間、大量配置時のframe spikeは未計測。
固定seedの街区をWindowsでprofileして閉じる項目であり、頂点数から合格と推定していない。

検証構成はWindows / MSVC 19.44 / `web-ui-release` / DX12 / RTX 3080。
`build.bat build`の全ターゲットとWeb UI検証が成功。
上記CTest正規表現の住宅関連11件が成功。専用検査は編集/runtime形式roundtrip、
自然選択と小さすぎる敷地の拒否、価格変更・支払失敗、回転0/.37/π/2/πでの直接配置、
保存復元、旧revision解決、全LODの境界・通路、小物の支持を確認する。
既存レビューのGCC float hashとMSVCの差は、変更前HEADの生成器を同じMSVCで別コンパイルした
baselineと比較し、`tools/builtin_review_hashes.h`へ記録した。現行変更後の値を正解として採用していない。
MSVCで既存の検査・撮影コードに生じた整数→optional<float>と変数隠蔽の警告も、型・名前だけ修正した。

画像は[レビュー画像フォルダ](visual-reviews/kawara-house-2026-10-09/)に保存。
CPU画像はproduction mesh / UV / 解決済み素材からBlender 4.3 Cycles CPUで生成。
1000×1100、正投影scale16、target=(0,0,4.5)、昼の固定光、露出+.15、32 samples。
既存の`render_photo_detached.py`のfront / three-quarter / rear / compact / far設定を使う。
DX12画像は1920×1080、single specimen、昼12時 / 夜21時。街路方向の近接視点もslot 0で撮影可能にした。
CPUとDX12は異なる描画系・光・カメラで、同条件のbefore/after比較ではない。
公開モデルには原写真・撮影用人物・車両は含めない。

編集用ファイルは`assets_source/projects/buildings/shirakabe-kawara-house.massetproj`。
レビューの`evidence.json`にあるSHA-256は、Gitの保存形式に合わせて改行をLFに揃えた内容から計算する。
原画像の丸窓・格子・白壁と濃茶の木組み・棟方向・段差を確認。
背面と玄関の見えない奥行きは制作上の仮定で、実物の測量・再現精度の認証ではない。

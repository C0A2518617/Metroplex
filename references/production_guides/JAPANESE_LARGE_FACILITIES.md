# 日本の大型施設：内蔵高層モデルの改修

対象はゲーム内蔵モデルの `28 Metroplex Tower` と `33 Civic Market Tower`。
マップ固有の装飾ではなく、通常の建物カタログ・区画選択・実行時描画に反映する。

## 造形

|項目|Metroplex Tower|Civic Market Tower|
|---|---|---|
|用途|高密度・レベル3のオフィス|高密度・レベル3の商業施設|
|標準敷地|30 × 26 m|36 × 28 m|
|モデル実高|84 m|57.55 m（選定用公称58 m）|
|構成|公共ロビー・低層部・細身の執務棟・段状の上層部|幅のある百貨店本館・飲食回廊・屋上庭園・上層レストラン|
|外壁|縦フィン、細い方立、階ごとの腰壁|石と陶板の売場外壁、端部の深い窓枠、ブロンズの縁、えんじ色の館名帯|
|入口|深い庇、独立柱、両開き自動ドア、案内サイン|中央の奥まった玄関、連続庇、立体展示窓、和文施設名|
|屋外|舗装広場、排水溝、ボラード、ベンチ、植栽|舗装広場、屋上庭園、ベンチ、パーゴラ、植栽|
|屋上・背面|設備ルーバー、空調機、搬入シャッター、通用口|設備ルーバー、空調機、搬入シャッター、通用口|

施設名の英字は厚みと取付ピンを持つ立体文字。日本語の施設サインは
`sign_metroplex_tower`（ID 102）、`sign_civic_market`（ID 103）として追加した。
既存の看板と同じ正面UV・縦横比維持・テクスチャ描画経路を通る。

## 夜間の材料

執務室には既存の部屋単位の点灯を使う。共用ロビー・吹き抜けは連続した
暖色の室内表現、庇の照明と立体文字は専用の発光材料にする。
屋上の細い金属柵と天窓には部屋の点灯模様を付けない。

`asset_material` の bit 31 が無地・不透明の建築照明を示し、bit 26 が
その中の公共ガラスを示す。名前で明示的に選ばれた材料だけに設定する。
bit 31 を確認してから bit 26 を読むため、樹木などの既存用途と混同しない。
ロビーの内部は材料による簡略表現で、歩行可能な室内や店舗シミュレーションの追加ではない。

## ゲームへの接続と互換性

- 内蔵配列番号、UUID、リビジョン1、モデル名を維持する。
- 新規選定の縮尺は0.75～1.15。高密度の大型区画が必要になる。
- 通常の道路沿い区画生成から両モデルが選定できることを回帰テストで確認する。
- 新モデルの階高・入口を、シミュレーション側の階数や高さ乱数で縦に引き伸ばさない。
- 旧セーブの小さな敷地では、従来の敷地フィット処理で建物全体が縮小される。
  保存済みの敷地そのものを拡張する変更は行っていない。
- 本体・細部・遠景・情報表示・物理境界で同じ変換を使用する。
- 既存の外観プリセットも引き続き利用できる。

## 実装と再現

オフィスの造形は `engine/assets/japan_large_facilities.h`、百貨店は
`engine/assets/department_store.h`、カタログ接続は
`engine/assets/growable_buildings.cpp`。立体文字は `raised_lettering.h` を共用する。

```powershell
python3 -X utf8 scripts/dev_check.py build
./scripts/capture_japan_facilities.ps1 -OutputRoot out/japan-facilities-new-capture
```

撮影スクリプトは `web-ui-release` の実行ファイルから、各モデルの全景・俯瞰・
背面・入口近景・夜景・入口夜景を1920 × 1080で保存する。
各実行には専用のユーザープロファイルを使い、モデル名を実行ログで照合する。
`manifest.json` に実行引数、画像、exe、シェーダ、看板テクスチャのハッシュを記録する。
既存の監査用画像・判定CSVを上書きしない。

検証対象は材料フラグの分離、サイン分類、実頂点の敷地内境界、段状の断面、
入口と玄関内部の空き、描画LODの分割、旧セーブの縮尺と選択判定。

## 2026-09-26 の検証記録

- 最終 `web-ui-release` ビルド：成功。
  `out/dev-check/build-20260926T083703Z-5a9976c4.log`
- 全CTest：117項目を実行。115項目通過、2項目は追加テストの無効な
  マスク材料と大型化前の狭小区画の期待件数で失敗した。
  `out/dev-check/test-20260926T081535Z-a69a7619.log`
- テストデータ・期待値を修正後、最終材料調整も含めて関連4項目
  （asset_preview、asset_command、metropolitan_building、growable_physical_bounds）
  を再実行し、4/4通過。全117項目の再実行はしていない。
  `out/japan-towers-20260926/final-material-tests.log`
- 最終メッシュ：オフィス258オブジェクト・20,776頂点、商業264オブジェクト・21,400頂点。
  どちらも36,000頂点の回帰テスト上限内。
- 最終撮影：`out/japan-towers-20260926/release-review/`。
  変更前の比較画像：`out/japan-towers-20260926/before/buildings/growable/`。

全景は `metroplex-tower-hero.png` と `civic-market-tower-hero.png`、入口夜景は
各 `*-street-night.png`。画像の加工・生成による置換を行わず、ゲームのDX12出力を保存する。

## 2棟限定の広告・懸垂幕プロトタイプ（2026-09-26）

`scripts/generate_facility_campaigns.ps1` で日本語の横看板・懸垂幕・案内板を
6種類生成し、内蔵モデル28・33に組み込んだ。現段階は開発時のテンプレート生成で、
ゲーム内の編集UIや季節による自動差し替えは実装していない。

- 商業：黄赤の大感謝祭、北海道物産展、暮らしの道具市、入口の催事案内。
- オフィス：紺系の入居企業案内、白地の都市と建築展。
- `engine/assets/facility_advertising.h` が枠・上下バー・固定金具・張り線を生成する。
  建物側に専用の壁面を確保し、入口と使用中の窓を避けて配置する。
- 布は張った平面として表現する。たわみや風によるアニメーションは含まない。

```powershell
./scripts/generate_facility_campaigns.ps1
python3 -X utf8 scripts/dev_check.py build
./scripts/capture_japan_facilities.ps1 -OutputRoot out/facility-campaigns-new-capture -Views hero,campaign
```

今回の確認は `web-ui-release` ビルドと2棟×2視点の実描画のみ。
ユーザーの指定に従い全CTestは実行していない。
ビルドは `out/dev-check/build-20260926T085754Z-c3e0968c.log` で成功、
画像は `out/facility-campaigns-20260926/review-01/` に保存した。
全景と近景で日本語の向き、広告の収まり、取付部、入口の空きを目視確認した。
この記録は上記の広告追加前のメッシュ件数・テスト記録と区別する。

## 商業棟の百貨店としての再設計（2026-09-26）

広告追加だけでは用途・入口・素材の魅力が弱かったため、モデル33の造形を
`department_store.h` で置き換えた。オフィス28の造形は変更していない。

- 本館は幅のある閉じた売場とし、連続したオフィス窓を端部の深い窓枠へ変更。
- 石材・陶板の外壁、えんじ色の館名帯、ブロンズの庇と縁で構成を分ける。
  共通の表面材置換からこの石材・陶板を除外し、指定した材質と目地寸法を維持する。
- 正面中央に奥行きのある玄関と受付の簡略表現を設ける。
  展示窓には立体の展示台、マネキン、器、箱、照明を配置する。
- 本館上部に客席が見える飲食回廊、屋上に植栽・日除け・テーブルと椅子を配置。
  最上部の設備は不透明な囲いとルーバーでまとめる。
- 横広告を幅20 mから13 mへ縮小し、懸垂幕を売場の壁面にまとめる。
- 室内と展示商品は外観用の簡略形状。歩行可能な売場や透過ガラス描画の追加ではない。

検証と成果物:

- `web-ui-release` 成功：`out/dev-check/build-20260926T091826Z-2a6c28cb.log`。
- 関連1本 `metroplex_metropolitan_building_tests.exe` 成功：
  `out/department-store-20260926/geometry-final.log`。
  敷地境界、中央玄関の空き、モデル選定、描画メッシュ分割を確認。全CTestは未実行。
- 商業棟：349オブジェクト、19,656頂点、実高57.55 m。
- 実描画5視点：`out/department-store-20260926/final-02/`。
  全景、広告近景、入口昼景、入口夜景、背面を目視確認した。

```powershell
./scripts/capture_japan_facilities.ps1 -OutputRoot out/department-store-new-capture -Model commercial -Views hero,campaign,street,street-night,rear
```

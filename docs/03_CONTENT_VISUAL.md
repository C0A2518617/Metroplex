# コンテンツと描画

編集する入力は `assets_source/`。ビルドが実行ファイル横へ配置する `assets/`、シェーダバイナリ、Web UIのdistは生成物。入力と生成物を同時に手修正しない。

## 制作の入口

| 対象 | 入口 |
| --- | --- |
| 建物の設計・制作・受入 | [建物制作教科書](make_building.md) |
| 失敗例と再利用する判断 | [制作事例](make_building_cases.md) |
| ブリーフとレビュー記録 | [テンプレート](make_building_templates.md) |
| 共通API・配置・保存への接続 | [建物の実装参照](make_building_implementation.md) |
| 建物タイプ・大型施設の補助資料 | [制作ガイド一覧](../references/production_guides/README.md) |
| カタログの参照画像 | [モデル画像](../references/visual/model_catalog/README.md) |

## 資産とカタログ

`engine/assets/`の文書・カタログと `engine/graphics/`のメッシュ生成を分ける。Asset Builder / CLIは `engine/assets/asset_builder.*`、公開済みローカル資産は `published_asset_catalog.h`、制作プロジェクトは `assets_source/projects/`。OBJのプレビューimportとglTF / GLB / FBXのメタデータ契約を区別する。Workshop公開は未実装。

アセットID、revision、用途、敷地、容量、保存済み配置の互換性を保つ。新しい見た目だけを追加してカタログ選択・配置・保存の接続を省略しない。テクスチャの登録は対応するmanifest、ビルド配置はCMakeを確認する。

## 形状・材質・LOD

建物テクスチャの安定ID、解像度、GPU常駐予算と追加手順は [素材テクスチャの登録と常駐](material_texture_runtime.md) を参照する。住宅街・駅周辺・湖岸の固定比較は [素材比較の撮影・計測](../scripts/material_scale_baseline.md) を使い、撮影と性能計測の条件を分けて記録する。

原寸と原点を決め、接地、入口からの動線、支持、開口、設備の保守空間を実際の立体で確認する。建物本体と完成敷地、小物の支持面を別々に点検する。

Near / Compact / Farでは用途・外形・屋根・入口の識別を保ち、細部を遠距離まで無制限に生成しない。LODごとに同じカメラで比較し、メッシュ・インスタンス・キャッシュ・可視化範囲の予算を確認する。

素材は色、粗さ、金属、法線、UV、昼夜の光を分ける。窓越しの局所画像は立体の通路や開口を埋めない。写真・生成画像は由来と使う面を記録する。画像保存はPNG / JPEG / WebP。

描画は `engine/graphics/dx12/` と `shaders/`。近景の街灯・車両灯・草は `street_lighting.h`、`vehicle_headlights.h`、`near_grass.*` / `near_grass_surface_mask.h`を参照する。CPUの採用条件とGPUの実画素を分けて確認する。

## UI・音声

UIの意味アイコンは `assets_source/ui/icons/icon_manifest.inc` を正本にする。ソースSVGと、配布するPNG等を区別する。製品HUDは `workplace/`、型・表示テストは `workplace/ui/`。

音声の入力と由来は `assets_source/audio*/`、VOICEVOXのCore・モデル・辞書と配布条件は [専用README](../assets_source/voicevox/README.md)。音声の依存やライセンスは [THIRD_PARTY.md](../THIRD_PARTY.md)も更新する。

## 検証結果の置き方

撮影と比較の出力は `out/visual_review/` 等の `out/` 配下。固定の比較入力だけを [references/visual/review_inputs](../references/visual/review_inputs/README.md) に保存する。画像カタログは制作時点の参考で、現行ビルドの合格証明にしない。

技術検証は寸法、配置、接地、LOD、保存互換性を対象にする。画像評価は同一条件の昼夜・正面・背面・側面・遠景で行い、負荷は実機で測る。主観レビューのAPIを通常のCTest合否へ組み込まない。手順は [開発手順](DEVELOPER_PLAYBOOK.md)と [Visual Review](../tools/visual_review/README.md)。

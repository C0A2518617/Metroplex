# 詳しい手順と限定技術資料

日常のコマンドは [03 開発手順](../03_開発手順.md)、現在の優先課題は [06 現状と課題](../06_現状と課題.md) を読む。

## 建物制作

| 文書 | 用途 |
| --- | --- |
| [建物制作教科書](make_building.md) | ブリーフ、形状、動線、素材、敷地、LOD、受入の工程 |
| [制作事例](make_building_cases.md) | 実際の修正と判断の根拠 |
| [ブリーフ・レビュー用テンプレート](make_building_templates.md) | 新規制作と引渡しの記録 |
| [実装リファレンス](make_building_implementation.md) | Metroplex固有のAPI、寸法、実装と検査 |

工業建物の出典・寸法は [中規模](../records/industrial-medium-2026-10-09.md)・[重工業](../records/industrial-heavy-2026-10-09.md) の制作記録を参照する。補助資料は [references/production_guides](../../references/production_guides/README.md)。

## 描画の専門資料

- [素材テクスチャの登録と常駐](material_texture_runtime.md): 素材ID、配列、予算、追加手順。
- [画面上の大きさに基づく植生LOD](vegetation_screen_lod.md): 形状選択、影、転送量と比較手順。

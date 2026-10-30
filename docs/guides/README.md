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

## 限定技術資料

| 文書 | 対象と限界 |
| --- | --- |
| [天候遷移CPU部品](weather_transition_cpu.md) | 雨量・湿潤のCPU応答。製品の天候機能全体の受入とは別 |
| [家計設備の適格性](household_eligibility_cpu.md) | 設備予算の対象判定修正。住宅自給全体の完成とは別 |
| [T01 試験計画と証跡](T01-test-tiers.md) | 初回plannerとreceiptの導入記録。現在のfast/related実行は03を参照 |

新しい資料には、前提・実行手順・対象範囲・確認日・根拠を記す。日付付きの長い調査経緯は [records/](../records/README.md) に置く。

## masterで追加された専門資料

- [素材テクスチャの登録と常駐](../material_texture_runtime.md): 素材ID、配列、予算、追加手順。
- [画面上の大きさに基づく植生LOD](../vegetation_screen_lod.md): resident植生の形状選択、影、転送量と比較手順。

既存ツールからの参照を維持するため、この2文書は現在のパスに保持する。

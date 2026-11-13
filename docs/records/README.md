# 調査・計測・制作の記録

記録時点の条件と判断を保存する場所。現在の問題と次の作業は [06 現状と課題](../06_現状と課題.md)、現在の仕様と更新先は [主要文書の索引](../README.md) を読む。以下は記録の案内で、現行ビルドの合格一覧ではない。計画・仮案・診断と採用・受入を区別する。

## 再開時に参照する記録

| 記録 | 内容と参照時の注意 |
| --- | --- |
| [Hachiyo性能・終了処理（11-13）](hachiyo-performance-2026-11-13.md) | 20サイクルの測定、未達の画質・長時間・回帰ゲート、保存確認、Git切り分け。出荷受入は未完了 |
| [キーアートV1・夜の看板・街の見た目（11-12）](status-2026-11-12-keyart.md) | 目標との差、実装、既知の問題と再開手順。関連する見た目の記録は下記 |
| [7530Uフレーム時間監査（11-08）](7530u-frame-time-audit-2026-11-08.md) | 対象PC・都市・操作条件を固定した限定比較 |
| [G01 成長調査](G01.md) | 固定入力・拡張診断・後続修正の時点別記録。先頭の旧人口値を現状扱いしない |
| [次の成長調査](next-growth-batch.md) | G01の調査計画。実施済みの結果とは分ける |
| [G02 継続比較](G02.md) | 保存hashに含む値の契約整理。往復保存と別プロセス継続を区別 |

## 性能・建設・保存・回帰

- [小さな街・地形・木の重さ](performance-terrain-trees-2026-11-01.md)、[10月31日のFPS・画質確認](performance-quality-2026-10-31.md)、[10月28〜29日までの軽量化](performance-optimization.md)。PC・ビルド・準備状態・解像度を揃えて読む。
- [建設ヒッチH4](construction-hitch-h4-2026-11-06.md)、[建設ヒッチとworker](construction-hitch-workers-2026-11-06.md)、[地形編集H2](terrain-edit-h2-2026-11-06.md)。
- [線路H1・段階1](rail-h1-stage1-2026-11-06.md)、[段階2](rail-h1-stage2-2026-11-06.md)。段階ごとの実装と未受入を混同しない。
- [テスト失敗T0](test-failures-t0-2026-11-06.md)、[性能改善の旧作業計画](performance-task-plan-2026-11-06.md)。当時の失敗分類・計画であり、現在のテスト免除や作業キューではない。
- [Hachiyo benchmark修正の追加パッチ](hachiyo-benchmark-followup-2026-11-13.patch)。開始時から未追跡だった実装に対する差分。適用元と使い方は [Gitへの切り分け](hachiyo-performance-2026-11-13.md#gitへの切り分け)を確認する。

## 成長・地理・施設の設計と診断

- [成長ラボ](growth-lab-2026-11-01.md)、[人口拡張の診断](population-expansion-diagnostic.md)。試算・診断を通常プレイの成長受入へ読み替えない。
- [日本の砂浜と松林](japanese-coast-2026-10-31.md)、[水質設計](water-quality-design-2026-11-11.md)。
- [施設の現実性との差](facility-reality-gap-2026-11-11.md)、[改善計画](facility-realism-plan-2026-11-11.md)、[施設テクスチャ](facility-textures-2026-11-11.md)。計画と実装・実画面の確認を区別する。

## 建物・見た目・キーアート

現在の制作工程は [建物制作教科書](../guides/make_building.md)、API・事例・テンプレートは [制作ガイド索引](../guides/README.md)を参照する。ここには判断の由来と当時の手順を残す。

- [日本建物のモデリング記録](jp-building-modeling-playbook.md)、[日本らしさの開発ループ](japan-look-loop.md)、[PLATEAU比較](plateau-comparison-2026-11-10.md)。
- [中層住宅41系統の実装記録](midrise-housing-2026-11-13.md)。各棟の参照寸法、PLATEAUの建物ID、敷地、外階段と中庭の仕様。
- [中層オフィス25系統の実装記録](midrise-office-2026-11-13.md)。各棟の一次資料、PLATEAUの建物ID、敷地と生成検証。
- [キーアートの目標と反省](key-art-target-2026-11-12.md)、[見た目K2](key-art-look-k2-2026-11-12.md)、[山の起伏S3](mountain-relief-s3-2026-11-12.md)。
- [夜の看板の契約](night-signage-contract-2026-11-12.md)、[夜空とbloom](night-sky-bloom-2026-11-12.md)。
- [中規模工業の設計](industrial-medium-2026-10-09.md)、[重工業の設計](industrial-heavy-2026-10-09.md)。アセットの出典・敷地寸法・設計根拠を保持する。

## 発売・外部公開の記録

- [Steamworks監査](steamworks-2026-09-16.md): 保存された公開説明・設定・要求。現在の外部管理画面の確認結果ではない。
- [発売前の最小チェック仮案](release-minimum-checklist-proposal.md): 出荷前の確認項目案。現在の出荷手順は [05 リリース](../05_リリース.md)を参照する。

## 記録を追加・更新するとき

- 日付・対象コミット/実行物・条件・結果・限界を添え、06の現在地とこの索引から辿れるようにする。異なる条件の結果を一つの「最新値」へ統合しない。
- 再利用できる手順や教訓は担当ガイド・Playbookへ反映し、個別の症状→原因→対処→証拠→限界をここへ残す。
- 古い記録を現在の成功に書き換えず、後続の記録へリンクする。出典や旧見出しへの参照は維持する。
- 画像・生ログ・大量の計測出力は `out/` に置く。記録が参照するローカル生成物は、他PCやclean checkoutで利用できるとは限らない。

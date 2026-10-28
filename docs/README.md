# Metroplex ドキュメント

開発と仕様確認の入口。実装の正本はコード、要求と受入状態の正本はロードマップに置く。

| 知りたいこと | 読む文書 |
| --- | --- |
| 製品の概要・コードの配置・作業規約 | [プロジェクト](00_PROJECT.md) |
| 環境準備・ビルド・試験・撮影 | [開発手順](DEVELOPER_PLAYBOOK.md) |
| 道路・区画・人口・経済・鉄道の規則 | [ゲーム仕様](01_GAME_DESIGN.md) |
| システムの責務・描画・保存互換性 | [技術構成](02_TECHNICAL.md) |
| 軽量化手法・実測効果・失敗例・残る性能課題 | [軽量化の記録](PERFORMANCE_OPTIMIZATION.md) |
| 資産・材質・音声・制作と検証 | [コンテンツと描画](03_CONTENT_VISUAL.md) |
| パッケージ作成・出荷前の残件 | [リリース](04_RELEASE.md) |
| 記録済みのストア説明と公開要件 | [Steamworks記録](05_STEAMWORKS.md) |
| 元の要求・受入状態・次の作業 | [ロードマップ](roadmap/README.md) |
| プレイヤーへの案内 | [サポート](SUPPORT.md)・[既知の制約](KNOWN_ISSUES.md)・[都市ネットワーク](city_networks.md) |
| 建物の制作 | [教科書](make_building.md)・[事例](make_building_cases.md)・[テンプレート](make_building_templates.md)・[実装参照](make_building_implementation.md) |

## 文書の置き方

- このフォルダには、現在読む仕様、手順、製品への約束、未完要求を置く。
- 再利用する補助資料は [references/production_guides](../references/production_guides/README.md)、画像参照は [references/visual](../references/visual/README.md) に置く。
- 撮影画像・比較画像・ビルドログ・計測結果の新規出力は `out/` に置く。レビュー画像をdocsへ追加しない。
- 完了した作業の長い時系列報告を現行仕様に追記しない。再利用する結論だけを対応する文書へ反映する。
- 「コードがある」「製品ループへ接続済み」「検証済み」「受入済み」を分けて記録する。過去の成功を現在の合格へ読み替えない。

## 引き継いだ補助資料

工業敷地の寸法・制作根拠は [中規模](industrial-medium-2026-10-09.md)・[重工業](industrial-heavy-2026-10-09.md) に残す。これらはアセットのprovenanceが参照する設計記録。
[天候CPU部品](weather_transition_cpu.md)・[家計設備の適格性](household_eligibility_cpu.md)・[試験計画の三層](T01-test-tiers.md) は限定範囲の技術資料で、機能全体の完成を表さない。

2026-10-23に構成を再作成した。削除した旧文書・画像はGit履歴で参照できる。建物ガイド内の過去資料へのリンクは再構成前のコミットへ固定している。

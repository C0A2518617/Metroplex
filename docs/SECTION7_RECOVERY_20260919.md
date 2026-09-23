# Section 7 — 終了・再開・復旧の仕上げ（2026-09-19）

`todo_one.md` の「7. 安心して終了・再開できる」に対する実装・確認記録。

## 実装済み

- 都市コンテナ内の **GameSession schemaをversion 9** へ更新し、目標継続時間・危機などを保存する。都市コンテナ外側のversionと混同しない。チュートリアル、鉄道を含む既存の永続状態を維持した。
- 手動保存・オートセーブのprimaryが破損または未対応schemaの場合、互換性のあるbackupを検査して復旧する。primaryとbackupがともに不適合なら現在のメモリ上の都市を変更しない。
- 終了時は保存／破棄／キャンセルを明示する。保存に失敗した場合は終了せず、再試行または明示的な破棄を案内する。
- 設定schemaをversion 2へ更新し、`language=ja|en`をネイティブ設定へ保存する。旧version 1設定には既定の日本語を補う。
- Web UIの言語変更は`uiLocale`として検証後にネイティブ設定へ即時保存し、設定snapshotの`language`をUIへ戻す。native適用イベントはsourceを区別してエコー送信しない。
- WebView2の初期化失敗・読込失敗時は、保存済み言語に応じたJA/ENの復旧案内を出し、ネイティブ代替画面へ移る。
- 現行ルールで生成しない旧イベント6種も旧セーブから安全に表示する。架空の発生閾値は表示せず、旧セーブ互換であることと保存済み残期間をJA/ENで説明する。
- 完了済みチュートリアルの保存をLoadした際、完了カードを毎回再表示しない。未完了の案内は復元し、New Gameでは表示状態をリセットする。

## 自動回帰

- `session_recovery_tests.cpp`: 設定の再起動往復、旧設定移行、未対応設定schema、無効言語、単体sessionと都市containerのprimary/backup復旧、失敗時の状態不変を一時ディレクトリだけで確認する。
- `save_recovery_tests.cpp`: 既存のsave family復旧と削除境界を確認する。
- `web_message_contract_tests.cpp`: `uiLocale`は`ja` / `en`だけを受理し、`fr` / `en-US`を拒否する。
- `nativeLocalePersistence.test.ts`: native snapshot適用、エコー防止、保存処理、日英の終了・復旧案内を確認する。
- `progressionExperience.test.ts`: snapshotが出し得る11種類すべてのイベント表示と、旧セーブ用イベントに閾値を捏造しない分岐を確認する。
- Standard/Normalの新規実走から生成した都市（人口231、消防1、駅2、車庫1、系統1、チュートリアル完了）を45秒別プロセスで再開。900 simulation ticks、自動保存1/1成功、元ファイルSHA256不変。`out/experience_4_7_course_restart_01/`。
- 都市live restore自己試験にセッションstate hashと完了カードの復元条件も追加。詳細結果は [4〜7統合記録](EXPERIENCE_4_7_20260919.md)。

## 実機確認が必要な項目

- 必須の`web-ui-release`共有ビルド後、JAとENそれぞれで言語変更→終了→再起動の往復を確認する。
- 実WebView2未導入環境または診断用失敗注入で、言語別の復旧ダイアログとネイティブ代替画面を確認する。
- 人による保存/破棄/キャンセル全ダイアログの任意操作。自動テストの保存層とsource契約の検査は、すべての実OS障害操作の代わりではない。

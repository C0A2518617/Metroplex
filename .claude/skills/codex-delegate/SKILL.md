---
name: codex-delegate
description: Delegate investigation or implementation to the Codex CLI (codex exec) and verify its result. Use when the user asks to consult Codex, have Codex do the work, or get a second opinion on design or code.
---

# Codex への依頼

詳しい手順書はユーザーの `C:\Users\sanak\Desktop\codexcall.txt`。要点だけ。

## コマンド

調査・評価（読むだけ）:

```bash
codex exec -m gpt-6.1-terra -c model_reasoning_effort=high -s read-only -C "<repo>" -o <出力>.md - < <依頼文>.txt
```

実装（書き込みあり。進捗を残す）:

```bash
codex exec -m gpt-6.1-terra -c model_reasoning_effort=high -s workspace-write -C "<repo>" --json -o <出力>.md - < <依頼文>.txt > <進捗>.jsonl 2> <エラー>.txt
```

- 依頼文はファイルに書いて標準入力で渡す。長文をコマンドラインに直接書かない。
- 実装では `--ephemeral` を付けない（固まったとき履歴から原因を追えない）。
- 実装は `run_in_background` で実行する。完了は通知されるので、`sleep` やポーリングで待たない。
- 結果は `-o` のファイルを読む。`| tail` で切らない。
- 一時ファイル（依頼文・出力・ログ）はスクラッチパッドに置く。リポジトリに置かない。

## 依頼文に入れること

1. 前提と制約: `CLAUDE.md` を読む、見た目を固定するテストを追加しない、コミットしない、撮影物は `out/`、ゲームのロジックと数値は変えない、パッケージを新規インストールしない。
2. 決定済みの事項（迷う余地を消す）。
3. 対象のファイル・行・計測値。広がりすぎる場合は「一覧で報告して止める」。
4. やってはいけないこと（例: 新たな `!important`）。
5. 迷ったら止めてよい（制約と代替案を報告させる）。
6. 検証コマンド（例: `cd workplace/ui && npm.cmd run check`、`git diff --check`）。
7. 報告形式: 変更ファイル、要点、例外（理由つき）、実行結果、懸念点、実機で見てほしい画面。

広い依頼は段階に分ける（トークン導入 → 文字の置換 → フォント同梱、のように）。

## 分担

- Codex: 調査、設計案、実装、軽い検証。
- こちら: ビルド、起動、実機の撮影・計測（`ui-capture` スキル）、コミット。Codex のサンドボックスは `cmake` が PATH に無く、C++ のビルドとテストが失敗することがある。
- 実装を頼む前に、作業用のブランチを切る。master に直接コミットしない。

## 固まったとき

- 30分以上、進捗ファイルのサイズもファイルの変更も増えない場合は、固まっている可能性が高い。目安は数分から十数分。
- `Get-Process codex,node` で PID を確認し、`Stop-Process -Id <PID> -Force`。同じ依頼を `--json` つきで出し直し、それでも止まるなら小さく分ける。

## 報告を受けたら

- 報告を鵜呑みにしない。「例外なし」「テスト成功」も、DOM計測（`ui-capture`）やコマンドの実行で確かめる。行番号も実ファイルで照合する。
- 見送りの判断は、理由、代替案、出荷物への影響（機能が既定で OFF かなど）を確認する。
- 変更はコミット前に `git diff --stat` で範囲を確認する。

## Windows の落とし穴

- `npm` は実行ポリシーで止まるので `npm.cmd`。
- `build.bat` は PowerShell で `.\build.bat`。
- コミットメッセージは、ファイルに書いて `git commit -F <ファイル>`（PowerShell 5.1 では `-F -` が使えない）。

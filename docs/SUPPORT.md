# Metroplex Support

製品版は `VERSION`（現在 `0.1.0`）。遊び方の仕様は `docs/01_GAME_DESIGN.md`。セーブ形式は `docs/02_TECHNICAL.md`。

## 不具合を報告する前に

タイトル画面の **Credits & Support** を開き、**診断概要をコピー**した内容と次を添えてください。

1. 期待した動作と、実際に起きたこと
2. 再現手順
3. 再起動後も再現するか
4. 都市規模、画質（`GraphicsPreset`）、解像度、Windows の表示倍率

**診断フォルダーを開く**で `%LOCALAPPDATA%\Metroplex\logs` の `metroplex.log`（過去 3 世代）と、重大な GPU 障害時の `fatal_diagnostic.json` を確認できます。Metroplex は診断を自動送信しません。

ログとセーブ名には Windows アカウント名、ローカルパス、都市名が入ります。共有前に確認してください。

再現できる問題: <https://github.com/C0A2518617/Metroplex/issues>

現行の製品制約は同梱の `KNOWN_ISSUES.md`、またはリポジトリの `docs/KNOWN_ISSUES.md`。

## セーブを復旧する

タイトルまたはポーズから **都市を読み込む**。各都市は手動セーブ 1 とオートセーブ最大 3。本体の検証失敗時は最後の検証済み `.bak` を試します。手作業の前に `%LOCALAPPDATA%\Metroplex\saves` 全体をコピーしてください。

中断書込みの `.tmp` は読み込み対象になりません。`.tmp` を正常セーブへ上書きしないでください。

ワールドセーブは magic `MPLXSAVE`、format **28**、互換下限 **14**（`engine/persistence/world_save.h`）。

## English

Open **Credits & Support** on the title screen. Use **Copy diagnostic summary** and include: expected vs actual, reproduction steps, whether it survives a restart, city size, graphics preset, resolution, and Windows display scaling.

Open the diagnostics folder for `metroplex.log` (three rotated generations) and `fatal_diagnostic.json` after a fatal GPU failure. Metroplex does not upload diagnostics.

Logs and save names can contain Windows account names, local paths, and city names. Report reproducible issues at <https://github.com/C0A2518617/Metroplex/issues>.

Save recovery: one manual save and up to three autosaves per city. Failed validation tries the last verified `.bak`. Copy `%LOCALAPPDATA%\Metroplex\saves` before moving files. Ignore leftover `.tmp` files.

World save magic `MPLXSAVE`, format **28**, min compatible **14**. See `docs/KNOWN_ISSUES.md` for current limitations.

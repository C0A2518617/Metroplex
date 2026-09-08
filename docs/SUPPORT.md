# Metroplex Support

## 不具合を報告する前に

タイトル画面の**クレジット・サポート**を開き、**診断概要をコピー**した内容と次の情報を添えてください。

1. 期待した動作と、実際に起きたこと。
2. 再現するまでの手順。
3. ゲームを再起動しても再現するか。
4. 都市規模、画質設定、解像度、Windowsの表示倍率。

**診断フォルダーを開く**から、`metroplex.log`、過去3世代のログ、重大なGPU障害時の`fatal_diagnostic.json`を確認できます。問題が起きた時刻を含む新しいファイルを添付してください。Metroplexが診断情報を自動送信することはありません。

ログやセーブ名にはWindowsアカウント名、ローカルのファイルパス、都市名、ゲーム内で行った操作が含まれる場合があります。共有前に内容を確認し、無関係な個人ファイルや認証情報は添付しないでください。

再現できる問題は <https://github.com/C0A2518617/Metroplex/issues> へ報告できます。

## セーブを復旧する

タイトルまたはポーズ画面から**都市を読み込む**を開きます。各都市には手動セーブと最大3世代のオートセーブがあります。選択した本体が検証に失敗すると、Metroplexは最後に検証済みの`.bak`を試し、復旧したことを結果に表示します。手動でファイルを移動する前に、`%LOCALAPPDATA%\Metroplex\saves`全体を別の場所へコピーしてください。

中断された書込みでは`.tmp`が残ることがあります。これは読み込み対象にならず、最後の有効なセーブは維持されます。`.tmp`を正常なセーブへ上書きしないでください。現在の制約は同じ場所の`KNOWN_ISSUES.md`にあります。

## English

## Before reporting a problem

Open **Credits & Support** from the title screen. Use **Copy diagnostic summary** and include the result with these details:

1. What you expected and what happened.
2. The exact steps that reproduce it.
3. Whether it still happens after restarting the game.
4. The city size, graphics preset, display resolution, and Windows scaling.

Use **Open diagnostics folder** to find `metroplex.log`, its three rotated generations, and `fatal_diagnostic.json` when a fatal graphics failure was recorded. Attach the newest files that cover the incident. Metroplex does not upload diagnostics automatically.

Logs and save names can contain the Windows account name, local file paths, city names, and actions performed in the game. Review files before sharing them. Do not include unrelated personal files or account credentials.

Report reproducible issues at <https://github.com/C0A2518617/Metroplex/issues>. Include the diagnostic summary in the issue body and attach logs only after reviewing them.

## Save recovery

Open **Load Game** from the title or pause menu. Each city has a manual save and up to three rotating autosaves. If the selected primary file fails validation, Metroplex tries its last verified `.bak` generation and identifies the recovery in the load result. Preserve the entire `%LOCALAPPDATA%\Metroplex\saves` directory before manually moving or replacing files.

An interrupted write can leave a `.tmp` file. Metroplex ignores incomplete staging files and keeps the last valid destination. Do not rename a `.tmp` file over a working save.

See `KNOWN_ISSUES.md` beside this guide for current limitations. Save format details are maintained in `docs/SAVE_COMPATIBILITY.md` in the source distribution.

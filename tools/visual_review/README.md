# Advisory Visual Review

建物の「撮影→Gemini目標生成→モデル修正→Gemini合否→次へ」は [BUILDING_LOOP.md](BUILDING_LOOP.md) を参照。
既存の所見レビューとは別の合否エンドポイントを使い、固定目標と判定履歴を保存します。

標準ライブラリだけのPythonクライアント。PNG / JPEG / WebPをローカルGeminiレビュアーサーバーへ送る。既定の接続先は `http://127.0.0.1:8765`（`REVIEW_SERVER_URL` / `--server` で変更可能）。APIキーとGemini実行は外部サーバーが管理する。

```bat
dev.bat visual chkdensity -i out\visual_review\legacy-inputs\01.webp
dev.bat visual chkreference -i out\visual_review\current.png -b out\visual_review\before.png -r references\visual\target.png --context "同じ視点" --output comparison.json
tools\visual_review\check.bat --list-presets
tools\visual_review\check.bat -i out\visual_review\legacy-inputs\01.webp -t chkdensity --validate-only
```

| 概念 | 引数 | 互換名 |
| --- | --- | --- |
| current | `--input / -i` | `--images` |
| before | `--before / -b` | `--before` |
| reference | `--reference / -r` | `--reference` |
| preset | `--preset / -t` | `--task` |
| context | `--context / --context-file` | 維持 |
| output | `--output` | 維持（保存先の基準は下記） |

画像は合計12枚・1枚8MiB・Base64化したリクエスト18MiB以内。`-i` 等は複数枚指定・繰り返し可能。画像とcontextファイルの相対パスは現在の作業ディレクトリ基準。

レビューは結果JSONを `out/visual_review/review-<UTC-ID>.json` に自動保存する。`--text` は日本語の `.txt` に自動保存する。標準出力と保存内容は同一。`--output comparisons/result.json` は `out/visual_review/comparisons/result.json` を意味し、絶対パスもこの出力ルート内なら利用できる。ソース側への出力・出力ルートを抜けるパスは拒否する。指定ファイルは上書きされるので、履歴を残すときは既定の自動名を使う。

`--list-presets` と `--validate-only` はサーバーもAPIも呼ばない。ローカル確認時は `--output` を指定した場合だけ結果を保存する。`--health` と従来の `--list-tasks` はローカルサーバーへGETするがGeminiは呼ばない。

`presets.json` は2026-09-30時点の外部Geminiサーバーのカタログを元にしたローカル設定。各presetに `description` と空でない `criteria` 配列を持つ。クライアントは観点をcontextに付加し、サーバーの既存 `task/context/images` プロトコルを使う。登録名の正本はサーバー側。旧互換のためサーバーだけにあるtask名も送信できるが、ローカル確認結果は `local_preset: false` / `server_registration_checked: false` と表示する。

独自の観点を追加する場合は `--presets-file` で別カタログを指定できる。必要なら `task` フィールドで登録済みサーバーtaskへ対応させる:

```json
{"my_windows": {"description": "窓の配置", "task": "general", "criteria": ["窓の反復と配置を確認する"]}}
```

標準の終了コードは0=正常受信またはローカル確認成功、2=引数・ファイルエラー、3=通信・サーバーエラー。レビューの主観所見で通常テストを失敗させない。旧 `--fail-on-issues` は手動の互換用途として残し、明示時だけ `needs_attention`=4 / `inconclusive`=5。facadeは自動付与せず、CTestとも連携しない。

ツールディレクトリに画像・生成物を保存しない。参照画像は `references/visual/`、現在・修正前のキャプチャとレビュー結果は `out/visual_review/` を利用する。

Flask画面版のサーバーにも対応する。`/review` が404のときだけ `/api/config` を取得し、画像をmultipartで `/api/evaluate` に送る。画面版に同名のモードがある場合は `-t real_like_japan` などの指定を優先する。タイムアウト後の自動再送はしない。Markdownの評価本文とモデル名を保存し、画面版が提供しない機械判定は生成しない。`--text --output result.json` の併用時はコンソールに本文、ファイルに構造化JSONを保存する（既定の`.txt`保存はコンソールと同じ内容）。

道路形状の一括撮影:

```bat
scripts\capture_road_matrix.bat
scripts\capture_road_matrix.bat --skip-build --evaluate
```

既定で `web-ui-release` をビルドする。一本道路・十字・T字・30度のト字分岐・直角カーブ・曲線・Y字・五差路と全景の9枚を、1マップ・1プロセスでPNGに保存する。結果は `out/visual_review/captures/road_matrix/<UTC>/` の画像、`index.html`、カメラ・実行時間・ハッシュ付き `manifest.json`。`--evaluate` は各画像に `check.bat -i IMAGE -t real_like_japan --text` を実行し、評価JSONと本文を同じフォルダへ保存する。

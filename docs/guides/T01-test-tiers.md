# T01: テスト反復の三層化と実行証跡

2026-10-31整理: 10月29日に `test-fast` / `test-related` と対象別ビルドが追加された。現在の実行手順は [03 開発手順](../03_開発手順.md) を優先する。以下のplanner単体・初回調査の制約は各記録時点の対象について読む。

> 三層化plannerの使用条件と制約を引き継いだ資料。件数・基準SHA・「未実行」は下記の調査時点の記録。日常の実行手順は [開発手順](../03_開発手順.md)、現在の登録は `CMakeLists.txt` を確認する。

**現在の実装 (2026-10-27):** planner は導入済みで、計画だけを出す。`dev_check.py` は既存の必須経路を実行し、下記「dev_check の実行証跡」の receipt を保存する。この資料は現在の full suite の合格を報告するものではない。初回候補の調査・導入記録と過去の失敗件数は履歴として区別する。

基準 branch: `codex/systems-visibility-review`

基準 HEAD: `f3b5691ffa7230b5669a00145e42c0cc8773cdae` (2026-10-20 読み取り時)。共有 checkout は多くの未コミット変更を含むため、この SHA 単独を実行入力の一致証拠には使わない。

初回候補の追加対象は `scripts/test_plan.py`, `tests/test_plan_tests.py`, 本書だった。2026-10-27 に既存 `dev_check.py` と Python テストを拡張し、`scripts/check_receipt.py` を追加した。以下の初回調査の件数・結果は履歴であり、現在の実行証明ではない。

## 初回 T01 調査時点の経路と観測 (履歴)

- `build.bat test` は `web-ui-release` configure、全 target build、`verify_web_ui.py`、全 CTest。必須チェックとして保持する。
- `verify_head.bat quick` も上記全経路と 50K state probe を実施する。`visual` は画像、`full` は 50K benchmark を追加する。名称の quick は CPU 単体テストの意味ではない。
- 初回 T01 候補作成では `scripts/dev_check.py test` を呼んでいなかった。現在の入口と receipt は下記の実行証跡を参照する。
- `CMakePresets.json` の test preset は dev/release のみ。必須経路は明示的に web-ui-release を使う。
- 共有 build の `CTestTestfile.cmake` は 2026-10-16 の **262 件**。同ディレクトリの LastTest.log は一部再実行の記録で、全 suite の最新状態ではない。既存 CTest JSON (2026-10-14、262 件) を planner の実データ dry-run に再利用した。
- 当時の CMake ソース末尾には bounded CPU の `blocked_redevelopment`, `clearance_cache`, `roads_zones_gate`, `economy_bootstrap`, `land_use_completed_capacity` が登録されていた (各 TIMEOUT 30/30/10/30/15 秒)。`terrain_lod_extent` は CPU でも 120 秒。古い 262 件 JSON にはこれらがなく、fast が空になった。現在も **空を成功テストとせず exit 2 にする**。
- LABELS は dx12/graphics/economy/save/long/performance 等が混在し、ラベル無しも多い。graphics は CPU geometry テストも含むため GPU とは断定しない。未分類は related に残し、手動確認を必要とする。

## 三層の選択

planner は標準ライブラリだけを使用し、JSON を読み、標準出力に計画を書く。subprocess、build、CTest、GPU、save 書き込み機能は持たない。出力成功は **PLAN_ONLY** であり、`suite_result` は常に **NOT_RUN**。

| 層 | 選定規則 | 用途 |
| --- | --- | --- |
| fast | 明示 `cpu` ラベル、正の TIMEOUT <=30 秒、slow 規則に該当しない | 小変更の反復。時間は上限メタデータで、実測速度の保証ではない |
| related | `--match` に合う fast と未分類テスト。slow は `deferred_slow` へ表示 | 複数の変更をまとめた関連検証。未分類の command/fixture/環境は実行前に確認 |
| slow | dx12/gpu/long/performance/fresh-process/startup/city/e2e ラベル、TIMEOUT >60 秒、または fixture/capture/benchmark/大都市/core 等の名前 | GPU、大都市、既知の重い core 等の別枠。全ての必須チェックを含むわけではない |

三層の `groups` は全登録を重複なく保持する。新規/不明テストは消えない。related 実行で slow が保留されても related が全体合格を意味することはない。fast と related の選定は重複し得るため、まとめて検証するときは選定名の和集合を一度だけ実行する。

`classifications` は各テストの層と選定理由を表示する。名前による保守的な slow 判定、slow ラベル、長い TIMEOUT、fast の明示メタデータ、不明分類を区別する。分類は実測時間や依存範囲の証明ではない。

```powershell
# 現在の構成に対応する inventory と登録数を指定する。
python3 -B scripts/test_plan.py fast --inventory <inventory.json> --expected-count <現在の登録数>
python3 -B scripts/test_plan.py related --inventory <inventory.json> --expected-count <現在の登録数> --match 'economy|private|procurement|construction_goods|land_use_completed|finance|growth|population_demography|save'
python3 -B scripts/test_plan.py slow --inventory <inventory.json> --expected-count <現在の登録数>
```

住宅優先配分の関連範囲は上の名前/ラベルパターンに、新しく統合される住宅配分テスト名を明示追加する。名前だけで依存関係の網羅は保証しない。save 不変条件、資金/ledger/stock/供給、建物 capacity、人口/growth を関連範囲として確認する。広い core と大都市 save/再開/起動が `deferred_slow` に出ることをレビューする。

## 同じ入力の重複 build / full CTest を避ける手順

1. 主統合が変更群を一つの isolated source に集約する。共有 checkout から build/runtime/save を直接流用して実行しない。コピーした generated CTest は絶対パスが共有 repo を指すので **実行禁止**。
2. 既存の build receipt と実行 receipt を先に読む。commit SHA に加え未コミット差分を含む source tree manifest、全対象 executable/DLL/assets の artifact manifest、CMakeCache/toolchain/構成、fixture/save コピー、環境 (cwd、PATH/runtime、GPU/driver、引数等) の SHA256 を照合する。ログ/一時出力は manifest から分離する。欠落や不一致なら同じ入力と断定しない。
3. 同じ入力・同じ選定名の既存 receipt があるなら、終了コードとログを再利用して重複実行を止める。既存 FAIL は FAIL のまま。修正前結果や関連テスト結果で full の合格を代替しない。build 後 source が変わったら旧バイナリを検証済みと扱わない。
4. 新たな build が必要な場合だけ、主統合が mandatory web-ui-release 全 target と Web UI 検証を一度実施し、receipt を保存する。
5. 最新の構成に対応する既存 CTest JSON がなければ、主統合が **isolated build** に対して `ctest --test-dir <isolated-build> -C Release --show-only=json-v1` のメタデータだけを保存する。`--expected-count` に既知の現在数を与える。278 は過去 full 数であり永久固定値ではない。
6. 最新 inventory を目視確認して planner を使う。実行する場合は主統合が出力 JSON の `selected` と `deferred_slow` をレビューし、空でないことを確認する。`ctest --test-dir <isolated-build> -C Release --output-on-failure --no-tests=error -R <ctest_name_regex>` に引数値として渡す。元の command/cwd/fixture/timeout を変更しない。並列化や timeout 緩和、除外による成功化はしない。
7. full suite が必要な最終統合点では全件を一度実施し、必須 build/Web UI receipt と結び付ける。既存 `build.bat test` は従来どおり完全経路。重複を避けるため、その直前に同じ build/full test を別入口で起動しない。既存の完全 receipt を使う場合も全 mandatory checks が同一入力を対象とすることを確認する。

planner の任意 `--identity identity.json --receipt receipt.json` は、上の五つの SHA256 manifest digest を指定した時だけ、計画 key が同じか比較する補助。manifest 自体の生成や正当性の検証を自動化していないため、証拠の確認は主統合が行う。異なる入力の receipt は `DIFFERENT_INPUT`、同じ入力の非ゼロ終了は `SAME_INPUT_RECORDED` / `FAIL` と明記する。自動 skip や合格化はない。

identity の必須キーは `source_tree_sha256`, `artifact_manifest_sha256`, `configure_sha256`, `fixture_manifest_sha256`, `environment_sha256` (各64文字小文字 hex)。receipt は `plan_key` と整数 `exit_code` を持ち、主統合が実ログの所在/ハッシュ、選定名、日時も同じ receipt に保持する。plan_key は inventory/identity/選定名/分類規則バージョンに依存する。

policy version 2 では、過去 receipt の終了コードが 0 でも `executed: true`、空でない正確な `selected` 配列、`suite_result: "PASS"` がなければ結果は `NOT_PROVEN`。空選択を PASS にしない。非ゼロ終了は旧形式でも `FAIL` のまま保持し、入力差があれば `DIFFERENT_INPUT` を併記する。これらは記録された主張の比較で、ログの真正性を検証する機構ではない。

## dev_check の実行証跡 (2026-10-27)

`python3 -X utf8 -B scripts/dev_check.py test` は従来のログ・終了コード・要約に加え、`.receipt.json` を保存する。source は `git ls-files -z --cached --others --exclude-standard` の各パスについて実際の作業ファイルの SHA256 を実行前後に記録する。未コミットの内容と新しい非 ignored ファイルも対象になる。削除は `absent`、読み取り不能や Git 不在は不完全と明記する。ignored 入力や外部依存はこの source manifest の対象外。

configuration は `build.bat`、`CMakeLists.txt`、`CMakePresets.json` を必須入力とし、任意の `CMakeUserPresets.json` と `build/web-ui-release/CMakeCache.txt` も実行前後に記録する。任意入力の不在は `absent`、必須入力の不在は不完全として区別する。初回 configure で cache が生成された場合も前後差として表示する。

成果物は `--artifact-input build/web-ui-release/bin/metroplex.exe` のようにファイルを明示指定する。オプションは繰り返せる。指定されたパスだけを実行後に記録し、未指定または欠落した成果物一覧を完全とは扱わない。全 executable、DLL、資産、fixture、toolchain、環境の収集は行わず、`reuse_proof` は常に false。この receipt を planner の五つの identity digest と同一視しない。

`command_result` は元コマンドの終了コード、`suite_result` は別に記録する。test の非ゼロ終了は `FAIL`、0 終了でも正の件数の全 CTest 完了行と進捗が揃わない場合、source/configuration の前後差または不完全がある場合は `NOT_PROVEN`。build の suite は `NOT_RUN`。元コマンドの終了コードは変更しない。前後のハッシュは実行途中の変更と巻き戻しを完全には検出できないため、同じ checkout で並行編集・ビルドをしない。ログにも SHA256 を保存するが、これだけで完全な実行入力の一致や再利用を証明しない。

CTest の `Skipped`、`Not Run`、`Disabled` 等の未実行表示をログ要約に数え、0 終了と 100% 表示があっても suite を `NOT_PROVEN` とする。symlink はリンク先の名前だけでは参照先の内容を証明できないため、dangling link を含め manifest を不完全とする。これらの場合も非ゼロ終了の `FAIL` は保持する。

## 初回 T01 で参照した過去 full の負の結果 (履歴)

初回 T01 は既存 `docs/roadmap/evidence/private-paid-procurement.json` の `completeCTest` と `g01-growth-blocker.json` を参照した。元の full は **278 完了 / 221 PASS / 57 FAIL**。次の分類は当時の原因注記であり、現在の回帰の断定でも、元の PASS 数への加算でもない。

| 排他的分類 | 件数 | 扱い |
| --- | ---: | --- |
| oldArtifactAlsoFails | 50 | 旧実行成果物でも失敗。ただし旧成果物から dirty source への完全な build provenance は未証明 |
| environmentRecovered | 3 | catalog / payload / playable-city night capture。補正後の個別 PASS は元 full FAIL を変更しない |
| oldAndNewStartupFailure | 2 | Shinkyo / Hachiyo。大都市起動の合格は未成立 |
| introducedFixtureMismatchRepaired | 1 | direct_construction。歴史的 fixture 修正と個別再検証を別 receipt として保持 |
| unresolvedAfterEnvironmentCorrection | 1 | `metroplex_tests`。cwd 修正後も 300 秒 timeout、未解決 |

関連テストと本体 QA は別記録。初回候補は新たな full PASS、全体受入、10K 到達、厳密継続一致を主張していなかった。現在の planner も baseline 分類で除外リストを作らない。

## 現在の軽量検証

初回 T01 は 3 ファイルの候補 patch として作成されたが、現在は導入済み。候補 patch の再適用は不要。

```powershell
python3 -B tests/test_plan_tests.py
python3 -B tests/dev_log_summary_tests.py
```

planner の Python unit は人工 inventory と receipt に対する選定・空選択・件数差・正規表現・失敗保持・source/configuration 入力差を検証する。dev-log unit は偽の build 実行と一時 Git repo を使い、dirty/new ファイルの検出、ignored 入力の除外、不明・空・変更中の結果を PASS にしないことを検証する。本体テストは実行しない。この軽量検証は CMake 再構成、実機/GPU、build/full test の証明を代替しない。

## 実行要件の明示分類 (2026-10-27)

`cmake/MetroplexTestRequirements.cmake` は、登録名ごとのレビュー済み実行要件を保持する。各行のコメントは検査入口のソースを指す。CPU のメッシュ生成・画像ラスタライズと、DX12 デバイスを起動するテストを区別し、Windows ウィンドウ、WebView2、外部ネイティブランタイム、資産、ファイル入出力もラベルに記録する。CPU は高速・資産不要・クロスプラットフォームという意味ではない。既存のコマンド、fixture、TIMEOUT、RUN_SERIAL は変更しない。

ルート構成に未分類テストが追加された場合は configure が失敗する。新しい入口を確認して明示登録する必要があり、未指定テストを自動で CPU 扱いしない。構成で無効なテストの登録は適用されない。`metroplex-test-metadata.txt` が現在構成の一覧を示す。

policy version 3 は従来の失敗保持に加え、`desktop`、`webview2`、`native-runtime` を slow 側へ分ける。未設定・無制限の TIMEOUT を fast と推測しない。実行要件の分類と、実測時間に基づく将来の制限値設定は別に扱う。

## UI起動の補助検証

UIビルド後、`python3 -X utf8 tests/web_ui_startup_tests.py --bundle-dir build/web-ui-release/generated/web_ui/app` で、実際のHTMLと生成バンドルの起動順序、最初の権威スナップショット、F2の反復入力、優先描画画面の需要表示を確認できる。Chromium系ブラウザが必要で、`--browser` で実行ファイルを指定できる。専用の一時プロファイルとheadlessモードを使い、ブラウザやバンドルがない場合も失敗する。暗黙のブラウザ依存をCPU専用CTestへ追加しないため、明示実行する補助検証としている。実機WebView2/DX12の回帰や完全CTestの代替ではない。

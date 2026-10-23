# T01: テスト反復の三層化候補

> 三層化plannerの使用条件と制約を引き継いだ資料。件数・基準SHA・「未実行」は下記の調査時点の記録。日常の実行手順は [開発手順](DEVELOPER_PLAYBOOK.md)、現在の登録は `CMakeLists.txt` を確認する。

基準 branch: `codex/systems-visibility-review`

基準 HEAD: `f3b5691ffa7230b5669a00145e42c0cc8773cdae` (2026-10-20 読み取り時)。共有 checkout は多くの未コミット変更を含むため、この SHA 単独を実行入力の一致証拠には使わない。

追加対象は `scripts/test_plan.py`, `tests/test_plan_tests.py`, 本書だけ。CMake、main、save、economy、本体の既存 runner は変更しない。候補は専用 workspace の `isolated/` にだけ作成した。共有 checkout/index/runtime/save の更新、commit/push/deploy は行っていない。

## 既存経路と今回の観測

- `build.bat test` は `web-ui-release` configure、全 target build、`verify_web_ui.py`、全 CTest。必須チェックとして保持する。
- `verify_head.bat quick` も上記全経路と 50K state probe を実施する。`visual` は画像、`full` は 50K benchmark を追加する。名称の quick は CPU 単体テストの意味ではない。
- `scripts/dev_check.py test` は必須経路のログと終了コードを保存する既存入口。今回これを呼んでいない。
- `CMakePresets.json` の test preset は dev/release のみ。必須経路は明示的に web-ui-release を使う。
- 共有 build の `CTestTestfile.cmake` は 2026-10-16 の **262 件**。同ディレクトリの LastTest.log は一部再実行の記録で、全 suite の最新状態ではない。既存 CTest JSON (2026-10-14、262 件) を planner の実データ dry-run に再利用した。
- 現在の CMake ソース末尾には bounded CPU の `blocked_redevelopment`, `clearance_cache`, `roads_zones_gate`, `economy_bootstrap`, `land_use_completed_capacity` が登録されている (各 TIMEOUT 30/30/10/30/15 秒)。`terrain_lod_extent` は CPU でも 120 秒。古い 262 件 JSON にはこれらがなく、fast が空になる。**空を成功テストとせず exit 2 にする**。
- LABELS は dx12/graphics/economy/save/long/performance 等が混在し、ラベル無しも多い。graphics は CPU geometry テストも含むため GPU とは断定しない。未分類は related に残し、手動確認を必要とする。

## 三層の選択

planner は標準ライブラリだけを使用し、JSON を読み、標準出力に計画を書く。subprocess、build、CTest、GPU、save 書き込み機能は持たない。出力成功は **PLAN_ONLY** であり、`suite_result` は常に **NOT_RUN**。

| 層 | 選定規則 | 用途 |
| --- | --- | --- |
| fast | 明示 `cpu` ラベル、正の TIMEOUT <=30 秒、slow 規則に該当しない | 小変更の反復。時間は上限メタデータで、実測速度の保証ではない |
| related | `--match` に合う fast と未分類テスト。slow は `deferred_slow` へ表示 | 複数の変更をまとめた関連検証。未分類の command/fixture/環境は実行前に確認 |
| slow | dx12/gpu/long/performance/fresh-process/startup/city/e2e ラベル、TIMEOUT >60 秒、または fixture/capture/benchmark/大都市/core 等の名前 | GPU、大都市、既知の重い core 等の別枠。全ての必須チェックを含むわけではない |

三層の `groups` は全登録を重複なく保持する。新規/不明テストは消えない。related 実行で slow が保留されても related が全体合格を意味することはない。fast と related の選定は重複し得るため、まとめて検証するときは選定名の和集合を一度だけ実行する。

```powershell
# 以下は主統合が後で、既存の最新 inventory を指定して使う計画作成コマンド。
python -B scripts/test_plan.py fast --inventory <inventory.json> --expected-count <現在の登録数>
python -B scripts/test_plan.py related --inventory <inventory.json> --expected-count <現在の登録数> --match 'economy|private|procurement|construction_goods|land_use_completed|finance|growth|population_demography|save'
python -B scripts/test_plan.py slow --inventory <inventory.json> --expected-count <現在の登録数>
```

住宅優先配分の関連範囲は上の名前/ラベルパターンに、新しく統合される住宅配分テスト名を明示追加する。名前だけで依存関係の網羅は保証しない。save 不変条件、資金/ledger/stock/供給、建物 capacity、人口/growth を関連範囲として確認する。広い core と大都市 save/再開/起動が `deferred_slow` に出ることをレビューする。

## 同じ入力の重複 build / full CTest を避ける手順

1. 主統合が変更群を一つの isolated source に集約する。共有 checkout から build/runtime/save を直接流用して実行しない。コピーした generated CTest は絶対パスが共有 repo を指すので **実行禁止**。
2. 既存の build receipt と実行 receipt を先に読む。commit SHA に加え未コミット差分を含む source tree manifest、全対象 executable/DLL/assets の artifact manifest、CMakeCache/toolchain/構成、fixture/save コピー、環境 (cwd、PATH/runtime、GPU/driver、引数等) の SHA256 を照合する。ログ/一時出力は manifest から分離する。欠落や不一致なら同じ入力と断定しない。
3. 同じ入力・同じ選定名の既存 receipt があるなら、終了コードとログを再利用して重複実行を止める。既存 FAIL は FAIL のまま。修正前結果や関連テスト結果で full の合格を代替しない。build 後 source が変わったら旧バイナリを検証済みと扱わない。
4. 新たな build が必要な場合だけ、主統合が mandatory web-ui-release 全 target と Web UI 検証を一度実施し、receipt を保存する。今回候補作成では一切実施していない。
5. 最新の構成に対応する既存 CTest JSON がなければ、主統合が後で **isolated build** に対して `ctest --test-dir <isolated-build> -C Release --show-only=json-v1` のメタデータだけを保存する。この T01 では CTest 自体を起動していない。`--expected-count` に既知の現在数を与える。278 は過去 full 数であり永久固定値ではない。
6. 最新 inventory を目視確認して planner を使う。実行する場合は主統合が出力 JSON の `selected` と `deferred_slow` をレビューし、空でないことを確認する。`ctest --test-dir <isolated-build> -C Release --output-on-failure --no-tests=error -R <ctest_name_regex>` に引数値として渡す。元の command/cwd/fixture/timeout を変更しない。並列化や timeout 緩和、除外による成功化はしない。
7. full suite が必要な最終統合点では全件を一度実施し、必須 build/Web UI receipt と結び付ける。既存 `build.bat test` は従来どおり完全経路。重複を避けるため、その直前に同じ build/full test を別入口で起動しない。既存の完全 receipt を使う場合も全 mandatory checks が同一入力を対象とすることを確認する。

planner の任意 `--identity identity.json --receipt receipt.json` は、上の五つの SHA256 manifest digest を指定した時だけ、計画 key が同じか比較する補助。manifest 自体の生成や正当性の検証を自動化していないため、証拠の確認は主統合が行う。異なる入力の receipt は `DIFFERENT_INPUT`、同じ入力の非ゼロ終了は `SAME_INPUT_RECORDED` / `FAIL` と明記する。自動 skip や合格化はない。

identity の必須キーは `source_tree_sha256`, `artifact_manifest_sha256`, `configure_sha256`, `fixture_manifest_sha256`, `environment_sha256` (各64文字小文字 hex)。receipt は `plan_key` と整数 `exit_code` を持ち、主統合が実ログの所在/ハッシュ、選定名、日時も同じ receipt に保持する。plan_key は inventory/identity/選定名/分類規則バージョンに依存する。

## 過去 full の負の結果を保持

既存 `docs/roadmap/evidence/private-paid-procurement.json` の `completeCTest` と `g01-growth-blocker.json` を今回読み取り、証拠を再利用した。元の full は **278 完了 / 221 PASS / 57 FAIL**。次の分類は原因注記であり、今回回帰の断定でも、元の PASS 数への加算でもない。

| 排他的分類 | 件数 | 扱い |
| --- | ---: | --- |
| oldArtifactAlsoFails | 50 | 旧実行成果物でも失敗。ただし旧成果物から dirty source への完全な build provenance は未証明 |
| environmentRecovered | 3 | catalog / payload / playable-city night capture。補正後の個別 PASS は元 full FAIL を変更しない |
| oldAndNewStartupFailure | 2 | Shinkyo / Hachiyo。大都市起動の合格は未成立 |
| introducedFixtureMismatchRepaired | 1 | direct_construction。歴史的 fixture 修正と個別再検証を別 receipt として保持 |
| unresolvedAfterEnvironmentCorrection | 1 | `metroplex_tests`。cwd 修正後も 300 秒 timeout、未解決 |

関連テストと本体 QA は別記録。現時点の経済変更について新たな full PASS、全体受入、10K 到達、厳密継続一致は本候補から主張しない。今回の runner は baseline 分類で除外リストを作らない。

## 導入と軽量検証

主統合だけが対象 source に候補 patch を適用する。最初に `git apply --check <T01-candidate.patch>`、次に `git apply <T01-candidate.patch>`。3 ファイルの追加だけなので CMake の同時編集と競合しない。既に同名ファイルが存在すれば停止してレビューする。commit/push/deploy は主統合の範囲。

```powershell
python -B tests/test_plan_tests.py
```

この Python unit は人工 inventory と receipt に対する選定・空選択・件数差・正規表現・失敗保持・入力一致判定のみを検証する。本体テストを実行しない。古い実 inventory の dry-run は related/slow を計画し、fast の空と 262 対 278 の不一致を正しく拒否することを確認した。最新 source の CMake 再構成、実機/GPU、build/full test の検証は今回の許可範囲外で未実施。

# 建設ヒッチ H4（2026-11-06、実装・未受入）

基準 HEAD `88970af9`、`perf/hitch-plan-stage1`。実機シナリオは実行していない。作業前の `docs/task.md` 差分と、作業中に現れた他の文書差分には触れていない。

## 実機ログの基準

`out/construction-hitch-workers/h2b-deferred` の CSV と同一runのログを照合。閾値は5 ms。入れ子の時間は合算しない。

| frame / 操作 | frame / pre-sim | 内訳 |
| --- | --- | --- |
| 298 / 整地 | 139.328 / 127.460 ms | brush 113.628、うち mutation 110.811、ensure 94.592（生成84.830・ページ一覧公開9.438）、検証2.760 ms。別区間のoverview準備8.544 ms、残り約5.287 ms。描画再構築はdeferred |
| 910 / 道路格子 | 78.836 / 40.263 ms | road-grid-build 35.1（うち区画形成21.031）、prepare-draw 28.670（road-geometry 10.8）、resource creation 13.803 ms |
| 5346 / 地上4本 | 110.288 / 93.066 ms | rail-commit 75.6、うち parcel-formation 59.3（formation 20.875・parcels 0.088・visual 37.363）、building-render-refresh 37.1（wind 8.4・construction request 27.5）、request内dispatch 23.398 ms |
| 6056 / 地下2本 | 57.696 / 41.511 ms | rail-commit 33.9、parcel-formation 29.1（formation 26.349・parcels 0.102・visual 1.499）ms |

地上4本の BuildScript begin→exec はログ時刻差81.385 msで、`Hitch: rail-commit` の75.6 msとは範囲が異なる。rail-commitのparcel以外の残りは約16.3 msで、各 `history-snapshot` は5 ms以上のログがない。構成別時間はこのrunでは不明。整地後の `terrain-water-publish` は12.0 msで、今回H3は変更しない。

## 変更と単体比較

- 施設・風車の再生成キーを、地形全体から施設の回転敷地と周辺サンプルを含むページ集合へ絞る。地形設定と編集済みページの内容を含み、退避ページも参照する。画面全体のrevisionと本体・敷地・風車の既存公開境界は維持。無効または巨大な範囲は従来の全地形キーへ戻す。
- 区画形成内の線路判定では、毎候補・毎線路で端点を全ノードから線形検索していた。1回の形成に限って端点を解決し、元の線路順・有効条件・1.70 m判定・駅/車庫判定を維持する。形成結果や全区画再構築は変えない。
- 性能runに `Rail commit phases`、`History snapshot phases`、`Construction facility preparation` を追加。医療圧力・civic更新、キャプチャ順、同期状態確定は変えない。

Ryzen 9 3900X、web-ui-release相当、複製セーブ由来。区画は前後3組を交互順で実行し各組7回、合計21回の中央値。道路格子をCPU上で再構成し、6,211セル・48道路・849線路・144 chunk。水域なしであり実フレームではない。変更前後の候補全フィールド・形成メトリクスはバイト一致。施設は単一プロセス内7回の中央値。

| 計測 | 前 | 後 |
| --- | ---: | ---: |
| 区画形成・道路検索キャッシュ無 | 20.203 ms | 5.233 ms |
| 区画形成・道路検索キャッシュ有 | 18.398 ms | 3.104 ms |
| 施設11件、遠方整地後の全件生成 / 局所キー確認 | 23.456 ms | 0.0112 ms |

施設比較は一時CPUコードの生成処理対キー確認であり、実アプリの施設タイル再利用や風車の著作モデルを含むフレームA/Bではない。遠方整地後は11件すべて局所キーが同じで、通常施設メッシュの頂点・属性・indices等は再生成結果と一致。敷地内変更・負座標境界・直接変更通知・退避・Undo/Redo・保存復元は `terrain_footprint_tests` で確認。線路除去・保存状態復元前後の区画一致は `core_simulation_tests` で確認。生値・一時コードは `out/h4-hitch/`。

## 検証と残り

`build.bat build` と `build.bat test-related rail`、`terrain`、`save` はすべて Ninja の `Re-checking globbed directories...` から進まず中断。buildは中断後に成功表示が出たが、通常のmetroplex.exeは12:35のまま更新されておらず、成功とは扱わない。web-ui-releaseの設定・既存ライブラリと個別コンパイルした変更objectで対象を再リンクし、rail 11/11、terrain 10/10、save 11/11、facility 2/2、construction 2/2 成功。エンジン非依存3件は構成済みexe。追加の `core_simulation_tests`、building base/snapshot/detail/fallback、既存 utility/civic facility、`metroplex_tests --terrain-edit-only` と `git diff --check` は成功。coreテストを最初にリポジトリ直下で実行した際はassetの相対パスが合わず失敗し、規定のbuildディレクトリでの再実行は成功した。

アプリ本体は同構成で個別コンパイル・リンクし `build/web-ui-release/bin/metroplex-h4-diagnostic.exe` を作成した。既存ライブラリ・build identity objectも使用する診断用で、正式な製品ビルドの代替とは限らない。実機の歴史Undo/Redo・保存・建物とGPUの一括公開、表示完了遅延、今回の実フレーム改善は未確認。

局所キーは既存の全地形キーと同じ可変ページ通知契約を前提とし、保持した可変参照からの書換え後には通知が必要。線路の端点一覧は形成ごとにノード数・線路数に比例する一時メモリを使うため、候補がごく少ない大規模都市では追加費用になり得る。

次に同条件の実機runで新ログとCSVを比較する。整地の新規ページ生成84.830 msを非同期化するには世代検証・原子的公開・建設/保存の隔離が必要。施設近傍の編集では再生成が残り、ワーカー化にはstale取消と公開の世代整合が必要。道路検索キャッシュ再利用は本CPU条件で約2 msの差に留まり見送り。道路描画10.8 msと資源作成13.803 msは別途計測し、必要なら分割を検討する。

```powershell
.\build.bat build
$scenario = (Resolve-Path 'out/construction-hitch-workers/scenario.txt').Path
$save = (Resolve-Path 'out/construction-hitch-workers/user-city.mplxsave').Path
python3 -I out/construction-hitch-workers/runner.py --exe build/web-ui-release/bin/metroplex.exe --output out/construction-hitch-workers/h4-check-1 --city-source "$save" --seconds 100 --performance-only "--extra=--perf-build-script=$scenario" --extra=--hitch-threshold-ms=5
cmake --build build/web-ui-release --config Release --target metroplex_dx12_authored_tiles_smoke
ctest --test-dir build/web-ui-release -C Release -R '^(metroplex_utility_distribution_live|metroplex_dx12_authored_tiles_smoke)$' --output-on-failure
```

出力先を変えた複数回のrunでframe/pre-sim・rail-commit・formation・wind・facility準備・履歴内訳・公開遅延を既存基準と比較し、施設付近の整地、撤去、Undo/Redo、保存→読込も確認する。通常ビルドが停滞する場合のみ上記の `--exe` を診断exeへ変え、正式ビルド未完了を明記する。CTestは通常の製品exeを使うため、正式ビルドが完了するまでは現行変更の統合検証として扱わない。


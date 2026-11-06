# H2 地形編集のCPU計測と変更（2026-11-06）

対象: perf/hitch-plan-stage1、基準HEAD 3365722b。H1実機ログの整地（frame 269）は frame 810.778 ms、pre-sim 748.912 ms、405ページ・386,269サンプル、mutation 443.838 ms。これは out/construction-hitch-workers/h1/stdout.log の値であり、計画書の別runにある412.987 msとは区別する。今回の変更後の実機シナリオは実行していない。

CPU単体計測は Ryzen 9 3900X、web-ui-release 相当のMSVC Release設定。Flat、解像度33、間隔0.5 m、中心(1000,1000)、Level 10 m、constant falloff。常駐ケースは事前に625ページ、非常駐は0ページ。半径170 mではどちらも405ページ・386,269サンプル。各条件を連続3回実行した中央値で、順序交互化なし。実地形生成や他のフレーム処理は含まない。

| 操作 | 半径 | 常駐 前→後 (ms) | 非常駐 前→後 (ms) |
| --- | ---: | ---: | ---: |
| brush全体 | 4 m | 0.069→0.015 | 0.088→0.026 |
| brush全体 | 170 m | 253.445→17.107 | 246.717→26.174 |
| Undo | 170 m | 3.665→4.319 | 2.926→3.467 |
| Redo | 170 m | 3.632→4.136 | 2.993→3.787 |

区間計測（同条件・3回中央値、ms）は関数内に一時的な時計を置いた別実行であり、サンプルごとの時計呼び出しで上表より時間が増える。下記は重複を含む内訳で、合計してはいけない。ensure はread/writeにも含まれ、元実装の一部のページ属性設定・最終集約での解決は含まない。delta構築時間のsortは内数。変更後はサンプルのdelta構築がjournal列挙中へ移るため、delta列の変更後は最終集約だけ。

| brush区間 | 常駐 前→後 | 非常駐 前→後 |
| --- | ---: | ---: |
| 全体（計測付き） | 324.150→51.392 | 329.507→59.483 |
| 読取・所有先解決 | 55.302→12.360 | 63.259→20.565 |
| ensure_resident（主ループ） | 42.742→0.018 | 51.600→8.828 |
| うち新規ページ確保 | 0→0 | 8.734→8.828 |
| journal挿入・変更列挙 | 77.814→10.234 | 77.047→9.818 |
| 実書換え・属性設定 | 42.992→0.444 | 43.329→0.416 |
| ページvalidate | 0.944→0.997 | 0.972→0.953 |
| 境界比較 | 0.155→0.113 | 0.154→0.093 |
| delta構築・集約 | 41.650→0.025 | 42.105→0.021 |
| うちソート | 11.677→0.009 | 11.652→0.009 |
| 一時journal等の破棄 | 26.386→0.004 | 26.819→0.004 |

常駐大ブラシのUndoの計測付き中央値は3.436→4.418 ms。事前検査0.493→0.218、実適用0.263→0.967、全常駐ページのvalidate 1.313→1.332、境界比較0.191→0.228、結果deltaコピー1.163→1.411、破棄0→0.175 ms。実適用の増加は、壊れた外部deltaでも実際の直前値を戻すための退避を含む。一時退避には変更サンプルあたりfloat 1個とページごとの配列管理が必要。データのあるページ数が異なるため、常駐と非常駐のUndo時間は直接比較しない。

原因はUndoだけではなく、サンプル単位ハッシュjournal、繰り返すページ解決、書戻しの再検索、deltaへの再集約・ソート、journal破棄の複合。実装は所有先を最大4件の固定配列で列挙し、ページを一度解決、ページ別連続deltaに走査順で記録し、旧面を全点読み終えてから適用する。ページの差分は添字順のためサンプル別ソートは不要。巨大なページ範囲ではページ索引を疎なmapに切り替える。既存のページ・境界検証は維持する。

brush失敗時は高さ・version・dirty/editedを戻し、新たに常駐したページを解放する。deltaも、範囲検査失敗時の新規常駐ページと、境界検証失敗時の実際の直前値・属性を戻す。従来、破損deltaは指定された逆値へ戻し、新規常駐ページを残す場合があったため、この異常系は修正した。ページ生成と解放によるrender revisionの進行は従来どおり。容量予約が変わるため、実メモリ容量を示す rollback_bytes は以前と同値とは限らず、delta適用時の一時退避は含まない。検証失敗・範囲不正以外の確保失敗などのC++例外に対する強い例外保証は、従来どおり設けていない。

変更前後の一時CPU比較では、全7操作・3 falloff・解像度2/3/5/33・負座標・傾斜端制限・重複dab・Undo/Redoと失敗を含む地形の高さ、常駐/保存ページ属性、cut/fill、変更ページとdeltaをシリアライズし、バイト一致した。時間と容量は比較対象外。常設terrain_edit_testsには境界4所有、重複dab、旧面を使うSmooth、保存済みページを含む失敗rollback、変更なし時の新規ページ解放、破損deltaの順逆rollbackを追加した。

検証: build.bat test-related terrain と save は両方ともNinja依存確認後に進まず停止。選択対象を同じRelease構成で個別コンパイル/再リンクし、CTest terrain 10/10、save 11/11、metroplex_tests --terrain-edit-only 成功。git diff --check 成功。計測コードとログは out/terrain-h2/ のみ。

残り: CPU単体でも17.1/26.2 msを連続占有し、他のフレーム処理を加える余裕はない。実機の現在値は未確認。H2-4の実装には不変入力での計画、ページ世代の再検査、全ページの原子的公開、編集中の建設判定・保存隔離、キャンセルとstale再計画が必要であり、現在の可変ページAPIと呼出し元に及ぶため今回は実装しない。実機結果を確認したうえで、ページ集合を世代付きで交換できる公開境界を設計する。


## H2 続き: 実セーブ由来の地形と描画更新（2026-11-06）

対象 HEAD `9c48a60e`。既存 H2 実機 run の frame 279 は 513.607 ms、pre-sim 459.026 ms、terrain upload 43.043 ms。`BuildScript` begin→exec は 438.348 ms、うち mutation 236.765 ms、405ページ・386,269サンプル。ログ上、残り 201.583 ms は mutation 以外全体であり、描画生成と断定できる内訳は残っていない。

`out/construction-hitch-workers/user-city.mplxsave` を `out/terrain-h2-followup/user-city.mplxsave` に複製して CPU で復元した。保存データの設定は Coastal・生成器 V20・seed 5719875898026042874・解像度33・間隔0.5 m・保存済み編集36ページ。整地は同じ `terrain_level 1000 1000 170 10`。カメラ近傍は実行時ストリーミング状態をセーブから厳密に復元できないため、(0,0) 周辺25ページと、記録済みカメラ (5.5,4) 周辺289ページの二条件を試した。どちらも整地対象405ページは新規生成、36保存ページは退避状態。全対象625ページを事前常駐した対照も測った。Ryzen 9 3900X、web-ui-release 相当 MSVC Release、各条件連続3回の中央値、前後の順序交互化なし。生成・公開の計測はページ単位の時計であり、ensure 内の部分区間なので合算しない。

| 初期条件・区間 | 変更前 ms | 変更後 ms |
| --- | ---: | ---: |
| 25ページ、brush全体 | 240.394 | 107.110 |
| 25ページ、mutation | 237.254 | 104.283 |
| 25ページ、ensure（内数: 生成 / ページ一覧公開） | 220.834 (217.399 / 3.323) | 87.843 (84.352 / 3.330) |
| 25ページ、検証 | 3.153 | 2.844 |
| 289ページ、brush全体 | 235.747 | 112.726 |
| 289ページ、mutation | 233.052 | 109.977 |
| 289ページ、ensure（内数: 生成 / ページ一覧公開） | 216.512 (207.276 / 9.125) | 93.396 (84.329 / 8.957) |
| 289ページ、検証 | 2.658 | 2.701 |
| 625ページ、対象常駐のbrush全体 | 19.123 | 19.035 |

新規ページ生成では同一サンプルの日本海岸レシピを、高さと景観属性のため二度評価していた。V19/V20 では結果を共有し、さらに同じ行の海岸線・砂浜幅を再利用する。レシピ高さは常に生成値で、正の境界の属性が編集済み隣接ページを参照する場合は従来どおりその編集を反映する。常駐済み・保存済みページの復元と他の生成器の経路は変えない。

mutation 外を CPU で近似した。実セーブ、カメラ高さ145 mの step=4・tile=4、水文/水を事前構築し、カメラ周辺289ページ・整地対象405ページを生成した状態で、旧来の `synchronize(...,8)` は 192.644 ms、対象収集は 0.317 ms、8タイル新規生成だった（3回中央値）。25ページ初期条件では 201.518 ms、対象収集 0.222 ms。これは実機の残差に近く同期メッシュ生成が有力だが、実機での対象数・キャッシュ・水文は再現できていないため実測値の確定ではない。289ページ近似で新経路の pending集合挿入は 0.019 ms、以後のストリーミング 0.084 ms、同期計画とスナップショット準備 4.544 ms、発行チケット0だった。ワーカーによる描画完了・GPU転送とアプリ全フレームは含まない。

変更後、大きな編集（変更ページ数が従来の同期再構築上限8を超えるもの）の直後の表示メッシュを既存の非同期描画経路へ渡す。小さな dab と hydrology debug は即時の同期経路を維持する。地形の書換え、検証、編集履歴、建設・保存が参照する権威状態は同期確定のまま。描画ワーカーは現行の terrain revision・レイアウト・hydrology/water/cutout の署名で再計画し、古い ticket を拒否するため、一時的に以前の表示が残っても完了後は同期基準と一致する。水文公開時の `terrain_flush_finish` には既存の同期描画更新が残り、H2 実機ログでは 5.6 ms だったが、異なる常駐状態では再び大きくなる可能性がある。GPU転送43 msも今回の対象外。

結果比較: 実セーブの25ページ/289ページ/全対象常駐の整地、Undo、Redoについて、成功・費用・変更ページ・差分・高さ・version・dirty/edited・景観属性・保存状態を時刻/容量を除いてバイナリ比較し一致。さらに V19/V20、3 seed、2間隔、海・岸・内陸、編集済み隣接ページの常駐/退避、重複 dab、失敗時 rollback を含む一時比較も一致（生データとコードは `out/terrain-h2-followup/`）。常設テストには海岸の生成高さと編集済み隣接属性の区別、常駐/非常駐編集の差分・費用、重複 dab・Undo/Redo・失敗 rollback、および大編集後の描画 replan・stale 拒否・同期基準との最終一致を追加。一次改修の複数 owners、旧値一度だけ、検証、rollback の契約を維持。既存どおり確保失敗など C++ 例外に対する強い例外保証は設けていない。

検証: 指定の `build.bat test-related terrain` と `save` は双方 `[0/2] Re-checking globbed directories...` から進まず中断。web-ui-release と同じ /O2・/MT・/W4・/WX 設定で変更したエンジン、テスト、アプリ本体を個別コンパイルし、アプリ本体も個別リンク成功。対象テストを変更 object で個別リンクして terrain 10/10、save 11/11、`metroplex_tests --terrain-edit-only` 成功。エンジンを使わない選択テストは構成済み実行ファイルを使用した。実機シナリオ・GPU表示は未実行。通常の完全ビルドおよび両 test-related は実機側で再実行する。

個別リンクした実行ファイルは、既存の実行ファイルを上書きせず `build/web-ui-release/bin/metroplex-h2-followup.exe` に配置した。通常ビルドが同じ Ninja 停滞で進まない場合は、下記の `--exe` をこのファイルに変更できる。ただし既存ライブラリと build identity object を再利用した個別リンクであり、完全な増分ビルドの代替として無条件に扱わない。

実機で内訳を確定するため、同一修正後ビルドに `--perf-sync-terrain-edit-render` を追加すると perf build script 中のみ旧来の同期表示更新を選べるようにした。フラグなしが新経路。両方とも `Terrain brush profile`（brush/mutation/sampling/write/validation、ensure とその生成/公開、初期常駐/退避、refresh、結果破棄）と `Terrain visual profile`（deferred、reset/LOD/cutout/synchronize/target collection、タイル件数）を `BuildScript exec` の直後に出す。入れ子の時間は合算しない。下記を新しい出力ディレクトリで実行し、両 run のフレーム279相当とプロフィール、後続の `terrain-water-terrain-mesh`、アップロード、表示の追従を比較する。必要に応じ順序を交互にして各3回繰り返す。

```powershell
.\build.bat build
$scenario = (Resolve-Path 'out/construction-hitch-workers/scenario.txt').Path
$save = (Resolve-Path 'out/terrain-h2-followup/user-city.mplxsave').Path
python3 -I out/construction-hitch-workers/runner.py --exe build/web-ui-release/bin/metroplex.exe --output out/construction-hitch-workers/h2-followup-sync --city-source "$save" --seconds 100 --performance-only "--extra=--perf-build-script=$scenario" --extra=--hitch-threshold-ms=5 --extra=--perf-sync-terrain-edit-render
python3 -I out/construction-hitch-workers/runner.py --exe build/web-ui-release/bin/metroplex.exe --output out/construction-hitch-workers/h2-followup-deferred --city-source "$save" --seconds 100 --performance-only "--extra=--perf-build-script=$scenario" --extra=--hitch-threshold-ms=5
```

CPU 単体でも mutation が約110 ms連続する。実機で同期描画を除いてもフレーム占有が大きければ H2-4 を提案する。不変入力から計画を生成し、ページ世代の検査と原子的な確定、保存・建設からの途中状態隔離、キャンセル/stale 再計画を備える必要があり、今回は実装していない。

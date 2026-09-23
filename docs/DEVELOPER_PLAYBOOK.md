# Metroplex 開発者プレイブック

ビルド・テスト・撮影・性能調査・復旧・出荷前確認の実務手順。
確認日: 2026-09-23。
対象: Windows / PowerShell / C++20 / DirectX 12 / WebView2。
このファイルは作業の入口であり、実装や製品仕様の代替ではない。
コマンド例は原則としてリポジトリのルートで実行する。
例中の出力名は毎回変え、以前の成功成果物を再利用しない。

## 01. 最初に押さえる原則

- 受け入れビルドは必ず `web-ui-release`。
- Pythonを直接呼ぶときは必ず `python3`。
- 普段のビルドは `./build.bat build`。
- 変更を仕上げるときは `./build.bat test`。
- より広い検証は `./verify_head.bat quick`。
- `quick` という名前でも全CTestを実行するので短時間とは限らない。
- 実装の正本はコード、テスト登録の正本はCMakeLists.txt。
- 設計の入口はdocs/00_PROJECT.mdから04_RELEASE.md。
- go_to_release.mdは04_RELEASE.mdへの案内であり独立チェックリストではない。
- 日付付きレポートの合格は、その時点・その条件の証拠に限る。
- 古い設計書の件数、描画方式、上限を現在の実装と混同しない。
- 特に影のカスケード、車・人の描画、上限設定は後続変更がある。
- まず再現条件を固定し、それから原因を絞り込む。
- 「起動した」「テストが通った」「美しくなった」は別の判定。
- 出荷前の最低PC・初見プレイ・長時間確認を自動テストで代替しない。

## 02. 開発環境の確認

初回やPATH変更後に確認する。

~~~powershell
Get-Location
Get-Command cmake,ninja,python3,git,node,npm
python3 --version
cmake --version
./scripts/check_environment.ps1
~~~

- Windows SDK、MSVCのC++ツール、DXCを用意する。
- CMakePresets.jsonの最低CMakeバージョンは3.25。
- Ninjaを使う構成なので、Visual StudioのIDEだけを開いても十分とは限らない。
- build.batはclが無ければvswhere経由でVsDevCmdを探す。
- 普通のPowerShellでも、その自動セットアップが成功すればビルドできる。
- 手動CMake作業にはDeveloper PowerShellが分かりやすい。
- check_environment.ps1のPython確認には古いpy呼び出しが残っている。
- その表示だけで判断せず、python3を別途確認する。
- setup.ps1は環境確認の入口であり、万能な自動インストーラではない。

## 03. ソースと生成物の場所

|場所|用途|
|---|---|
|engine/app|起動、都市フィクスチャ、メインループ|
|engine/game|現行のゲームセッション・ルール|
|engine/graphics|描画データ生成、LOD、可視性、非同期処理|
|engine/graphics/dx12|GPUリソースとDX12描画|
|engine/platform/windows|Win32、WebView2など|
|engine/terrain|地形、水域、生成・編集データ|
|shaders|HLSLと共有描画契約|
|tests|C++などの回帰テスト|
|workplace/ui/src|React製HUDのソース|
|workplace/runtime.js|ネイティブ連携を含むWeb実行コード|
|assets_source|ランタイム資産の入力|
|tools|コンパイラ、プローブ、ベンチマーク|
|scripts|起動、計測、撮影、パッケージ用の入口|
|build/web-ui-release/bin|受け入れexeとステージ済み資産|
|out|ログ、測定結果、キャプチャなどの生成物|

game/直下の予約ディレクトリに本番ロジックを追加しない。

## 04. 日常ビルドの基本

~~~powershell
./build.bat build
if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
~~~

- 引数なしのbuild.batもbuildと同じ。
- configure、全ターゲットのbuild、ステージ済みWeb UI検証まで実行する。
- 成功時はweb-ui-release build passedという完了メッセージを確認する。
- コンパイルだけ成功しても、後段のWeb UI検証が失敗する場合がある。
- C++だけでなくUIやシェーダを変更した後にもこの入口を使う。
- exeだけを別フォルダへコピーして動作判定しない。
- shaders、assets、web_uiなど実行ファイル横のデータも必要。
- 実行中のexeがリンクを妨げたら、まず対象PIDとexeのパスを確認する。
- 別の開発者やプレイヤーのプロセスを名前だけで一括終了しない。
- Debugで動いたことをReleaseの受け入れ結果に置き換えない。
- 初回は依存取得やUI依存の準備が発生するので増分ビルドより遅い。
- 失敗時は最初のエラーを直し、末尾のninja停止だけを原因扱いしない。

## 05. ビルドの落とし穴とログ

Codexなどへ結果を返す場合は、全文をPC側へ保存して要約だけ返す入口を使える。内部では同じ `build.bat` を実行するので、必須のweb-ui-release、Web UI検証、全CTestを省略しない。

~~~powershell
python3 scripts/dev_check.py build
python3 scripts/dev_check.py test
~~~

- 開始時はログのパス、終了時は終了コード・試験件数・最初のエラー周辺だけをJSONで返す。プロセスの終了コードはそのまま引き継ぐ。
- 全文は毎回一意の `out/dev-check/*.log` に保存し、終了コードを `.log.exit.json`、要約を `.log.summary.json` に保存する。前回のログを上書きしない。
- 途中経過は `python3 scripts/summarize_dev_log.py <開始時に返ったlogのパス>`。終了コードの記録がないログは `unrecorded` と表示し、成功に見える末尾だけで合格扱いしない。
- エラー周辺は最初の該当箇所の前3行・後5行、各行300文字まで。さらに調べる場合だけ、表示された行番号の周辺を元ログから限定して読む。
- 通常の進捗確認でログ全体、巨大なコマンド行、全profile配下のパス一覧を転送しない。検索は対象ファイルを絞り、件数や合計サイズはPC側で集計して返す。
- `max_output_tokens` で全文の末尾を切るだけでは、必要なエラーが欠落しうる。先にローカルで要約・絞り込みを行う。
- この入口も同じビルドツリーを使う。同時に別のビルド・GPU検証を開始しない。

手動でログを保存する場合:

~~~powershell
New-Item -ItemType Directory -Force out | Out-Null
./build.bat build *> out/dev-build-01.log
$buildExit = $LASTEXITCODE
Get-Content out/dev-build-01.log -Tail 40
if ($buildExit -ne 0) { throw "Build failed: $buildExit" }
~~~

- CMakeのbuild presetは対象が限定されている。
- `cmake --build --preset web-ui-release` だけでは全テストexeを保証しない。
- 全ターゲットを更新するbuild.batを最終確認に使う。
- 同じビルドツリーに複数のビルドを同時実行しない。
- 子エージェントがいる場合もビルド担当は一人に決める。
- `./build.bat clean` は構成済みターゲットをcleanする。
- `./build.bat rebuild` はconfigure後にcleanして全体を再ビルドする。
- cleanは通常の増分ビルドが壊れたときなど、理由がある場合に限る。
- build/全体を消すことと、ターゲットのcleanは別操作。
- ビルドログには使ったツリー、終了コード、検証結果を残す。
- PowerShellで外部コマンドが失敗しても必ず例外になるとは限らない。

## 06. テストに使うbatの選び方

|入口|実際に行うこと|
|---|---|
|./build.bat test|全ビルド、Web UI検証、全CTest|
|./verify_head.bat quick|上記に加えて50Kの状態プローブ|
|./verify_head.bat visual|quickに建物の固定視点撮影を追加|
|./verify_head.bat full|visualに50K定常・建設集中ベンチを追加|
|./scripts/benchmark_city_50000.bat --no-pause|既存exeで50Kの2条件を計測|
|./scripts/benchmark_city_200000.bat --no-pause|既存exeで200Kを計測・検証|

- ベンチ用batは、基本的に先にビルド済みであることが前提。
- `--no-pause` は自動実行で入力待ちを残さないために付ける。
- verify_headの出力はout/verification/latest。
- latestは固定名なので、比較したい過去結果は先に別名で保管する。
- フルテストの実行時間を短い単体テストの時間から予想しない。
- 96件の全回帰が約814秒だった実測例がある。
- 件数・時間は固定契約ではなく、変更や環境によって増減する。
- テスト失敗を無視して次のパッケージ作成に進めない。
- ストア提出の承認とローカル検証成功は別物。

## 07. CTestで絞り込む

~~~powershell
ctest --test-dir build/web-ui-release -N
ctest --test-dir build/web-ui-release -N -R 'async_road_activity'
ctest --test-dir build/web-ui-release -C Release --output-on-failure -R '^metroplex_async_road_activity_tests$'
ctest --test-dir build/web-ui-release --output-on-failure --repeat until-fail:3 -R '^metroplex_async_road_activity_tests$'
~~~

- -Nは登録一覧を表示するだけでテストを実行しない。
- 先に-Nで一致件数を見れば、正規表現の書き間違いを発見できる。
- 一致テストがゼロのコマンドを「テスト成功」と報告しない。
- -Rは正規表現なので、完全一致には先頭・末尾アンカーを付ける。
- -Lでラベル選択もできるが、ラベルの実在を先に確認する。
- -j 4などの並列実行は独立したCPUテストで有効。
- RUN_SERIAL指定のある描画・起動テストを勝手に並列化しない。
- 同じGPUの性能測定と別の描画テストを同時に走らせない。
- create/loadの組には前提ファイルが必要なものがある。
- DEPENDSは実行順序の指定であり、選択されなかったcreateを必ず追加する機能ではない。
- 保存関連を絞るときはcreateとloadを両方選ぶ。

## 08. 変更箇所からテストを選ぶ

|変更対象|代表的なCTest名|
|---|---|
|車・人の生成と公開|metroplex_async_road_activity_tests|
|車・人のGPU描画|metroplex_dx12_actor_instances_smoke|
|基本DX12起動|metroplex_dx12_smoke|
|敷地の小物・舗装|metroplex_parcel_life_dressing_tests|
|人口都市の生成|metroplex_population_city_fixture_tests|
|Hachiyoの構成|metroplex_hachiyo_fixture_tests|
|樹木の非同期更新|metroplex_async_terrain_vegetation_tests|
|樹木の可視性|metroplex_vegetation_visibility_tests|
|樹木のGPU常駐・差分転送・画面サイズ変更|metroplex_dx12_vegetation_residency_smoke|
|地形の段階アップロード|metroplex_terrain_render_staging_tests|
|新規地形の生成条件・決定性|metroplex_terrain_blueprint_tests|
|地表の岩メッシュ・配置|metroplex_terrain_rocks_tests|
|地形と敷地|metroplex_terrain_footprint_tests|
|水域の読み込み|metroplex_water_streaming_tests|
|Webメッセージ契約|metroplex_web_message_contract_tests|
|セーブ復旧|metroplex_save_recovery_tests|
|80M起動|metroplex_hachiyo_loading_regression|
|起動キャンセル|metroplex_startup_cancel_regression|

名前は確認日時点の例。現在の一覧は毎回CTestで確かめる。

## 09. テストが失敗したとき

- まず対象名、終了コード、最初の失敗メッセージを保存する。
- build/web-ui-release/Testing/Temporary/LastTest.logも確認する。
- LastTestsFailed.logが前回の失敗を残している場合に注意する。
- 現在の実行ログと時刻を優先する。
- タイムアウト、assert、画像差分、GPU初期化失敗を分ける。
- フレーム時間の悪化をテスト環境の競合と実装退行に分ける。
- 不安定な失敗は同じ条件で複数回再実行する。
- 再実行で通っただけなら、原因が解明済みとは書かない。
- メッシュ差分には最初の頂点・位置・色・flags・materialを出す。
- 個数が一致していても幾何や材質が一致するとは限らない。
- キャッシュあり／なし、同期／非同期の参照一致を維持する。
- 単体テストのfixtureが本当に目的の経路を通っているか確認する。
- 例: 1台だけの車では1tick進むだけで車輪LODテンプレートのキーが変わる。
- キャッシュ共有を検証するなら同一時刻で再公開するケースも使う。
- 失敗を消すためだけに許容値や期待件数を緩めない。
- 修正したら関連テストを先に、その後で全回帰を実行する。

## 10. New Gameと都市フィクスチャ

~~~powershell
./build.bat run
./build.bat run 50000
./build.bat run 200000
./build.bat run 1000000
./build.bat run 10000000
~~~

- 引数なしは通常のNew Game経路を確認する入口。
- 人口指定は事前生成された決定論的な都市フィクスチャ。
- フィクスチャの人口や資金を自然成長の達成証拠に使わない。
- 建設・初回案内・資金繰りは新規都市で別途試験する。
- 50Kは小規模の見た目・建設回帰に使いやすい。
- 200Kは街区、建物、公共施設が混在した比較に使う。
- 1M・10Mはスケール増加時の確認に使う。
- 80Mはbuild.bat runの人口分岐に追加されていると仮定しない。
- Hachiyo専用の入口を次節のとおり使う。
- ショーケース引数を付けた起動を実績資格の検証に使わない。
- 通常プレイの設定・セーブに影響する起動は本人の作業として扱う。

## 11. Hachiyo 80Mの起動

~~~powershell
./scripts/play_hachiyo.bat
./scripts/play_hachiyo.bat -Build
./scripts/play_hachiyo.bat -View Region
./scripts/play_hachiyo.bat -View Minato
~~~

- play_hachiyo.batはhachiyo.ps1のPlayモードを呼ぶ。
- 通常のPlayは既存のweb-ui-release exeを再利用する。
- ソースを直した直後は先にbuild.bat build、または-Buildを使う。
- exeが無い場合は、SkipBuildを指定しなければビルドする。
- -SkipBuildと-Buildを同時指定するような曖昧な使い方を避ける。
- ViewはDowntown、Region、Nishihara、Higashihama、Kitamoriなど。
- Minato、Haruno、Aoba、Shiramineも選択肢にある。
- 引数の全選択肢はhachiyo.ps1のparamを確認する。
- Playはプレイヤー用の見えるウィンドウで起動する。
- PlayはPIDを表示して先に終了し、ゲーム本体は動き続ける。
- ランチャー終了をゲーム終了やロード完了と混同しない。
- 80Mは8000万個体の車・人を積分する意味ではない。

## 12. テスト用プロファイルを分離する

自動試験ではプレイヤーのsettings.iniやsavesを書き換えない。
既存の計測スクリプトに分離機能がある場合はそれを使う。
直接起動する場合の最小例は次のとおり。

~~~powershell
$repo = (Get-Location).Path
$profileRoot = Join-Path $repo 'out/manual-smoke/profile'
New-Item -ItemType Directory -Force $profileRoot | Out-Null
$previousLocal = $env:LOCALAPPDATA
try {
    $env:LOCALAPPDATA = $profileRoot
    $p = Start-Process "$repo/build/web-ui-release/bin/metroplex.exe" -ArgumentList '--smoke-test','--flat-terrain' -WorkingDirectory $repo -WindowStyle Hidden -PassThru
    $p.WaitForExit()
    if ($p.ExitCode -ne 0) { throw "Smoke failed: $($p.ExitCode)" }
} finally {
    $env:LOCALAPPDATA = $previousLocal
}
~~~

perf-ui-soakを直接使う場合は、対応する--perf-profileも指定する。
実プレイと同画質で比較するなら設定を独立プロファイルへコピーし、その事実を記録する。
設定をコピーしない試験は、初期設定条件の試験として扱う。

## 13. 50K・200Kの性能計測

ビルド済みのexeで短い固定ベンチを実行する。

~~~powershell
./scripts/benchmark_city_50000.bat --no-pause
./scripts/benchmark_city_200000.bat --no-pause
~~~

- 50Kは定常と同期した建設集中の2ケース。
- 200Kは計測後にverify_city_200000.pyで結果を検証する。
- 固定出力先はout/city_50000とout/city_200000。
- 比較結果を残すなら、次の実行前に別名へ保存する。
- UIを含む継続試験にはrun_ui_soak.ps1を使う。

~~~powershell
./scripts/run_ui_soak.ps1 -Population 200000 -Seconds 60 -OutputRoot out/ui-soak-200k-01 -StillCamera -FixedSpeed 1 -Cap60
~~~

OutputRootは空の新規ディレクトリにする。
この入口は1920×1080、ウォームアップ120フレームを指定する。
通常のUI巡回もあるため、固定UIの専用計測とは条件を区別する。

## 14. 80Mの性能計測

Hachiyoを扱える既存のmeasure_shinkyo.ps1を利用できる。
名前がShinkyoでも-City hachiyoを受け取る。

~~~powershell
./scripts/measure_shinkyo.ps1 -City hachiyo -OutputRoot out/hachiyo-perf-01 -Seconds 30 -CameraHeight 150 -Speed 1 -Cap60 -SceneCapture
~~~

- 既定のCasesはrunning-static、paused-static、running-pan、paused-pan。
- 実行中と停止中の差を見てシミュレーション負荷を切り分ける。
- カメラの静止と移動の差を見てストリーミング負荷を切り分ける。
- 1ケースだけなら-Cases running-staticなどを指定する。
- 都市内を連続移動する比較には-CityLoopを使える。
- 遠くへ移動する負荷は-WidePanで別条件として計測する。
- 都市名、時刻、地形引数、カメラの原点をmanifestで確認する。
- このスクリプトの既定時刻は16.25で、14.5の個別測定とは一致しない。
- 出力先は未作成の新規ディレクトリが必要。
- --play-city=80000000と--play-city=hachiyoを同じfixtureだと決めつけない。
- 測定中にビルド・別ゲーム・GPUキャプチャを並走させない。
- 高速化のために車・人が消えていないことも必ず確認する。
- 樹木と非同期の車・人を含むシーンでは、実行ファイルに `--perf-require-ready-scene` を渡すと、樹木ワーカーとGPU転送が完了し、車・人の正常公開が少なくとも1回成功してからwarmupを開始する。`--perf-ui-soak` と併用する診断用オプションで、交通のない画角や同期描画の測定には使わない。
- 準備条件を満たせなければ測定は開始しない。起動プロセスのタイムアウトを設定し、ログの `Performance scene readiness` で樹木の転送残数・車人の期限切れを調べる。測定後も車人の最終数・最大公開数・期限切れ件数を確認する。

## 15. 数値を読むときの基準

- 平均FPSだけでなくp95、p99、1% low、最長フレームを見る。
- フレーム時間は小さいほど良く、FPSは大きいほど良い。
- 60FPS上限で張り付く場合、余力の比較にはCPU/GPU msも見る。
- CPU時間とGPU時間は並列に進むため単純加算しない。
- frame_capの待ち時間は、重たい仕事そのものではない。
- シミュレーションの実効速度・completion ratioをFPSと並べる。
- 停止中60FPSでも、等速・x10の快適性は証明できない。
- ポーズ、固定画角、画質、解像度、VSync、時刻を記録する。
- GPU名だけでなくドライバ、CPU、RAMも記録する。
- warmup期間と測定期間を分ける。
- 累積カウンタにはwarmup込みのものがある。
- 樹木公開の単発停止は `vegetation_population_ms` だけで断定せず、フレームCSVの `vegetation_request_ms`・`vegetation_poll_ms`・`vegetation_install_ms` を照合する。2026-09-21の途中計測にある `vegetation_log_ms` は同期Trace出力の費用で、現在その反復ログはメインループから削除している。
- road_activity_async_expiredだけでなく正常公開数を見る。
- 車・人が0の高FPSは正常な比較基準にならない。
- 地形更新件数0の移動試験では本当にページ境界を越えたか確認する。
- 以前の実プレイと条件が違うなら、改善率を断定しない。
- 生ログと実画像を残し、失敗した中間版も比較から隠さない。
- 最新の80M測定例はRUNTIME_UX_20260920.mdを参照する。
- 大量の遠景樹木を含む移動時の改善・追加計測は [MOVEMENT_PERFORMANCE_20260921.md](MOVEMENT_PERFORMANCE_20260921.md) を参照する。
- 情報ビューのGPU常駐色、CPU集計・探索キャッシュ、道路構築workerの変更と80Mでの検証は [CITY_THROUGHPUT_20260921.md](CITY_THROUGHPUT_20260921.md) を参照する。情報ビュー測定は `scripts/measure_information_views.ps1` を使い、タイミングと画像を別実行にする。
- 川岸がズームで変形する問題と道路・線路・建物の遠景形状修正は [LOD_SHAPE_CONTINUITY_20260921.md](LOD_SHAPE_CONTINUITY_20260921.md) を参照する。川の撮影・ズーム測定は `scripts/measure_river_lod.ps1` を使う。
- 景観の霧・森林、線路の連続高さと切土、HUD、およびズーム時のactorバッファ作成停止の改善は [SCENERY_RAIL_UI_20260921.md](SCENERY_RAIL_UI_20260921.md) を参照する。地下入口の実地形確認は `scripts/capture_rail_grade.ps1` を使用し、地形のGPU反映完了後に撮影する。

## 16. 街のスクリーンショット

~~~powershell
./scripts/capture_city_200k.ps1 -OutputDirectory out/city200k-review-01 -IncludeEvening
./scripts/hachiyo.ps1 -Mode Capture -SkipBuild -OutputDirectory out/hachiyo-review-01
./scripts/capture_building_visuals.bat out/building-review-01 --no-pause
~~~

- 必要なexeとprobeを先にweb-ui-releaseでビルドしておく。
- 200K撮影はstreet、rooftops、heroを既定で生成する。
- IncludeEveningは夕方のheroを加える。
- HachiyoのCaptureは-SkipBuildを付けなければビルドする。
- Hachiyo Captureは独立プロファイルと都市セーブも出力する。
- 建物撮影batの案内件数をカタログの総モデル数と混同しない。
- 実際の出力メタデータを確認する。
- UIだけのPNGを街のレンダリング成功として扱わない。
- perfの.scene.bmpは実GPUシーン、.ui.pngはUI出力として区別する。
- 比較は同じ画角・距離・時刻・露出・画質で行う。
- 画像を見ずに「見た目が改善した」と結論を出さない。
- 地形・水・空を変更したときは31節の非平坦シーン撮影と実プレイ計測も行う。
- 撮影専用のCinematicやDOFの調整を通常プレイへ無断で混ぜない。
- run_visual_regression.ps1は既定exeが旧build/releaseを指すので、そのまま使わない。
- 実行時は `-Executable ./build/web-ui-release/bin/metroplex_render_benchmark.exe` を明示する。

## 17. 保存都市・地形の診断

~~~powershell
./scripts/measure_saved_city.ps1 -Save 'C:/captures/input.city' -OutputRoot out/saved-review-01 -Seconds 30 -Speed 1 -SceneCapture
./scripts/measure_saved_city.ps1 -FreshTerrain river-terrace -OutputRoot out/shore-review-01 -Seconds 40 -ShoreCamera -TransitionProbe
~~~

- 最初の例の入力パスは実在するセーブに置き換える。
- SaveとFreshTerrainは片方だけを指定する。
- TransitionProbeはSeconds 40以上が必要。
- TransitionProbeとSequence、ZoomSweep、PitchSweepを併用しない。
- 地形診断はmaterial、height、normal、depth、lodなどを選択できる。
- 選択肢はmeasure_saved_city.ps1のValidateSetで確認する。
- 深度表示で地面の重なり、法線表示で照明の不連続を切り分ける。
- 河岸だけでなく陸地、世界端、道路設置後も見る。
- 近景と遠景の静止画だけでなく、ズームの途中も確認する。
- 入力セーブの正本を直接上書きしない。
- 編集地形が非居住ページへ移っても残ることを確認する。
- 旧生成器のセーブと新規生成の地形差を描画不具合と混同しない。

## 18. Web UIを修正するとき

~~~powershell
npm --prefix workplace/ui ci --ignore-scripts --no-audit --no-fund
npm --prefix workplace/ui run check
npm --prefix workplace/ui run build
./build.bat build
python3 scripts/verify_web_ui.py --build-dir build/web-ui-release
~~~

- ciは依存の初回準備やlockfile更新後に行う。
- checkにはTypeScript、関連JSの構文、Vitestが含まれる。
- npm単体のbuildはUIの高速確認用で、本番ステージ確認の代替ではない。
- 最終的にはCMake経由でexe横のweb_uiを更新する。
- workplace/ui/distやbin/web_uiを直接直さない。
- TSXだけでなくruntime.js、localization.js、CSSの経路も確認する。
- 表示倍率、狭い幅、長い日本語、スクロール時を試す。
- 底部ツールバーを直すなら、未選択時と建設ツール展開時の両方を見る。
- scripts/dev_web_ui.batはDebugのweb-uiを使う補助入口。
- 今回の受け入れ規約では、それをweb-ui-releaseの代わりにしない。
- npm依存を更新しただけの変更を無関係な修正に混ぜない。

## 19. UIとネイティブの境界

- 金銭、人口、需要、建設可否、セーブはC++側が権威。
- JSで同じ計算を再実装して帳尻を合わせない。
- engine/ui/web_message_contract.*から契約を確認する。
- Web側はworkplace/ui/src/bridgeを確認する。
- 既存メッセージにfieldを足すときは欠損時の扱いも決める。
- 読み込み中にUIが見えたことと、都市操作可能は別の状態。
- readyハンドシェイク前の建設・保存コマンドを通さない。
- エラー時には無反応より、失敗理由と復旧方法を出す。
- ツール切替後の入力捕捉とキーボードフォーカスを確認する。
- 透明なWeb領域からネイティブへ入力が正しく届くか見る。
- マウスの押下から解放まで同じツールが所有できるようにする。
- DOMのスクロールバーを隠すだけでサイズ計算の誤りを放置しない。
- ローカライズは固定幅を超える文言も試す。
- ブラウザ単体の見た目とゲーム内WebView2の結果は両方確認する。
- UI変更には契約テストと実ゲーム起動の両方が必要。
- 主な回帰にはweb_ui_ready_handshakeやweb_ui_f2_hud_regressionがある。

## 20. シェーダ・描画変更の手順

- HLSLだけでなくC++側の頂点構造、root constants、input layoutも読む。
- cmake/MetroplexShaders.cmakeをシェーダビルドの正本にする。
- scripts/compile_shaders.pyだけで全シェーダが更新されたと考えない。
- 新しいentry pointにはコンパイル、依存、ステージコピーを追加する。
- .csoの存在だけでなく、実行中exeが読むディレクトリを確認する。
- include先を変更したとき再コンパイルされる依存関係も必要。
- DX12のCPU構造体とHLSLのstride・型・semanticを一致させる。
- フラグの格納先をroad_flagsとroad_profileで取り違えない。
- 共有flagsの未使用bitを使う前に全消費側を検索する。
- 平滑法線、車両材質、光源のvisual codeを壊さない。
- 描画統計はフレームごとに初期化し、累積値と分ける。
- 平均GPU時間を影、地形道路、建物、水、ポストへ分けて見る。
- 影のキャッシュを導入したら動的な車・人の影も確認する。
- 可視物を描くテストと、画面外を描かないテストの両方を用意する。
- 空のシーンだけ通るsmokeでは新しい描画経路を検証できない。
- 受け入れには実GPU画像を使い、UI画像だけで代用しない。

## 21. 3D・テクスチャ・アセットの編集

- 入力はassets_source、exe横assetsは生成物。
- カタログ、配置、材質、レンダラのどの経路が使われるか先に追う。
- 手続き生成モデルとmassetprojを取り違えない。
- 外部OBJ制作にはtools-external/model-workbenchの説明とAGENTS.mdを読む。
- Asset BuilderとCLIは共通の検証契約を使う。
- 既存のJSONバッチ例はexamples/asset_builderにある。

~~~powershell
./build/web-ui-release/bin/metroplex_asset_cli.exe apply examples/asset_builder/ai_office.commands.json out/office-review.massetproj --asset-root assets_source
~~~

- パスは既存出力を上書きしない名前にする。
- テクスチャは解像度だけでなくUVの縦横比、繰り返し、mipmapを確認する。
- 看板文字を窓と同じ伸縮UVに載せない。
- 法線、roughness、ガラスと金属の違いを実際の照明で確認する。
- 著作権・由来・ライセンスをmanifestやTHIRD_PARTY.mdに残す。
- モデルを増やしたらカタログ件数依存のテストと撮影一覧も確認する。
- glTF等の名前が文書にあるだけでインポータが実装済みとは考えない。
- 3D編集を委任する運用ではAstra、その他はSolというユーザー指定を守る。

## 22. モデル監査の撮影

~~~powershell
./scripts/capture_kansa_models.ps1 -OutputDirectory '作業場/3dmodel_kansa'
./scripts/capture_kansa_models.ps1 -OutputDirectory '作業場/3dmodel_kansa_recheck' -ReviewCsv '作業場/3dmodel_kansa/kansa_result.csv' -RejectedOnly -Rebuild
~~~

- 事前にweb-ui-releaseをビルドする。
- このスクリプトの-Rebuildは、既存画像をスキップせず再撮影する指定。
- C++全体の再ビルドを意味するスイッチではない。
- RejectedOnlyには明示的なReviewCsvが必要。
- 対象名で絞るModelNamesや裏側を撮るRearもある。
- スイッチやカタログ抽出方法は実行前に本文で確認する。
- レビュー済みの合否・備考はユーザーのデータとして保護する。
- 再撮影先を分け、旧画像と新画像を比較できるようにする。
- 部分再撮影で全体CSVを空の判定へ戻さない。
- SkipReviewCsvはCSV更新を避ける用途に使う。
- 画像とモデル名の対応を確認してからレビュー依頼する。
- 小さな住宅・木など、合格済みの基準モデルを勝手に置換しない。
- 高ポリゴン化だけで情報量を増やさず、材質と形状の役割を分ける。

## 23. 地形・敷地・LODの実装上の注意

- 描画用の近景ページと遠景の地形が同じ高さの正本を使うようにする。
- 詳細データの要求範囲と、描画してよい範囲を混同しない。
- 準備済みページの実際のfootprintで粗い地形を置換する。
- 未準備の詳細LODへ切り替えて地面を消さない。
- 準備できるまでは粗い表示を維持する。
- 焦点中心の固定正方形を地面所有権として使うと矩形の境界が出やすい。
- 地面当たり判定の索引構築もメインスレッドの負荷になり得る。
- 地形生成だけワーカーへ移して、公開時の重い処理を残さない。
- 敷地舗装を植栽予算超過の早期returnで飛ばさない。
- 遠景には軽量な地面・境界、近景には詳細な小物という役割分担をする。
- 道路、公園、公共空間の予約範囲を私有地の舗装で覆わない。
- 樹木のstable IDと実際の配置をLOD間で一致させる。
- 森の近景・遠景を別の乱数配置で生成しない。
- LOD遷移は単なる距離統一ではなく、準備状態と所有権の統一も必要。
- 地形編集、ズーム往復、世界端への移動を同じ回帰セットに入れる。
- キャッシュ解放時の大きなvector破棄にも時間を計測する。

## 24. 車・人を滑らかにする設計

- 道路の車・人は表示用であり、交通シミュレーションの権威ではない。
- 表示の滑らかさのために権威tickを勝手に進めない。
- 道路アクターの現行実装はroad_activityとasync_road_activityから読む。
- 詳細形状は共有不変テンプレート、個体差は位置・向き・色で渡す。
- shared_ptr<const RoadRenderMesh>などで不要な全メッシュ複製を避ける。
- 失効した結果があっても次の結果からテンプレートを回復できる設計にする。
- 安定IDで前回・今回の姿勢を対応させる。
- 新しく現れた個体は他個体の旧位置から補間しない。
- yawは最短回転方向で補間する。
- ポーズ中は描画フレームが続いても車・人の時刻を進めない。
- 近景形状を保ち、中遠景は閉じた低ポリゴン形状を用意する。
- 面積の小さい三角形を消すだけのLODは穴を作るので避ける。
- 前後姿勢を含む範囲でカリングし、補間途中の消失を防ぐ。
- 影のカリングはカメラではなく各光源カスケードの範囲を使う。
- 車の塗装色を共有テンプレートへ焼き付けたまま使い回さない。
- ガラス、タイヤ、金属、灯火に車体色を掛けない。

## 25. 非同期処理と上限の考え方

- ジョブは不変スナップショットを所有し、変更中の世界への参照を避ける。
- 結果にはscene/epoch、入力範囲、時刻などを付ける。
- 古い世界の結果は破棄し、現在の世界へ混ぜない。
- カメラが少し動くだけで全結果を破棄する設計は更新飢餓を起こす。
- 使用可能な旧結果と、破棄必須の旧結果を区別する。
- ワーカー失敗をログに残し、黙って表示を止めない。
- メインスレッドでは準備済み結果の公開を短く保つ。
- 大容量CPUメッシュの解放も仕事なので、適切なワーカーへ退避する。
- GPUバッファの再利用とフレームフェンスの安全性を両立する。
- 可視数0のたびにバッファを破棄・再確保しない。
- 不変テンプレートの境界を毎フレーム全頂点走査で計算しない。
- オブジェクトの任意個数上限は既定unlimitedという方針。
- unlimitedでも画面外カリング、LOD、空間キャッシュは残す。
- GPU実メモリ、32bitインデックス、転送予算の安全制約は外さない。
- size_t最大値をそのままreserveへ渡さない。
- 明示的な有限予算やゼロを与えるテストも維持する。

## 26. 起動・白画面・クラッシュの調査

- ランチャー待ち、CPU生成、GPUアップロード、UI準備を分けて計測する。
- Playが既存exeを再利用しているか、ビルド待ちなのかを最初に確認する。
- ロード表示は重い初期化中でも更新できる独立した経路を使う。
- UIが先に表示されても、操作可能になるまでは入力をゲートする。
- 起動中のキャンセルと、通常の終了を両方試す。
- 起動成功の判定を「プロセスが存在する」だけにしない。
- 初めて正しい街が見えるまでの時間も記録する。
- 進行段階ログはStartup stage、Resident landscape、initial uploadなどを見る。
- ログの通常場所はLOCALAPPDATA/Metroplex/logs。
- 自動試験では独立プロファイル側のログを見る。
- 同じ名前の古いログと、いま起動したPIDのログを取り違えない。
- 例外の終了コード、stderr、直前の段階をセットで残す。
- バッファ上限で拒否された場合は必要量と現在のメモリ予算を確認する。
- 上限撤去だけでOOMやドライバリセットを解決しようとしない。
- 関連手順・記録はSTARTUP_UX_20260920.mdとRUNTIME_UX_20260920.md。
- 実装変更後はHachiyo起動とstartup_cancelのCTestを再実行する。

## 27. セーブ・復旧・音・アイコン

- プレイヤーのセーブライブラリはLOCALAPPDATA/Metroplex/saves配下。
- テストでは入力をコピーし、正本とコピーのパスを記録する。
- 保存は書けたことだけでなく、別プロセスで読めることを確認する。
- 中断・破損時に既存セーブやバックアップが残ることを確認する。
- バージョン番号はworld_save.hやcity_save.cppを正として読む。
- 描画キャッシュを権威あるセーブデータとして扱わない。
- コア試験用セーブと製品都市コンテナを取り違えない。
- 音の入力・出典はassets_source/audio_sourcesと関連READMEを確認する。
- prepare_audio_assets.ps1の引数・出力を読んでから音声を再生成する。
- 音量だけでなくループ継ぎ目、距離減衰、停止・ミュートも試す。
- 意味アイコンの正本はassets_source/ui/icons/icon_manifest.inc。
- ランタイムは生成済みアトラスを使い、SVG/XMLを直接解釈しない。
- 絵文字で既存の意味アイコン体系を置き換えない。
- 新規アイコンは意味名、ソース、アトラス生成、UI参照を一緒に検証する。
- verify_web_ui.pyを通し、実ゲーム内の倍率でも見えることを確認する。
- アセット生成で必要になる外部取得は、通常ビルドと区別して実行する。

## 28. Windows・Git・作業場の安全運用

- 変更前にgit status --shortを確認し、他人の未コミット変更を保護する。
- 調査にはrg、rg --files、Get-Content、Get-FileHashを使う。
- PowerShellでexeやbatを変数から呼ぶ場合は呼び出し演算子&を使う。
- ネイティブの終了コードは$LASTEXITCODE、Start-ProcessはExitCodeを確認する。
- 自動起動は原則WindowStyle Hidden、本人が遊ぶ起動は見えるウィンドウ。
- 起動したPIDを保持し、タイムアウト時もそのPIDだけを停止する。
- 引数に空白を含むパスを渡す際は引用符と実際の受け取りを確認する。
- 環境変数の変更はtry/finallyで復元する。
- build、out、ステージ済み資産をソースと混同してcommitしない。
- git diff --checkで空白の問題を確認する。
- CRLF/LF警告とコンパイルエラーは区別する。
- 作業コミットは意図したファイルだけを追加し、無関係な変更を混ぜない。
- 削除前は対象の絶対パスが想定範囲内にあることを確認する。
- パスを別シェルへ組み立てて渡して再帰削除しない。
- scripts/shutdown.batは開発テストではなく、PCのシャットダウンを予約する。
- シャットダウン取消はshutdown /a。予約が無い場合の1116は別の状態である。

## 29. リリース用のパッケージ

~~~powershell
./build.bat test
if ($LASTEXITCODE -ne 0) { throw 'Tests failed; do not package' }
./scripts/package_release.ps1 -OutputDir "$((Get-Location).Path)/out/release-review-01"
./scripts/validate_package.ps1 -PackageDir out/release-review-01
~~~

- package_release.ps1は指定出力ディレクトリがあれば削除して作り直す。
- 出力はリポジトリoutの子に限定されるが、既存成果物の上書きには注意する。
- 毎回新規の名前にし、比較用パッケージを保護する。
- パッケージ検証だけでビルドや全テストを済ませたことにはならない。
- release_candidate.ps1は全ビルド・試験・パッケージ・起動smokeをまとめる。
- 既定ではclean checkoutが必要。
- -AllowDirtyは非出荷のリハーサル用で、正式な出荷証明にしない。
- exe横のassets、shaders、web_uiとライセンスを揃える。
- 追加シェーダはpackage検証の必須一覧も追従させる。
- Steam SDK自体や開発用steam_appid.txtを同梱しない。
- Steamworksへの公開や実アカウントの実績解除は別途承認された作業。
- 最低PC、150%倍率、初見プレイ、長時間試験を残ゲートとして扱う。

## 30. 引き継ぎ・完了報告のチェック

- 何を変更し、何を変更していないかを短く書く。
- 必須ビルドのコマンドと結果を記載する。
- テストは名前または選択式、成功件数、失敗件数を記載する。
- 未実施の試験を成功したことにしない。
- 計測には都市、画質、解像度、カメラ、速度、期間を付ける。
- FPSだけでなく車・人・地形が表示されている証拠を残す。
- スクリーンショットは元の実GPU出力を保存する。
- 文書の正本と、日付付きの実験記録を混ぜない。
- 旧文書との不一致を見つけたら、現在のコードと確認日を明示する。
- 未解決の再現条件、期限超過、性能不足は隠さず分けて書く。
- 共有作業では担当ファイルと検証担当を明示する。
- 同じファイルへの競合編集、同じビルドツリーへの同時ビルドを避ける。
- コミットしていない場合、作業内容が未コミットであることを必要に応じて伝える。
- 個人の環境パスや一時プロファイルを製品コードへ埋め込まない。
- 文書のみの変更なら、危険なコマンド例を実行して動作確認しない。
- コマンド例はスクリプトのparamや本文と照合し、リンクと行数を点検する。
- このプレイブックも将来の変更で古くなるため、使用する入口を読んでから実行する。

## 31. 地形・水・空の検証と画質判定

全CTestの合格は必要な回帰確認だが、景観の受け入れ判定ではない。まず各試験のfixture、画角、assertを読む。たとえば2026-09-23時点のTamagawa昼夜・100K撮影は `--flat-terrain` を使い、主に空白画像の検出、色、決定性を検査する。新しい山、斜面材質、湖の反射を直接合格させる試験ではない。`metroplex_performance_statistics_tests` も統計計算の試験で、実都市のGPU予算を保証しない。

|確認|合格から言えること|別途必要な確認|
|---|---|---|
|地形・岩の単体試験|生成条件、有限なメッシュ、配置の制約、描画データの受け渡し|地形の輪郭・谷・地表素材が実GPUで自然か|
|全CTestと既存DX12撮影|登録済みの機能・既存fixtureの回帰が通る|新しい非平坦fixtureの山・岸・水・空、近景と遠景の遷移|
|固定画角の実GPU画像|そのexe・設定・時刻・画角の描画状態|移動時、時刻遷移、通常プレイ、別GPUでの安定性|
|一時停止のFPS・GPU時間|その画角の静止画描画負荷|シミュレーション実行、カメラ移動、地形ストリーミング、VRAMの上限|

画質の反復は、関連する単体試験と `python3 scripts/dev_check.py build` の後に実GPU画像で行う。静止画像で問題を発見したら修正し、関連試験と再撮影を繰り返す。最後のコード・シェーダ・アセット変更後に `python3 scripts/dev_check.py test` で全CTestを実施する。試験を先に全部通しただけで撮影を省かず、最終全CTest後に変更した場合は影響範囲の再検証と受け入れ試験をやり直す。

新しい回帰試験は、非平坦な新旧presetの固定点や断面、保存前後の複数地点、岸と水の既知形状など、実装と独立した期待値を置く。同じ生成関数を期待値側でも呼ぶだけでは共通の誤りを見逃す。画面内反射は既知の遮蔽物を置いたオン・オフのGPU撮影で反射の出現・消失と画面端を検査し、見た目の最終判定は人が画像を見る。閾値や基準画像は変更前に固定し、テスト対象の処理が実際に走った証拠も残す。

撮影例。`-OutputRoot` は毎回新しいパスにし、既存画像を保護する。

~~~powershell
./scripts/capture_terrain_quality.ps1 -OutputRoot out/terrain-day-01 -Views mountain-hero,slope-soil-rock,lake-day-reflection,city-view,hachiyo-hills -Modes normal -DebugPasses none -Hour 13.5
./scripts/capture_terrain_quality.ps1 -OutputRoot out/terrain-sunset-01 -Views lake-sunset -Modes normal -DebugPasses none -Hour 17.5
./scripts/capture_terrain_quality.ps1 -OutputRoot out/terrain-night-01 -Views lake-moon -Modes normal -DebugPasses none -Hour 22
~~~

- 同じMetroplexシーンの変更前後で、seed、都市とセーブ、カメラ、時刻、解像度、画質、露出、天候、描画設定を揃える。参考作品の別地形と画素単位で比較して「勝った」とは判定しない。
- 山のシルエットと谷の断面、斜面の土・岩・草の比率と周期模様、近景・遠景の材質境界、岸線と浅瀬、太陽・月・雲、水面の反射と画面外への切り替わりを画像で確認する。通常画質とCinematicを分けて評価する。
- 山頂から近景までの複数距離、ズーム往復、カメラ移動、昼・夕・夜、地形編集とセーブ再読込を確認する。静止画1枚の成功を時間的な安定性や旧セーブ互換性へ外挿しない。
- 撮影スクリプトはexe・ステージ済みshaderのSHA-256、引数、BMPの寸法とハッシュを記録する。一方、現状はテクスチャ等の全アセットのハッシュと「植生・転送が完了した」判定を持たず、一時停止の `--perf-ui-soak` で撮る。この限界を記録し、見た目の比較では使用アセットとシーン準備状態も別途確認する。BMPのハッシュ一致は再現性の証拠であり、画質の点数ではない。
- 実プレイ性能は13〜15節の計測入口で、等速の静止と移動を分けて測る。GPU/CPU ms、p95/p99、1% low、転送・地形更新、表示された車・人・植生を変更前後の同条件で比較する。高解像度テクスチャの変更では別途VRAM使用量も測る。60fps上限に張り付いた値や一時停止値だけで「60fps達成」と書かない。
- DX12デバッグレイヤーとGPU検証が必要な不具合は別構成で調査する。必須の `web-ui-release` 受け入れビルドを置き換えない。
- 結果は「機能回帰」「画質レビュー」「実プレイ性能」「未検証・既知の欠点」に分けて報告する。合否基準を撮影後に都合よく緩めず、性能・VRAMの目標は対象PCと画質を明記して比較前に決める。

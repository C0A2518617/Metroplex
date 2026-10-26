# 無駄削減5項目の実装・確認記録（2026-10-26）

対象masterは `4ae50d6d15753ed15a85fa00638519591f1400f9`。開始時・実装後ともremote masterと一致した。元の `/workspace/Metroplex` は別のHEAD `45c95c4c6fcf123e1913426260c82b6941a2ea60` でクリーンだったため、そこを更新せず独立checkoutで実装した。

## 変更内容

| 項目 | 変更・保護したもの | 主要ファイル |
|---|---|---|
| 日常ビルドと全検証の分離 | build/run/rebuildは製品ターゲット。testは全ターゲット＋CTest。certify-lodは完全なGPU認証。verify-releaseは全回帰＋認証＋BC7検査。品質不合格は元形状、未完了・古い証跡は出荷検査失敗。撮影行列・品質基準・ランタイム証明検査は維持。 | build.bat、scripts/compile_lod_assets.py、scripts/release_candidate.ps1 |
| 増分処理・VOICEVOX分離 | ファイル単位の出力依存と追加ファイル検出。BC7も入力変更・出力欠落時に生成。合成DLL・モデル・辞書は通常コピー／配布対象外。生成スクリプト、ソース環境、ソース資産を直接読む専用smoke試験、WAV・クレジット・利用条件を維持。 | CMakeLists.txt、cmake/MetroplexRuntimeAssets.cmake |
| 資産一覧の整合 | 同じJSONからCMakeステージング、配布コピー、完全性検査を実施。RmlUi建設UI・肖像・タイトル背景・RmlUi/FreeTypeライセンスを同梱。古いビルドにVOICEVOXが残ってもコピーしない。 | scripts/runtime_assets.json、runtime_assets.py、package_release.ps1、validate_package.ps1、tools/rmlui_probe/CMakeLists.txt |
| 建物エンコード再利用 | 同一の不変な保存スナップショット内で検証済みバイト列を再利用。検証バッファは全保存ファイルの割当て前に解放。独立した状態ハッシュ計算・保存形式・チェックサム・原子的置換・復旧処理は維持。 | engine/persistence/world_save.cpp |
| BC7完全性・診断 | 全建物スライス＋道路24枚のDX10/BC7 sRGB形式、寸法、mip数、正確なペイロード長を検査。キャッシュstamp一致でも破損DDSは再生成。実行時は失敗したパスと理由を記録し、既存PNG/RGBA8フォールバックを使う。 | scripts/verify_bc7_textures.py、compile_bc7_textures.py、engine/assets/bc7_image.h、engine/graphics/dx12/dx12_renderer.cpp |

製品アセット・LFS設定・鉄道実装は変更／削除していない。追加候補や保存一時ファイルのストリーム化には拡張していない。

## Linuxでの結果

GCC 14.2、CMake 3.31.6、Ninja、Release、システムフォント無効で検証。

- 変更前master：保存復旧、private procurement保存、baked LOD runtimeの3 CTestが通過。
- 変更後：BC7 loader、world save building bytes、runtime asset pipeline、baked LOD runtime、LOD quality、LOD quality image、save recovery、private procurement saveの **8 CTestすべて通過**。
- `metroplex_tests --persistence-only`：**失敗0**。従来形式、復旧・破損検査、鉄道を含む保存統合試験。
- `metroplex_rail_line_builder_tests`、`metroplex_rail_vehicle_runtime_tests`：**2/2通過**。
- runtime asset pipeline内部の **10ケース通過**：全815項目の合成配布コピー、必須UI欠落、LFSポインター、合成ランタイム混入、初回／無変更／更新／追加／出力欠落時のステージング、DDS破損と修復、LOD証跡の失効・受理／拒否・読み取り専用失敗。
- Linuxで構築できる実際の資産ステージングは **592ファイル、欠落0・余剰0**。再実行は `ninja: no work to do.`。生成UIアイコンatlasも構築できた。
- 同じ建物バイト列をdecodeしたスナップショットから旧版／変更版が出力した18,034 bytesの保存ファイルは完全一致。SHA-256：`e7840fa43e4acd559141dd5e152af8ab61b5e3c3e94cdd617c24e0a046d9d34a`。別々に構築したPODにはpadding差があり得るため、比較入力を共有した。
- PowerShellの配布・検証・release candidateの3本：tree-sitterで構文エラー0。これはPowerShellによる実行確認ではない。
- `git diff --check` 通過。元checkoutと基準checkoutはクリーンなまま。

再実行例：

```sh
cmake -S . -B build/linux-review -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DMETROPLEX_ENABLE_SYSTEM_FONTS=OFF -DBUILD_TESTING=ON
cmake --build build/linux-review --parallel 3 --target \
  metroplex_tests metroplex_save_recovery_tests metroplex_private_procurement_save_tests \
  metroplex_baked_lod_runtime_tests metroplex_world_save_building_bytes_tests \
  metroplex_bc7_image_tests metroplex_lod_quality_tests \
  metroplex_rail_line_builder_tests metroplex_rail_vehicle_runtime_tests
ctest --test-dir build/linux-review --output-on-failure \
  -R '^metroplex_(save_recovery_tests|private_procurement_save_tests|baked_lod_runtime_tests|world_save_building_bytes_tests|bc7_image_tests|runtime_asset_pipeline_tests|lod_quality_image_tests|lod_quality_tests|rail_line_builder_tests|rail_vehicle_runtime_tests)$'
build/linux-review/bin/metroplex_tests --persistence-only
cmake --build build/linux-review --target metroplex_runtime_assets
```

## 限定測定

有効な空き区画1,000／10,000／50,000個を持つ建物スナップショットを用意し、各12回の保存の先頭3回を除いた9回の `SaveReport.serialization_ms` 中央値を比較。他システムは最小状態。全ファイルのチェックサム計算・I/Oより前の区間であり、実際の都市全体の保存時間ではない。

| 区画 | 変更前 | 変更後 |
|---|---:|---:|
| 1,000 | 0.202 ms | 0.117 ms |
| 10,000 | 3.270 ms | 1.991 ms |
| 50,000 | 14.032 ms | 7.122 ms |

VOICEVOX除外対象のLFS実体サイズ合計は184,858,101 bytes（約176.3 MiB）。小さな非LFSファイルを含めた元ツリーは約176.9 MiB。配布から減る一方、従来欠落していた肖像・背景・RmlUi資産が追加されるため、この値を最終パッケージの純減量とはしていない。

## 制約と既存失敗

- 製品 `metroplex` のLinuxビルドは、`engine/app/diagnostic_city_input.h` がWindows専用ヘッダーを読むため `Windows.h: No such file or directory` で失敗。無変更masterでも同じ箇所・理由で再現した。今回の変更で生じた失敗ではない。
- LFSポインター **1,423件**（実体の論理サイズ1,633,675,935 bytes）が未取得。一覧はクラウドの `/tmp/metroplex-audit-evidence/lfs-missing.txt`。本物の画像・音声・合成環境を使う配布検査／起動の成功は主張しない。
- PowerShell実行環境は未導入。一時取得のための `https://api.github.com/repos/PowerShell/PowerShell/releases/latest` へのGETはプロキシに `403 Forbidden` で拒否された。取得は中止し、独立した構文解析と共通Python処理の試験を実施した。
- Windows / DX12 / WebView2 / MSVC、texconv実行、GPUの完全LOD認証、VOICEVOX合成smoke、PowerShell実配布作成、配布exe起動は未検証。Linuxの合成DDS・合成資産試験で代替済みとは扱わない。
- 基準／変更後ともGCCの既存警告が出る。今回の関連テストに新規の失敗は残っていない。

クラウドのログは `/tmp/metroplex-audit-evidence/` の `final-ctest.log`、`final-persistence.log`、`rail-tests.log`、`pipeline-tests.log`、`baseline-product-build.log`、`modified-build.log`、`*-save-timing-final.txt` に保持。

## 自宅Windowsでの最終確認

1. 確認用ブランチを別checkout/worktreeに取得し、`git lfs pull` で実体を揃える。普段の作業と保存データを保護する。
2. `build.bat build` を2回実行。2回目に全回帰exeやLOD撮影が走らないことを確認。
3. `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/release_candidate.ps1 -OutputDir out\Metroplex-review`。全CTest、完全LOD認証、BC7、配布検査、隔離プロファイルのsmoke起動をまとめて実行する。完全認証には時間が掛かる。`build/web-ui-release/lod-acceptance.json` と `lod-cache` 内のHTMLも確認する。
4. 配布版を隔離した `LOCALAPPDATA` で起動し、タイトル背景、肖像、RmlUi建設UI・サムネイル、鉄道建設・運行・アナウンス、コピーした既存セーブのロード／別名保存／再ロードを確認。元のセーブは上書きしない。
5. 配布フォルダーの検査用コピーでDDSを1枚だけ一時退避し、検査が失敗し、起動ログがそのパスとPNG/RGBA8への移行理由を示すことを確認。外観を確認してDDSを戻し、配布検査を通す。復旧PNGは残す。

masterへのmerge・PR作成・自宅PCへの配備はこの作業に含めない。

## 追加：壁より先に詳細パーツが現れる問題（2026-10-26）

作業開始時の公開済み確認用ブランチは `85a154e25e525bee0c8c64b44b1d624b4e84f02c`、remote master は引き続き `4ae50d6d15753ed15a85fa00638519591f1400f9`。両方の該当経路をソースで確認した。ユーザーの厳密な実行ビルドと都市規模は不明で、Windows で症状を再現したという意味ではない。

### 原因と変更

- 都市切替の `reset_construction_updates` は本体と敷地の worker／GPU タイルを無効化していたが、詳細 worker、取り出し済みの保留結果、詳細 GPU タイルを残していた。同じ座標の旧都市の詳細だけが表示される経路があった。現在はこれらと旧本体 worker・保留 decode・本体公開証跡も一緒に無効化する。実行中ジョブを同期 join せず、不要な結果を捨てる。
- 詳細 worker の不変スナップショット、CPU 結果、GPU タイルに都市の世代番号を渡す。ロードし直した同一セーブにも新しい世代を割り当てる。renderer は当該世代の本体公開前のアップロードを拒否し、色・影・煙の描画でも世代と本体準備を確認する。
- テナント外観や描画密度の変更で、未公開の本体より先に新しい詳細を準備できた。タイル方式では公開済みの本体スナップショットから詳細を準備し、本体更新トランザクション中は新たな詳細の要求・公開を待たせる。完成済み詳細はその間も残す。空間単位で本体・接地面を置換する際は、その置換対象の詳細だけを同時に外す。無関係なタイルは消さない。
- 起動時だけだったロード表示を、成功した都市復元と新規都市作成にも再利用する。本体・恒久的な敷地面・フォールバック・地形／水／道路のアップロード、および UI の準備が 3 フレーム連続で揃ってから、従来と同じ最終 GPU 待機をして表示・入力・都市時間を再開する。任意の装飾詳細が全域で揃うことは待たない。
- 準備の待機は 10 分でエラー終了し、未完成状態を無理に開放しない。ロード画面のキャンセルも維持する。この期限は Windows で測定した所要時間から得た値ではなく、終了しない待機を防ぐ上限。GPU ドライバー自体の停止を解除する仕組みではない。

主要実装は `engine/app/main.cpp`、`engine/graphics/async_building_details.*`、`engine/graphics/dx12/dx12_renderer.*`。都市世代の判定とロード準備の判定は、それぞれ `building_detail_publication.h` と `city_presentation_gate.h` に切り出した。

本体生成の非同期方式、初期／通常の既存転送予算、GPU フェンスによる退役、LOD の証明・フォールバック、保存処理と鉄道処理を維持した。**近景だけ先に完成させる生成器への変更ではない**。現行の初回本体＋敷地トランザクションが揃うまでロード表示を維持するため、大都市では従来ゲーム画面内で見えていた待ち時間がロード画面に移る。通常更新中は追加の詳細ストリーミングが遅れる場合がある。全域の同期生成や転送予算の増加は加えていない。

### Linux の実行結果

- 基準 master の `metroplex_building_detail_tests`：通過。
- 新規の `metroplex_city_presentation_tests`：初回・都市切替・同一セーブ再ロード、旧本体の完了通知／保留 CPU 結果、同都市の表示維持、準備の連続 3 フレーム、タイムアウトと期限リセットを確認し通過。
- 拡張した `metroplex_building_detail_tests`：実 worker の実行中結果の破棄、取り出し済み結果の世代、同座標・同 tick の別都市との分離を確認し通過。既存の本体・敷地 worker 試験（古い世代／invalidate／更新時の再利用を含む）も通過。
- 上記 4 件と、前節の BC7・保存・資産一覧・LOD・鉄道の 10 件、合計 **14/14 CTest 通過**。`metroplex_tests --persistence-only` も **失敗 0**。エンジンと関連試験の Linux ビルド成功。関連回帰に新しい失敗はない。
- 製品 main のコンパイルは `diagnostic_city_input.h` → `win32_window.h` → `Windows.h` 不在で停止。前節の無変更 master と同じ既存制約。DX12／Win32／WebView2 はビルド・実行未検証。
- 補助的な tree-sitter C++ 構文確認では、renderer.cpp と DX12 試験はエラー 0。main と renderer.h は基準にもある解析エラー（28／4 件）があり、追加のエラー文脈は 0。最初の解析木走査はツールが segfault したため cursor 走査で再確認した。これは Windows コンパイラーの代用ではない。
- LFS 実体未取得 1,423 件という前節の制約は変わらない。画像・音声・実配布の確認を済ませたとは扱わない。

ログは `/tmp/metroplex-audit-evidence/wall-build.log`、`wall-baseline-ctest.log`、`wall-final-ctest.log`、`wall-persistence.log`、`wall-product-build.log`、`wall-cpp-contexts.log`。Linux の再実行は前節の対象に次の 4 ターゲット／CTest を追加する。

```sh
cmake --build build/linux-review --parallel 3 --target \
  metroplex_city_presentation_tests metroplex_building_detail_tests \
  metroplex_building_base_tests metroplex_parcel_dressing_worker_tests
ctest --test-dir build/linux-review --output-on-failure \
  -R '^metroplex_(city_presentation_tests|building_detail_tests|building_base_tests|parcel_dressing_worker_tests)$'
```

### 自宅 Windows で追加確認すること（未実施）

1. 同じ確認用ブランチを更新し LFS 実体を取得する。`build.bat test` で Windows コンパイルと全回帰を確認する。拡張した `metroplex_dx12_authored_tiles_smoke` は、本体公開前の詳細拒否、通常更新中の旧完成済み外観、転送途中の都市切替、旧世代の拒否、色・影の残骸がないことを画像比較する。
2. 普段のセーブのコピーで、初回起動→都市 A ロード→都市 B ロード→A 再ロード→空の新規都市を確認する。近い座標に異なる建物がある 2 都市が望ましい。ロード画面の解除直後に壁と敷地面があり、旧都市の部材だけが浮かないこと、都市時間と入力がロード中に進まないことを確認する。
3. 大都市を近景で開き、すぐ移動・ズームして詳細生成が進行中の状態から都市を切り替える。ロード画面のキャンセルも確認する。待ち時間を記録し、ログの `Construction committed` と `Startup ready` に対応させる。
4. 同じ都市で通常の建設進捗、建物の撤去、カメラの Near/Mid 切替を確認する。変更のない建物の詳細が一斉に消えず、撤去後の屋根・部材や影が取り残されないことを確認する。
5. 起動時／切替時のロード表示、WebView2 HUD の再表示とフォーカス、鉄道運行、別名保存・再ロードを確認する。10 分の期限は通常操作で待って試す必要はなく、純粋な判定ロジックは Linux で境界値を確認済み。実機結果と都市規模・ビルド SHA はこの節に後日追記する。

## 追加：CPU 計測・UI コマンド・カタログの構造整理（2026-10-26）

起点は `review/waste-reduction-20261026` の `9776fba613044c076bfb9ff2a14f03a3182b2113`。着手時の remote master は `4ae50d6d15753ed15a85fa00638519591f1400f9` で、既存の 5 項目と壁／詳細表示の修正を維持した。Tracy とカタログは指定された `gpt-6.1-sol` の子エージェントに別ファイルを割り当て、共通ビルド・統合・Git 操作は主担当で行った。

### 実装した範囲

- **1 / Tracy CPU 記録**：`cmake/MetroplexProfiling.cmake` の interface target を通して、公式 v0.14.1 の `Tracy::TracyClient` と必要な定義を一緒にリンクする。公式 archive の SHA-256 を固定し、BSD-3-Clause の全文を `THIRD_PARTY.md` に保持。package／CMake install にもこの通知を同梱する。ON は localhost・on-demand の CPU 計測で、sampling・system tracing・GPU capture は有効化していない。OFF は取得・リンク・時計取得なし。同じスコープ／同じ行の zone 名衝突を解消し、既存 benchmark の動的名 `core::ScopedZone` API も維持した。
- **3 / 型付きコマンド**：`ValidatedWebCommand` は検証済みの string／number／boolean を所有する。WebView2 host からアプリケーションへ move し、各ハンドラーが型付き getter で参照する。通常処理から canonical JSON の再生成と文字列探索・再解析を除去した。診断用の `to_json()` は明示的に呼んだ時だけ生成する。JSON の parser/schema、重複キー、64 KiB、96 フィールド、文字列長、有限数、許可フィールド、Unicode surrogate の検査は維持した。
- **2・4 の限定部分**：512 件上限と FIFO、都市切替時の clear を `WebCommandQueue` に集約。所有者は従来と同じ UI／アプリケーションスレッドで、ゲーム状態を更新する順序・責務は main に残した。RmlUi も共通検証を通す。実際の RmlUi と React RoadsTray が送る既存の `roadBuilder/selectNarrowLane` が許可リストから漏れていたため、このアクションだけを追加した。未知アクション・未知フィールドの拒否は維持する。UI 全体の再実装・状態管理方式の変更はしていない。
- **5 / CPU 境界**：`metroplex_ui_contracts` は renderer・Windows host・font・simulation をリンクしない。既存の JSON 試験に混在していた calendar／regional demand／road focus の検査は、内容を保って `ui_simulation_contract_tests` に分離。`cpu-contracts` preset は製品・shader・資産・Windows SDK の設定前に分岐し、7 件の CPU 回帰を通常の configure/build/ctest で実行できる。通常ビルドは同じ実装をリンクする。Linux 用ゲーム移植や engine 全体の target 分割ではない。
- **6 / カタログ**：現行 palette と履歴付き catalog が共通の順序付き登録手順を使う。grocery 中間版と first4 pass1 など履歴側だけが行う処理は明示的な archive hook として保持。UUID／revision／形状／材料／appearance／provenance／不変 snapshot を検査した。資産ファイルや保存形式は変更していない。
- **7 / D3D12MA** は導入していない。DX12 資源の実機計測を先に行うという区切りを維持する。

### Linux で実行した結果

| 検証 | 結果 |
|---|---|
| 新しい `cpu-contracts` preset、Tracy OFF | configure/build 成功、**7/7 CTest** 通過 |
| 同じ CPU 構成、Tracy ON | configure/build 成功、記録試験を含む **8/8 CTest** 通過 |
| 公式 v0.14.1 capture／csvexport | 接続成功。5 種類、計 **50 zone** の期待件数を実ファイルから確認。同じ出力先で再実行しても以前の記録を保持 |
| 動的 `ScopedZone` adapter | ON/OFF の厳格警告ビルド成功。動的名と空名 fallback の **2 zone** を実記録し、元文字列変更後の名前保持も確認 |
| OFF の依存 | `_deps` なし、compile commands に Tracy 定義／include なし、probe に Tracy／steady_clock symbol なし。OFF macro と adapter の `-O0` object に未解決 symbol なし |
| 実エンジンの zone 使用箇所 | Tracy ON で `profiling.cpp` と `population_lod.cpp` の object compile 成功。benchmark の ON/OFF 構文確認、OFF の engine＋benchmark link 成功 |
| JSON／キュー | 既存契約試験と追加試験が通過。型の等価性、数字文字列を誤変換しないこと、JSON に見える文字列、Unicode・NUL、無効入力に command を返さないこと、64 KiB 境界、入力寿命、FIFO、512 件上限、clear を検査 |
| RmlUi コマンドのソース確認 | ソースから完全な JSON literal として抽出できた **15 件**が共通 validator を通過。動的生成全件や RmlUi 実行の検証ではない |
| カタログ変更前後 | 両 mode 各 **94 entries**、過去 revision **401／241 件**。事前採取した **1,020 行**の inventory が全行一致（SHA-256 `04e9caf1cb7a3aabcc19ad988a06338c7c1fc47b05a32fe7a076a66fecabfb9e`） |
| engine と関連回帰 | 建物 catalog／geometry／worker、UI simulation、visual inspector、保存・復旧、BC7、資産一覧、LOD、鉄道を含む **21/21 CTest** 通過 |
| 保存統合 | `metroplex_tests --persistence-only`：**失敗 0** |

カタログの hash は float のビットを含み、生成器に libm 演算もある。Linux の固定 digest を Windows に強制せず、通常試験では factory/reset、旧形状の保持された生成定義、revision chain、snapshot の不変条件を検査する。完全な変更前後比較には `--compare-inventory SAME_TOOLCHAIN_BASELINE` を使う。今回の完全一致は GCC 14.2 / Linux / Release の結果であり、異なる compiler のビット一致を保証する主張ではない。

新規試験の初回にはテスト入力のタイプ名誤記と既存仕様に合わない拒否期待があり、試験を修正した。製品の検証を緩めて通したものではない。別途見つかった `selectNarrowLane` は上記の既存 UI／handler に根拠のある欠落修正。最終の関連試験に失敗は残っていない。GCC の既存警告は残る。

主要ログはクラウドの `/tmp/metroplex-structure-{final-build,tests,persistence,syntax}.log`、`/tmp/metroplex-cpu-contract-{build,tests}.log`、`/tmp/metroplex-integrated-tracy-{build,tests}.log`、`/tmp/metroplex-catalog-integration-compare.log`。実記録は `build/cpu-contracts-tracy/profiling-capture/capture-*/`、動的名の記録は `/tmp/metroplex-tracy-adapter-proof/`。これらの一時ログ／バイナリはリポジトリへ追加しない。

### 再実行と Windows 最終確認（未実施）

軽い CPU 試験は以下で再実行できる。

```sh
cmake --preset cpu-contracts
cmake --build --preset cpu-contracts
ctest --preset cpu-contracts
```

Tracy を試す場合は通常 build directory と分け、CPU 構成に `-DMETROPLEX_ENABLE_TRACY=ON` を指定する。対応する公式 v0.14.1 `tracy-capture` と `tracy-csvexport` のパスを `METROPLEX_TRACY_CAPTURE_EXECUTABLE`／`METROPLEX_TRACY_CSVEXPORT_EXECUTABLE` に設定すると CTest に実記録試験が加わる。外部ツールを指定しなければ probe のみで、接続成功を確認したことにはならない。

自宅では前節の壁・保存・配布確認に加え、次を確認する。

1. 確認用ブランチを更新して LFS 実体を揃え、`build.bat build` で MSVC／Windows 製品コンパイルを確認する。上記 CPU preset と `metroplex_ui_simulation_contract_tests`、`metroplex_building_catalog_compatibility_tests`、WebView2 probe を実行する。
2. RmlUi と Web UI の建設・道路（「一方通行・生活路」を含む）・鉄道操作、名前変更（日本語・引用符）、設定変更が従来通り動くことを確認。IME の確定／取消、DPI 変更、フォーカス移動、ドラッグ、F2 の HUD 表示切替も確認する。
3. コピーした既存セーブを開き、建物の形・材料・壁／詳細の順序、都市切替、別名保存と再ロードを確認する。元セーブは上書きしない。
4. 必要に応じ別 build directory で Tracy ON の probe と製品を Windows でビルドし、同じ v0.14.1 viewer/capture を localhost で接続する。通常配布用 preset は OFF を維持する。

**Windows / MSVC / DX12 / WebView2 / RmlUi の実行・実配布起動は未検証。** tree-sitter の補助確認では変更した Windows ソースに基準から増えたエラー文脈はなかったが、Windows compile の代用ではない。Linux 製品 main の Windows 専用ヘッダー依存、未取得 LFS 1,423 件、PowerShell 実行環境の不在は前節と同じ制約。JSON 処理量の削減や構造整理について、未測定の FPS／ロード時間向上は約束していない。

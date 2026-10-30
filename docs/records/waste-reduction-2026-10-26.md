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

## 追加：詳細部材の pass 分類と列車外殻の CPU 比較（2026-10-26）

起点は確認用ブランチの `76d88dfffa014cbb6c5ef27802f25216a2a77722`。開始時と公開直前の照合で remote master は `4ae50d6d15753ed15a85fa00638519591f1400f9`、remote の確認用ブランチは起点と一致し、開始時の作業差分はなかった。指定した `gpt-6.1-sol` の子エージェント2名が分類器／列車プローブを別ファイルで担当し、DX12 接続、共有ビルド、統合確認、Git 操作は主担当が行った。

対象は合意した A・B のみ。可視判定、動的解像度、motion vector／TAA、保存形式、資産、LOD、既存列車描画には変更を加えていない。

### A：詳細・小物・瓦礫の二重投入を限定的に省く

**`METROPLEX_EXPERIMENTAL_OVERLAY_PASS_RANGES` は既定 OFF。通常 preset は従来の二重投入を維持する。** ON の専用ビルドでだけ、GPU に渡す mesh が確定した時に純 CPU の `overlay_pass_ranges.h` で分類し、元の index buffer 内の連続範囲を参照する。shader、頂点、index、属性、転送量、PSO は変更しない。

- `basic.hlsl` の `main` → `trueOverlayTransparency` → `opaqueOverlayPS`／`transparentOverlayPS` の契約に合わせる。元の構造タグと、実際にアップロードする `authored_surface_tags` 適用後のタグを区別する。alpha test、歩行者の coverage fade、小物の距離 cutout、HDR alpha の反射情報は shader に残す。
- 一様な alpha／タグで判定できる三角形だけを片方に限定。煙は透明、動的 fire、alpha 境界付近、頂点間で異なる alpha／metadata、非有限値などは両 pass に残す。不正な topology／タグ対応は分類を使わず従来範囲へ戻る。この fallback は既存入力の再生であり、不正 geometry を修復する機能ではない。
- 各 pass 内の元の index 順序・重複回数と、既存 culling が選んだ範囲を保持する。三角形の並べ替えや新しい透明 sorting は行わない。専用 glass pass も変更しない。
- 分類後の連続範囲が合計256を超えた mesh は全体を従来経路へ戻す。細分化による draw call と CPU メモリの増大を制限するが、256以内でも draw call が増える場合はあるため、実機の CPU/GPU 時間で判断する。
- 詳細の現行／保留分類を対応する GPU buffer 世代と一緒に交換する。通常更新中の完成済み表示、都市 epoch、部分 upload、フェンスによる退役は維持する。影は分類を一切使わず元の全範囲を描く。
- 診断用 `set_overlay_pass_range_bypass(true)` で同じ resident buffer の従来描画へ戻せる。既定 OFF のビルドを、この API で ON にすることはできない。

既存 building detail 試験の **94件の revision-one カタログ**から生成した詳細 mesh で、CPU の投入候補を集計した。実都市や GPU rasterization の計測ではない。

| 指標 | 結果 |
|---|---:|
| 元の詳細三角形 | 254,586 |
| 従来の2 pass 合計 | 509,172 |
| 分類後の2 pass 合計 | 258,480 |
| 曖昧なため両 pass に残した三角形 | 3,894 |
| 範囲上限などによる mesh 全体 fallback | 0 |

この fixture では投入候補が約49.2%減る。**フレーム全体の triangle 数・GPU 時間・FPS が同率で改善する意味ではない。** 元の三角形が少なくとも一方に残り、同じ pass 内で重複せず、64三角形単位の既存 culling 境界から逸脱しないことを検査した。

### B：既存中間車の不透明な剛体外殻だけの比較

`tools/rail_geometry_probe/` は独立した CPU 実行ファイルで、製品 renderer から参照しない。Orange Line preset の **car index 3、19.5 m 中間付随車**の金属外殻／屋根を選び、現行 `append_tokyo_commuter_car_raw` が使う `product::commuter_body` と同じ開口・材質・色を使った。元の `build_commuter_train_visual` が生成する頂点の連続部分に実在し、その区間を跨ぐ三角形がないことも検査する。

局所 mesh を1回生成し、1個48 bytes の float 3×4姿勢行列を更新する方式と、同じ外殻を各姿勢で CPU 再生成する方式を比較した。**同一外殻10個、120フレーム、直線上で同じ yaw・移動量**。実際の異なる10両編成全体を共有した比較ではない。三角形は両方式とも毎フレーム7,460で、削減するのは CPU 再生成と転送候補データである。

| 指標 | 現行生成方式の外殻だけ | 共有外殻＋姿勢のモデル |
|---|---:|---:|
| 120フレームで CPU 生成する頂点 | 943,200 | 初回786 |
| 定常1フレームの転送候補 bytes | 474,660 | 480 |
| 初期 geometry を含む合計 bytes | 56,959,200 | 105,066 |

1外殻は786頂点・2,238 indices・746三角形、geometry は **47,466 bytes**（48-byte vertex、32-bit index、1-byte structural）。bytes は実際の生成件数から計算した **upload payload のモデル**。DX12 転送を実行した値ではなく、allocator の余剰、resource alignment、frame slot、draw metadata を含まない。共有 geometry の寿命・GPU shader／instance 入力・全描画 pass の接続は未実装。

実生成器との **50姿勢**比較（0／±16 km と小数座標、5 yaw、2標高）で indices・材質・色・UV・構造タグは一致。float 行列と packed normal の回転には丸め差があり、最大位置差は原点付近0.000000954 m、遠方0.000976563 m、法線角差0.158414°。試験の許容値は原点付近0.000003 m／遠方0.003 m／法線0.25°。bit単位の全属性一致や見た目の同等性を主張しない。非有限入力12例と検証対象外の座標の拒否も通過した。

任意の `--benchmark` は warmup20回、各方式200回、順序を交互にして測る。GCC14.2／Linux／Release の今回の平均は10外殻生成 **469.57 µs/frame**、姿勢データ作成 **0.098 µs/frame**。後者は極小処理で時計 overhead の影響も大きい。共有 mesh の初回生成は定常時間の外、頂点の GPU 変換や描画はどちらにも含まない。全列車の処理時間・ゲームの FPS への外挿はしない。時間の閾値を回帰試験には設けていない。

**未対応**：曲線での車体／台車姿勢、台車・車輪、連結、窓・ガラス、ドア、選択表示、影、pitch／roll、完全な編成。同じ外殻の payload を減らせることは示せたが、既定描画への採用は行っていない。

### Linux 検証の実結果と限界

- engine と関連ターゲットの Release ビルド成功。分類、列車プローブ、建物本体・詳細・worker、都市切替、mesh visibility、鉄道、既存 UI／カタログ／保存復旧／資産一覧／BC7／LOD を含む **26/26 CTest通過**。
- `cpu-contracts` の configure/build 成功、**8/8 CTest通過**。分類器単独は厳格警告と ASan／UBSan でも通過。
- 分類試験は alpha 境界、材質・タグ・packed profile、煙／fire／歩行者／透明窓、未分類 fallback、範囲上限、全整列部分範囲、元 index の順序／重複回数、頂点／属性の非変更を検査する。
- 着手時の回帰6件のうち4件は成功、2件は executable 未ビルドで `Not Run`。対象をビルド後に両方通過した。既存 GCC 警告は残るが、今回の最終関連試験に失敗はない。
- DX12 smoke に同一 resident geometry の filter／bypass 画像 hash、投入候補数、shadow cache OFF との同等性検査を追加したが、**Windows 専用のため未実行**。renderer.cpp／smoke は tree-sitter error0、renderer.h は基準からある4件で追加文脈0。これは MSVC コンパイルの代用ではない。
- Windows／DX12 の見た目・フレーム時間・GPU性能、WebView2／実配布起動は未検証。LFS は1,423件すべて pointer のままで、画像 payload を使う確認は未実施。今回必要な CPU geometry fixture は manifest とテキストモデルから検証した。

主要ログ：クラウドの `/tmp/metroplex-render-{build,final-build,tests,final-tests,cpu-tests}.log`、`/tmp/metroplex-rail-geometry-comparison.log`。一時バイナリとログは commit しない。

Linux での再実行：

```sh
cmake --preset cpu-contracts
cmake --build --preset cpu-contracts
ctest --preset cpu-contracts
# 通常の engine テスト構成を使う。CPU-only preset には列車生成器を含めない。
cmake --build build/linux-review --target metroplex_rail_geometry_probe metroplex_building_detail_tests
build/linux-review/bin/metroplex_rail_geometry_probe --benchmark
ctest --test-dir build/linux-review --output-on-failure -R '^metroplex_(rail_geometry_probe|building_detail_tests)$'
```

### 自宅 Windows の短い最終確認（未実施）

1. 確認用ブランチの最新 commit と LFS 実体を揃える。普段のセーブはコピーを使う。通常製品は `METROPLEX_EXPERIMENTAL_OVERLAY_PASS_RANGES=OFF` で build し、これまでの壁・ロード・鉄道・保存の確認を行う。
2. Visual Studio の開発者シェルで、別の build directory にだけ ON を指定する：

```powershell
cmake --preset web-ui-release -B build/overlay-pass-review -DMETROPLEX_EXPERIMENTAL_OVERLAY_PASS_RANGES=ON
cmake --build build/overlay-pass-review --target metroplex metroplex_dx12_authored_tiles_smoke metroplex_overlay_pass_ranges_tests metroplex_rail_geometry_probe
ctest --test-dir build/overlay-pass-review --output-on-failure -R '^metroplex_(dx12_authored_tiles_smoke|overlay_pass_ranges_tests|rail_geometry_probe)$'
```

3. smoke の `overlay-replay.png`／`overlay-filtered.png`／`overlay-uncached-shadows.png` の hash が同一で、ON の投入候補数だけ減ることを確認する。同じ smoke を OFF の通常構成でも実行する。可能なら Debug／DX12 debug layer の検証も行う。
4. ON/OFF を同じ都市・カメラ・品質で比較する。近景の看板・植栽の alpha test、煙／火災、歩行者と小物の fade、透明窓／反射、影、配置小物と倒壊瓦礫を見る。初回ロード、同都市更新、都市切替、Near/Mid 遷移で詳細の欠落・ちらつきが増えないことを確認する。
5. 既存 performance CSV／PIX で detail の GPU時間、CPU render時間、draw calls、frame p95/p99 を比較する。見た目や CPU 時間が悪化した場合は **OFF の既存構成に戻す**。Linux の件数だけを理由に既定 ON に変更しない。列車プローブの成功を、列車の DX12 instancing が完成した証拠として扱わない。

## 追加：CPU 検証の再利用と火災・ゾーニング処理（2026-10-26）

起点は `review/waste-reduction-20261026` の `fe3a3a05457f92a4b46eaa9593c103732b9f31e9`。着手時に checkout と remote の一致、clean な作業ツリー、remote master `4ae50d6d15753ed15a85fa00638519591f1400f9` を確認した。指定された `gpt-6.1-sol` の子エージェント3つへ economy/fire、rail、zoning を分担し、共有ビルド・等価性確認・計測・統合は主担当が行った。

### 採用した限定変更

1. **テナント検証**：`AggregateEconomy` が所有するテナント配列は、reconcile と restore だけが置き換える。変更前に検証済みフラグを無効化し、完全なテナント検証後に地区数と一緒に記録する。tick 内だけこの結果を再利用し、動的な会計・経済状態は毎 tick 検査する。公開 `validate_invariants()` は常に全検証。途中で失敗する restore、地区数変更、clear、copy/move も試験した。検証用の2フィールドは保存・hash に含めない。
2. **鉄道 UI の運行前検証**：`RailVehicleRuntime::make_plan()` の1回の呼び出し内だけ、駅の stop/port 情報を保持して各経路端点のアンカー解決と旧駅の接続判定に再利用する。寿命はその bind 内だけで、長期キャッシュは導入していない。全駅分の一時領域を使う代わりに、区間ごとの反復生成を除く。開業可否・車庫・編成長・ホーム・実際の運行開始検査は維持する。
3. **火災の派生集計**：公開 `damage()` は従来どおり即時に集計する。`advance_fires()` 内では被害計算、順序、状態遷移、占有率と各 revision 更新をそのまま実行し、建物が変わった時の全都市集計を最後の1回にまとめる。最後の火災を含む hash 再計算も必要なので残す。中間に callback や集計の利用者はない。ただし公開 mutable access で古い建物参照が残る場合は、中間検証の `stable` 値まで保つため従来の逐次経路へ戻す。対象参照の事前確認は最初の被害処理時だけ行い、idle／phase-only 更新で全対象を追加走査しない。
4. **列車 tick 内の計画検証**：各計画の整合性結果を同じ tick 内の編成間で共有する。毎 tick 上書きし、再構築成功後は新計画を検証、失敗後は無効扱いを保持する。速度制限・ホーム・線路・運行状態の変更を次の tick へ持ち越すキャッシュは導入していない。
5. **ゾーニング**：全入力が空なら terrain sampler／道路索引を作る前に空 mesh を返す。hover が空の時は、キャッシュ済みベースを既存の同期コピー型 `set_preview_mesh(const RoadRenderMesh&)` に直接渡し、main の一時コピーだけを除く。従来の空 append でも生成されていたゼロ structural tag は worker 結果の採用時に1回だけ補う。これによりキャッシュに1 byte/vertex（98,304セルなら393,216 bytes）増えるが、約21.2 MB のベース一時コピーを繰り返さなくなる。hover がある場合の base→hover 順序、renderer 所有コピー、upload/revision、worker の世代判定は維持する。

ジョブの全面一括化、更新頻度・精度の低下、保存形式変更、長期の鉄道キャッシュ、renderer の所有権変更は採用していない。既存の描画試作は引き続き **default OFF**。列車頂点再生成の全面置換や新しい描画経路は今回の対象外。

### Linux の等価性・回帰結果

| 検証 | 実結果 |
|---|---|
| 着手時の既存関連試験 | 保存・鉄道3件、economy／災害／tenant／zoning等7件、計10件通過 |
| 完全再ビルド後の関連 CTest | 新規3件を含む **13/13 通過** |
| 既存 CPU contracts | **8/8 通過** |
| `metroplex_tests --persistence-only` | **失敗0** |
| economy/fire の変更前後比較 | 月次境界・会計 totals/hash、建物／区画／火災／集計／占有率、ledger、revision のトレース一致 |
| rail の変更前後比較 | 状態・姿勢・停車・保存復元・失敗ステータス等 **376,848 bytes が完全一致** |
| zoning の変更前後比較 | 属性・indices・順序・構造タグ・counter を含む fingerprint 一致。全8入力組合せ、並列閾値前後、古い worker 結果の拒否も通過 |

比較には起点のヘッダーと static library を保存し、同じ公開 API の試験を変更前・変更後の両方へリンクした。fire は通常被害、廃墟化、焼失、修復可能な消火、同一 tick 再呼び出し、単独 damage、参照の世代不一致・欠落、燃焼中の撤去を検査する。rail は現行駅と旧駅、複数計画の一部だけ無効、線路無効化、速度制限、ホーム変更、編成がホームに収まらない再構築失敗、休止・再開、保存復元を検査する。旧駅の内部線路が restore 時に修復される既存仕様も維持する。

トレース SHA-256：economy/fire `efaa970bdfaf2196535cda83fc59d7b214b8da118dd936b43c484662ee61ac55`、rail `d1e846308b8da6e18226d9e1db39ca611a491f6b788eebf4bf8709010c27a1ed`。同一 GCC/Linux 条件の前後比較であり、この digest を別 compiler の Windows 試験へ固定しない。

途中の試験入力・型指定の誤りは修正した。旧 library と ABI が変わった新 economy object を混ぜた一時試験は不適切なため破棄し、依存 object を完全に再ビルドした結果だけを採用した。最終の関連試験に失敗はなく、新規3試験の厳格警告確認も通過。既存ソースの GCC 警告は残る。

### 同条件での CPU 比較

Linux KVM／AMD EPYC 9V74、5論理 CPU 表示・cgroup 4 CPU 割当、GCC 14.2.0。エンジンは Release `-O3 -DNDEBUG`、Tracy OFF。プローブは simulation/UI が `-O3`、rail が `-O2`。旧・新それぞれ同じ条件でビルドし、コンパイルや他の試験を停止して **旧→新→新→旧（ABBA）** を直列実行した。表の範囲は2回の run の中央値または p95 の最小〜最大で、信頼区間ではない。VM 外部の負荷は制御していない。

| 処理・合成条件 | 旧中央値 ms | 新中央値 ms | 旧 p95 ms | 新 p95 ms |
|---|---:|---:|---:|---:|
| 全不変条件検証、テナント1万 | 0.602–0.626 | 0.0584–0.0585 | 1.021–1.181 | 0.061–0.063 |
| 全不変条件検証、テナント10万 | 12.085–12.696 | 0.0587–0.0592 | 14.477–17.724 | 0.067–0.109 |
| 経済 tick 全体、テナント10万 | 12.224–12.850 | 0.159–0.163 | 14.605–17.866 | 0.218–0.237 |
| 火災更新全体、1万建物・32火災 | 23.872–24.223 | 1.208–1.209 | 25.781–27.943 | 1.391–1.462 |
| 火災更新全体、10万建物・1火災 | 19.471–20.397 | 19.586–20.521 | 23.522–25.126 | 20.255–22.747 |
| 火災更新全体、10万建物・8火災 | 109.993–112.452 | 18.909–21.336 | 113.352–119.272 | 23.802–34.247 |
| 火災更新全体、10万建物・32火災 | 402.159–413.122 | 18.562–21.710 | 419.032–456.978 | 19.995–31.014 |
| 開業可否1回、現行駅・128区間・16編成 | 5.635–5.808 | 0.1838–0.1840 | 5.775–6.509 | 0.224–0.230 |
| 開業可否1回、旧駅・128区間・16編成 | 16.844–17.554 | 0.266–0.269 | 19.920–22.050 | 0.324–0.437 |
| 列車 tick 全体、現行駅・128区間・16編成 | 0.315–0.327 | 0.0402–0.0403 | 0.398–0.496 | 0.053–0.064 |
| 列車 tick 全体、旧駅・128区間・64編成 | 2.494–2.581 | 0.2428–0.2433 | 2.766–2.791 | 0.315–0.369 |
| 空 zoning 呼出し、道路除外5,000件 | 0.628–0.656 | 約0.00003 | 0.693–0.768 | 約0.00004 |

- 経済：144地区・人口30万人、就業容量入力と infrastructure feedback 有効。ウォームアップ16 tick、計測32 tick。月次境界の外で測り、変更時の完全検証・reconcile の費用は上表の tick に含めない。テナント以外の動的検証も表の「全不変条件検証」に含む。全ケースで旧新の最終 hash・安定判定が一致した。
- 火災：有効な永続状態を毎回復元し、idle 対照の後の `advance_fires(20)` **全体**を9回計測。復元・事前検証は計測外。全建物集計だけの時間ではない。9標本の nearest-rank p95 は最大値で、1火災の条件では改善がほぼないことも示している。被害量・最終 hash は全 run で一致。10万建物・32火災の現実の発生頻度は未確認。
- 鉄道：同じ25.6 kmの直線、2駅、1サービス、128区間（全体138 edge／141 node）。5回ウォームアップ、31標本、開業可否は1標本3呼出しの平均、tick は1呼出し。現行駅と旧駅を区別し、旧駅の極端な512区間ケースは今回は増やしていない。建物・交通・描画・UI 全体を含む実都市の計測ではない。
- zoning：41標本、5回ウォームアップ。新しい空呼出しは時計等の overhead に近く、ナノ秒単位の速度倍率には意味がない。ベース一時コピーの削減はソースと payload 比較で確認したが、Windows main／DX12 setter／GPU 転送を含む所要時間は未計測。renderer 側の必要なコピーと転送は残る。

これは関数・合成 fixture の CPU 比較であり、Windows の実都市、FPS、フレーム p95/p99 の改善率へ換算しない。高速化再生で変わる呼出し回数や実都市のテナント数・路線・災害頻度も、この表だけでは判断できない。

クラウドの再現資料は `/tmp/metroplex-cpu-implementation/` の `compare_probes.py`、`probes/`、`comparison.json`、`before-*.txt`／`after-*.txt`、`final-build.log`、`final-ctest.log`、`persistence.log`、`cpu-contracts.log`、各 `*.trace`。プローブは前回監査の実コードを再利用し、合成規模を限定している。一時 binary／計測結果は製品配布へ含めない。

### 再実行と自宅 Windows 確認（未実施）

新規試験は通常の engine 構成へ登録した。`cpu-contracts` preset は小さな境界試験専用のままで、次の engine 試験を含めない。

```sh
cmake --build build/linux-review --parallel 3 --target metroplex_cpu_economy_fire_tests metroplex_cpu_rail_reuse_tests metroplex_cpu_zoning_tests
ctest --test-dir build/linux-review --output-on-failure -R '^metroplex_cpu_(economy_fire|rail_reuse|zoning)_tests$'
build/linux-review/bin/metroplex_tests --persistence-only
```

1. Windows では確認用ブランチと LFS 実体を揃え、通常の MSVC 製品ビルドと上記3試験・保存回帰を実行する。描画試作は OFF のまま確認する。
2. 元セーブのコピーを使い、等速／高速の月次境界、建設・撤去、税収・雇用・企業会計、別名保存と再ロードを確認する。同じ入力を使う場合は起点の `fe3a3a0` と比較する。
3. 現行駅／旧駅を持つ路線で、UI を閉じた時・開いた時・一時停止中の操作応答、運行開始拒否理由、速度制限・ホーム変更、線路撤去、休止／再開、保存再ロードを確認する。無効路線の列車が進まず、別の有効路線へ影響しないことを見る。
4. 災害の試験用都市で複数火災、消火、廃墟化、燃焼中の撤去を確認する。元セーブへ被害を与えない。被害と会計を確認し、可能なら火災更新が重なる frame の CPU 時間を記録する。
5. zoning の hover／paint／erase、ズーム、道路・地形編集、都市切替を確認する。格子・プレビューの色と透明順序、古い格子の残留やちらつきが増えないことを見る。通常操作と更新発生 frame を分けて CPU 時間を記録する。

**Windows／MSVC／DX12／WebView2／RmlUi・実都市の最終動作は未検証。** main の tree-sitter 比較では基準から増えたエラー文脈は0だが、Windows compile の代用ではない。今回の CPU fixture は LFS payload を必要とせず、資産実体・配布起動の検証範囲は拡大していない。

## メモリ保持と日付付き記録の照合

起点は `e9af23c89690bcbc65c7c034b14898dca891d3fd`。作業開始時に checkout と remote の確認用ブランチが一致し、remote master は `4ae50d6d15753ed15a85fa00638519591f1400f9`、作業ツリーはcleanだった。Linux検証後、メモリ修正2件と関連試験・記録を同じ確認用ブランチへcommit/pushする承認を得た。masterへの取り込み・PR・配備は対象外。

### 記録の対象確認（調査終了・削除なし）

現ツリーとクラウド内のもう一方のcheckoutを検索し、当初6コミットだった浅い履歴をmaster側へ200段深め、207コミットのファイル名履歴も照合したが、「作業内容-202610XX.md」という実名・同名系統は見つからなかった。取得範囲の最古の日付は2026-10-04で、全履歴を確認したとは扱わない。類似候補は次の6件で、用途が異なり対象を特定できなかった。その後ユーザーが探索・統合・削除の依頼を取り下げたため、候補文書を保持して調査を終了した。原仕様・進捗/TODO、日付付きJSON証拠や画像入力も削除しない。

| 候補 | 本体との対応と残る役割 |
|---|---|
| `docs/records/industrial-medium-2026-10-09.md` / `industrial-heavy-2026-10-09.md` | 本体の工業建物に反映済みの設計根拠。`industrial_medium.cpp` / `industrial_heavy.cpp`、現行・旧版の計20 asset projectがprovenanceとして参照。正式docsの入口も保持を明記。単純削除しない。 |
| `docs/records/glass-ui-review-2026-10-23.md` | Glass既定化・dock・自治体ブラシは実装あり。都市ネットワーク全画面modalの統合、都市ツール配置、CSS/icon統合など未完提案も混在。削除・大規模UI改修へ自動展開しない。 |
| `references/docs_archive/workshop_polish_20261009.md` | repair-workshopの制作・旧revision互換に対応。`scripts/review_workshop_polish.py`のsource receipt入力でもあり、単純削除しない。 |
| `references/docs_archive/NEW200K_20261001.md` / `NEW200K_DENSE_20261001.md` | 本体のNew200K fixtureと起動・試験経路は存在する。当時の比較・改善候補を含む過去記録で、現在の合格/未解決をそのまま表さない。今回の移管対象から除外。 |

対象を特定しないまま、別の記録を消して統合完了とは扱わない。この照合に伴うファイル削除・記録移管は行わずに終了した。

既存の整理履歴は確認できた。2026-10-23の `f7b1248` は `docs/workshop_polish.md` を現在のarchiveへ移動し、`workshop_interior_proof.md` や工業・住宅の古いレビュー類を削除している。記憶された名前のファイルがその中にあった証拠はなく、既に整理済みの記録と新たな未完作業を区別する。

### 採用した限定修正

1. `growable_building_mesh.cpp` の建物・appearance・construction templateのcache hitを、全メッシュのdeep copyから不変原本のpin付き参照へ変更した。miss時の生成・cacheへの登録、建設中detailの空出力、出力側のdamage/signageは同じ。cache原本・編集元・非同期世代は残す。減るのは建物ごとの一時コピーと割当であり、cache全体の常駐量ではない。
2. `dx12_renderer.cpp` の列車／道路actorの空メッシュ経路は、従来は各slotのDEFAULTと専用UPLOADを無期限に保持していた。120描画frameの猶予後、当該slotの既存fence待機を経てUPLOADを解放し、DEFAULTを既存の保守的なfence退役へ渡す。変更のないempty revisionも対象。非空・一時停止・短時間非表示の保持は同じ。空からの再表示では資源再作成の費用が発生し得る。

メモリ所有の棚卸しでは、次を変更しないと判断した。

- 建物本体の圧縮scratchは転送完了まで必要で、現行でも転送queueへ全量を渡すと解放済み。詳細tileのCPU surface tagも転送後解放済み。
- async railはsnapshotとfutureを所有し、結果をmoveしてepochで旧結果を棄却する。建物scene/cacheはshared ownershipで都市・root・世代を区別する。
- 道路segment原本と合成meshは編集再構成に必要。水面のstructural/traffic列統合は公開CPU契約を変えるため見送った。
- 動的actorの非空な2 slot分のDEFAULT/UPLOAD、補間用previous vertex、描画中資源、旧表示と置換uploadの重なりは必要。共通DEFAULT/UPLOAD poolは既に各16 MiBに制限されている。
- 既定OFFのoverlay比較、列車の独立probe、保存・LOD・資産互換、頂点異常の監視は変更しない。頂点異常のストレス試験は実施していない。

### Linux検証と数値の範囲

Release engineの増分buildと関連CTest **8/8**、独立CPU contracts **10/10** が成功（両集合には重複あり）。新規のpin/retention試験はcold/warm参照・eviction後の寿命、非空保持、120 frame境界、empty revision継続、再出現、2 slotの独立性、serial再開始を確認した。pin試験はASan/UBSanも成功。関連回帰にはbuilding base/city presentation、growable physical bounds、overlay分類、zoning、upload deltaを含む。新規2試験の厳格警告付きsyntax検査も成功。

本体出力の旧新比較は37 fixture × 5 layer × cold/warm。construction進捗、回転・階数、2種類のsign appearance、地形編集、Growing/FullyDeveloped/Burned damage、Dining tenant signageを含む。頂点・index・structural・rigid metadata・描画IDを含む371行が完全一致し、両traceのSHA256は `6a815997bf58024c05353c1f77efc7050f529626744db4a4e3bf0184d9b6e960`。

小さな単一warm Combined fixtureで、実関数中の `operator new` 要求量は **23,419 bytes/16回 → 20,815 bytes/13回**。2,604 bytes・3割当の削減であり、RSSや街全体のRAM減少量ではない。Linux/GCC14.2、Release engine（O3/NDEBUG、Tracy OFF）、probe O2、同一fixtureの比較。時間/FPSの向上は測っていない。

GPU側の削減は理論上、期限を過ぎた空slotが所有する3本のDEFAULT容量と3本のUPLOAD容量の合計が対象。たとえば各slotの合計容量が128 MiBなら2 slotでDEFAULT 256 MiB、UPLOAD 256 MiBが退役/解放対象になるが、これは仮定例で実都市の測定値ではない。DEFAULTはGPU完了と既存16 MiB poolの影響を受ける。WindowsのVRAM/RAM使用量は未測定。

証拠: `/tmp/metroplex-memory-{build,tests,contract-build,contract-tests,syntax}.log`、`/tmp/template_mesh_output_probe.cpp`、`/tmp/template_mesh_output.{before,after}.txt`、`/tmp/template_mesh_allocation_probe.cpp`、`/tmp/template_mesh_allocation.{before,after}.txt`。DX12のtree-sitter比較はcpp 0→0、header 4→4で新しいエラー文脈なし。これはWindowsコンパイル/実行の代替ではない。途中の未存在target指定とPython module探索パス不足は検査手順を修正して解消し、製品の失敗として数えていない。

### 自宅Windowsで残る確認

1. MSVCで製品と新規2試験をbuildし、通常の描画比較は既定OFFを維持する。
2. 建設中・完成・火災被害・看板付き建物を含むコピー都市で、表示、編集、都市切替と再ロードを確認する。
3. 列車・道路actorの多い場面から、本当に対象meshが空になる場面/都市へ切り替える。短時間の復帰、120描画frame超後の復帰の両方で車体・影・ガラス・補間が戻り、古い都市の表示が残らないことを確認する。
4. 一時停止した非空表示は保持されること、長時間空になった後のRAM/VRAMと退役資源が落ち着くこと、復帰frameの再割当停止が許容範囲かを確認する。DX12 debug layerで資源寿命の警告も確認する。

Windows/DX12/実配布起動・device復旧は未検証。今回のLinux試験は資産のLFS実体を要求しない範囲で、LFS不足や実画素の受入範囲を広げていない。

## 実験的な自然地形と地形表示切替（レビュー用実装、2026-10-26）

基点は `e0dbf2c75f449c2e870914bb8284beaf8515eeb3`。開始時の checkout と remote `review/waste-reduction-20261026` が一致し、remote master は `4ae50d6d15753ed15a85fa00638519591f1400f9`。今回の変更はユーザー承認を受けて同じ確認用ブランチへ公開する。masterへは取り込まない。既定の日本地形、旧生成方式、過去の最適化と既定OFFの描画試作は保持する。

### 実装と互換性

- New World の実際のカードに **自然地形（実験版）** を追加。安定ID `NaturalTerrainV1`、fixture値 **7**、生成版 **17**。UIの選択・seed変更・プレビュー・型付きコマンド検証・作成・保存・ロード・UIへの再表示を接続した。既存9選択肢のID/順序と既定選択は維持。
- `natural_terrain.{h,cpp}` は、49.152 km四方の有限領域に、不規則な海岸を持つ島、連続した主山脈と支脈、丘陵・低地、優先洪水法による流下先/集水量、盆地・湖・河川を生成する。領域外は海底へ連続する。193×193の広域設計格子（256 m）を滑らかに補間し、既存heightfieldページ/編集/LODを使用する。洞窟・voxel・侵食simulationの導入ではない。
- 開始点は自然に乾いて緩やかな512 m近傍を探索し、そこを既存のworld原点に移す。開始点のための円盤状平坦化は行わない。生成済み広域データは不変・共有所有で、ページ/worker/snapshotごとの再構築を避ける。弱参照レジストリは期限切れentryを除去する。
- 保存container/sectionの形式は変更せず、既存のfixture/seed/generator_versionを保存する。版17とNaturalの不正な組合せ、未知fixture/版、Naturalの海面変更を拒否する。編集済みページを保存し、未編集部分を版17から再生成する。将来の地形変更は新しい生成版を追加し、17を再解釈しない。代表高さ/開始点の固定期待値試験を追加した。旧実行ファイルには版17の保存を読ませない。
- Naturalだけに既存の連続法線、岸付近の細分化、遠景の接続頂点生成を適用。海・湖・川の水面は同一の地形/水判定から切り出し、川ごとの重複ribbonで合流部を重ねない。乾いた地面の高さを水面datumにする不具合と、乾地の海面datumを山間河川へ線形補間する不具合を統合試験で検出・修正。盛土後の水面も切り取る。旧方式の水際処理は変更しない。
- 新規作成の既存GUIが送る `newWorldPreset` / `newWorldCreate` が検証許可リストに未登録だったため、必要なschemaを登録。重複キー、64 KiB、文字列長、Unicode、許可field、protocolVersionの検査を維持。作成receiptのrequestIdだけ既存GUI契約どおり文字列として検証する。

### 下部バーの表示切替

**なし → 等高線 → 標高ヒートマップ → なし**。初期値はなし。ボタンの状態/アクセシビリティ名、凡例、native snapshotと検証済みcommandを接続し、建設tool変更とは独立させた。再起動時はなしに戻す表示専用状態で、地形・当たり判定・セーブ地形を変更しない。

- 等高線はworld標高に固定した5/25/125/625 m間隔。画素より密になる線を消し、平地全体が線色になることを抑制する。カメラが動いても基準高さは変わらない。
- ヒートマップは **基準面0 mからの標高**。固定凡例は −50 / 0 / 50 / 200 / 500 / 1500 m。海面・湖面・河川面は元の表示を保つ。**水面下の実水深を色分けする機能は今回未実装**。地形所有の水面には統一した川床depthがないため、海抜を水深と称して表示しない。
- terrain色passのuniform分岐のみで有効化し、道路・建物・建設preview・影のshaderは変えない。なしでは線/色計算を省く。診断debug表示を優先する。見やすさ、夜間、他情報ビューとの組合せはWindows受入が必要。

### Linux検証結果

GCC 14.2 / C++20、Release、AMD EPYC 9V74のクラウドVM（5 vCPU）。Sol 6.1子を生成器・GUI・試験・描画に分担し、主担当が水/保存/遠景の統合と最終検証を実施した。

| 検査 | 結果 |
|---|---|
| エンジンと関連native試験のbuild | 成功。Windows専用main/DX12 C++のMSVCコンパイルは対象外 |
| 関連CTest | **13/13合格**：Natural、表示計算、New World、JSON、Blueprint、地形staging、LOD範囲、日本DEM、道路整地、地形cutout、保存復旧、保存建物bytes、core simulation |
| 純CPU契約集約 | **11/11合格**。最後のprotocolVersion拒否追加後も合格 |
| 最終のJSON/queue/New World契約 | **3/3合格** |
| 保存集約/地形編集集約 | `metroplex_tests --persistence-only` / `--terrain-edit-only` とも **失敗0** |
| 新方式 | 3 seedの再生成一致・seed差、全高さ有限、Xページ境界の高さ/水属性一致、開始点、河川の実sample流下順、編集/盛土水際、海/湖/川mesh、保存file roundtrip、無効configの原子的拒否、固定版期待値を確認 |
| 追加の限定probe | seed 0〜99の河川中心9点/segmentでdry/逆勾配0、開始点近傍の乾燥を確認。全uint64 seedの保証ではない |
| 旧方式比較 | 基点archiveと旧headerで作ったprobe対新archive：12生成版×441高さsample、12個のbit hashが完全一致（1/3/5/6/7/8/9/10/11/12/13/16） |
| GUI model/markup | **30/31合格**。選択ack待ち、戻る/cancel/reopen、重複create抑止、3モード巡回と連打、古いsnapshot、建設状態変更を確認。唯一の失敗は以前からのタイトルPNGのLFS pointer/hash不一致 |
| HLSL | 公式Linux DXC 1.9.2609.5でterrain `main` VS / `mainPS` PS / `terrainShadowPS`を全てコンパイル成功。DX12実行の代用ではない |

全機能の `metroplex_tests` も実行したが、未取得LFS画像のinvalid JPEGと、CTestの作業ディレクトリに期待する `assets/ui/icons/metroplex_ui_icons.masset` がないため途中abort。配置先 `bin/assets` の生成atlasは存在する。既存のアセット環境不足を合格扱いせず、abort後の全機能は未検証。テスト期待値のうち「最大対応版=16」だけ新方式追加に合わせて17へ更新し、旧16の定数/形状検査は維持した。

### オフライン地形図と限定計測

`build/natural-terrain-review/`（Git対象外）に3枚のPNG、`natural_metrics.csv`、`natural_preview.cpp`、旧新hash一覧、16 km遠景probe結果を保持。PNGは512²の高さ/陰影/河川線から作った**オフライン地形図であり、DX12スクリーンショットではない**。白十字は自然開始点。previewでは細い川に説明用の線を重ねている。

| seed | 広域生成中央値 / 5回中最大 ms | 広域データ bytes | 最高点 m | 陸地中の傾斜5%未満 | 開始512 m範囲の高低差 m |
|---|---:|---:|---:|---:|---:|
| 1000 | 23.11 / 24.43 | 2,533,032 | 2,512.7 | 42.2% | 3.30 |
| 2731 | 22.09 / 22.49 | 2,524,612 | 2,115.0 | 43.0% | 4.02 |
| 9001 | 22.34 / 22.57 | 2,523,708 | 2,266.5 | 44.5% | 3.55 |

sample単体は512²点の1走査で約100〜105 ns/点。広域データ量はvector容量合計で、allocator overhead・denseページ・GPU資源は含めない。seed1000、0.5 m source spacing、原点中心16×16 kmのCPU遠景meshは単発 **1,053 ms**、地面62,221頂点、水面215,667頂点、process最大RSS **51,160 KiB**。これは初回非同期mesh生成も含む別の処理で、23 msの生成器構築値に含めない。いずれもWindowsロード時間/FPS/VRAMへ換算しない。

初稿の四角い海岸は地形図確認後に修正した。現在も主島と主山脈を軸にした一つの生成族で、全地理タイプを網羅しない。256 m流域格子のD8方向による河川の折れ、priority-flood由来の湖面/盆地の単純さ、遠景の小河川取りこぼしやLOD切替時の見え方は実験版の限界。侵食・蛇行・洞窟・無限の新しい陸地まで完成したとはしない。

### 自宅Windowsでの短い受入

1. LFS実体を揃えた確認用ブランチ上でMSVC製品buildと上記native試験を実行。新規作成の既定が日本のまま、旧保存と旧9モードが開けることを確認。
2. 自然地形（実験版）を選択、seed変更、戻る/cancel/再度開く、作成連打を試す。1000/2731/9001で開始地点の地面・水・植生・カメラ接地を確認。同seedの再作成で地形が一致することも確認。
3. 川の合流・湖岸・海岸・山を近景〜遠景へ移動。水面の段差/重なり、川床露出、LOD穴、ロード中の欠落を確認。道路・鉄道・橋のpreviewと敷設、地形盛土/掘削後の水際を確認する。保存して終了/再開し、編集と未編集部分の両方が維持されることを確認。
4. 下部ボタンを「なし→等高線→標高→なし」と連打し、道路建設中/通常選択/日夜/ズーム/他情報ビューで確認。等高線がカメラと一緒に移動しないこと、道路previewが読めること、なしに戻ること、水面を水深色と誤認させないことを確認。
5. DX12 debug layerのエラー、初回遠景生成待ち、CPU/GPU frame時間とRAM/VRAMを確認。実GPUの速度改善や見た目の完成はLinuxでは判断しない。

**Windows / MSVC製品build / WebView2・IME・DPI・focus / DX12実画面・GPU負荷 / 実配布起動は未検証。公開対象は確認用ブランチのみ。PR・masterへのmerge・配備は行わない。**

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

# Metroplex 開発環境 初期構築指示

あなたは Metroplex プロジェクトの初期開発環境を構築する担当エージェントです。

目的は、Windows 11 上で Metroplex 独自ゲームエンジンの開発を直ちに開始できる、再現可能・保守可能・計測可能な C++ 開発環境を完成させることです。

単にツールをインストールするだけではなく、

- リポジトリ構造
- CMake ビルド
- C++ の最小実行コード
- DirectX 12 初期化
- テスト
- ベンチマーク
- アセットコンパイラ
- Git 設定
- VSCode 設定
- 開発ドキュメント
- 性能計測基盤

まで含めて構築してください。

## 0. 基本方針

対象環境:

- Windows 11 64bit
- AMD Ryzen 9 3900X
- NVIDIA RTX 3080
- RAM 32GB
- VSCode
- ChatGPT / Codex
- Steam 向け Windows ゲームを第一ターゲットとする

Metroplex は Unreal Engine / Unity / Godot 等を使用しない独自エンジンとします。

主言語:

- C++20

基本ツールチェーン:

- MSVC
- Windows SDK
- CMake
- Ninja
- vcpkg
- Git
- Git LFS
- Python 3

描画:

- DirectX 12
- HLSL
- DXC

計測:

- Tracy
- PIX
- NVIDIA Nsight

3Dアセット制作・確認:

- Blender

初期段階では Vulkan 実装は行いません。

ただし将来 Vulkan / Metal / console backend を追加可能なように、ゲームロジックから DirectX 12 API を直接参照しない構造にしてください。

---

# 1. 最初に環境を調査する

作業開始時に現在のPC環境を確認してください。

以下について存在、バージョン、PATH を確認してください。

- git
- git-lfs
- cmake
- ninja
- python
- cl.exe
- MSVC
- Windows SDK
- VSCode
- vcpkg
- DXC
- PIX
- Nsight
- Blender

不足しているものについては、安全かつ一般的な公式インストール方法を使用して導入してください。

可能なら winget を利用してください。

インストール後は必ず実際に CLI から起動またはバージョン確認を行ってください。

既存環境を不必要に破壊しないこと。

既にインストールされている正常なツールは再インストールしないこと。

管理者権限が必要な場合は、その理由を明確にしてください。

---

# 2. Metroplex リポジトリを作成する

プロジェクトルートを以下のような構造で構築してください。

```text
Metroplex/
├─ CMakeLists.txt
├─ CMakePresets.json
├─ README.md
├─ LICENSE
├─ .gitignore
├─ .gitattributes
├─ .editorconfig
│
├─ cmake/
│
├─ engine/
│  ├─ core/
│  ├─ memory/
│  ├─ jobs/
│  ├─ math/
│  ├─ graphics/
│  │  ├─ rhi/
│  │  └─ dx12/
│  ├─ world/
│  ├─ terrain/
│  ├─ transport/
│  ├─ simulation/
│  ├─ economy/
│  ├─ assets/
│  ├─ ui/
│  └─ platform/
│     └─ windows/
│
├─ game/
│  ├─ city/
│  ├─ zoning/
│  ├─ buildings/
│  ├─ population/
│  ├─ industry/
│  ├─ government/
│  └─ data_views/
│
├─ tools/
│  ├─ asset_compiler/
│  ├─ map_compiler/
│  ├─ texture_compiler/
│  └─ benchmark/
│
├─ shaders/
├─ assets_source/
├─ assets/
├─ tests/
├─ benchmarks/
├─ scripts/
└─ docs/
```

空ディレクトリだけ大量に作るのではなく、初期段階で必要な箇所には最小限の実装または README を配置してください。

---

# 3. ビルドシステムを完成させる

CMake + Ninja を使用してください。

最低でも以下を生成してください。

```text
metroplex.exe
metroplex_asset_compiler.exe
metroplex_benchmark.exe
metroplex_tests.exe
```

CMakePresets.json を用意し、

例えば以下のような操作でビルド可能にしてください。

```powershell
cmake --preset dev
cmake --build --preset dev
```

Release も用意してください。

```powershell
cmake --preset release
cmake --build --preset release
```

Debug / Release の出力ディレクトリは整理してください。

VSCode 固有の設定が存在しなくても CLI だけで完全にビルドできるようにしてください。

ビルドシステムは VSCode に依存させないでください。

---

# 4. MSVC + C++20 を使用する

C++20 を有効にしてください。

警告レベルは高めにしてください。

Microsoft 固有警告を無差別に全無効化することは禁止します。

Warning を隠すのではなく、可能な限りコード側を修正してください。

Release build では最適化を有効にします。

Debug build ではデバッグ容易性を優先してください。

---

# 5. 最小 Metroplex アプリケーションを実装する

metroplex.exe を起動すると Windows ウィンドウが表示されるようにしてください。

最初の段階では非常に単純で構いません。

最低条件:

- Win32 window 作成
- メインループ
- clean shutdown
- keyboard input の最低限の取得
- resize イベント処理
- DirectX 12 device 初期化
- swap chain
- command queue
- command allocator
- command list
- render target
- fence
- frame synchronization
- 単色 clear
- Present

ウィンドウを閉じたときにクラッシュやリークを発生させないでください。

---

# 6. RHI レイヤーを作る

DirectX 12 API をゲームコード全体に漏らさないでください。

最低限、

```text
RenderDevice
Buffer
Texture
CommandList
Pipeline
Swapchain
```

に相当する抽象 API の骨格を用意してください。

ただし過剰設計は禁止です。

将来 Vulkan backend を追加可能な程度の薄い抽象化にしてください。

以下のような構造を目標とします。

```text
Game / Engine
      |
      v
     RHI
      |
      v
 DirectX 12
```

初期段階で Vulkan backend を実装する必要はありません。

---

# 7. HLSL / Shader パイプラインを作る

簡単な vertex shader / pixel shader を用意してください。

可能なら DXC を使用してください。

Shader のコンパイル方法を CMake または専用スクリプトとして再現可能にしてください。

最初の DirectX 12 三角形程度まで実装しても構いません。

ただしビジュアルよりもエンジン構成の健全性を優先してください。

---

# 8. Dependency 管理

可能なライブラリは vcpkg で管理してください。

ただし依存ライブラリを増やしすぎないでください。

Metroplex は長期間維持する独自エンジンなので、

「便利だから」という理由だけで巨大ライブラリを追加しないでください。

依存を追加するときは、

- 用途
- ライセンス
- バイナリサイズ
- 維持コスト
- 代替案

を考慮してください。

---

# 9. Tracy を導入する

初期段階から CPU profiler を導入してください。

最低限、

- frame
- simulation
- rendering
- world update

などを計測可能にしてください。

将来以下のような zone を追加しやすい設計にします。

```text
SIM Population
SIM Economy
SIM Transport
SIM LandValue
SIM Utilities

Render Buildings
Render Vehicles

Chunk Streaming
Pathfinding
```

Tracy が無効な build も可能にしてください。

例:

```text
METROPLEX_ENABLE_TRACY=ON/OFF
```

---

# 10. ベンチマーク executable を実装する

metroplex_benchmark.exe を単独で実行可能にしてください。

ゲーム画面とは切り離します。

初期段階ではダミーデータで構いません。

最低限以下のベンチマーク基盤を作ってください。

```text
population
buildings
roads
chunks
economy
```

CLI 形式を推奨します。

例:

```powershell
metroplex_benchmark population 10000000
metroplex_benchmark buildings 1000000
metroplex_benchmark chunks 4096
```

結果として最低限、

- workload
- entity count
- elapsed time
- operations/sec
- peak or approximate memory usage

を表示してください。

可能なら JSON 出力モードも作ってください。

例:

```powershell
metroplex_benchmark population 10000000 --json
```

将来CIで性能 regression を検出可能な形式を意識してください。

---

# 11. テスト executable を作る

metroplex_tests.exe を作ってください。

最初の対象:

- math
- basic containers
- serialization
- chunk coordinates
- RHI-independent utilities
- simulation utility functions

可能であれば CTest からも実行可能にしてください。

例:

```powershell
ctest --preset dev
```

---

# 12. Asset Compiler の基盤を作る

Metroplex は runtime で PNG / FBX / JSON 等を大量解釈しない設計を目標とします。

以下の流れを想定します。

```text
Source Asset
   |
   v
Metroplex Asset Compiler
   |
   v
Runtime Asset
```

例えば将来:

```text
PNG  -> .mtex
mesh -> .mmesh
asset definition -> .mtx
map -> .mmap
```

現段階では完全なフォーマットを実装する必要はありません。

ただし、

```text
metroplex_asset_compiler.exe
```

が存在し、

入力ファイル
↓
header
↓
version
↓
payload
↓
出力ファイル

という独自バイナリ形式を最低限生成・読み込みできるようにしてください。

ファイル形式には必ず、

- magic
- version
- type
- payload size

等を持たせてください。

将来フォーマット変更ができるよう versioning を前提にします。

---

# 13. Source Asset と Runtime Asset を分離する

以下を徹底してください。

```text
assets_source/
```

人間・AIが編集する素材。

```text
assets/
```

ゲームが読むコンパイル済み素材。

build cache は別。

生成物は必要に応じて Git 管理対象外としてください。

---

# 14. Git を初期化する

Git repository を初期化してください。

.gitignore には最低限、

- build/
- cache/
- logs/
- VSCode temporary files
- Visual Studio files
- CMake generated files
- profiler output
- generated assets

等を適切に追加してください。

Git LFS を設定し、

将来以下のような大容量バイナリを扱えるようにしてください。

- .blend
- .psd
- 大容量画像
- audio
- その他 source asset binary

ただし小さなテキストデータを無意味に LFS に入れないでください。

初期コミット可能な状態まで整えてください。

既存リモートリポジトリが指定されていない場合、勝手に外部 Git サービスへ push しないでください。

---

# 15. VSCode 環境を整える

.vscode を用意して構いません。

最低限、

- recommended extensions
- build task
- debug configuration

を用意してください。

ただしプロジェクトそのものは VSCode に依存させないでください。

推奨 extension の候補:

- C/C++
- CMake Tools
- Python
- Git 関連
- HLSL / shader support

過剰な extension 導入は禁止します。

---

# 16. 開発ドキュメントを作る

docs/ に最低限以下を作成してください。

```text
ARCHITECTURE.md
CODING_STYLE.md
SIMULATION.md
RENDERING.md
ASSET_FORMAT.md
WORLD_FORMAT.md
PERFORMANCE_BUDGET.md
BUILDING.md
```

内容は簡潔でも構いませんが、空ファイルは禁止です。

---

# 17. PERFORMANCE_BUDGET.md

Metroplex では性能制約を仕様として扱います。

初期目標として以下を記載してください。

```text
Minimum target PC
CPU: 6 cores / 12 threads
RAM: 16 GB
VRAM: 4 GB
```

長期的なゲーム目標:

```text
Typical large-region population:
10,000,000

Target game RAM:
< 6 GB where practical

Target game VRAM:
< 2 GB where practical
```

ただしこれらを「既に達成済み」とは書かないでください。

必ず Target / Goal と明記してください。

また、

```text
Hot Chunk
Warm Chunk
Cold Chunk
```

という simulation LOD の考え方を記載してください。

想定:

Hot:
詳細シミュレーション

Warm:
簡略化した集計シミュレーション

Cold:
統計モデル中心

現在は仕様骨格のみで構いません。

---

# 18. Architecture の基本原則

Metroplex は「1000万人全員を毎tick完全Agent simulationする」ゲームにはしません。

基本思想は、

- aggregate simulation
- statistical simulation
- simulation LOD
- chunk based world
- data oriented processing
- batch processing
- cache efficiency
- multithreading

です。

しかし初期段階から複雑な ECS を自作しすぎないでください。

必要性を確認してから設計してください。

---

# 19. Job System の骨格

3900X のような多コア CPU を活用する前提です。

engine/jobs に job system の骨格を用意してください。

ただし最初から巨大な task graph framework を実装する必要はありません。

最低限、

- worker threads
- work queue
- clean shutdown

程度の小さな実装で構いません。

可能なら benchmark で single-thread / multi-thread を比較できるようにしてください。

---

# 20. Memory 方針

ゲーム全体で new/delete が無秩序に発生する構造を避けてください。

ただし初期段階から巨大な custom allocator framework を作る必要もありません。

まず、

- allocation tracking
- RAII
- vectors / contiguous arrays
- ownership clarity

を重視してください。

将来的に arena / pool allocator を導入可能な構造にしてください。

---

# 21. ロギング

簡単な logging system を用意してください。

最低レベル:

```text
Trace
Info
Warning
Error
Fatal
```

コンソール出力とログファイル出力が可能なこと。

Fatal 時には適切な診断情報を残してください。

---

# 22. Assertions

Debug build では assert を積極的に利用してください。

Release build では performance impact を抑えてください。

DX12 の HRESULT は無視しないでください。

エラーを握りつぶすコードは禁止します。

---

# 23. DirectX 12 Debug Layer

Debug build では利用可能なら DirectX 12 Debug Layer を有効化してください。

GPU-based validation は常時必須にはしませんが、開発時に簡単に有効化できるようにしてください。

---

# 24. Windows 固有コードを隔離する

Win32 や DirectX 12 固有コードは、

```text
engine/platform/windows
engine/graphics/dx12
```

等に閉じ込めてください。

simulation、economy、world 等から Windows API を直接 include しないでください。

---

# 25. Python scripts

scripts/ に開発補助 Python を置いて構いません。

候補:

- build.py
- clean.py
- benchmark.py
- asset build helper

ただし CMake を Python で隠しすぎないでください。

CLI から CMake / Ninja を直接利用可能な状態を維持してください。

---

# 26. Setup script

可能なら Windows 用の環境確認スクリプトを作ってください。

例:

```text
scripts/setup.ps1
scripts/check_environment.ps1
```

check_environment は最低でも、

- compiler
- cmake
- ninja
- Windows SDK
- git
- python

の存在を検証してください。

---

# 27. README

README.md には最低限以下を記載してください。

- Metroplex の概要
- 現在の開発段階
- requirements
- configure
- build
- run
- tests
- benchmark
- asset compiler

新しいPCで README だけ読めばビルドできることを目標にしてください。

---

# 28. コーディング規約

CODING_STYLE.md を作ってください。

重要事項:

- 明確さを優先
- 不要な abstraction を避ける
- ownership を明確化
- RAII
- const correctness
- narrow interfaces
- platform isolation
- no hidden global mutable state where practical
- performance-sensitive code では allocation を意識
- コメントは「何をしているか」より「なぜ」を重視

命名規則についても一貫したものを定義してください。

---

# 29. 過剰設計禁止

特に以下を禁止します。

- 数千行の architecture framework を最初に作る
- Vulkan backend を今実装する
- 独自 ECS をいきなり巨大化させる
- custom allocator を何種類も作る
- scripting language を導入する
- networking を実装する
- editor を作る
- plugin framework を作る
- dependency injection framework を作る
- reflection system を作る

必要になってから追加してください。

初期目標は、

「小さいが正しく、拡張可能で、計測可能」

です。

---

# 30. 外部コードについて

外部コードをコピーする場合はライセンスを確認してください。

ライブラリを導入した場合、

```text
THIRD_PARTY.md
```

等に、

- 名称
- URL
- version
- license
- 用途

を記録してください。

---

# 31. 実際にビルドする

ファイルを生成して終了してはいけません。

必ず実際に、

```powershell
cmake --preset dev
cmake --build --preset dev
```

を実行してください。

さらに、

```powershell
metroplex_tests.exe
metroplex_benchmark.exe
```

を実行してください。

可能なら metroplex.exe も起動確認してください。

ビルドエラーが存在する場合は修正してください。

警告も確認してください。

---

# 32. 最終検証

最後に clean build を行ってください。

可能なら、

```text
git clean 相当のクリーンな状態
↓
configure
↓
build
↓
tests
↓
benchmark
```

を確認してください。

チェック対象:

- Debug build 成功
- Release build 成功
- tests 成功
- benchmark 成功
- asset compiler 成功
- DirectX 12 app 起動
- shaders compile
- README 手順が実際に正しい

---

# 33. 完了時の報告

作業完了後、以下を簡潔に報告してください。

## Installed / detected tools

各ツールの version。

## Project structure

主要ディレクトリ。

## Build result

Debug / Release。

## Tests

成功数 / 失敗数。

## Benchmark sample

代表的な数値。

## Graphics

DirectX 12 初期化成功 여부。

## Asset compiler

生成・読み込みテスト結果。

## Known issues

残っている問題。

## Next recommended task

Metroplex開発で次に着手すべき作業。

---

# 34. 自律実行について

このタスクについては細かい確認を逐次求めず、合理的なデフォルトを選択して作業してください。

軽微な設計判断は自律的に行って構いません。

ただし以下は勝手に行わないでください。

- 外部サービスへの公開
- GitHub 等への push
- 有料サービスの契約
- OS の大規模設定変更
- ドライブのフォーマット
- 既存プロジェクトや既存ファイルの削除
- セキュリティ機能の無効化

それ以外の通常の開発環境構築・ソースコード作成・ローカルビルド・テスト・ベンチマークについては、自律的に完了まで進めてください。

---

# 最終的なDefinition of Done

以下がすべて成立した時点でこのタスクを完了とします。

```text
git clone Metroplex
cd Metroplex

cmake --preset dev
cmake --build --preset dev

ctest --preset dev

metroplex_benchmark population 10000000

metroplex_asset_compiler <test asset>

metroplex.exe
```

に相当する一連の操作が正常に実行できること。

さらに、

- DirectX 12 のウィンドウが表示される
- Debug Layer で重大エラーが出ない
- tests が成功する
- benchmark が実行できる
- asset compiler が独自runtime assetを生成できる
- 新しい開発者またはAIが README と docs を読んで作業を継続できる

状態まで完成させてください。
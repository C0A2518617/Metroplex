# Metroplex Instruction — Chunk Simulation LOD Prototype

現在の Metroplex は以下まで完了しています。

* Windows / C++20 / CMake / Ninja / MSVC 開発環境
* DirectX 12 window / render loop
* RHI 基礎
* HLSL triangle pipeline
* Asset compiler / MPLX format
* Benchmark executable
* 10,000,000件 benchmark
* Debug assert 基盤
* Tracy-compatible profiling zones
* `world update` profiling zone
* Debug / Release clean build
* CTest
* local commit `c010c37`

`Instruction.md` は今回の指示内容で置き換えて構いません。

今回の目的は、Metroplex の最重要設計である

**Chunk-based World + Hot / Warm / Cold Simulation LOD**

の最小プロトタイプを完成させることです。

ゲーム機能や見栄えを増やすことが目的ではありません。

---

# 1. 作業開始時の確認

最初に以下を確認してください。

```powershell
git status
git log --oneline -10
```

ユーザーによる `Instruction.md` 等の変更は意図されたものとして扱い、勝手に元へ戻さないでください。

既存コードと以下のdocsを読んでください。

```text
docs/ARCHITECTURE.md
docs/SIMULATION.md
docs/WORLD_FORMAT.md
docs/PERFORMANCE_BUDGET.md
docs/RENDERING.md
```

既存方針と矛盾しないようにしてください。

---

# 2. 今回の設計原則

Chunk は Metroplex の主要な spatial partition とします。

ただし、

**Chunkを全データの強制ownership境界にはしないでください。**

交通網、鉄道、電力、企業、通勤、地域経済など、将来的に複数chunkへ跨るデータが存在できます。

Chunk の主目的は、

* spatial partition
* streaming
* simulation scheduling
* aggregation
* rendering visibility

です。

---

# 3. Chunk Coordinate

最小限の chunk coordinate 型を実装してください。

例:

```cpp
struct ChunkCoord
{
    int32_t x;
    int32_t y;
};
```

必要なら hash / equality を追加してください。

ただし、

* 1 chunk が何mか
* map最大サイズ
* world originの最終仕様

などは今回確定しないでください。

---

# 4. Chunk State

最低限、

```text
Hot
Warm
Cold
```

の3状態を持たせてください。

必要なら、

```text
Unloaded
```

を内部状態として追加して構いません。

意味は以下とします。

## Hot

プレイヤーが現在詳細に観察・操作している地域。

* 高頻度update
* 詳細population state
* 詳細simulationへ拡張可能

## Warm

近隣または重要地域。

* 中頻度update
* aggregation中心
* Hotほど詳細に更新しない

## Cold

遠方地域。

* 低頻度
* statistical / aggregate update
* individual-level処理を最小化

---

# 5. 重要：状態とデータ形式を分離する

Hot / Warm / Cold は、

単なる `if(state == Hot)` の巨大分岐コードにしないでください。

しかし、最初から複雑な polymorphic hierarchy も作らないでください。

目的は、

```text
Chunk
 ├ state
 ├ aggregate data
 ├ optional detailed data
 └ update schedule
```

程度の小さな設計です。

---

# 6. Chunk Manager

最小限の ChunkManager / WorldChunks 相当を実装してください。

責務:

* chunkの作成
* chunkの検索
* state管理
* update scheduling
* state transition
* lightweight statistics

巨大なWorld frameworkにはしないでください。

---

# 7. Population Distribution

現在の population benchmark を利用して、

人口を複数chunkに分散できるようにしてください。

例えば、

```text
10,000,000 population
across
1,024 chunks
```

など。

ただし人口を必ずしも「1000万人分の重いAgent object」として保持しないでください。

既存の data-oriented / SoA 方針を維持してください。

---

# 8. Chunk Population Aggregate

各chunkに最低限、

```text
population
working_age_population
employed
unemployed
households
```

などの aggregate statistics を持たせてください。

実験モデルなので必要最小限で構いません。

これをゲーム最終仕様として固定しないでください。

---

# 9. Hot Population

Hot chunk は今回、

PopulationData の詳細レコードへアクセス可能な状態としてください。

最低限、

* population record
* employment state
* home chunk
* aggregate generation

程度を扱えれば十分です。

人物の名前、個性、行動AI、経路探索などは不要です。

---

# 10. Warm Population

Warm chunk は Hot より低頻度で更新してください。

例えば概念的には、

```text
Hot: every simulation step
Warm: every N steps
Cold: every M steps
```

とします。

N / M は benchmark で比較可能なreasonable defaultを選択してください。

値を最終仕様としてdocsに固定しないでください。

---

# 11. Cold Population

Cold chunk では1000万人全員を毎tick走査することを避けてください。

Cold updateは、

* population aggregate
* employment aggregate
* demographic/statistical transitions

等を chunk-level で更新する方向を試してください。

ここが今回の重要検証ポイントです。

---

# 12. Simulation Scheduler

simulation tickに、

```text
Hot update
Warm scheduled update
Cold scheduled update
```

を実装してください。

例えば、

```text
tick 1: Hot
tick 2: Hot
tick 3: Hot + Warm
...
tick 60: Hot + Warm + Cold
```

のような scheduling が可能であれば十分です。

巨大な generic task graph framework は作らないでください。

---

# 13. State Transition

chunk が、

```text
Cold → Warm → Hot
Hot → Warm → Cold
```

へ安全に遷移できるようにしてください。

今回の重要検証は、

**LODを切り替えても人口・集計値が不整合にならないこと**

です。

transition前後で、

* population count
* employment aggregate
* household aggregate

等が突然失われないようにしてください。

---

# 14. Cold → Hot Reconstruction

Cold状態ではaggregate中心にしても構いません。

Cold → Hotになったときに必要な詳細データが存在しない場合、

deterministic reconstruction / materialization の最小prototypeを実装して構いません。

ただし最終的な人口モデルを今回決めないでください。

重要なのは、

```text
aggregate
↓
detail materialization
↓
aggregate
```

を往復しても大きな数値不整合を起こさないことです。

---

# 15. Determinism

state transitionやpopulation生成に乱数を使う場合、

```text
world seed
chunk coord
```

等から決定論的に生成してください。

同じseedと同じchunkなら、同じ条件で同じpopulation stateを再構築できる方向を優先してください。

---

# 16. Benchmark Mode

既存 `metroplex_benchmark` に chunk benchmark を追加してください。

例:

```powershell
metroplex_benchmark chunks 1024 --population 10000000
```

可能なら、

```powershell
metroplex_benchmark chunks 4096 --population 10000000
```

も実行可能にしてください。

---

# 17. Benchmark Scenarios

最低限以下を測ってください。

## Scenario A

```text
Population: 10M
Chunks: 1024
Hot: 1
Warm: 8
Cold: remaining
```

## Scenario B

```text
Population: 10M
Chunks: 4096
Hot: 9
Warm: 40
Cold: remaining
```

数字は実装上合理的でない場合調整可能です。

---

# 18. Benchmark Metrics

最低限、

```text
total population
total chunks
hot chunks
warm chunks
cold chunks

hot update time
warm update time
cold update time
world tick time

population data memory
chunk metadata memory
working set

detailed population records processed
aggregate records processed
```

を計測してください。

---

# 19. Baseline Comparison

可能なら以下を比較してください。

```text
All-Hot simulation
vs
Hot/Warm/Cold simulation
```

10M population で、

Simulation LOD がどれくらいCPU処理量を削減するかを実測してください。

これが今回の最重要結果です。

---

# 20. Transition Stress Test

chunk state を頻繁に切り替えるstress testを作ってください。

例えば、

```text
camera region moves
→ Hot region changes
→ previous Hot becomes Warm/Cold
```

を数千回繰り返してください。

確認項目:

* crashしない
* populationが消えない
* aggregate totalが大きくズレない
* memory leakしない
* invalid referencesが発生しない

---

# 21. Invariants

最低限以下をassert/testしてください。

```text
sum(chunk.population) == world.population
employed <= working_age_population
population >= 0
households >= 0
```

モデル上成立する追加invariantがあれば導入してください。

---

# 22. Renderingとの分離

今回、chunk simulation stateとrendering visibilityを完全に同一にしないでください。

例えば、

```text
Hot simulation
```

だから必ず描画される、

```text
Cold simulation
```

だから必ず描画されない、

とはしません。

Simulation LOD と Rendering LOD は別概念です。

この原則をコード構造でも維持してください。

---

# 23. Streaming Prototype

今回の streaming は最小限で構いません。

本格的なdisk streaming systemは不要です。

まず、

```text
resident chunk
non-resident chunk
```

を区別できる程度のprototypeを検討してください。

ただし Cold simulation が「unloadedだから停止」とは限りません。

unloadedな詳細データでもaggregate simulationは継続可能な設計を意識してください。

---

# 24. Chunk Serialization

今回、本格的な `.mmap` world formatを確定する必要はありません。

ただし将来、

```text
Chunk aggregate
Chunk detail
Chunk metadata
```

をserializationできるよう、依存関係を不必要に複雑化しないでください。

speculative binary schemaを大量に作ることは禁止します。

---

# 25. Profiling

既存の計測基盤へ最低限、

```text
World Update
Chunk Hot Update
Chunk Warm Update
Chunk Cold Update
Chunk Transition
Population Aggregate
```

を追加してください。

TracyがOFFでも通常buildできることを維持してください。

---

# 26. Multi-threading

既存Job Systemを合理的に利用可能なら、

chunk単位のparallel processingを試してください。

ただし、

```text
1 chunk = 1 OS thread
```

のような設計は禁止です。

worker pool / batch processingを使用してください。

single-thread baselineも残してください。

---

# 27. Cache Efficiency

Cold / Warm chunkの小さなaggregate updateのために、

巨大なpopulation detail arraysを毎回touchしないでください。

これは重要です。

測定可能なら、

```text
records touched / tick
```

を出してください。

---

# 28. 10M人口の意味

今回の目標は、

```text
10,000,000 people exist in world state
```

であり、

```text
10,000,000 people execute detailed AI every tick
```

ではありません。

この区別をdocsにも明記してください。

---

# 29. Tests

最低限追加してください。

* ChunkCoord equality/hash
* chunk creation
* state transition
* total population preservation
* Hot→Cold→Hot roundtrip
* deterministic reconstruction
* scheduling frequency
* invalid state detection

CTestから実行可能にしてください。

---

# 30. Performance Target

絶対値の性能目標を今回無理に設定しないでください。

まず実測してください。

ただし比較結果として、

```text
All-Hot
vs
Simulation LOD
```

の改善率を出してください。

例:

```text
All-Hot: 35 ms/tick
LOD:      4 ms/tick
Reduction: 88.6%
```

実際の数値のみ報告してください。

---

# 31. Memory

以下を分離して計測してください。

```text
Population detail
Population aggregates
Chunk metadata
World manager
Process working set
```

可能なら、

```text
bytes / resident detailed person
bytes / cold population
bytes / chunk
```

も算出してください。

---

# 32. Nsight確認

現在の環境には Nsight Graphics が手動導入されています。

今回の報告にある `Nsight Compute` が、

* 別途検出されたもの
* Nsight Graphicsとの名称混同

のどちらなのか、一度だけ環境を確認してください。

ツールの再インストールやdriver変更は不要です。

結果のみ最終報告してください。

---

# 33. Documentation

必要に応じて更新してください。

```text
docs/SIMULATION.md
docs/WORLD_FORMAT.md
docs/PERFORMANCE_BUDGET.md
```

特に、

```text
Simulation LOD
Rendering LOD
Streaming residency
```

を別概念として記述してください。

benchmarkの実測結果は Target と区別してください。

---

# 34. 禁止事項

今回は以下を実装しないでください。

* traffic pathfinding
* roads
* zoning
* buildings gameplay
* citizen names
* citizen individual AI
* vehicles
* detailed commute
* economy expansion
* taxation
* politics
* full savegame system
* complex world editor
* GPU-driven simulation
* giant ECS
* complex allocator framework

---

# 35. Clean Validation

最後に、

```text
clean Debug build
clean Release build
CTest
chunk benchmark
10M population benchmark
DX12 application startup/shutdown
asset compiler regression test
```

を実行してください。

既存機能を壊していないことを確認してください。

---

# 36. Git

今回の変更を論理的な単位でcommitしてください。

外部remoteへのpushは禁止です。

`Instruction.md` の更新はユーザー管理ファイルとして、必要なら実装commitから分離してください。

---

# 37. Definition of Done

今回のタスクは以下で完了です。

* Chunk world prototypeが存在する
* Hot / Warm / Cold stateが存在する
* 10M populationをchunkへ分散できる
* state別のupdate frequencyが異なる
* Cold populationを毎tick全走査しない
* Hot/Warm/Cold transitionが正常
* population totalが保存される
* deterministic testが成功
* 10M / 1024+ chunks benchmark成功
* All-Hotとの性能比較が存在
* memory breakdownが存在
* Debug / Release成功
* CTest成功
* docs更新
* regressionなし

---

# 38. 最終報告

以下を報告してください。

## Commits

commit hash / message

## World Configuration

population
chunks
Hot / Warm / Cold counts

## Performance

All-Hot ms/tick
LOD ms/tick
reduction %

Hot update ms
Warm update ms
Cold update ms

## Work Reduction

detailed records processed/tick
aggregate records processed/tick

## Memory

population detail
aggregates
chunk metadata
working set

## Transition Test

transition count
failures
population mismatch

## Tests

passed / failed

## Nsight

Nsight Graphics / Compute の検出結果

## Architecture

追加・変更した主要構造

## Known Issues

残っている問題

## Recommended Next Step

実測結果に基づく次の開発項目を1〜3件提示してください。

最重要なのは、

**Hot/Warm/Cold が概念として存在することではなく、10M population環境で実際にCPU処理量とメモリアクセスを減らせることを数字で証明すること**

です。

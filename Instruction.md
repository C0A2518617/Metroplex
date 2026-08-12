# Metroplex — Freight / Logistics Phase

## 0. このフェーズの目的

次の実装フェーズでは、Metroplex に **貨物・物流・市場アクセス** を導入する。

既に存在する、

* Aggregate Economy
* Commercial / Industrial activity
* External Economy
* Imports / Exports
* Transportation / Commuting / Accessibility
* Municipal Finance
* Land Value
* Utilities

を接続し、工業・商業が単に「労働者と需要があれば活動する」だけではなく、

```text
Production
    ↓
Goods Demand / Supply
    ↓
Freight Flow
    ↓
Transport Network
    ↓
Market Access
    ↓
Sales / Imports / Exports
```

という物流制約を持つようにする。

このフェーズの中心目標は、

> **物資そのものを個別 Agent として追跡せず、集約フローによって物流のボトルネック・市場アクセス・輸出入を都市経済へ反映すること。**

である。

---

# 1. 基本原則

物流は個別荷物シミュレーターにしない。

以下のような単位で、すべての貨物を追跡する設計は禁止する。

```text
Truck #18342
    carrying:
        Steel 12.8 t
        from Factory A
        to Warehouse B
```

Metroplex の simulation truth は、

```text
Goods Category
× Origin
× Destination
× Aggregate Flow
```

とする。

画面上のトラック等は Visual Traffic として別途代表表示できる。

---

# 2. Goods Categories

最初から数百種類の商品を作らない。

最低限、少数カテゴリで開始する。

例：

```text
Consumer Goods
Industrial Inputs
Industrial Outputs
Bulk / Heavy Goods
```

より単純にする場合は、

```text
Consumer
Industrial
```

でもよい。

ただし将来、

* Food
* Construction Materials
* Fuel
* Machinery
* Electronics
* Raw Materials
* Agricultural Goods

などを追加できる構造にする。

カテゴリ数は simulation cost の scaling axis になるため、データ駆動で拡張可能にする。

---

# 3. Supply と Demand

各 chunk / economic region について、最低限以下を持てるようにする。

```text
goods supply
goods demand
unmet demand
surplus supply
```

Industrial は主として supply を生成し、Commercial / Households / Industry は demand を生成する。

ただし Industrial を単純な供給源として固定しない。

工業自身も、

```text
Industrial Inputs
```

を必要とし得る構造にする。

---

# 4. Production と Goods Flow の境界

このフェーズで詳細な製造レシピシステムを作らない。

例えば、

```text
2 iron
+ 1 coal
= 1 steel
```

のような完全な production chain は不要。

最低限、

```text
firm activity
→ goods supply
```

および、

```text
firm activity
→ input demand
```

を aggregate quantity として導出する。

将来 Supply Chain Phase を追加できる構造を残す。

---

# 5. Freight OD

貨物も通勤と同様、Origin-Destination フローとして扱う。

例：

```text
Industrial Region A
    ↓ 8,000 flow units
Commercial Region B
```

または、

```text
Industrial Region A
    ↓
External Gateway C
```

とする。

全 origin × destination を毎 tick 総当たりしない。

Transportation フェーズと同じく O(N²) を避ける。

---

# 6. Destination Candidate Limiting

候補 destination は最低限、

* nearby demand centers
* commercial centers
* industrial consumers
* warehouses if added later
* external gateways

等から絞り込む。

Transportation で導入した最大候補数・空間検索・region grouping 等を再利用する。

Freight 独自に別の O(N²) システムを作らない。

---

# 7. Freight Accessibility

最低限、

```text
freight accessibility
market accessibility
external market accessibility
```

を計算する。

評価には、

```text
travel time
network connectivity
congestion
distance
capacity
```

を使用する。

将来的には、

```text
toll
fuel cost
rail cost
port cost
handling cost
```

も generalized logistics cost に追加可能にする。

---

# 8. Logistics Cost

貨物輸送には generalized logistics cost を導入する。

最低限、

```text
travel time
distance
congestion
```

から算出する。

貨物は commuter と異なる cost profile を使用できるようにする。

例えば長距離トラックは、

```text
distance
```

や、

```text
congestion
```

への感度が通勤とは異なる可能性がある。

ただし最初から複雑な現実物流モデルにしない。

---

# 9. Shared Road Capacity

貨物交通は道路容量を通勤交通と共有する。

最低限、

```text
passenger flow
+
freight flow
→ total road load
```

とする。

必要なら freight vehicle equivalent を使い、

```text
1 freight flow unit
= X passenger vehicle equivalents
```

のように換算する。

ただし magic coefficient を乱造しない。

---

# 10. Freight / Passenger Feedback

以下が自然に成立すること。

```text
Industrial growth
→ Freight traffic ↑
→ Road V/C ↑
→ Congestion ↑
→ Commute time ↑
→ Worker accessibility ↓
```

逆方向にも、

```text
Commuter congestion ↑
→ Freight travel time ↑
→ Logistics cost ↑
→ Industrial profitability ↓
```

が成立可能にする。

これにより、

> 工業都市は雇用を増やす一方、物流交通によって道路負荷も増加する

という trade-off が生まれる。

---

# 11. Industrial Integration

Industrial activity に最低限、

```text
input accessibility
output market accessibility
external gateway accessibility
logistics cost
```

を接続する。

道路が完全に遮断された工場が、輸出市場へ無制限に商品を販売できてはならない。

物流制約は、

* revenue
* profitability
* expansion pressure
* closure pressure
* employment

へ bounded / delayed feedback を与える。

---

# 12. Commercial Integration

Commercial activity は、

```text
consumer demand
goods availability
delivery accessibility
```

から影響を受ける。

商品供給が不足した場合、

```text
commercial sales capacity ↓
```

となり得る。

ただし「商品が一瞬足りない → 商店が即全滅」という挙動にはしない。

在庫相当の smoothing / resilience を持たせてもよい。

---

# 13. Household Consumption

Household consumption と goods demand を接続する。

ただし monetary consumption と physical goods flow を混同しない。

例えば、

```text
$100M consumption
```

が必ず、

```text
100M freight units
```

になるわけではない。

Economy 側の monetary flow から、適切な normalized goods demand を導出する。

---

# 14. Imports

都市内部で供給できない需要は、外部市場から import 可能にする。

最低限、

```text
unmet local demand
→ import demand
```

とする。

Import 成立には、

```text
external gateway accessibility
external supply availability
```

が必要。

都市外部との道路接続が完全に切断された場合、imports が無制限に成立してはならない。

---

# 15. Exports

Industrial surplus は external market へ export 可能にする。

最低限、

```text
surplus production
external demand
gateway accessibility
```

から export flow を計算する。

Exports は、

* industrial revenue
* economic output
* tax base

へ接続する。

---

# 16. External Economy Integration

既存の Aggregate Economy の External Economy を再利用する。

Freight 側で新しい外部経済を二重実装しない。

最低限、

```text
external demand index
external supply availability
regional economic condition
```

等を interface 経由で利用する。

---

# 17. External Gateways

都市外との接続地点を gateway として扱う。

最低限、

```text
Road Gateway
```

を実装する。

将来、

```text
Rail Freight Terminal
Port
Airport Cargo
```

を追加できる構造にする。

Gateway には最低限、

* capacity
* inbound flow
* outbound flow
* connectivity
* congestion

を持てるようにする。

---

# 18. Gateway Capacity

External connection を無限容量にしない。

例えば高速道路出口ひとつだけの都市で、

```text
infinite imports
infinite exports
```

が成立してはならない。

Gateway capacity を超えた場合、

```text
import constraint
export constraint
```

が発生する。

---

# 19. Storage / Inventory

完全な warehouse simulation はまだ不要。

ただし短期の物流不足による極端な振動を防ぐため、

```text
inventory buffer
```

または同等の smoothing を導入してよい。

例：

```text
commercial inventory
industrial input reserve
```

を aggregate stock として持つ。

ただし warehouse building system まで今回の scope に入れない。

---

# 20. Stock と Flow

このフェーズでも stock / flow を明確に分離する。

例：

```text
Inventory = stock
Production = flow
Consumption = flow
Imports = flow
Exports = flow
Freight traffic = flow
```

単位系を明確にする。

---

# 21. Conservation

最低限、goods flow に簡易 conservation を持たせる。

概念的に、

```text
Starting Inventory
+ Production
+ Imports
=
Consumption
+ Industrial Use
+ Exports
+ Ending Inventory
+ Loss / Adjustment
```

が大きく破綻しないこと。

ただし完全な物理質量保存モデルである必要はない。

正規化 unit を使ってよい。

---

# 22. Double Counting 防止

以下を注意する。

```text
Production
Shipment
Commercial Sale
Export
```

をすべて Economic Output として足してはならない。

貨物流通は経済活動の別表現であり、既存 Economy の売上・output と二重計上しない。

---

# 23. Routing Integration

Transportation の network cost / routing infrastructure を再利用する。

Freight 専用の道路 graph を作らない。

最低限、

```text
mode = freight_road
```

のような cost profile を追加可能にする。

network generation / cache invalidation も既存基盤を共有する。

---

# 24. Freight Routing Cache

貨物 OD についても caching を検討する。

Cache key 例：

```text
origin
destination
network generation
freight mode
```

Transportation と共通 infrastructure が利用できるなら共有する。

---

# 25. Update Cadence

全 freight flow を毎 tick 完全再計算しない。

最低限、

* network dirty
* economy dirty
* demand dirty
* scheduled cadence

を使用する。

Production / demand は比較的ゆっくり変化するため、traffic rendering cadence と同じ速度で更新する必要はない。

---

# 26. Feedback Smoothing

以下のループに注意する。

```text
congestion ↑
→ freight accessibility ↓
→ industry ↓
→ freight ↓
→ congestion ↓
→ industry ↑
→ freight ↑
```

100%即時反映すると振動する。

必ず、

* smoothing
* inertia
* delayed response
* partial reassignment

を使用する。

---

# 27. Logistics Failure

物流障害が都市経済へ波及すること。

例：

```text
Gateway disconnected
→ Imports ↓
→ Goods availability ↓
→ Commercial activity ↓
```

および、

```text
Gateway disconnected
→ Exports ↓
→ Industrial revenue ↓
→ Employment ↓
```

が発生する。

---

# 28. Recovery

物流障害を解除した場合、回復可能であること。

```text
Gateway restored
→ freight accessibility recovery
→ imports / exports recovery
→ economic recovery
```

permanent zero state に固定されないこと。

---

# 29. Freight Centers / Regional Aggregation

性能上必要なら、貨物需要・供給を regional center へ集約してよい。

例：

```text
Industrial Freight Center
Commercial Demand Center
External Gateway
```

ただし gameplay 上の実在施設と simulation aggregation object を混同しない。

---

# 30. Warehouses への拡張余地

将来 Warehouse / Distribution Center を実装できるようにする。

概念的には、

```text
Producer
→ Warehouse
→ Commercial
```

を追加可能にする。

今回のフェーズで building placement / warehouse management までは不要。

---

# 31. Rail Freight への拡張余地

道路 freight を最初の対象とする。

ただし interface は将来、

```text
road freight
rail freight
port freight
```

を追加できる構造とする。

Rail freight を hardcode で不可能にしない。

---

# 32. Industrial Location Feedback

物流 accessibility が工業立地へ影響できる構造にする。

例えば、

```text
highway access
external gateway proximity
low congestion
```

が industrial attractiveness を高め得る。

Land Value / Development へ直接強い feedback はまだ不要。

次の Building Development フェーズで本格接続できるよう diagnostic / interface を用意する。

---

# 33. Commercial Location Feedback

商業についても、

```text
consumer accessibility
delivery accessibility
```

を別々に評価できる構造が望ましい。

人が来やすい場所と、物流しやすい場所は同じとは限らない。

---

# 34. Diagnostics

最低限、以下を観測可能にする。

```text
Total Goods Supply
Total Goods Demand

Local Goods Delivered
Unmet Demand

Imports
Exports

Freight Flow
Freight Road Load

Average Logistics Cost
Freight Accessibility

Gateway Inbound Flow
Gateway Outbound Flow
Gateway V/C

Industrial Input Constraint
Industrial Market Constraint

Commercial Goods Constraint
```

---

# 35. Constraint Diagnostics

Industrial について、

```text
growth constraint:
    labor
    utility
    local demand
    external demand
    input shortage
    logistics cost
    gateway capacity
    road congestion
```

を識別できるようにする。

Commercial について、

```text
constraint:
    household demand
    goods shortage
    delivery accessibility
    workforce
```

を識別できるようにする。

---

# 36. Heatmaps / Debug Visualization

最低限、

* freight flow
* logistics cost
* freight accessibility
* import/export flow
* goods shortage
* gateway load

を debug overlay で確認可能にする。

既存 Transportation overlay を拡張してもよい。

表示数が増えすぎる場合は category / page 切替を導入する。

---

# 37. Visual Trucks

Visual freight vehicles を追加する場合、

```text
aggregate freight flow
→ representative truck spawning
```

とする。

トラック個体が simulation truth になってはならない。

実際の flow が100,000 units でも、画面上では数十〜数百台で表現してよい。

今回 Visual Truck 実装自体は必須ではない。

---

# 38. Save / Load

Freight state を Save / Load 対応する。

必要に応じて、

* inventory
* aggregate freight flows
* gateway state
* smoothing state
* generation counters
* logistics diagnostics

を保存する。

routing cache のような再構築可能な派生データは保存しなくてもよい。

---

# 39. Save Versioning

Freight save section を versioning する。

破損データ・不正 size・不正 enum 等を拒否する。

---

# 40. Determinism

同一、

* seed
* network
* zoning
* economy
* goods demand
* external economy

なら同一 freight state へ到達すること。

routing tie-break / destination selection / aggregate reduction は deterministic にする。

---

# 41. Continuation Test

必須。

```text
1000 ticks
→ save
→ load
→ 1000 ticks
```

と、

```text
2000 continuous ticks
```

を比較する。

最低限、

* freight flow
* imports
* exports
* inventory
* industrial activity
* commercial activity
* state hash

が一致すること。

---

# 42. Performance

人口に比例した goods Agent を生成しない。

主な scaling axis は、

```text
chunks
goods categories
freight OD groups
network edges
gateways
```

とする。

人口100倍で貨物 simulation cost が100倍になる設計は禁止。

---

# 43. Benchmark

最低限、

```text
1024 chunks
4096 chunks
16384 chunks
65536 chunks
```

または現行 transport benchmark と互換の規模で計測する。

測定対象：

```text
goods supply/demand update
freight OD matching
routing
road load assignment
gateway processing
full freight tick
```

---

# 44. Candidate Scaling Benchmark

Transportation と同様、

```text
naive candidate count
actual evaluated candidate count
```

を出す。

O(N²) 回避が実際に機能していることを数値で示す。

---

# 45. Population Scaling

可能なら、

```text
100K
1M
10M
100M
```

人口について同一 chunk / network 規模で比較する。

人口そのものが freight computation を直接線形増加させないこと。

---

# 46. Scenario — Healthy Logistics City

十分な道路、工業、商業、外部 gateway が存在する。

期待：

* imports stable
* exports stable
* low unmet demand
* reasonable logistics cost
* sustainable industry

---

# 47. Scenario — Industrial Export City

大量の industrial production と十分な external demand を用意する。

期待：

```text
industrial production
→ freight flow
→ exports
→ industrial revenue
```

が成立する。

---

# 48. Scenario — Gateway Bottleneck

External gateway capacity を不足させる。

期待：

```text
gateway V/C ↑
→ export/import constraint
→ industrial/commercial impact
```

が発生する。

---

# 49. Scenario — Road Freight Congestion

Industrial region と gateway を低容量道路で接続する。

期待：

```text
freight traffic ↑
→ congestion ↑
→ logistics cost ↑
```

が成立する。

同じ道路を commuter が使う場合、commute accessibility も悪化すること。

---

# 50. Scenario — Freight Corridor Upgrade

道路容量を増強または別経路を追加する。

期待：

```text
logistics cost ↓
gateway accessibility ↑
exports ↑
industrial constraint ↓
```

が発生する。

---

# 51. Scenario — Import Dependency

Commercial demand が高い一方、local production を低くする。

期待：

```text
imports ↑
```

によって需要を満たす。

Gateway を切断すると goods shortage が発生する。

---

# 52. Scenario — Disconnected Industrial Zone

工業地帯を道路網から切断する。

期待：

* output market accessibility collapse
* freight flow collapse
* industrial profitability degradation

再接続後は回復可能。

---

# 53. Scenario — External Demand Shock

External demand index を低下させる。

期待：

```text
exports ↓
industrial revenue ↓
employment pressure ↑
```

が bounded / delayed に発生する。

---

# 54. Long-Run Stability

最低限、

```text
10,000 ticks
```

を実行する。

確認：

* NaN
* infinity
* negative inventory
* negative shipment
* impossible exports
* uncontrolled inventory growth
* permanent freight oscillation
* route assignment explosion
* economic runaway

が発生しないこと。

---

# 55. Goods Conservation Test

専用テストを用意する。

一定期間について、

```text
production
imports
consumption
industrial use
exports
inventory delta
```

を比較し、許容範囲を超えた goods creation / destruction がないことを確認する。

丸め・smoothing による微小誤差は許容してよい。

---

# 56. 注意点 — 商品 Agent 化しない

このフェーズ最大の注意点。

以下は禁止。

```text
1 citizen buys 1 product
→ generate product object
→ assign truck
→ pathfind
→ deliver
```

この設計では巨大都市を扱えない。

あくまで aggregate demand / aggregate freight flow を扱う。

---

# 57. 注意点 — 倉庫ゲームにしない

Warehouse は将来有用だが、今回の scope では logistics core の成立を優先する。

倉庫の棚、荷積み、搬入口、個別配送等は不要。

---

# 58. 注意点 — 経済を二重実装しない

Freight に、

```text
revenue
profit
GDP
tax
```

の独自コピーを作らない。

既存 Aggregate Economy を source of truth とする。

Freight は、

```text
availability
flow
cost
constraint
```

を Economy に提供する。

---

# 59. 注意点 — 物流が必ず国内完結しない

都市内 production だけで全需要を満たす必要はない。

都市は外部市場から import してよい。

逆に工業生産を都市内 consumer demand だけに制限しない。

Exports を成立させる。

---

# 60. 注意点 — Gateway を魔法の穴にしない

External Gateway は市場との接続点であり、

```text
road connection exists
→ infinite trade
```

にはしない。

capacity と accessibility を持たせる。

---

# 61. 注意点 — Freight と Commuting を完全統合しない

道路容量は共有するが、需要特性・cost profile・destination selection は異なる。

```text
commuter OD
freight OD
```

は別データとして扱う。

---

# 62. 注意点 — 精密すぎる単位を使わない

実際のトン・箱数・パレット数を厳密再現する必要はない。

正規化 freight unit を使ってよい。

ただし docs に単位の意味を明記する。

---

# 63. Documentation

以下を追加する。

```text
docs/FREIGHT_LOGISTICS.md
```

最低限、

* goods categories
* production / demand abstraction
* freight OD
* imports / exports
* external gateways
* logistics cost
* transport integration
* inventory
* conservation assumptions
* diagnostics
* determinism
* save format
* performance
* known limitations

を記載する。

---

# 64. Definition of Done

以下をすべて満たした時点で Freight / Logistics Phase 完了とする。

* goods supply が存在する
* goods demand が存在する
* freight OD flow が存在する
* O(N²) destination evaluation を行わない
* logistics cost が存在する
* freight accessibility が存在する
* freight が道路容量を消費する
* freight と commuter congestion が相互作用する
* imports が存在する
* exports が存在する
* external gateway capacity が存在する
* industrial activity が物流制約と接続される
* commercial activity が goods availability と接続される
* short-term buffer / smoothing が存在する
* goods conservation を検証できる
* diagnostics が存在する
* debug visualization が存在する
* Save / Load が存在する
* deterministic continuation が成立する
* Debug tests が通る
* Release tests が通る
* CTest が通る
* benchmark が通る
* long-run simulation が安定する
* `docs/FREIGHT_LOGISTICS.md` が存在する

---

# 65. 実装完了報告で出す数値

最低限以下を報告する。

```text
Population

Goods Supply
Goods Demand
Unmet Demand

Imports
Exports

Freight OD Groups
Freight Candidate Evaluations

Total Freight Flow

Passenger Road Load
Freight Road Load
Combined Road Load

Average Freight V/C
Maximum Freight / Combined V/C

Average Logistics Cost
Freight Accessibility

Gateway Inbound
Gateway Outbound
Gateway V/C

Industrial Logistics Constraint
Commercial Goods Constraint
```

---

# 66. Scenario 比較

最低限、

```text
Healthy
Gateway Bottleneck
Road Congestion
Disconnected Industry
Import Dependency
External Demand Shock
Recovery
```

について主要メトリクスを比較する。

「動いた」だけではなく、期待した因果が発生していることを示す。

---

# 67. Transportation Regression

Freight 導入後も既存 Transportation のテストを必ず通す。

特に、

* commuter accessibility
* average commute
* V/C
* congestion
* disconnected routing
* deterministic continuation

が Freight 追加によって破壊されていないこと。

---

# 68. Economy Regression

既存 Economy について、

* household income
* employment
* commercial activity
* industrial activity
* tax base

が正常範囲で動作すること。

Freight constraint を入れた結果、通常都市が無条件で即死する場合は feedback 強度を見直す。

---

# 69. 次フェーズについて

Freight / Logistics 完了後は、

```text
Building Development / Redevelopment
```

を次の有力フェーズとする。

ここまでに、

* zoning
* land value
* housing demand
* commercial / industrial demand
* employment
* utilities
* civic services
* finance
* accessibility
* freight accessibility

が揃う。

これらを利用すれば、

```text
Zoning
+ Demand
+ Land Value
+ Accessibility
+ Utilities
+ Economic Viability
        ↓
Development
        ↓
Building / Density / Redevelopment
```

という都市成長モデルを構築できる。

---

# 70. Building Development で次に扱う内容

次フェーズでは有力候補として、

* vacant land development
* building capacity
* density selection
* redevelopment
* demolition / abandonment
* building age
* economic viability
* zoning compliance
* land-value-driven intensity

を扱う。

この段階で初めて、現在まで作ってきた統計システムが「実際に街の形を変える」ループを強く持つことになる。

---

# 71. Asset Generation との境界

Building Development と Building Assets は分けて考える。

次フェーズで必要なのは、

```text
何が
どこに
どの密度で
建つか
```

を決定する simulation。

高品質な3D建物生成・テクスチャ・プロップ制作は後からでもよい。

Simulation building と Visual asset を密結合しない。

---

# 72. その後の候補

Building Development の後は、状況に応じて、

```text
Public Transit
Pollution / Environment
Regional Economy
Building Assets / Procedural Generation
Weather / Seasons
```

等を検討する。

ただし次フェーズを自動実装しない。

Freight 完了時点で性能・安定性・都市挙動をレビューして決定する。

---

# 73. 最後の注意

このフェーズの目的は、トラックを大量に走らせることではない。

物流は、

```text
Industry
Commercial
External Economy
Transportation
Employment
Land Use
Municipal Finance
```

を接続する経済インフラである。

理想的には、プレイヤーが道路や物流接続を変更した結果、

```text
新しい幹線道路を建設
→ freight travel cost ↓
→ industrial exports ↑
→ firm profitability ↑
→ employment ↑
→ tax base ↑
```

が成立する。

同時に、

```text
工業を集中させすぎる
→ freight traffic ↑
→ congestion ↑
→ commuter accessibility ↓
→ labor shortage
```

という副作用も成立する。

つまり、

> **道路一本の意味が「車が通れる」だけではなく、都市経済そのものを変えること。**

これを巨大人口でも軽量な aggregate simulation として成立させる。

実装・テスト・ベンチマーク・長期安定性確認・ドキュメント作成まで完了したらコミットする。

`Instruction.md` 自体にユーザー変更が存在する場合は、明示的な指示がない限りコミットしないこと。

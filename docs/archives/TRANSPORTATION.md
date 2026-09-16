# Transportation / Commuting / Accessibility

Metroplex の交通シミュレーションは、個人や車両ではなく chunk を起点・終点とする集約モデルです。交通量は経済・住宅・雇用を接続するための simulation truth であり、画面上の車両数ではありません。

## ネットワークと容量

`RoadNetworkSource` が安定 ID、道路形状、方向、道路階層、容量、自由流コストを保持し、`RoadNetwork::compile()` が決定的な CSR グラフを生成します。Local / Arterial / HighCapacity のプロファイルは速度・容量の初期値を提供します。各 edge は passenger flow、freight flow、road-equivalent flow、capacity、V/C、free-flow cost、congested cost を持ちます。

容量超過は BPR 型の bounded cost function で travel cost を増加させます。`cost_ceiling`、無効容量の検出、非負制約により、渋滞が無限大へ発散しないようにしています。MSA の flow blending と前回コストを使うため、毎 tick の全量再配置による oscillation を抑えます。

## OD と routing

`AggregateMobilityDemand` は resident workers と sector job capacity から sparse passenger OD を作ります。候補は近傍 radius、major employment centers、top-K に限定され、chunk 全組合せの dense matrix は作りません。freight も economy の interval exports/imports から sector 別の sparse OD を生成します。

`AggregateNetworkAssignment` は OD pair を routing 単位とし、origin-grouped Dijkstra を既定にします。同一 origin の複数 destination は一つの shortest-path tree から復元し、cache key は origin、destination、network revision、cost hash で無効化されます。Dijkstra の距離と edge ID の比較は deterministic tie-break を持ちます。

## Accessibility と雇用

`AggregateTransportDemand` は通勤 OD と渋滞後コストから次を更新します。

- job accessibility（住宅側から到達できる employment opportunity）
- worker accessibility（雇用側へ到達した worker capacity）
- average commute cost / free-flow cost / delay
- commute burden と congestion exposure
- inbound / outbound commuters、traffic volume、V/C

Accessibility の destination 評価は major centers と OD 流量上位 destination に限定し、最大 64 destination とします。全 chunk pair の O(N²) 走査をしません。network が分断された OD は unmatched / disconnected として保持され、近さだけで accessibility を与えません。

chunk ごとの診断には、road capacity / network bottleneck、employment の insufficient jobs / disconnected network / excessive travel time / congestion、firm labor の insufficient workers / poor transport access / congestion を記録できます。`unreachable_commute_demand` と `disconnected_population/jobs` は診断から消さずに保存します。

交通結果は次の simulation boundary で migration、housing、land value、goods flow の入力になります。Economy の employment matching は accessibility を firm capacity に反映できる入力境界を持ち、交通の影響は bounded な遅延 feedback として扱います。

## 更新 cadence、dirty、保存

transport demand は `update_period`、mobility は `refresh_period` を持ちます。道路 topology revision と cost/capacity revision は別管理で、road edit は routing rebuild と交通再割当を debounce できます。CSR、spatial index、routing cache は派生状態で、save には authoritative road source と、必要な flow / congestion / accessibility / generation state を保存し、load 後に deterministic に再構築できます。

Save format は versioned section 方式で、transport demand と goods flow を必須 section として検証します。NaN、負の flow/capacity/cost、範囲外の診断 enum、chunk 数不一致、壊れた OD reference は拒否します。

## Debug visualization

DX12 アプリの PageUp / PageDown で transport overlay を切り替えます。表示順は job accessibility、worker accessibility、commute burden、travel time、traffic flow、congestion、V/C です。道路の flow / congestion 表示と chunk overlay は aggregate state をサンプリングしたもので、simulation flow と同数の visual vehicle を生成しません。

## ベンチマークと検証

Release benchmark の代表的な workload は次の通りです。

```text
metroplex_benchmark road_network 1000 --fixture benchmark --json
metroplex_benchmark network_assignment 10000000 --chunks 4096 --grid 128 --json
metroplex_benchmark congestion_assignment 10000000 --chunks 4096 --grid 128 --iterations 8 --json
metroplex_benchmark transport_demand 10000000 --chunks 4096 --grid 128 --ticks 1000 --json
```

出力には population、network nodes/edges、commuter demand、matched/unmatched、平均 travel cost、平均/max V/C、congested edges、job/worker accessibility、conservation residual、routing search 数、OD 数、state hash を含めます。人口だけを増やしても個人単位の pathfinding は増えず、主な scaling axis は nodes、edges、chunks、OD groups、active origins です。

Debug / Release tests では balanced、bottleneck、disconnected、capacity change、alternate route、path cache、thread-count determinism、save/load continuation、長期 finite invariant を確認します。

## 制限事項

現在の access mapping は prototype の chunk-to-node mapping であり、最終的な parcel access point ではありません。候補 destination、local assignment ratio、freight matching は集約 heuristic です。公共交通の mode split、lane-level traffic、信号制御、parking、individual vehicle entity はこのフェーズの対象外です。

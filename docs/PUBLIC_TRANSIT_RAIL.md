# Public Transit / Rail Operations

Metroplexの鉄道は道路とは別のRail subsystemとして管理する。`RailNode`/`RailEdge`のインフラ、Station、Depot、Rail Service、独立したStop/Pass pattern、編成数から派生するfrequency/headwayを決定論的に保持する。

## Construction and terrain

Trackは二点クリックで建設でき、`TerrainHeightfield`の標高・常駐状態と`WaterGeography`の水域を参照する。Surfaceは3%を超える勾配を拒否し、水域はBridgeへ昇格できる。Elevated、Bridge、Undergroundもedgeのelevation modeとして保存される。建設費は長さとモードから算出されFinanceへ渡す。

## Stations, depots, services

Stationはplatforms、platform/passenger capacity、accessibility、接続edgeを持つ。Depotは接続edge、enabled、trainset capacity、assignmentを持つ。Serviceはname、type、route edges、stations、独立したStop/Pass pattern、Depot、trainsets、operating stateを持ち、Local/Rapidが同じcorridorを共有できる。

## Operations and passenger metrics

完全な時刻表や信号閉塞は行わず、cycle time、assigned trainsets、edge capacityからfrequency/headwayを導出する。Frequencyはwaiting time、capacity、ridership、operating costに影響し、共有edgeのusageからV/Cとcongestionを集計する。候補駅・transfer候補には上限があり、全駅対全駅探索を避ける。

`RailOperationsMetrics`はrail trips、mode share、wait/travel time、load factor、overload、rail V/C、bounded accessibility、road reliefを公開する。Rail shareは上限付きで、存在するだけの駅が需要を過大評価しない。道路・開発への接続は既存accessibility経路へ渡す外部指標として扱い、RailがRoad passengerを二重計上しない境界を保つ。

## Visuals and persistence

Track、Station、Depot、列車はRail stateからrenderer-only meshとして生成される。Visual trainはsimulation truthではないので、カメラ/FPS/visual ON/OFFでstate hashは変わらない。地下線路と地下列車は地上表示から除外する。

Save format version 14のRail sectionにgraph、stations、depots、services、stopping patterns、assignments、operating state、aggregate metricsを保存する。ロード時にID、参照、容量、stop pattern、有限値を検証し、壊れたRail saveを拒否する。Visual train transformは保存せず、load後に再構築する。

## Known limitations

Passenger ODへの完全なmode-choice統合、徒歩アクセス、信号閉塞、時刻表、地下照明、貨物gateway、複雑な乗換探索は今後の拡張点である。現在はRailのモデル境界と運行集計を固定し、既存Road transportを壊さない縦切りを提供する。

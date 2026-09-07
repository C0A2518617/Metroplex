# Public Transit / Rail Operations

Metroplexの鉄道は道路とは別のRail subsystemとして管理する。`RailNode`/`RailEdge`のインフラ、Station、Depot、Rail Service、独立したStop/Pass pattern、編成数から派生するfrequency/headwayを決定論的に保持する。

## Construction and terrain

Trackは二点クリックで建設でき、`TerrainHeightfield`の標高・常駐状態と`WaterGeography`の水域を参照する。Surfaceは3%を超える勾配を拒否し、水域はBridgeへ昇格できる。通常建設では既存線への52度超の接続と最小半径20m未満のsampled curveを拒否し、急角度または急曲線の理由を建設プレビューへ返す。自動接続のBezier handleは最大24mまで確保し、長い接続で不必要な小半径を作らない。Anarchyだけはこれらの配置制約を無視できる。Elevated、Bridge、Undergroundもedgeのelevation modeとして保存される。建設費は長さとモードから算出されFinanceへ渡す。

## Stations, depots, services

Stationはplatforms、platform/passenger capacity、accessibility、接続edgeを持つ。Depotは接続edge、enabled、trainset capacity、assignmentを持つ。Serviceはline ID、name、type、route edges、stations、独立したStop/Pass pattern、Depot、trainsets、fare、operating stateを持つ。同じline IDのLocal/Rapid/Expressは線形と駅順を共有し、運用・停車駅・運賃を種別ごとに持つ。プレイヤーUIではService typeを建設物カードとして選ばせず、「新しい路線を作る」から路線編集を開始し、3D画面の水色の停車ポイントを2駅以上順番に選んで開業するworkflowとして表示する。

路線詳細の種別シートがこの状態の正本UIである。各列に運行状態、運用編成数、自動計算した本数・間隔、運賃、利用者、全駅の停車／通過を表示し、Local/Rapid/Expressの追加と個別削除を行える。最後の1種別は個別削除できず、路線削除を使う。路線削除は確認後に同じline IDの全種別を削除するが、再利用できるよう駅・線路・車庫は残す。

## Operations and passenger metrics

完全な時刻表や信号閉塞は行わず、cycle time、assigned trainsets、edge capacityからfrequency/headwayを導出する。Frequencyはwaiting time、capacity、ridership、operating costに影響し、共有edgeのusageからV/Cとcongestionを集計する。運賃は経路の一般化費用へ加算されるため、高くすると選択率が下がり得る。乗換経路では実際に利用した各Serviceの運賃を合算し、輸送された人数との積を運賃収入として通常のMunicipal Financeへ渡す。候補駅・transfer候補には上限があり、全駅対全駅探索を避ける。

`RailOperationsMetrics`はrail trips、mode share、wait/travel time、load factor、overload、rail V/C、bounded accessibility、road reliefを公開する。Rail shareは上限付きで、存在するだけの駅が需要を過大評価しない。道路・開発への接続は既存accessibility経路へ渡す外部指標として扱い、RailがRoad passengerを二重計上しない境界を保つ。

## Visuals and persistence

Track、Station、Depot、列車はRail stateからrenderer-only meshとして生成される。Visual trainはsimulation truthではないので、カメラ/FPS/visual ON/OFFでstate hashは変わらない。地下線路と地下列車は地上表示から除外する。

現行Save format version 20のRail section v11にgraph、stations、depots、services、line ID、fare、stopping patterns、assignments、operating state、車両仕様、aggregate metrics、駅内edgeの駅ID・track indexを保存する。v10以前のServiceはline IDをService ID、fareを$2.50として移行し、v8以前は駅内edgeの識別も復元する。ロード時にID、参照、容量、運賃範囲、stop pattern、有限値を検証し、壊れたRail saveを拒否する。Visual train transformは保存せず、load後に再構築する。

## Known limitations

個人単位の永続待ち行列、信号現示を編集する閉塞、自由時刻表、地下照明、貨物gateway、複雑な乗換探索は今後の拡張点である。現在の旅客需要は建物人口・雇用から作るチャンク集計で、徒歩圏、道路との選択、停車パターン、頻度、容量、運賃を通常ゲームへ接続する。

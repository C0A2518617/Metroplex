# 80M都市の性能改善（2026-09-20）

## 対象と測定条件

- Hachiyo 80M fixture：初期人口80,000,000、192 simulation chunks、8都市領域、22,646棟、14,558道路区間。
- 人口は集計シミュレーション。8千万人の個別agentを描画・更新するテストではない。自然成長したStandardセーブとも区別する。
- `build.bat build` による **web-ui-release**、RTX 3080、1920×1080、Medium、60 FPS上限。
- カメラ高さ指定1000、pan 60、時刻16.25固定、warmup 120 frames、各条件60秒。通常速度・10倍速はrunning-pan、停止はpaused-static。
- 人口・建物・車両の削減、画質/影解像度の引き下げ、tick間引き、検証無効化は行っていない。
- ビルド、重いCPUテスト、複数GPUプロセスと性能測定を同時実行しない。SceneCapture/readbackは別の15秒診断実行に分離。
- 再現コマンドは `scripts/measure_shinkyo.ps1 -City hachiyo -Seconds 60 -Cases running-pan -Speed 1 -CameraHeight 1000 -PanSpeed 60 -Cap60 -AllowSimulationLag -OutputRoot <新規出力先>`。Speed 10/100およびCases paused-staticを個別実行する。
- 各runの `measurement-manifest.json` に実行引数、exe SHA-256、22 shader CSO SHA-256を記録。

## ボトルネック

今回の最新描画を含むbaselineではGPUが主因。古い2026-09-18のCPU優勢の測定を現在値として流用しない。

- x10：GPU 29.19 msのうち太陽影が24.51 ms（約84%）。移動列車の更新が静止建物まで再描画させていた。
- 汎用10両列車のmesh生成は毎frame平均4.57 ms。構造・窓・台車を含む同じ車種の形状を繰り返し構築し、vectorの伸長も発生。
- シミュレーションはx10で平均10.64 ms/frame、約6.85 ticks/frame。経済検証、建物集計/ハッシュ、表示用投影も調査対象。

## 実装済み

1. **静止/移動casterを分離した太陽影キャッシュ**
   - 2048²×3の静的depthを保持し、各cascadeの実依存が変わったときだけ静止物を描画。
   - 静的depthをlive mapへcopy後、現在の列車/道路actorを同じprojectionとdepth比較で重ねる。退出したactorの古い影は次のcopyで消える。
   - 光空間の量子化セルから中心座標を直接復元。セル内の微小移動でcache keyが変わる桁落ちを除去。
   - 資源revision、quality、texture array、foliage LODのview origin、resize、shadow ON/OFF、cascade数を依存に含める。
   - 追加GPU depthメモリ **48 MiB**。buffer専用の既存メモリカウンタと混同せず `shadow_static_depth_bytes` に別記。
   - 停止時もcopy/動的pass分の約0.36 ms GPU負担が増える。停止FPSは60 cap近傍で維持。
2. **列車mesh生成**
   - drawableな編成数から3つのvectorを事前確保。実10両例で予約量は実データの約1.01倍。
   - 編成共通のdoor計算を車両loop外へ。
   - 同一heading・車種・motor/pantograph・wheel・door・色・light条件の車両を呼び出し内で再利用。最大16種類、約4 MB。初回/曲線unique key/上限超過は従来生成。
   - indices/structure/非位置属性は完全一致。canonical float位置の再配置差は検証範囲で最大1 ULP（16 km座標で約0.977 mm）。形状・ポリゴン数は変更しない。
3. **経済のinvariant検証**
   - 一時initializer-listを作る有限値検査を直接のscalar検査へ変更。同じフィールドと範囲を毎tick検証。
   - 変更部分のみの独立/O2検証では約13.7%短縮。ゲーム全体が13.7%速くなるという意味ではない。
4. **建物metrics/hash走査の融合**
   - 各集計値の加算順、ハッシュのrecord/field順を維持。demolished recordもhash対象のまま。
   - 22,646 parcels × 500強制ticks、交互8run中央値1609.43→1590.18 ms（1.20%短縮）。128 tick prefixのhashが一致。
   - hash演算自体は残る。計測上、融合した本体hashはmetrics bucketへ移るので、hash bucket単独の減少を高速化率として扱わない。
5. **fallback建物投影の正確な再利用**
   - 表示に必要なinstance、容量、page情報を既存の単一classifierで準備し、前回の結果と全フィールドを比較。hashだけで同一視しない。
   - 一致時はpageのinput hashのみ更新し、再確保・sort・materialize・upload指示を省く。変化時は準備済みデータから描画pageを作る。
   - 退去/入居だけで外観が変わらない場合は再利用し、age/condition class、容量、terrain、asset、解体・復元などは反映。
   - 7シナリオの凍結旧版/new版でmetrics・全page・全instanceのbit表現が一致。すべての比較フィールドを個別変更するnegative testも追加。
   - 全22,646棟がfallbackの合成テストでは1投影あたり約3.94 ms短縮。ただし80M実都市のfallbackは一部だけなので、この上限値を実都市の改善率に置き換えない。

## 性能実測（build06）

| 条件 | 修正前 FPS | 修正後 FPS | FPS改善 | 1% low（前→後） | p99 frame ms（前→後） |
|---|---:|---:|---:|---:|---:|
| x1 / pan | 32.68 | 57.91 | +77.2% | 20.51→35.62 | 45.04→24.02 |
| x10 / pan | 29.09 | 46.74 | +60.7% | 18.49→24.47 | 49.48→37.87 |

- x1：GPU 29.38→5.52 ms、太陽影24.60→0.794 ms。実効速度0.99983倍。
- x10：GPU 29.19→6.33 ms、太陽影24.51→1.107 ms。実効速度9.99807倍。
- シミュレーションCPU/tick：x1 **2.005→1.901 ms（約5.2%短縮）**、x10 **1.5525→1.5536 ms（実質不変）**。FPSが上がって1frameのtick数が減るため、`sim_ms/frame`だけの比較は不可。
- 表の測定exe：`4DC3492AE19EB6002E9D3374E7E205F28E12C99C2AD676C6333FE9947DC849FE`。build05→06はtestのみ変更、製品exe hashは同一。
- 最終配布ビルドはbuild09、exe SHA-256 `BA847AAB8CAF87CD45F312E4EF60F21A53CAB2F218549EAAA9036B08A20E0CC0`。build06以後の変更はDX12 smoke自己テストとasset previewテストのみで、通常ゲームの描画・シミュレーション処理は変更していない。22 shader CSOのhashも一致。
- 再測定でx1 57.9–58.0 FPS、x10 46.5–47.0 FPSを確認。ただし異なるCPU最適化段階も含むので、すべてが同一binaryの反復ではない。baselineは各条件1回の60秒測定。
- **build09の最終確認**（`final09-x10/`、同条件60秒）：x10 **46.27 FPS（baseline比+59.0%）**、1% low 24.31 FPS、p99 37.93 ms、実効9.999999倍、GPU 6.35 ms、影1.121 ms。1 tickのシミュレーションCPUは1.569 msで、引き続き本体throughputの有意な向上は主張しない。FPS改善と指定10倍速の維持を最終binaryでも確認した。

### 100倍速と残る制約

- 最終100倍速指定：**37.82 FPS、実効14.15倍、1.508 ms/tick**。100倍には届かない。
- 比較用stage02（既にGPU改善後）も実効14.33倍で、追加投影最適化による最大throughputの有意な改善は確認できない。最初の修正前binaryのx100測定は無いため、GPU改善を含む全修正のx100速度向上率は算出しない。
- 結論：**FPSの大幅改善は確認。シミュレーション本体の改善は限定的で、最大再生速度の課題は残る。** tick数・検証・集計の正確さを落として速度を稼いではいない。
- 順序保持した施設影響cacheも調査したが、このfixtureでは該当utility施設0件で距離判定内側loopが実行されないため未実装。土地利用bucket全体の重さをこのloopのせいにしない。
- 次に本体throughputを進めるなら、経済/土地利用/鉄道の実CPU/tickを細分化してから対象を選ぶ。今回追加したvisual内訳ではutility再構成は微小で、authored revision走査と準備が主成分だった。

## 中間実測：stage02

| 条件 | baseline FPS | stage02 FPS | baseline 1% low | stage02 1% low | 実効シミュレーション速度（前→後） |
|---|---:|---:|---:|---:|---:|
| x1 / pan | 32.68 | 58.04 | 20.51 | 36.31 | 0.99977→0.99988 |
| x10 / pan | 29.09 | 46.48 | 18.49 | 23.14 | 9.96785→9.99977 |
| pause / static | 約59.12 | 59.02 | — | 56.36 | 0→0 |

- GPU影：x1 24.60→0.793 ms、x10 24.51→1.124 ms。静的cascade再利用96–97%。
- x10 simulation CPU時間/tickは1.553→1.563 msで、この段階では全体CPU速度の有意な改善は主張しない。
- 最初のstage01「cascadeごとのkey分離」だけではFPS改善なし。動く列車の広域boundsが全cascadeをdirtyにしたため、static/dynamic分離へ進んだ。
- stage02 exe: `6B8EA138A203449299AB47350053A8CE76DCF61F69C5ADC3AD491A1156E59487`。

## 検証・証拠

- `out/perf-80m-20260920/build-baseline.log`、`build02.log`、`build03.log`、`build04.log`：mandatory build成功。途中build01のtest変数shadow警告は修正済み。
- `tests-focused04.log`：async road activity / station train / color space / mesh visibility、4/4成功。
- `parcel-probe/verification.txt`、`o2-ab.csv`：独立Release hash/性能比較。
- `benchmarks/economy_validation_equivalence.cpp`：NaN/Inf/境界値と集計状態restoreのalways-on検証。
- `tools/benchmark/train_template_cache_probe.cpp`：76条件、raw/cached比較、unique曲線/16件上限fallback。NDEBUGでも検査を省略しない。
- `tools/benchmark/parcel_projection_equivalence.cpp`、`projection-probe/verification.txt`：旧/new 7シナリオ、62行のexact出力がbyte一致（SHA-256 `BBE8A2D3097E41DDD2524D616AB11F733D8314B0E29D7BED630D6C54B1FC99C8`）。
- `baseline/`、`after01/`、`after02/`：生report、frame CSV、telemetry、manifest。
- `after03/`、`final/`：prepared projection導入後と最終測定。`sim_*`はper-frame値。per-tickは `値 × frames / simulation_ticks`。
- `after02-diagnostic-scene/running-pan/result.txt.scene.bmp`：実際の80M都市のGPU画像。`.ui.png`はHUDのみなので都市画像として扱わない。
- `shadow-validation/`：静止cached/no-cacheの画像差は163/2,073,600 pixels（0.00786%）、MAE 0.000102/255、最大差5。ほぼ同等だがbit-identicalとは言わない。移動列車の近景も別撮影で確認し、別processの動的位相差は画質差として扱わない。
- `build09.log`：最終mandatory web-ui-releaseビルドとWeb UI検証成功。
- 全92件の回帰：初回CPU **70/71**、UI/DX12 **20/21**。失敗した2件を修正後、`tests-regression-recheck09.log` で **2/2成功**。合計92件すべて成功（全体実行＋修正対象の再実行）。
  - asset preview：既存追加の側壁材質1件が総数期待に未計上。条件付き期待値と材質名・texture・実使用の検査を追加。また、影のsource契約検査をcascade別key／静的・動的pass分離へ追随。
  - DX12 smoke：旧frame単位の`+1`期待をactive cascade slice数へ変更。再描画時は全slice描画・再利用0、再利用時は描画0・全slice再利用を厳密確認。影カメラ内の動的列車の進入・移動・退出でも静的sliceが再利用される検査を追加。

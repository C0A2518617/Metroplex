# 素材・部品・植生を増やす前の比較基準

`material_scale_scenes.json` が住宅街・中央駅・湖岸、近景/通常/遠景の条件の正本です。生成フィクスチャだけを使い、利用者の都市は開きません。都市の x/z は注視する地面位置、height は視野のスパンです。湖岸は固定seedから最初の湖岸を選び、実際に解決した座標と地形generatorを保存します。generatorを変更した場合は同じ地形の比較として扱わず、新しい基準を作ります。

受入構成 `web-ui-release` をビルドした後、リポジトリルートで実行します。このスクリプト自体はビルドしません。

```powershell
python3 -X utf8 -B scripts/material_scale_baseline.py --exe build/web-ui-release/bin/metroplex.exe --output out/material-scale/baseline --plan-only
python3 -X utf8 -B scripts/material_scale_baseline.py --exe build/web-ui-release/bin/metroplex.exe --output out/material-scale/baseline
```

既定は静止画9枚と、3場面のpan/zoomを各3回です。撮影と性能計測は別プロセスで実施し、すべて新規の隔離profileを使います。1920×1080、画質1、7月中旬、晴れ、13:30、内部解像度100%、動的解像度OFFを固定します。実行ファイルと全シェーダのハッシュを各試行前後に照合し、途中変更は失敗にします。materials/texturesの全ファイルのSHAも保存します。exe内のcommit/dirtyも保存しますが、これだけでソースとバイナリの一致が証明されたとは扱いません。

静止画はsimulation停止、描画アニメーション固定、60fps上限です。撮影に伴うreadbackの影響があるため、このFPSはプレイ性能として利用しません。motionでは画像/UI readbackとFPS上限を使いません。既定はsimulation停止の描画用microbenchmarkです。通常速度で都市を進める場合は、別出力先に `--phase motion --simulation live` で実施します。liveでも準備待ち中はsimulationを停止し、準備完了後の計測から通常速度に戻します。両者の結果は混ぜません。CPUのビルド・他のゲーム・GPUテストとの同時実行を避けてください。

panは計測開始から7.2m/sで水平移動します。zoomは計測開始に同期する12秒周期の対数補間で、通常スパンの0.2倍から4倍へ離れて戻ります。ズーム中の視野スパンはraw CSVにも保存します。古いexeを調べるときだけ `--legacy-zoom` を指定できます。その場合は起動からの時間に依存する旧sweepとなり、厳密なA/B性能比較には使用できないことをmanifestに記録します。

`--phase capture`、`--scenes residential station shore`、`--bands near normal far`、`--repetitions 1` で試行を限定できます。1回の実行は配線の検証には使えますが、性能差の有意性は示しません。

結果は `index.html` の画像一覧、`manifest.json` の条件・実ハードウェア・検証結果・各回の集計、場面別の `run.json` / `perf.txt` / `perf.txt.frames.csv` / `perf.txt.telemetry.csv` / `stdout.log` に残ります。RAMのcommit/working setとGPU使用量はUMAで重複するため単純加算しません。出力先はこのworktreeの `out/` 内の新規ディレクトリに限定し、既存結果を上書きしません。

新しいexeではlegacy固定配列の枚数/bytesと、追加素材poolの割当/退役/転送staging/転送量/予算/eviction/fallback/常駐/要求/pending/failedをraw CSVに記録します。集計は各最終値/最大値、転送bytesの合計、累計eviction/fallbackの最初と最後の差です。既存exeに項目がない場合は `materials.available=false` とし、ゼロと解釈しません。累計counterをフレーム数だけ加算しないでください。

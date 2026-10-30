# 植生LODの比較資料

`vegetation_lod_compare.py` は `material_scale_baseline.py` の撮影結果を読むCPU専用の比較ツール。ゲームやビルドは起動しない。PythonとPillowが必要。

```powershell
python scripts/vegetation_lod_compare.py `
  --before out/material-scale-baseline/final-v1 `
  --after out/vegetation-screen-lod-capture `
  --output out/vegetation-screen-lod-review-20261030 `
  --before-runtime C:/absolute/path/to/preserved/bin/metroplex.exe `
  --after-runtime build/web-ui-release/bin/metroplex.exe
```

出力先は新しいディレクトリを指定する。`index.html` に切替・スライダー、`contact-sheet.png` に一覧、各caseに全解像度の左右比較と同じ位置の原寸crop、`comparison.json` に検証結果と未丸めの数値を保存する。before/after原画像もそのままコピーする。Pillowは比較図の合成にだけ使い、生成画像でゲーム画面を補わない。

都市・カメラ・時刻・季節・画質・DRS・simulation条件と画像SHA256を照合する。実カメラはperf記録、実時刻・月が出力されない現行形式では時刻・季節はrecipeとCLI引数を証拠とする。exe/shaderは変更内容として双方のhashを記録し、素材hashは同一を要求する。`--before-runtime` と `--after-runtime` を指定すると保存した実行ファイル・全shader・全素材を再hashして撮影時の記録と照合する。指定しない場合は「撮影時の記録のみ」と明記する。ソースcommitの正当性まで証明する仕組みではない。

通常は全caseの対応と撮影batch完了を要求する。途中確認に限って `--allow-partial`、特定sceneの比較には `--scenes shore` を使える。生成途中のcaseは含めず、欠けたcaseをJSONに残す。

静止画の実target heightは厳密に照合する。時間に基づくpan/zoomはFPSによって最終sample時刻が変わり、地形追従後の終点target heightも変わり得るため、その終点値は双方を記録する。移動の指定経路・始点・固定軸・角度・FOV・span条件の照合は維持する。

色面積は画面全体と固定cropのHSV分類で、植物だけの識別ではない。標準の湖岸cropは右岸の樹冠、左奥湖岸、前景。その他sceneは中央・右・前景。独自cropは `--crop-config path.json` に `{"canopy":[0.52,0.12,1,0.58]}` のような正規化矩形を渡せる。after画像を見てから有利な領域だけを選ばず、before/afterで同じ領域を使う。

RGB一致は全byteを直接比較する。小さなMAEを表示桁でゼロに丸めて「完全一致」と呼ばない。色面積・MAE・RGB histogram差は変化量の説明であり、画質の自動合否基準にはしない。

CPU stallのp95/maxはraw frame CSVから計算する。p95はnearest-rank。植生GPU時間・draw call・新LOD counterは存在する項目だけを比較し、欠落はゼロと区別する。静止画FPSを性能改善の証拠にせず、移動caseを別集計する。`runtime_including_warmup` の累積counterは測定区間の1フレーム費用として扱わない。

# 写真室内テクスチャ：町工場1棟での実証

これはrevision 3時点の初回実証記録。現在は[revision 4の室内6種類・外観仕上げ](workshop_polish.md)へ進んでいる。

2026-10-09。対象は **ID15 Repair Workshop**、12×16mの2階建て町工場。初回工業制作のrevision 2を残し、写真室内を使うrevision 3を自然成長・直接配置へ接続した。建物件数は変わらない。

ユーザーの提案を受け、2階事務室と1階加工場の昼・夜画像を作った。通常の斜め視点でも、青い単色窓から室内の明暗が見える窓へ変わる。夜は家具や機械の形を残して明るくなり、搬入口付近の床にも光が落ちる。深夜2時には消灯する。

## 実機比較

左が変更前、右が変更後。上段は12時、下段は21時。両側とも同じDX12撮影条件・カメラ・original配色を使用した。比較用JPEGでは両側を同じ矩形で切り出して縮小している。色・露出の補正はしていない。

![斜め視点の昼夜比較](visual-reviews/workshop-interior-proof-2026-10-09/comparison.jpg)

![正面の昼夜比較](visual-reviews/workshop-interior-proof-2026-10-09/front-comparison.jpg)

[街路高さの昼夜比較](visual-reviews/workshop-interior-proof-2026-10-09/street-comparison.jpg)、[背面と深夜消灯](visual-reviews/workshop-interior-proof-2026-10-09/rear-and-closed.jpg)。原寸PNGは `out/visual-reviews/workshop-interior-proof/{before,after}`。各8枚、合計16枚。

## 作ったテクスチャと描画

内蔵 **ImageGen** で新規生成した[室内アトラス](../assets_source/textures/buildings/industrial_workshop_interior_daynight_v01.png)。[使用プロンプト全文](../assets_source/textures/buildings/industrial_workshop_interior_daynight_v01.prompt.txt)を画像と同じディレクトリに保存した。生成結果をピクセル加工せずコピーした。

実画像は1254×1254pxのPNG、2×2配置。上段が昼、下段が夜、左列が事務室、右列が加工場。プロンプトでは2048pxを指定したが、実際の出力サイズは1254pxだった。GPUでは既存の建物テクスチャ配列に512×512pxとして読み込まれ、各室内は256×256px相当になる。

窓枠、見込み、庇、機械、内部階段、搬入口は立体のまま。窓の室内画像は開口ごとにUVを収め、縦横比を保って切り取り、視線による浅いUV移動と角度に応じたガラス反射を加える。夜は昼画像から夜画像へ移り、画像の明暗を保った発光を重ねる。アトラスの隣区画が混ざらないよう、UVの余白と最大mipを制限している。

開いた加工ベイでは、搬入経路のさらに奥、Z=-6.20mに室内画像の面を置いた。正面から奥の機械が読める。斜めからは実際の側壁に隠れるため、写真面を開口の手前へ貼って全角度から見せる処理にはしていない。

近接画像で見つけた階間スラブの露出端の隙間は、独立した外周見切りで塞いだ。階段の床開口と搬入経路は維持する。照明はこの棟のローカル座標を使う限定的な近似で、屋根・上階・裏側へ搬入口の光を漏らさない。

## コストと保存

|項目|revision 2|revision 3|
|---|---:|---:|
|編集オブジェクト|177|182|
|材質|10|14|
|Near頂点|5,352|5,452|
|Near三角形|2,676|2,726|
|Far頂点|4,176|4,276|
|完成敷地|12×16m|12×16m|

テクスチャ1枚を追加。常駐テクスチャ配列の増加はmip込みで約1.33MiB、室内の画素は昼・夜の2回サンプリングを使う。個別GPU時間や、多数配置した街区でのGPU性能は未計測。

manifestの7bitテクスチャ番号は今回の127で上限に達する。次に画像を増やす場合は、同じアトラス内での構成変更か番号形式の拡張を先に設計する。無断で128を追加して番号を切り落とさない。

[revision 3保存用アーカイブ](../assets_source/projects/buildings/archive/repair-workshop-revision3.massetproj)、[revision 2保存用アーカイブ](../assets_source/projects/buildings/archive/repair-workshop-revision2.massetproj)。元のrevision 1も引き続き残る。初回実証時の新規配置はrevision 3、旧セーブは保存されたrevisionを解決する。revision 2の文書ハッシュと保存復元も検査した。

## 検証と再実行

必須 `web-ui-release` ビルド成功：`out/dev-check/build-20261009T124610Z-3e697ef4.log`。

関連7検査PASS：`out/dev-check/workshop-interior-related-final.log`。対象はasset preview、asset command、Kansa建物、industrial review、直接配置、実寸bounds、product geometry。追加のcore simulationとrevision 2保存復元を含むindustrial reviewもPASS：`out/dev-check/workshop-interior-save-core.log`。重複を除く関連8検査が成功。全214件の再実行はしていない。

Near/Farの実三角形による搬入口・歩行・機器保守経路、4回転の配置、配色、編集/runtimeの往復、旧版保存を確認。UVの0〜1範囲、室内のoffice/workshop/rear分類、遠景の材質保持、室内座標が街灯として誤認されないことも検査した。

```powershell
python3 -B scripts/dev_check.py build
& scripts/capture_workshop_interior_proof.ps1 -Phase after
python3 -B scripts/review_workshop_interior_proof.py
```

before撮影には変更前に退避した実行ファイルとシェーダーを使った。ローカルの `out/visual-reviews/workshop-interior-proof/baseline` にある。同スクリプトの `-Phase before` で使う。[証拠manifest](visual-reviews/workshop-interior-proof-2026-10-09/evidence-manifest.json)に両側の実行ファイル・シェーダー、各画像、ソース、画像生成元、プロンプト、編集元のSHA256と撮影引数を記録した。baselineのassetsは現在のstaged assetsへのjunctionで、追加アトラス以外の従来画像は共通。

初回14棟の画像・389ファイル照合記録はrevision 2時点の履歴として保持する。今回のrevision 3をその古い画像・ソースハッシュで受け入れたとは扱わない。

## 判断と残る限界

この棟では、昼に用途を伝え、夜に人が使う室内を見せる効果を確認できた。外形・窓枠・屋根・敷地と組み合わせる方式として採用できる。

今回は**浅いパララックス付きの室内写真**であり、レイと仮想の部屋箱の交差を計算する完全なinterior mappingではない。近接・極端な斜め角度では平面の性質が出る。また事務室・加工場の2種類を反復するため、同じ部屋の繰り返しも分かる。量産の前には室内の種類、窓ごとの遮蔽・点灯差、遠景での安定性を増やす余地がある。

ズーム倍率・角度の既定制限と設定での解除は、今回まだ実装していない。比較画像の構図を製品の新しいカメラ制限として扱わない。

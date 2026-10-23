> 2026-10-09の制作・検証記録。現在の機能受入とは区別する。画像と完了時の記録は再構成前のGit履歴を参照する。

# 町工場の写真室内と外観の仕上げ

2026-10-09。対象は **ID15 Repair Workshop**、12×16m。初回の[写真室内実証](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/workshop_interior_proof.md)から、室内画像・点灯・足元・実際の工具家具を改善して **revision 4** とした。件数は増えていない。revision 1・2・3は既存セーブ向けに保持する。

## 昼夜の実機比較

左がrevision 3、右がrevision 4。上段12時、下段21時。同じDX12カメラ・original配色・露出設定で撮影し、比較では両側を同じ矩形で切り出し縮小した。色・露出の加工はしていない。

![正面の昼夜比較](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/visual-reviews/workshop-polish-2026-10-09/front-comparison.jpg)

![通常斜め視点の昼夜比較](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/visual-reviews/workshop-polish-2026-10-09/comparison.jpg)

[街路目線](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/visual-reviews/workshop-polish-2026-10-09/street-comparison.jpg)、[背面と深夜消灯](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/visual-reviews/workshop-polish-2026-10-09/rear-and-closed.jpg)、[左右・屋根・背面夜](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/visual-reviews/workshop-polish-2026-10-09/additional-angles.jpg)。各版12枚、計24枚の原寸PNGと撮影ログは `out/visual-reviews/workshop-polish/{before,after}`。

## 改善した内容

室内は2種類から6種類へ増やした。窓ごとに固定で割り当て、カメラ移動やLOD切替で別の部屋へ入れ替わらない。

|新規アトラス|事務室|加工場|
|---|---|---|
|[A](../../assets_source/textures/buildings/industrial_workshop_rooms_a_v02.png)|鋼製机・経理書類・作業着|緑の旋盤・材料棚・赤い工具箱|
|[B](../../assets_source/textures/buildings/industrial_workshop_rooms_b_v02.png)|図面・CAD・製図机|組立作業台・工具板・ボール盤|
|[C](../../assets_source/textures/buildings/industrial_workshop_rooms_c_v02.png)|会議・休憩卓・冷蔵庫・掲示板|部品棚・青い通い箱・梱包台|

内蔵ImageGenで昼夜を対にした3枚を生成した。各1254×1254px、左列が事務室、右列が加工場、上段が昼、下段が夜。Cは初回生成で昼だけペンダント照明が欠けていたため、ImageGenの編集で昼にも同じ器具を追加した。採用画像は生成出力をピクセル加工せずコピーした。各画像の隣の `.prompt.txt` に生成・編集指示を残した。

夜は経理室を暖色、製図室を白い照明と画面光、会議室を早めの消灯にした。21時には3つの正面窓が異なる状態になる。深夜2時には工場・事務室とも発光が止まる。

外観には既存の架空社名画像「旭製作所」を使った小さな看板、緑の歩行帯と白い縁、搬入口の排水グレーチングを追加した。下階の壁は上階より少し冷たい色へ変えた。搬入口の中には、支持脚を持つ作業台、引き出しと取っ手のある赤い工具箱、万力、壁付け工具板、天井照明を立体で追加した。斜めから奥の写真面が隠れても、作業台は実際の形として見える。

新しい写真室内の視差は各窓のUV方向から計算する。側面・背面でも向きが反転しにくく、上から見たときは画像の床側へ寄る。窓際には薄い陰影を加えた。旧revision 3の室内は従来のアトラスと処理を維持する。

## 描画・保存・負荷

新規画像はGPU上で各512×512px、室内1区画256×256px相当。常駐テクスチャ配列は3枚、mip込み約4MiB増える。既存のrevision 3用画像も保持する。室内の描画は昼夜2回の画像サンプリングを使用し、追加の個別ライトバッファは作らない。多数配置時のGPU時間は未計測。

従来の7bitテクスチャ番号では127が上限だった。写真室内だけを識別できる材質フラグを使って8bitへ拡張し、新しい128–130を割り当てた。既存の窓の乱数、透明ガラス、alpha cutoffの意味は保つ。一般材質を無条件に拡張してはいない。

|項目|revision 3|revision 4|
|---|---:|---:|
|編集オブジェクト|182|222|
|材質|14|24|
|Near頂点|5,452|6,412|
|Far頂点|4,276|5,236|
|完成敷地|12×16m|12×16m|

[現在の編集元](../../assets_source/projects/buildings/repair-workshop.massetproj)、[revision 3保存用](../../assets_source/projects/buildings/archive/repair-workshop-revision3.massetproj)、[revision 2保存用](../../assets_source/projects/buildings/archive/repair-workshop-revision2.massetproj)。旧文書のハッシュ一致と保存復元を検査する。

## 検証と再現

必須 `web-ui-release` のビルド、関連8検査、実機24画像を確認した。関連検査はasset preview、asset command、Kansa建物、industrial review、直接配置、実寸bounds、product geometry、core simulation。全214件は再実行していない。

最終ビルドの記録は `out/dev-check/build-20261009T135340Z-2a6771ca.log`、関連検査は `out/dev-check/workshop-polish-related-final.log`。編集元を保存したあとに再ビルドし、staged assetsにも同じ内容を反映した。

Near/Farの搬入・歩行・設備保守経路、4回転での配置・保存復元、旧revision 2・3の不変性、原寸敷地、配色継承、編集/runtime往復を検査した。3枚すべてがoffice/workshop双方で使われること、室内UVの0–1範囲、8bit番号と従来フラグの区別も確認した。

```powershell
python3 -B scripts/dev_check.py build
& scripts/capture_workshop_interior_proof.ps1 -Phase after -Output out/visual-reviews/workshop-polish -BeforeRevision 3 -AfterRevision 4
python3 -B scripts/review_workshop_polish.py
```

before用の実行ファイルとシェーダーは変更前に `out/visual-reviews/workshop-polish/baseline` へ退避した。assetsは現在のstaged assetsへのjunctionで、旧画像は同じ内容を保持する。[証拠manifest](https://github.com/C0A2518617/Metroplex/blob/8dc3aeca3b96d649e5576590166ef132ec25a5c4/docs/visual-reviews/workshop-polish-2026-10-09/evidence-manifest.json)には両側の実行ファイル・シェーダー・原寸画像・生成画像・プロンプト・ソース・編集元のSHA256と撮影引数を保存した。未完了ビルドで撮影した `iteration1` は無効として除外した。

室内は浅い視差を持つ写真面で、完全なレイ交差のinterior mappingではない。極端な近接・斜め視点では平面の性質が残る。6種類も別の窓では再利用する。奥の写真面が側壁に隠れるのは実際の遮蔽として残した。カメラの既定ズーム・角度制限は今回実装していない。

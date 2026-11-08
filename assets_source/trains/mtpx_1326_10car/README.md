# MTPX 1326 10両編成

既存の1号車を両端の運転台付き車両に使い、2〜9号車を中間車として制作した。各車20.20 mピッチで、9か所に貫通幌・連結器のロック部・配管を組み付けた。中間車は車体断面、材質、窓ガラス、室内表示、車体に組み込んだ方向幕を1号車と共有する。

| 号車 | 車種 | 屋根機器 |
|---|---|---|
| 1 | Tc・先頭車 | 空調、補助機器、無線アンテナ |
| 2・5・8 | M・電動中間車 | 空調、補助機器 |
| 3・6・9 | Mp・電動中間車 | 空調、補助機器、シングルアームパンタグラフ |
| 4・7 | T・付随中間車 | 空調、補助機器 |
| 10 | Tc・最後尾車 | 空調、補助機器、無線アンテナ |

編成は中央特快・高尾行きで表示を揃え、10号車は運転台を外側へ向けて尾灯を点灯する。表示の文字は等倍で描画する。デモの架線下面と集電舟の接触高さは4.96 m、軌間は1,067 mm。

BlenderファイルにはLOD別の10両編成と撮影用の軌道・架線・カメラが入っている。車両と連結部は個別のオブジェクト。GLBはLODごとに10両と9つの連結部を収録し、車番と役割をノードのextrasに記録する。車両当たりの実測trisは `formation_manifest.json` に記録。Blender上で静止状態を撮影した確認画像は `out/train-1326-10car/` に保存する。

```powershell
& out/train-car01-bpy/Scripts/python.exe assets_source/trains/mtpx_1326_10car/build_formation.py
```

`--no-render` を付けると書き出しのみ。Python 3.11、bpy 4.5、Pillow、NumPyを使用し、隣の `mtpx_1326_car01` にあるBlenderモデルと素材を参照する。

ゲーム用のGLBは `build_game_glb.py` で書き出す。先頭車・後尾車、電動車・パンタグラフ付き電動車・付随車、貫通幌を収録し、近景LODではドア・台車・車軸を別ノードにしている。ゲームはこのキットを組み合わせて3・6・8・10両を走らせる。

```powershell
& out/train-car01-bpy/Scripts/python.exe assets_source/trains/mtpx_1326_10car/build_game_glb.py
python scripts/package_mtpx_1326.py
cmd /c build.bat build
& scripts/capture_mtpx_1326.ps1
```

運休中に交通トレイの路線設定から両数を選ぶ。開業時には停車ホームの有効長と運行区間の長さを検査する。撮影スクリプトは50,000人のプレイ用都市を起動し、各編成が地上線を走行中のフレームを `out/mtpx-1326-gameplay` に保存する。

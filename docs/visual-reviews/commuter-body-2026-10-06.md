# 通勤車体の形状レビュー（2026-10-06）

基準: `6e379a0fe29101e7f7a276f1c419999ebee1dbbe` / `codex/systems-visibility-review`。

## 変更

- 上下対称の汎用ロフトと重なる屋根を、腰下の絞り・垂直な窓帯・丸い屋根肩を持つ一続きの断面へ変更。汎用ロフト自体は変更していない。
- 主車体の半幅1.430 mを維持。下端は1.335 mへ絞る。JR公表の車体外寸2.950 mを主ロフト幅へそのまま代入していない。
- 側窓と乗降扉の位置で車体を実際に抜き、薄い環状枠と奥行きを作る。側窓ガラス面は半幅1.402 m。扉の窓も閉じた板の上に重ねず葉の開口内へ配置。
- 扉を開くと腰帯・継ぎ目も開口で途切れる。敷居高さ1.240 m（接地基準込み）、外端半幅1.474 m、既存の扉中心・移動量を維持。
- 前面ガラス周縁を中空の環状面にし、外周からガラスへ10 mm落とす。前面から側面へ回る面を4分割の曲面にし、屋根の端との隙間を閉じる。
- 左右・前後のスカートの面の向きを修正。
- 機器の追加・編成変更は行っていない。モーター車、パンタグラフの既存条件を維持し、3両の役割をテスト。

## 保存画像

- [変更前後・同条件4方向PNG](commuter-body-2026-10-06/before-after.png)
- [開扉・側面PNG](commuter-body-2026-10-06/open-doors.png)
- [計測の全5セット](commuter-body-2026-10-06/metrics.json)
- [最終テストログ](commuter-body-2026-10-06/tests.txt)

形状変更コミット: `161f356e5bc3b3dd5a935653ad8f1a1a0dced1ab`。
途中比較はLibrary `libfile_070456a6dfc88191841d1961208fc99a` に保存済み。最終画像とZIPのLibrary保存は接続エラーで失敗したため、最終比較画像を本リポジトリにも保存した。

## 実メッシュ比較

`tools/commuter_mesh_review.cpp` は本番の `build_commuter_train_visual` が返す頂点・インデックス・法線をそのまま書き出す。画像は `scripts/render_commuter_mesh_review.py` によるLinux/Blender CPUの灰色レンダーであり、画像生成AI・テクスチャによる置換は使わない。変更前後でカメラ、照明、露出、サンプル数を固定した。

撮影用の1両は両端運転台・パンタグラフ付きの検証用構成。実際のE233編成の車種割当を示す図ではない。3両の実生成テストで中央の電動車だけに集電装置が付くことを別途確認した。

側面・斜め画像から窓の張り出しと屋根の二重構造を確認し、修正を反復した。屋根画像で発見した前頭部との隙間と、前面画像で発見したスカートの片側の逆向き面も修正した。

## 参照と限界

[JR東日本 E233紹介](https://www.jreast.co.jp/hachioji/chuousen/gaiyo/pdf/e233_shoukai.pdf) の「前面は丸み」「拡幅車体2950 mm」を参照。ユーザー指定Library PNG `libfile_1a6ad390d2d0819191f2c6ab1aeed2eb` は指定されたmaterialization手順で取得を試み、保存先を明示した再試行もダウンロード失敗。実ピクセルは確認できておらず、この写真との一致検証は未完了。

Windows/DX12の見え方、フォント、材質、影との同等性は主張しない。Windowsでの確認基準は `web-ui-release`。Linuxではエンジン・エクスポーター・テストのReleaseビルドが成功。アプリ本体 `metroplex` は `engine/platform/windows/win32_window.h` が `Windows.h` を要求するためビルド不可。環境用の回避変更は行っていない。

## 検証

通過: `commuter_body_geometry`、`product_geometry`、`train_formation_clearance`、`station_boarding_geometry`、`rail_vehicle_runtime`、`lod_geometry_continuity`、`station_catenary_detail` の7テスト。

追加テストは、実三角形への交差判定で窓が凹んでいること、開扉を車体や腰帯が塞がないこと、車体の面の向き・非退化・有限座標、乗降クリアランス、車種別屋根機器を検証する。乗降・架線テストには複数の向きとNear/Medium/Farの組合せが含まれる。

失敗（基準の車両生成コードへ戻した同環境でも同じ失敗を確認）:

- `station_mesh_allocation`: `warm name reserve increased retained capacity`。既知のallocation-budget問題は未解決。
- `asset_station_train`: `alignedDisplayVertices > 0U`（2019行）。FreeType/Fontconfig開発ファイルがなく、Linux文字生成がmetric-onlyとなる環境。既存の文字表示検査を削除・緩和していない。

既知の大量生成時CPU頂点破損は今回修正していない。全ストレスケースの健全性やWindowsでの予算適合を保証する結果ではない。禁止されたevaluate系bat、visual_review/check.batは実行していない。

## 再現

```sh
cmake --preset release
cmake --build --preset release --target metroplex_commuter_mesh_review metroplex_commuter_body_geometry_tests
build/release/bin/metroplex_commuter_mesh_review after.mesh
build/release/bin/metroplex_commuter_mesh_review after-open.mesh open
blender -b -t 4 -P scripts/render_commuter_mesh_review.py -- after.mesh after
blender -b -t 4 -P scripts/render_commuter_mesh_review.py -- after-open.mesh after-open side
```

Windowsでは `web-ui-release` を使ってビルドし、出力先を `build/web-ui-release/bin/metroplex_commuter_mesh_review.exe` に読み替える。これらはローカルAPIを利用しない。

## 生成コスト

同じ1両・Release・CPU、各100回の生成を5セット交互に測定。各セットの中央値/P95をさらに中央値で集計した。描画時間・GPU性能の計測ではない。

| 指標 | 変更前 | 変更後 | 差 |
|---|---:|---:|---:|
| 頂点 | 5786 | 7398 | +27.9% |
| 三角形 | 5684 | 6774 | +19.2% |
| 生成時間 中央値 ms | 0.281 | 0.432 | +53.8% |
| 生成時間 P95 ms | 0.454 | 0.663 | +45.9% |

凹み・側面の分割・前頭部の曲面化により生成コストは増加した。環状枠と壁の頂点を共有化して抑えたが、性能改善としては扱わない。既知の大量生成問題は別件として残る。

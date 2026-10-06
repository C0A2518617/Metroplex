# 道路点検蓋の仕上げ（2026-10-06）

信号の検査・保存区切り `4a0fe8ea11034c8a047132b78c0f450bf1d6e534` から継続。実装commit `9195f41ea18dd344e618d0f312d2117180a4ff7d`。対象は `codex/systems-visibility-review`。

## 仕上げ

- 丸い下水蓋（64cm、既存16角ファン）：汎用の斜め格子、外枠、蓋と枠の暗い継ぎ目、対向する開閉キー用くぼみの陰影。
- 水道点検蓋（32×24cm）：既存の青系枠、滑り止め格子、枠の継ぎ目、一方の開閉くぼみと反対側の控えめな蝶番状パッド。
- 地下消火栓蓋（50×38cm）：既存の黄系枠、滑り止め格子、枠の継ぎ目、対向する二つの開閉くぼみ。

これは独自の汎用意匠。自治体章・メーカーの写真/商標/固有の滑り止めパターンはコピーしていない。既存の色分けを維持し、全国共通の色規格という意味は追加していない。側溝グレーチング（element 15）の形・模様は変更していない。

すべて不透明メッシュ上の**プロシージャル色表現**。新規テクスチャ、法線マップ、実際の凹凸や貫通穴、地下の開口はない。くぼみは暗い材質表現であり、開閉機構や実物の滑り抵抗を再現したという主張ではない。四角蓋の1mm上に重ねた内板を廃止し、1枚4頂点・2三角形へ削減した。

`maintenance_cover_material.h` をC++レビューとHLSLが共有。局所メートル座標で模様を固定し、fwidthで境界を平滑化、細格子は画素占有が粗くなると減衰する。Nearのみ生成し、Mid/Farには追加処理・頂点を発生させない。GPUピクセル演算は増えるが、画像サンプラー・テクスチャメモリは増えない。

従来のcinematic昼間経路は丸蓋の材質模様を一定の金属色で上書きしていた。新経路は蓋のalbedoを金属ライティングへ渡す。実DX12トーンマッピング後の明るさは未確認。

## 参考にした一次資料

- [長島鋳物：下水道製品](https://www.nagashima-imono.co.jp/products/sewerage/)：蓋/枠の嵌合、開放、蝶番・ロック、滑り止めを持つ鉄蓋という構成。
- [同：上水道製品](https://www.nagashima-imono.co.jp/products/waterworks/)：バルブ/消火栓用途の区別、視認性と滑り止めの両立。
- [同：スリップ防止技術](https://www.nagashima-imono.co.jp/technology/asps/)：実物は表面突起と性能試験に基づくこと。今回の格子は外観用の独自簡略図形であり、ASPS等の独自技術や性能を再現していない。

## 路面への追従

従来は蓋の各頂点で地形を再サンプルしていた。実際の道路面は道路メッシュ頂点間の平面補間なので、地形標本と差が生じる。Rolling地形の専用検査では、変更前方式の路面隙間が **0.024mm** に縮む標本を検出した。

蓋および既存補修パッチの高さを、先に生成済みの車道面三角形へ投影する。道路頂点自体は変更しない。丸蓋の頂点は路面+11mm、四角蓋/補修パッチは+4mmという既存の描画オフセットを維持する。蓋三角形内部の標本を含む今回の検査範囲では隙間 **3.538–11.311mm**。地形曲率による内部補間差を含むため厳密な全点等間隔ではない。

路面を支える三角形が得られない場合は従来の地形サンプルへ戻る。道路の破損頂点を書き換える、隠す、削除する補正は追加していない。今回のfixtureでは全点が車道三角形内にあることを検査した。既知のCPU頂点破損問題を解決したという主張はしない。

新しい描画専用elementは水道23・消火栓24。既存16（丸蓋）/17（補修）と同じくRGに親道路の照明座標、UVに模様座標を保存する。asset_materialは既存道路照明情報を維持。信号マーカー・信号flag・RoadsideProp・actor法線flagを付けない。23/24はelementフィールドの数値であり、bit23/24を追加する処理ではない。街灯プール座標とcinematic材質分岐も対応させた。

## 検証

[対象7検査](tests.txt) 全通過：`maintenance_cover`、`road_surface_offset`、および信号作業の5検査。

- 専用検査の18ケース：3回転×直線/曲線×平地/固定4%縦断勾配/起伏地形。蓋の頂点、各辺中点、三角形重心を実車道路面と照合。有限値、交差点カットバック、照明メタデータ、局所UVを検査。
- 橋/トンネル各1ケースは生成なし。既存の構造判定・配置間隔・交差点除外条件を維持。
- Mid/Farで3種の蓋は生成なし。側溝の変更なし。
- 共有材質の色範囲、明暗の隙間、色枠、詳細減衰を検査。
- [数値ログ](geometry-and-material.txt)。CPU実メッシュと共有材質をPNG化し、丸・水道・消火栓の上面と斜め視点を目視確認。

[基準総合テスト](baseline-tests.txt) は資産関連等の失敗937行を出し、`build/web-ui-release/assets/ui/icons/metroplex_ui_icons.masset` が見つからず途中終了。[変更後](after-full-tests.txt) も同じ失敗937行、同じ途中終了で、新しい失敗文言はゼロ（[比較](baseline-comparison.txt)）。途中終了後の検査は未実行であり、総合テスト全通過とは扱わない。

`web-ui-release` のLinux構成で対象エンジン・テスト・exporterをビルド。新しい共通材質ヘッダーをWindows側の3か所のシェーダー生成依存へ追加。アプリ全体の制約は信号記録の [UI probe不存在](../junction-signals-2026-10-06/linux-preset-build.txt) / [Windows.h依存](../junction-signals-2026-10-06/linux-app-build.txt) と同じ。**Windows/MSVC、DXCによるHLSLコンパイル、DX12実画面の深度バイアス・Z-fighting・トーンマッピング・GPU時間は未検証**。

カフェ・住宅・駅・列車・カントの実装と信号状態/形状は保持。禁止batは実行していない。

## CPU・頂点負荷

Collector道路120m、segment id=9、丸/水道/消火栓を4組。Release、warmup1回＋30回×前後交互3反復。[全記録](lod-and-repeat-metrics.txt)。静的メッシュ生成の測定でありFPSではない。

| LOD | 頂点 before→after | 三角形 before→after | 生成中央値ms範囲 before→after |
|---|---|---|---|
| Near | 3540→3508 | 4266→4250 | .1102–.1116→.1143–.1201 |
| Mid | 2108→2108 | 2056→2056 | .0608–.0616→.0609–.0619 |
| Far | 256→256 | 242→242 | .00428–.00432→.00436–.00445 |

Nearは32頂点・16三角形減、路面投影のためCPU中央値が約0.003–0.010ms増。遠景ジオメトリは完全一致。GPU材質の追加計算負荷は未計測。

## 代表画像・再現

代表は `after-round-review.png`（丸：上面/斜め）と `after-square-review.png`（水道/消火栓：上面/斜め）。画像は実エンジンの三角形と共通材質関数のCPU評価を使用した正投影レビュー。表示露出は固定、実ゲームの影・反射・HDR/トーンマッピングを再現しない。新しい材質用画像アセットとしてゲームに読み込ませるものではない。

`before.mesh` / `after.mesh` は実頂点・色・UV・flag・材質metadataと三角形indexのテキスト書出し。Gitから取得可能。比較時の形状証拠として保存する。PNGは `png-sha256.txt` の全ファイルで実体・サイズ・ハッシュを確認済み。

```sh
cmake --preset web-ui-release
cmake --build build/web-ui-release --target metroplex_maintenance_cover_tests metroplex_maintenance_cover_mesh_review metroplex_road_surface_offset_tests
build/web-ui-release/bin/metroplex_maintenance_cover_tests
build/web-ui-release/bin/metroplex_maintenance_cover_mesh_review /tmp/covers near
python3 scripts/render_maintenance_cover_review.py /tmp/covers /tmp/covers-review
```

Windowsでは `.exe` と出力先を読み替える。`mid`/`far`でLOD計測。C++ exporterは共有関数からPPM標本を生成し、PythonはそれをメッシュのUVで描く。Beforeは `4a0fe8e` のエンジン静的ライブラリに同じexporterをリンクして末尾引数 `baseline` を指定する。画像生成AI、大型素材、新規ゲーム依存なし。オフラインレビューのみ既存PythonのPillow/numpyを使用。

## 配送制約

`.gitattributes` の `*.png filter=lfs diff=lfs merge=lfs -text` がすべての候補パスに適用され、非LFSの既存例外は見つからなかった。`out/` はGit対象外、`references/visual/` は生成物禁止。属性の変更や拡張子偽装による迂回は行わない。

LFSアップロードの既知エラー：`Git credentials for https://github.com/C0A2518617/Metroplex.git not found.`。既存の正式Library手順も接続エラー。PNGはポインタだけをcommitしていない。コード・検証記録・実メッシュは通常Gitで公開できるため、新しいLFSオブジェクトを含まないことを確認して `GIT_LFS_SKIP_PUSH=1` で通常push。force-pushや新規認証は使用していない。

代表4PNG＋両READMEの小さいバッチでも正式Library手順は開始時の接続エラーで失敗し、保存済み項目はない。**Library IDなし**。実際のエラーは `library upload failed: hosted apps tools/list request failed: network`。これは保存結果不明のタイムアウトではなく、保存処理を開始できなかった失敗。代表4画像の検証済み絶対パス・サイズ・SHA-256は `representative-images.json`。

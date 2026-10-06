# 道路信号の表示・点滅修正（2026-10-06）

基準 `1062c35070c5d7a8cb0f5d6e2fb002393a1069cf`、実装 `5536d1a5fb306a548dcb44ab9a94307eb36994a4`。
対象ブランチ `codex/systems-visibility-review`。masterは変更していない。

## 変更と向き

- 車両灯は既存支柱・横桁・灯器本体の位置を維持し、灯面と既存フードを進入車両側へ向けた。`placement.direction` は交差点から外向き。従来の `-direction` は交差点内向きで、運転者から裏面になっていた。
- 新しい正面は `+direction`、見る人の右方向は `-placement.normal`。既存の赤/黄/青の座標 `normal * (-.34/0/+.34)` は、この正面から **青・黄・赤** になる。左右座標だけを逆にして運転者へ裏面を向けたままにする修正ではない。フードの全廃や全面刷新、青を純青へ変える変更はない。
- 歩行者は上赤の立ち姿、下青の歩行姿。全側面が発光する箱を、独自の頭・胴・腕・脚からなる片面の平面メッシュへ置換。赤37頂点22三角形、青45頂点26三角形。写真・テクスチャ・ゲームの新規依存なし。非発光の既存筐体の道路側面に6mm離して配置し、裏面と側面には発光メタデータを与えない。
- カフェ・住宅・駅・列車・線路カント・マンホール・支柱配置探索・左側通行・道路構造の実装は変更していない。

## 共通信号状態

80秒周期、ノード別オフセット、車両の従来区間は維持。すべてシミュレーション時刻を使い、実時間や描画フレーム数では点滅させない。

| 位相（秒） | 歩行者表示 | 新規横断 |
|---|---|---|
| 0–58 | 赤 | 不可 |
| 58–66 | 青連続 | 可（従来どおり） |
| 66–72 | 青点滅 | 不可（明半周期にも不可） |
| 72–80 | 赤 | 不可 |

点滅は1シミュレーション秒周期、点灯0.5秒・消灯0.5秒、66秒で点灯開始。消灯半周期では赤も消灯する。C++/HLSL共用の `junction_signal_pedestrian_stage` を進入判断と描画が参照する。長時間経過時も精度を保つため、CPUは80秒へ縮約してからfloat化し、DX12の時刻定数＋ノード位相と同じ加算丸めで評価する。

既存の `local_road_traffic.inl` は、横断の開始線を越えた人を信号で再停止させず、横断中の占有を保持する。車両は、自分の進入・退出道路に横断者の占有があれば青でも進入しない。今回この規則は維持。新規進入が止まる66秒、次の車両青が始まる80秒も変えず、既存14秒のクリアランスを6秒点滅＋8秒赤に表示上分割する。幅広い道路等で80秒を越えて横断しても占有が優先される。全都市・全経路での安全保証を行うものではない。

## 一次資料と近似の範囲

- [大阪府警：灯火の配列](https://www.police.pref.osaka.lg.jp/sogo/oshirase/koho/kidscorner/guidance/question/kotsujiko/2517.html)：横型は正面から青・黄・赤。
- [コイト電工：歩行者用交通信号灯器](https://www.koito-ind.co.jp/product/traffic/pedestrian_signal.html)：上下の人型表示の参考。掲載写真のコピーやトレースではなく、この修正の簡潔な独自図形を使用。
- [道路交通法施行令 第2条](https://laws.e-gov.go.jp/law/335CO0000000270)：青点滅では新規横断を開始せず、横断中は渡り終えるか引き返す扱い。ゲームは既存経路を渡り終える方を採用。
- [警察庁：歩行者・自転車の交通安全ガイド](https://www.npa.go.jp/koutsuu/kikaku/trafficsafety/traffic_safety_english.pdf)：関連する公的案内。PDF本文の本環境での抽出ができず、周波数・秒数の根拠とはしていない。

**1Hz・6秒はゲーム内の近似値であり、公的仕様の規定値を確認したという主張ではない。** 点滅周波数の公的仕様本文は今回確認できなかった。既存の進入8秒・クリアランス14秒を短縮せず、6回の明瞭な点滅の後にも8秒の赤を残す値を選んだ。実際の交差点の横断距離・歩行速度に応じた信号設計を全面再現する変更ではない。

## 検証と制約

[変更前4検査](baseline-tests.txt) 全通過。[変更後5検査](tests.txt) 全通過。今回の対象で基準失敗・新規回帰はいずれもなし。

- `junction_signal_display`：周期境界、12半周期のオン/オフ、点滅中の赤消灯、新規進入不可、車両との排他。停止/0.1/1/8倍速の時刻標本、負時刻・10億秒経過でCPUとGPU相当float時計が一致。
- 同テスト：T字/四差路/五差路×3回転×セグメント順逆の18ケース。実三角形の法線、左右順、上下順、片面平面性、頂点/三角形数を検査。
- `junction_traffic_control`：周期排他、左側通行の停止線、ノードオフセット、軽量制御との整合。
- `junction_walkway_clearance` / `road_junction_wire_work`：既存支柱の支持・クリアランス、交差点設備の回帰。
- `local_road_traffic`：横断待ち/横断実行、停止状態の保存、複数周期の高密度道路・交差点の運行、鋭角・短距離リンクでの既存デッドロック検査。

LinuxでWindows基準の `web-ui-release` を構成してエンジンと対象ツールをビルド。プリセット全体は `metroplex_web_ui_probe` がLinuxに存在せず失敗（[ログ](linux-preset-build.txt)）。本体単体は既存の `Windows.h` 依存で失敗（[ログ](linux-app-build.txt)）。該当main.cpp/Windowsヘッダーは基準から未変更。**Windowsコンパイラ、HLSLのDXCコンパイル、DX12実画面、実ゲームの時間倍率操作は未検証**。evaluate系batと `tools/visual_review/check.bat` は実行していない。ルートAGENTS.mdと関連.agents/skillsはチェックアウトに存在しなかった。

## 実メッシュPNG

独自CPUラスタライザのZバッファで実メッシュを描画。画像生成AIは使用していない。透視の実ゲーム画面ではなく正投影の形状レビュー。昼夜は同カメラで環境色を切替え、信号色はシェーダー定数を直接表示する簡略線形色。**DX12のHDR/露出/トーンマッピング/影/ブルームは再現していない**。道路表面は灰色の簡易材質で、道路模様の品質比較には使えない。

- `after-vehicle-day.png` / `after-vehicle-night.png`：進入側正面で青・黄・赤の各位相。
- `after-pedestrian-day.png` / `after-pedestrian-night.png`：赤・青・点滅オン・点滅オフ・赤への復帰。
- `after-vehicle-back.png` / `after-pedestrian-back.png`：裏面に点灯色なし。
- `after-driver-eye.png`：眼高1.3mの進入方向。`t-*` / `five-*` はT字・五差路の同条件。
- `before-*`：基準実メッシュ。`before-junction-side.png` は旧灯面が交差点側を向くことを示す。
- 全PNGの実ファイル検証済み。`png-sha256.txt` にサイズとSHA-256を保存。

## 負荷・LOD

同じ回転四差路の生成（Release、1回warmup＋30回、変更前後を交互に3反復）。[全計測](lod-and-repeat-metrics.txt)。フレームレートやGPU性能の計測ではない。

| LOD | 頂点 before→after | 三角形 before→after | 中央値msの範囲 before→after |
|---|---|---|---|
| Near | 1386→1650 | 1390→1486 | .133–.138→.155–.172 |
| Mid | 190→190 | 150→150 | .040–.045→.042–.042 |
| Far | 126→126 | 94→94 | .027–.030→.028–.030 |

Nearの増加は4基で264頂点・96三角形（人型2枚/基）。生成CPU中央値は約0.02–0.04ms増であり、負荷改善とは扱わない。点滅によるメッシュ再生成・アップロードはなく、既存定数バッファの時計だけを使う。Mid/Farは既存どおり信号ハードウェアを省略する（点滅して見えるという主張ではない）。LOD省略方針は変更していない。

## 再現

```sh
cmake --preset web-ui-release
cmake --build build/web-ui-release --target metroplex_junction_signal_mesh_review metroplex_junction_signal_display_tests metroplex_junction_traffic_control_tests metroplex_junction_walkway_clearance_tests metroplex_road_junction_wire_work_tests metroplex_local_road_traffic_tests
ctest --test-dir build/web-ui-release -R 'metroplex_(junction_signal_display|junction_traffic_control|junction_walkway_clearance|road_junction_wire_work|local_road_traffic)_tests' --output-on-failure
build/web-ui-release/bin/metroplex_junction_signal_mesh_review /tmp/signals.mesh 4 near
python3 scripts/render_junction_signal_review.py /tmp/signals.mesh /tmp/signals
# T字: 4を3へ、五差路: 4を5へ。LOD: nearをmid/farへ。
```

Windowsでは実行ファイルの `.exe` と出力パスを読み替える。Beforeは基準エンジン静的ライブラリへ同じexporterをリンクし、描画時 `--baseline` を指定する。PythonレビューはPillow/numpyを使用するがゲーム側の依存追加はない。

## 保存状態

LFS本体アップロードはGit認証情報を取得できず失敗（`lfs-upload.txt`）。新しい資格情報や永続アクセスは作成していない。画像はこの作業環境の本ディレクトリに実PNGとして残してあり、Gitへはポインタだけを登録しない。Gitに保存するのは本記録・検証ログ・ハッシュと再現コード。リモートからPNGを取得できる状態にはなっていない。

Libraryの正式なバッチアップロード手順（現行スキルから取得したhelper、READMEと36 PNGの順序付き要求）を実行したが、接続エラーで保存処理を開始できなかった。**Library IDは発行されていない。** 検証済み実PNGの保存先は `/workspace/Metroplex/docs/visual-reviews/junction-signals-2026-10-06/`。この保存先のPNGはGit未追跡であり、当環境を失う前に転送または再生成が必要。

マンホール作業の配送区切りで `before.mesh` / `after.mesh` も通常Gitへ保存。代表画像は `after-vehicle-day.png` と `after-pedestrian-day.png`。これらを含む4PNGへの縮小Library要求も同じ接続エラーで未配送。詳細は隣の `maintenance-covers-2026-10-06/representative-images.json` とREADMEを参照。

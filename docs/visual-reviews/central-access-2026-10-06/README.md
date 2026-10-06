# CentralTenCar 通行・4線案内修正 (2026-10-06)

対象: 地上、島式2面4線。基準は `0f3a0c6cf1bab9c3aab12297464ec5c182cc2a8e`、作業ブランチは `codex/systems-visibility-review`。既存敷地内の正面階段室を含む承認済み修正。店舗・全装飾の追加は行っていない。

## 完了内容

- 両ホーム階段上端でガラス・横桟・柱を除外し、幅1.6mの階段、踊り場、橋の両側通路を接続。階段屋根の頭上空間も確保。
- ホームリフトを中実柱から中空シャフト、下部入口・床、上部橋床の開口へ変更。上部は閉じた安全扉で保護。**静的構造のみ**で昇降・扉アニメーションはない。代表歩行者は階段を使う。
- 反対側橋入口にIC改札と側方の区切りを設置。正面改札の壁際の抜けを閉じ、既存西側棟の外形内に3折返し階段を設置。正面入口→改札→階段室→上階通路→橋→両ホームを接続。島式ホームの乗降辺は塞いでいない。
- 番線1/2と3/4を各島の別乗降辺に対応。案内板・運行表示・接近表示を物理track_indexで分離。代表乗客は4線の列と正しい扉側へ移動。階段・リフト周辺の迂回を実経路に反映。
- 代表者上限48を維持。既存の需要・出生・市民集計へ加算しない。無接続時の旧固定人物描画で通行不可を隠さない。

## 検証

`tests.txt`: 対象17テスト中13成功、4失敗。新規central_station_access/runtime、既存Localの経路・runtime・render・geometry・integration、boarding marks、編成clearance、駅境界、拡張geometry、延伸、civic saveが成功。

新規通行検査は実生成三角形に対し体積（経路上は幅0.46m・頭上2.1m、列は別の体積検査）と足場を確認。Near/Medium、角度0/0.71rad、205/245/305m（10/12/15両用）、実延伸および保存復元、両入口から4線、階段上端、改札側端、橋、リフト安全扉、列と迂回路を含む。Farは遠景シルエットで歩行検証対象外。

4線の運行runtime検査は既存の既知generic 3両列車で行い、乗車100・降車24を確認。正面改札・階段通過、全4線の列・表示・乗降方向、延伸時の経路更新、集計への非干渉を検査。**10/12/15両はホーム長と列配置の検証であり、その長さの実列車の扉交換を実装・検証したという意味ではない。** 未知・author済み編成は従来どおり既知の扉契約なしに代表乗降を生成しない。

以下4失敗は基準版でも同じ失敗を再現した。今回の成功扱いには含めない。

| テスト | 基準版と共通の失敗 | 記録 |
|---|---|---|
| station_paid_access | IC reader label has no actual glyph triangles | baseline-paid-access.txt |
| station_information | LED glyph ink missing or clipped by metrics | baseline-information.txt |
| station_mesh_allocation | warm name reserve increased retained capacity | baseline-allocation.txt |
| asset_station_train | alignedDisplayVertices > 0U | baseline-asset.txt |

Linux環境はフォント描画依存が不足しており文字ピクセルの合格確認はできていない。既存の大量頂点破損の一般的な修正を今回の成果とはしていない。エンジンと対象テストはネイティブReleaseビルド済み。Windows本体はWindows.h依存でLinuxビルド不可（linux-app-build.txt）。Windows/web-ui-releaseとDX12実動作は未確認。禁止されたevaluate系bat/check.batは未実行。

## 計測

metrics.jsonは同環境で各5回、各回ウォーム20生成の中央値/p95。基準32,176頂点/37,728三角形→修正33,984頂点/40,440三角形（+5.6%/+7.2%）。中央値の中央値は0.873→0.992ms（約+14%）。これは駅を含む一つの生成RoadRenderMeshでありGPU draw call数ではない。

runtime-metrics.txt: 代表36人の描画22,264頂点/38,344三角形、ウォーム生成中央値1.425ms、p95 1.851ms。歩行tick平均0.0502ms。共有CPU環境でばらつきがありフレームレート保証ではない。Centralは基準でUnsupportedLayoutのため代表歩行更新の同条件前後比はない。

## 画像と再現

- `final-comparison.png`: 全景、ホーム目線、階段上端、改札、反対側入口、リフトの同カメラ比較。
- `final-hall-stair.png` / `final-hall-portal.png`: 新設正面階段室と上階接続。
- `intermediate-stair-comparison.png`: 中間チェックポイント。最終画像ではない。Library `libfile_89807740b5b481919958920ccbe29060`。

画像はproduction build_rail_meshの実三角形をBlender CPUで撮影した無彩色クレイ表示。ガラスを含め不透明診断材質で、DX12・PNGテクスチャ・実文字の画面ではない。参照Library入力の階段PNGと再現ZIPはこの環境でmaterialize失敗し、環境内の明示保存先へ一度だけ再試行しても失敗した。入力画像を読めたとはしていない。

```sh
cmake --preset release
cmake --build build/release --target metroplex_central_station_mesh_review metroplex_central_station_access_tests metroplex_central_station_runtime_tests
ctest --test-dir build/release -R '^central_station_(access|runtime)$' --output-on-failure
build/release/bin/metroplex_central_station_mesh_review /tmp/central.mesh
blender -b --python scripts/render_central_station_review.py -- /tmp/central.mesh /tmp/central
```

Library最終ZIPには元解像度の前後PNG、before/final.mesh、撮影・exportソース、検証記録を収録。地形上の広場とformationの高低差が2cmを超える条件では通行をBlockedにして浮遊経路を出さない。造成・高低差対応、実リフト昇降、未知編成の扉対応は別作業。

実装コミット: `a092d6e`。

最終Library成果物: `libfile_2b07544337d48191a011713353ac5bb4` (CentralTenCar-final-review.zip, version 0)。

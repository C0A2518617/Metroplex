# CentralのLocal相当仕上げ — 2026-10-06

基準: `00b6528619b93d744635c75ccd5d17a849f233e3`。地上CentralTenCarの近距離設備・細部の整合を最後の駅改良とする。新形式、店舗経済、動くリフト、Local拡張モジュール機能の完全移植は範囲外。

## 固定した完了基準と結果

| 要素 | 基準Central | 今回 |
|---|---|---|
| 照明・梁・カメラ・スピーカー・券売機・4線案内 | 既存 | 維持。重複追加なし |
| ホーム床・端部 | 単純なコンクリート直方体 | Local共通の連続床、表面材質、端部支持・基礎に置換 |
| 乗降辺 | 点字帯 | Localの端部プレート、縁下配線、排水口を島の両辺へ適用 |
| ベンチ | 簡易箱形 | Local共通の連結座席・脚・肘掛けに置換。各島1基の密度を維持 |
| 屋根・機器取付 | 共通梁・照明等は既存 | 共通の照明取付板、機器配管、採光パネルを適用。柱に沿う樋配管 |
| 駅名・駅舎小物 | 共通駅名板・券売機等は既存 | 既存柱に計4枚の駅名板、壁ポスター1、公共側の自販機＋回収箱1組、出口表示1 |

Nearに細部、Mediumに簡略形状、Farは従来の低コスト形状。新しい床上小物は中央設備帯・駅舎壁際・公共側のみに配置。Localの背面フェンスや背面設備帯は島式へ移植していない。既存の階段室・静的リフト・改札境界、4線の経路と列を維持。

## 検証方法

`central_station_access`: 実生成三角形で代表歩行者の身体・歩行姿勢体積、足場、両入口から4線、階段・橋・改札・リフト入口、列を確認。205/245/305m、角度0/0.71rad、Near/Medium、実延伸と保存復元。4線それぞれの案内表示面への見通しも追加検査。

`central_station_runtime`: 両入口の接続、4線の列・運行表示、正しい乗降側、代表者上限と集計分離、延伸更新。実乗降は既知generic 3両で検査し、10/12/15両はホーム長・列配置である。動くリフトは実装していない。

既知の4失敗は[前回記録](../central-access-2026-10-06/README.md)を参照。今回追加したstation_static_equipmentの文字失敗も、旧基準`0f3a0c6`で同じ `Near truthful lettering missing` を再現した（baseline-static.txt）。Localの文字テスト本体は今回変更していない。Centralについては、既存券売機2基の形・材質、追加設備数、券売機重複なし、高架へ漏れないことを文字テストより先に確認するよう更新。

Windows/web-ui-releaseおよびDX12実動作は未確認。Linuxエンジン・対象テストで検証。既存の大量頂点破損の一般的な修正は今回の成果ではない。evaluate系batとtools/visual_review/check.batは未実行。

## 撮影の制約と再現

実production meshを撮影。前後は同カメラ・照明。Local参考は同じ共通部品の別位置からの近景。色は頂点色と材質区分を使うCPU診断表示で、DX12シェーダーの再現ではない。LFS参照しかないPNGの取得は既存認証不足で失敗。新規認証を要求せず、実テクスチャ・文字ピクセルの確認は未完として明記する。

```sh
cmake --preset release
cmake --build build/release --target metroplex_central_station_mesh_review metroplex_central_station_access_tests metroplex_central_station_runtime_tests
ctest --test-dir build/release -R '^central_station_(access|runtime)$' --output-on-failure
# 引数: 出力、near/medium/far、central/local、ホーム長
build/release/bin/metroplex_central_station_mesh_review /tmp/central.mesh near central 205
blender -b --python scripts/render_central_station_finish.py -- /tmp/central.mesh /tmp/central platform equipment stairs hall end
```

Blender 4.3 CPU、48 samples、診断用透過ガラスと照明を使用。PNGは最終比較と元解像度の前後・Local参考を成果物ZIPに収録。固定した整合範囲で作業を終了し、新しい設備・改善案を追加しない。

## 結果

実装コミット: `da55acb`。対象18件中13成功、5件失敗。既知4件と旧基準でも再現した静的設備の文字失敗。`tests.txt` と `static-final.txt` を参照。

| 長さ | Near三角形 前→後 | Medium三角形 前→後 | Far |
|---|---:|---:|---:|
|205m|40,440→57,617|31,628→35,500|132→132|
|245m|45,436→65,789|35,884→40,204|132→132|
|305m|52,616→77,081|42,228→47,188|132→132|

Farは各長さでメッシュのSHA-256まで基準と一致。各生成結果は一つのRoadRenderMeshで、GPU draw call数の計測ではない。

出口表示の裏面が入口側4線案内を隠さないよう既存案内板の背面へ配置し、入口からの見通しを検査した。最終配置コミット: `de6a1fa`。

レンダーとビルド終了後の205m生成計測（各5回のウォーム20生成中央値、その5中央値の中央値）はNear 0.903→1.607ms、Medium 0.601→0.803ms、Far 0.00476→0.00472ms。詳細はcpu-metrics.json。共有CPUのためフレームレート保証ではない。

代表歩行者36人の描画は22,264頂点/38,344三角形のまま。最終配置での歩行更新平均0.0434ms、描画生成ウォーム中央値1.250ms、p95 1.889ms、乗車100・降車24。代表者上限48、需要・出生集計へ追加なし。

最終Library成果物: `libfile_edec751e95cc81919615189eb4f2498b`、`Central-Local-level-final.zip` version 0。比較PNG・元解像度12景・実メッシュ3種・再現ソース・検証記録を収録。

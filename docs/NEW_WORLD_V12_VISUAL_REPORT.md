# New World V12 地形・水際の改善記録

確認日: 2026-09-23。比較は seed 1000、1920×1080、cinematic、同一カメラ、11:30、60 FPS 制限で実施した。

## 変更

- 山体の大きさと都市を建てる盆地・河岸段丘は維持し、山腹の支谷を細く深くした。上流で分岐した細い侵食溝は既存の谷へ合流し、山麓に近づくと従来の広い谷断面へ戻る。独立した高周波ノイズは加えていない。
- V12 の常駐地形メッシュでは既存の近傍高さサンプルから曲率を算出し、凸部の岩肌と凹部の土を区別する。岩肌の暗い等高線状模様と過度な疑似凹凸は弱めた。
- 支流の拡幅を河口から約 220 m に限定し、地形水路と水面リボンの幅を合わせた。本流に重なる支流水面は切り取り、浅瀬の色・光を控えめに追加した。
- 晴天の遠景にかかる大気散乱を少し強めた。New World の 3 プリセットと対応する CLI 地形を V12 に切り替えた。

## 同一視点の確認

|条件|変更前 V11|変更後 V12|
|---|---:|---:|
|Mountain Basin mountain-hero FPS|58.91|58.41|
|同 GPU 時間|6.12 ms|6.13 ms|
|同フレーム時間 p99|17.28 ms|17.25 ms|
|常駐地形の生成・アップロード|25.08 s|25.27 s|
|ピーク常駐メモリ|554.9 MiB|556.7 MiB|

画像は `out/mountain-hero-before-20260923/mountain-hero-cinematic-none/result.txt.scene.bmp` と `out/mountain-v12-materialfix-20260923/mountain-hero-cinematic-none/result.txt.scene.bmp`。近景は `out/mountain-v12-materialfix-20260923/slope-soil-rock-cinematic-none/result.txt.scene.bmp`。合流部は `out/confluence-v12-mouthfix-20260923/result.txt.scene.bmp`。湖畔は `out/lakeside-v12-final-20260923/lake-day-reflection-cinematic-none/result.txt.scene.bmp`。画像とログはローカル生成物で、Git には含めない。

メモリは同じ mountain-hero を 12 秒撮影したプロセスの working set を 500 ms 間隔で採取した最大値。変更前は `ffd1be3` を別の `web-ui-release` 作業ツリーでビルドした。記録は `out/mountain-v11-ram3-20260923-manifest.json` と `out/mountain-v12-ram3-20260923/capture-manifest.json`。FPS と GPU 時間は 40 秒撮影で、メモリ測定とは独立した実行である。

合流部の大きな三角形の乾いた砂地は解消した。山腹には二次的な尾根・谷が読み取れる。急斜面はまだ単調な灰色面が多く、Cities: Skylines II の山岳表現に到達したとは評価しない。空・雲も既存の表現を調整した範囲である。

## 検証

`python3 scripts/dev_check.py build` で必須の `web-ui-release` ビルドと Web UI 検証を実施。`python3 scripts/dev_check.py test` は全 113 CTest が通過した。新しい回帰条件は山腹の排水接続、山麓と開始地点の保全、3 プリセット、水面リボンの重なり、支流河口の幅を対象にする。全件ログは `out/dev-check/test-20260923T134023Z-d27f46fe.log`。

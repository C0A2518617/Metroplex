# 高密度商業10枠の対応・続行手順

開始HEAD c0f85db2cedbee1c693eed150ff9b8bb82bc345b。対象branchは codex/systems-visibility-review のみ。初期ローカル work (eeb9fb5) を保持して切替えた。旧公開revisionと保存済み配置を維持する。同一UUIDの後継revisionを追加し、低・中密度完成資産を変更しない。

|ID|既存カタログ名|対応案|今回|
|---|---|---|---|
|14|Grand Department|ターミナル百貨店：重厚な低層部・屋上庭園・搬入口|rev2公開|
|32|Railway Galleria|駅前商業タワー：大入口・敷地内連絡デッキ外観・上階レストラン|rev2公開|
|60|Hikari Camera & Electronics|大型家電店：看板・側面ガラス階段・荷捌き|rev2公開|
|46|Shopping Street Block|大型ファッションビル：街路側の小売を保ち、ショーウィンドー・局所吹抜け・広告|未着手 rev1|
|13|Commerce Plaza|都心ホテル：商業用途の後継外観、車寄せ・宴会低層棟・客室窓|未着手 rev1|
|76|Hoshi Department Tower|映画館付き百貨商業：百貨店を残し映画館の上階を追加、盲壁・ポスター|未着手 rev1|
|74|Koyo Entertainment|飲食娯楽タワー：階別看板・カラオケ・上階の独立点灯|未着手 rev1|
|69|Department Court Block|昭和大型百貨店：既存のcourt型を継承、タイル壁・増築部・設備|未着手 rev1|
|33|Civic Market Tower|再開発複合商業：市場/商業を継承、広場・低層店舗・段状上層|未着手 rev1|
|45|Ekimae Tenant Building|狭小雑居：細い入口・袖看板・外階段・隣棟間隔|未着手 rev1|

13/46/76の業態は新revisionの外観の案。旧版を改名・置換しない。実カタログ確認後の最も自然な対応として記録する。ホテル宿泊経済や駅接続の機能は追加しない。用途別の営業時間/点灯回路を分離し、4bitの照明領域を建物IDと混同しない。

次の区切り案：13/46/76、次に69/74、最後に33/45。各便で最新remote HEAD、作業tree、LFS取得状態、旧資産hashを確認。高密度の完成indicesだけを増やす。旧revision1をlegacy_revisions_に入れてから現行に置換する。

制作コードは engine/assets/high_commercial.*、メッシュ連携は asset_preview.cpp と photo_building_sites.h、限定経路は storefront_pedestrians.cpp。新しい全人口屋内探索は不要。最大12人/100m以内/既存20Hzを維持し、Near/Compactの実三角形で4回転・道路設備・閉店・未接続を試す。

再生成：metroplex_high_commercial_review assets_source <output>/<14|32|60> <ID>。Blender 4.3.2 CPUの render.py を同じoutputとIDで実行。実ゲームカメラ値を使う参考描画でありDX12キャプチャではない。新bitmapなし。日本語はNoto Sans CJKのベクター輪郭で、tools/generate_high_commercial_labels.py とOFLを保持。

正式 cmake --preset web-ui-release / cmake --build --preset web-ui-release を試す。Linuxのmetroplex_web_ui_probe不足は既知だが、関連targetは個別build/testする。evaluate系BAT、tools/visual_review/check.batは禁止。force push、master/main更新、認証設定変更は禁止。確認PNGのexact-pathだけ.gitattributesの普通Git例外へ追加可能。新LFS素材を加える便では空cache取得とSHA256照合が必要。

全10棟の昼夜一覧は最終便で作る。本便の画像は最初の3棟に限定し、残り7棟を完成扱いにしない。全10の最終表に全ID/revision、LOD量、CPU生成計測、検査結果、公開commit、DX12/GPU未確認を揃える。


## 再開時の環境・検査

Linux GCC14.2 / python3 3.12 / Blender4.3.2。CMake/Ninjaは `/tmp/metroplex-build-tools` にあり、`PATH=/tmp/metroplex-build-tools/bin:$PATH PYTHONPATH=/tmp/metroplex-build-tools cmake ...` を使った。別環境では通常のインストール済みCMake/Ninjaを使用する。最終書出しraw（mesh/massetproj/legacy-catalog）は `/workspace/high-commercial-batch1-raw` に保管し、Gitには軽量な指標/カメラ/画像/hashだけ保存。メッシュはreview targetから再生成できる。

`verify_preservation.py` はこの便の開始baselineを固定している。次便はこの便のcurrent-all-layers.txtを次便の開始baselineとして別フォルダへコピーし、既存便の証拠を上書きしない。32 CTestは31成功、集約は旧来685 FAIL行/12式でabort。追加3targetの早期停止も記録済み。旧headと現行を同じCTest working directoryで比較した結果はfailure-comparison.jsonを参照。古い93件やID58/59の敷地前提を高密度制作の成功件数へ数えない。

近景で透明階段や庇下面を評価するにはstreet/left/rightも見る。夜21時は14/60の小売閉店後なので、営業中評価は19:30のnear-open-nightを使用。Windows/DX12実画面とGPU性能受け入れは引き続き未確認。


第1便の実装・画像公開commitは `23abf442d2f2017ab4b10978c2cea690808ebb01`。その後の文書commitも含め、再開時は必ずremote HEADを取得して確認する。81 PNGの空Git再取得hash照合済み。制作待ちは13/33/45/46/69/74/76の7棟。次の便ではホテル・ファッション・映画館付き百貨商業（13/46/76）を推奨する。

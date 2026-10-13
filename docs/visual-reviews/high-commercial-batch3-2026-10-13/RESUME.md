# 高密度商業：8/10から残り2棟への引継ぎ

対象repo C0A2518617/Metroplex、branch codex/systems-visibility-reviewのみ。第3便開始HEADe2ba2730355354939a6b7cf6215d4e5365a2142a。今回69/74をrev2として制作。旧196revisionと1,764組の文書/LOD/配色を固定baselineにし、公開6棟14/32/60/13/46/76と低中完成品を保護する。次便の開始baselineにはこの便のcurrent-all-layers.txtを別フォルダへコピーし、旧証拠を上書きしない。

|ID|用途対応|現在revision|状態|
|---|---|---|---|
|14|ターミナル百貨店|2|第1便公開済み|
|32|駅前商業タワー|2|第1便公開済み・今回変更なし|
|60|家電量販店|2|第1便公開済み|
|13|都心ホテル外観・商業シミュレーション|2|第2便公開済み|
|46|ファッションビル・中央吹き抜け|2|第2便公開済み|
|76|映画館付き百貨商業|2|第2便公開済み|
|69|昭和大型百貨店、前庭・裏のくぼみ・低い増築、タイル外壁、屋上設備|2|第3便公開済み|
|74|飲食娯楽タワー、架空店の階別看板、カラオケ、上階の灯り|2|第3便公開済み|
|33|市場を継承する再開発複合商業、広場、低層店舗、段状上層|1|未制作|
|45|狭小縦長雑居、細い入口、袖看板、外階段、隣棟間隔|1|未制作|

残りは33/45の2棟。最後に全10棟の同条件昼夜一覧とID/revision/LOD/CPU/検査結果/公開commit/未確認事項をまとめる。旧版用途と保存形式を変えず、同UUIDの新revisionのみ追加する。ホテル宿泊、駅接続、全人口屋内探索を追加しない。

## 実装と検査の場所

engine/assets/high_commercial.* とtools/high_commercial_review.cppが中心。indicesの追加は完成したslotだけ。growable_buildings.cppの既存archive処理を再利用。客室/小売/飲食/共用のobject_scheduleと、限定来客のscheduleを混同しない。常時点灯ロビーは商業の24時間経済を意味しない。

最大12人/近距離100m/20Hzを維持。店舗入口はx=-5に予約しているが、狭小45にそのまま流用しない。layout/route/共有照明の既存対応幅を確認し、実寸の入口・看板・階段・裏口を配置する。領域14のx=-5照明を別位置へ無理に使わず、既存4bit領域契約を守って必要な限定領域を選ぶ。道路設備のphase0遮蔽、phase3接続、4回転、閉店、未接続、メッシュ干渉を検査。

ID32は完全重複三角形0件だが、帯と柱の部分的同一平面重なりを468組検出した。公開rev2は変更していない。DX12影響を確認し、必要なら別途新revisionで面を分離する。今回46では柱3cm後退で0組になり、coplanar監査targetを追加した。近景の開口枠の奥行き面を単に数値のために削らない。今回13は202の論理オブジェクトに窓配列をまとめ、512上限とLOD予算を検査する。

Linux GCC14.2、python3、Blender4.3.2。CMake/NinjaはPATH=/tmp/metroplex-build-tools/bin:$PATH PYTHONPATH=/tmp/metroplex-build-toolsで使用。正式web-ui-releaseは既知のmetroplex_web_ui_probe未定義でbuild停止するため、対象targetを個別buildする。evaluate BAT / tools/visual_review/check.bat / force push / master/main更新は禁止。既存game素材のLFSを維持。新LFSがあれば空cache取得hash確認。今回追加bitmapなし。確認PNGはexact-pathだけ普通Gitへ保存可能。

生メッシュの再生成はmetroplex_high_commercial_review assets_source <output>/<slot> <slot>。render.pyは生産メッシュとゲームカメラ値のCPU参考描画でありWindows/DX12キャプチャではない。第3便rawは/workspace/high-commercial-batch3-rawに保管する。最終公開画像はこのフォルダのrenders.json/image-hashes.json/remote-verification.jsonで追跡する。

集約の既知失敗は685 FAIL行/12式。追加asset_previewとasset_commandは各1式の旧93件前提、core_simulationは7行/4式（旧93件と58/59の古い敷地期待値）。新規失敗なしを開始時点の実行ログと照合する。成功件数やテストケース数とFAIL出力行を混同しない。Windows/DX12・GPU実測は未確認。

74の限定経路は夜20–02時。検査は21時営業/02時退出/03時閉店を使う。上階飲食2回路・カラオケ1回路・共用3回路を分ける。69の売場0回路と食堂2回路も区別。新しい材質名は一意でなければvalidateが失敗する。今回看板色3種は15–17slotの保護材で、建物配色は0/1のみ。

ID32は[ID32.md](ID32.md)に分類済み。468組は帯と柱の意図的接合部だが、外向き同一面の競合疑い。CPU画像の黒斑は確認、DX12影響は未確認。必要ならrev3で柱後退または面分割を検討し、全件を独立した不具合と扱わない。

撮影は同一出力先につきBlender1プロセスに限る。第3便render.pyはfcntlの排他ロックを保持し、入力bytesのhashを読み込み時に確定して完了時も一致を要求する。シェルへのCtrl-CだけではBlender子プロセスが残る場合があるので、停止時は対象PID/コマンドを確認し、所有する撮影プロセスの終了まで確認する。実行中にメッシュを再生成しない。画像53枚（2棟×26+12棟配置）をverify_images.pyで照合してから、一覧4枚を追加し57枚のmanifestを作る。

検査用rawを移動する前にsummarize_images.pyで投影値と一覧を作る。移動先は/workspace/high-commercial-batch3-raw。verify_remote.pyは公開後の空Git領域でPNGと文字OBJの実体を取得する。追加bitmap/LFS素材なし。

最終関連38 CTest=37成功+既知集約abort。旧196revision/1,764組一致、新69/74の18組のみ追加。現在198revision/1,782組。次便は第3便current-all-layers.txtを新しい固定baselineとして保存する。

残りの構成下書き：33は旧Civic Market Tower（36×28m/58m）の市場商業を継承し、低層市場店舗と歩道へ開いた広場、段状の上層を組み合わせる。45は旧Ekimae Tenant Building（11×10m/26m）の縦長テナントを継承し、細い入口、袖看板、外階段、隣棟間隔を表現する。45は共用ground()の±8m柱・幅12m什器やx=-5経路を流用せず、狭小専用の実寸布局と限定照明領域を先に設計する。いずれもまだrev1で未制作。

第3便公開実装・画像commit: `3c3d83a6f7af529cf7898772d0be5bd7d2c1b2dc`。57 PNGと9モデルソースを空Git領域へ取得してhash確認済み。最終公開記録はremote-verification.jsonを参照。残り33/45の制作開始時はremote HEADを確認し、通常branch更新のみで続ける。

# 高密度商業：6/10から残り4棟への引継ぎ

対象repo C0A2518617/Metroplex、branch codex/systems-visibility-reviewのみ。第2便開始HEAD5016aca2520b5c9ccb664031d2344c563979d784。今回13/46/76をrev2として制作。旧193revisionと1,737組の文書/LOD/配色を固定baselineにし、前便14/32/60と低中完成品を保護する。次便の開始baselineにはこの便のcurrent-all-layers.txtを別フォルダへコピーし、旧証拠を上書きしない。

|ID|用途対応|現在revision|状態|
|---|---|---|---|
|14|ターミナル百貨店|2|第1便公開済み|
|32|駅前商業タワー|2|第1便公開済み・今回変更なし|
|60|家電量販店|2|第1便公開済み|
|13|都心ホテル外観・商業シミュレーション|2|第2便公開済み|
|46|ファッションビル・中央吹き抜け|2|第2便公開済み|
|76|映画館付き百貨商業|2|第2便公開済み|
|69|昭和大型百貨店、courtを保つ増築、タイル外壁、屋上設備|1|未制作|
|74|飲食娯楽タワー、階別看板、カラオケ、上階の灯り|1|未制作|
|33|市場を継承する再開発複合商業、広場、低層店舗、段状上層|1|未制作|
|45|狭小縦長雑居、細い入口、袖看板、外階段、隣棟間隔|1|未制作|

次は69/74、最後は33/45の2棟ずつを推奨。最後に全10棟の同条件昼夜一覧とID/revision/LOD/CPU/検査結果/公開commit/未確認事項をまとめる。旧版用途と保存形式を変えず、同UUIDの新revisionのみ追加する。ホテル宿泊、駅接続、全人口屋内探索を追加しない。

## 実装と検査の場所

engine/assets/high_commercial.* とtools/high_commercial_review.cppが中心。indicesの追加は完成したslotだけ。growable_buildings.cppの既存archive処理を再利用。客室/小売/飲食/共用のobject_scheduleと、限定来客のscheduleを混同しない。常時点灯ロビーは商業の24時間経済を意味しない。

最大12人/近距離100m/20Hzを維持。店舗入口はx=-5に予約しているが、狭小45にそのまま流用しない。layout/route/共有照明の既存対応幅を確認し、実寸の入口・看板・階段・裏口を配置する。領域14のx=-5照明を別位置へ無理に使わず、既存4bit領域契約を守って必要な限定領域を選ぶ。道路設備のphase0遮蔽、phase3接続、4回転、閉店、未接続、メッシュ干渉を検査。

ID32は完全重複三角形0件だが、帯と柱の部分的同一平面重なりを468組検出した。公開rev2は変更していない。DX12影響を確認し、必要なら別途新revisionで面を分離する。今回46では柱3cm後退で0組になり、coplanar監査targetを追加した。近景の開口枠の奥行き面を単に数値のために削らない。今回13は202の論理オブジェクトに窓配列をまとめ、512上限とLOD予算を検査する。

Linux GCC14.2、python3、Blender4.3.2。CMake/NinjaはPATH=/tmp/metroplex-build-tools/bin:$PATH PYTHONPATH=/tmp/metroplex-build-toolsで使用。正式web-ui-releaseは既知のmetroplex_web_ui_probe未定義でbuild停止するため、対象targetを個別buildする。evaluate BAT / tools/visual_review/check.bat / force push / master/main更新は禁止。既存game素材のLFSを維持。新LFSがあれば空cache取得hash確認。今回追加bitmapなし。確認PNGはexact-pathだけ普通Gitへ保存可能。

生メッシュの再生成はmetroplex_high_commercial_review assets_source <output>/<slot> <slot>。render.pyは生産メッシュとゲームカメラ値のCPU参考描画でありWindows/DX12キャプチャではない。第2便rawは/workspace/high-commercial-batch2-rawに保管する。最終公開画像はこのフォルダのrenders.json/image-hashes.json/remote-verification.jsonで追跡する。

集約の既知失敗は685 FAIL行/12式。追加asset_previewとasset_commandは各1式の旧93件前提、core_simulationは7行/4式（旧93件と58/59の古い敷地期待値）。新規失敗なしを開始時点の実行ログと照合する。成功件数やテストケース数とFAIL出力行を混同しない。Windows/DX12・GPU実測は未確認。

第2便公開実装・画像commit: `0f5b3ee3d5e3e3a5c4f77c9312c20cf6ac71e3d3`。remote-verification.jsonで83 PNG/7モデルソースの空Git領域再取得を確認済み。現在196revision/1,764組。次便はこのcurrent-all-layers.txtを開始baselineとして保存し、公開6棟のrevision2を含めて保護する。rawメッシュは上記workspaceフォルダへ移動済み。

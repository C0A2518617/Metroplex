# 全10棟完成後の検証手順

高密度商業の制作待ちは0棟。現行は14/60/13/46/76/69/74/33/45 rev2、32 rev3。旧32 rev2を含め公開旧版は不変。全10棟の用途、完成敷地、LOD、画像、検査結果はREADME.mdとall10-metrics.jsonを参照。過去便の「残り33/45」は当時の記録であり、現在の未完了リストではない。

次に残る検証はWindows/DX12実画面とGPU/VRAM/影パス性能、道路や周辺市街地を含むライブ撮影。ユーザーが依頼した場合に行い、CPU参考画像をネイティブ実機確認と扱わない。ID32は旧rev2/newrev3を同一位置・カメラ・時刻・配色で比較し、柱接合部のちらつきと影を確認する。

続行時はbranch codex/systems-visibility-reviewとremote HEADを確認してから作業する。他のローカル変更を保護し、force/master/mainは使わない。追加改修は公開版を直接書き換えず新revisionにする。本便current-all-layers.txtは201revision/1,809組で、次回の固定baseline候補。

LinuxはPATH=/tmp/metroplex-build-tools/bin:$PATH、PYTHONPATH=/tmp/metroplex-build-tools、python3を使用。正式web-ui-release buildは既知のmetroplex_web_ui_probe未定義。関連targetを個別buildし、selected-tests.jsonの40 CTestと追加3実行を検査する。集約685 FAIL行/12式、追加asset_preview/asset_command各1式・core_simulation7行/4式が既存基準。実ログ差分で比較し、FAIL行をテストケース数と数えない。ゲームLFS原本欠落で失敗が増えた状態を基準として扱わない。

生メッシュは/workspace/high-commercial-batch4-raw。再生成はmetroplex_high_commercial_review assets_source <output>/<slot> <slot>。render.pyは出力先排他lock、読み込みbytesのhashと完了後hashを検査する。実行中に入力を更新しない。中断時は所有するBlender子PIDの終了まで確認する。検査順はverify_images.py、compare_id32.py、summarize_images.py。画像と投影値を確定してからrawを移す。

新33/45の前庭は地上限定経路。45は入口x=-1・既存照明領域15、33はx=-5・領域14。外階段・駅連絡デッキや上階へ来客AIを追加しない。限定歩行は最大12人/100m/20Hz。ホテルや映画館等は既存商業容量で、別の宿泊・娯楽経済を導入していない。

公開後はverify_remote.pyへ実装commitと存在しない取得先を指定し、対象branchを空Git領域へ取得して画像・OBJ実体hashを検証する。ゲーム素材LFS維持、画像のexact-pathだけ通常Git。evaluate BAT / tools/visual_review/check.bat / ユーザー宅Gemini API / 認証変更・課金は禁止。

最終実装・画像の公開commitは`0727b0686a99d0605b0d596a067899869c2ecded`。空Git領域から88 PNG・11モデルソースの実体取得とhash照合を完了。検証記録追加commitはこの後の通常docs commitで、モデル・画像を変更しない。

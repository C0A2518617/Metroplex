# 全11棟の引継ぎ

49/50、11/39/73、53/58/12、68/41/75を全てrevision2として完成。追加業態の下書きは残っていない。全ID/revision、敷地、全LOD量、昼夜一覧、シミュレーションとの境界、検証結果はREADME参照。作業branchは `codex/systems-visibility-review` のみ。更新時は必ず最新remoteHEADと差分を確認し、旧公開revisionのhashを緩めない。

最終便の生メッシュ・massetproj・保存復元検査用catalogは `/tmp/medium-batch4-final-raw`。前便は `/tmp/medium-batch3-final-raw`、`/tmp/medium-batch2-final-raw`。再生成は `metroplex_medium_commercial_review assets_source <output> <68|41|75>`。記録のcameras.jsonには実Mid/Farカメラも含む。画像再描画はこのフォルダのrender.py / render_distance.py、一覧はcreate_overview.py。rawを元の各IDフォルダへ戻せばverify_delivery.pyが生成元hashも照合する。保存先フォルダ名を変えるときはcreate_block.py / create_overview.pyの入力パスも確認する。

途中退避ZIP `/workspace/metroplex-batch3-source-checkpoint.zip` と対応JSONを保持。`/workspace/metroplex-batch4-source-checkpoint.zip` は最終便の撮影途中の退避であり、最後の床面重複修正より前の版。Git公開版を完成版の正とする。

正式presetはLinuxのmetroplex_web_ui_probe不足でbuild不可。関連ターゲットを個別buildして29検査を実施。既知の集約abort685 FAIL行/12式は順序hash比較を続け、行数とテスト数を混同しない。Windows/DX12実機、ネイティブ透明描画/照明、GPUフレーム時間は残る確認項目。画像は制作メッシュのCPU参考レンダーである。BAT/evaluateは禁止、通常pushのみ。

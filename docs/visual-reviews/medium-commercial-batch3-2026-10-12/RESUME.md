# 次便への引継ぎ

53/58/12 rev2と11/39/73 Compact改善の実装・撮影・検査はREADME参照。次便は68家電/家具、41ビジネスホテル、75娯楽ビルのみ。公開後のremoteHEADを必ず確認し、現行94資産hashを新たに固定してから着手する。前便Near/Far・低密度・旧revisionは保持。

生メッシュ `/tmp/medium-batch3-final-raw`。前便LOD比較元 `/tmp/medium-batch2-final-raw`。環境切断時のソース退避ZIP `/workspace/metroplex-batch3-source-checkpoint.zip` は変更せず保持。ZIPは途中時点のため公開HEADより古い。

正式presetはLinuxのmetroplex_web_ui_probe不足でbuild不可。関連ターゲットを個別build。既知集約abort685 FAIL行/12式は順序hash比較を続ける。Windows/DX12実機、GPUフレーム時間は未確認。BAT禁止・通常pushのみ。残り3業態の設計とシミュレーション境界はREADME末尾に保存済み。

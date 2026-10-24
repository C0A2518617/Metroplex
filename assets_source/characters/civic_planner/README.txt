Metroplex — 都市計画担当「森 蓮 / Ren Mori」

プレビュー: preview.html をブラウザーで開く。
モデル編集: ren-mori.blend を Blender 4.3 以降で開く。
MPFBのインストールなしでも、骨格・表情・アニメーションの編集と描画が可能。
テクスチャは .blend 内に格納。外部テクスチャフォルダーは不要。

収録内容
- 全身の人体・衣装・眼鏡・市章ピン。仕上げと見栄えの主対象は顔〜胸。
- 52個の表情用シェイプキー（Basisを除く）。骨格はMakeHuman標準リグ。
- 4状態: calm / concern / urgent / pleased。
- 各状態96フレーム、24 fps、4秒。384×384透過WebP。
- 1024×1024透過PNG。正面・側面・背面および全身の確認画像。
- 状態とタイムラインの対応は states.json。

タイムライン
1–96: 平常 / 97–192: 心配 / 193–288: 危機 / 289–384: 喜び
各範囲をループ再生。状態間の補間用クリップは含まない。
Shape KeysはRen_Mori.Body、アニメーション骨格はRen_Mori.Rig。
まつ毛・眉・歯の対応する表情はドライバーで本体と連動。

Web UI用の顔画像は、胸像PNGよりも *-avatar.png / *.webp を使用すると
小さい枠でも顔が読みやすい。背景色はUI側で重ねるため、画像は透過。
プレビューの発言と都市状態はサンプル。ゲーム内では都市フィードの
まちづくり部門の記事と課題に、この担当者を割り当てる。

再生成 (Metroplexのルートから実行)
python3 assets_source/characters/civic_planner/fetch_dependencies.py
blender --background --factory-startup --python-exit-code 1 --python assets_source/characters/civic_planner/create_planner.py
blender --background --factory-startup --python-exit-code 1 --python assets_source/characters/civic_planner/finish_planner.py
blender --background --factory-startup --python-exit-code 1 --python assets_source/characters/civic_planner/render_delivery.py -- loops
blender --background --factory-startup --python-exit-code 1 --python assets_source/characters/civic_planner/render_delivery.py -- views
python3 assets_source/characters/civic_planner/encode_delivery.py

制作環境: Blender 4.3.2 / MPFB 2.0.18 / Cycles OptiX / RTX 3080。
PNG静止画: 128 samples / 動画フレーム: 48 samples、denoising使用。
再描画スクリプトはOptiX対応GPUを前提とする。別環境ではdevice設定を変更。
素材出典・ライセンスは SOURCE-LICENSES.txt。

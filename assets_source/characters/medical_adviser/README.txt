Metroplex — 医療担当「橘 葵 医師 / Dr. Aoi Tachibana」

preview.html: 状態、動作、64/96/128px、正面・側面・背面・全身を確認。
aoi-tachibana.blend: 編集可能な全身モデル。仕上げの主対象は顔〜胸。
テクスチャ、標準骨格163本、表情キー52個をモデル内に収録。
Blender 4.3以降で開ける。閲覧・表情編集にはMPFBの導入は不要。

白衣、青緑のVネック医療服、聴診器、医療マークの名札で職種を表現。
聴診器は不使用時の首掛け。チューブを襟の後ろに回し、二股の金具と
イヤーピースを左胸、チェストピースを右胸に垂らす。耳元には装着しない。
髪は後ろにまとめ、目・眉・口元が見えるようにした。
UI用カメラは聴診器まで入る384pxの胸像。各状態24fps/96フレーム/4秒。

1–96: 平常 / 97–192: 心配 / 193–288: 緊急 / 289–384: 改善
各範囲をループ再生。状態間の補間クリップは含まない。
まつ毛・眉・歯の表情は本体からドライバーで連動。
医療の記事には aoi-tachibana の画像セットを使用。
医療容量の回復ニュースは、シミュレーション由来のsourceKeyとtoneで識別。

再生成 (Metroplexルートから)
python3 assets_source/characters/civic_planner/fetch_dependencies.py
blender --background --factory-startup --python-exit-code 1 --python assets_source/characters/medical_adviser/create_doctor.py
blender --background --factory-startup --python-exit-code 1 --python assets_source/characters/medical_adviser/animate_doctor.py
blender --background --factory-startup --python-exit-code 1 --python assets_source/characters/medical_adviser/render_delivery.py -- stills
blender --background --factory-startup --python-exit-code 1 --python assets_source/characters/medical_adviser/render_delivery.py -- views
blender --background --factory-startup --python-exit-code 1 --python assets_source/characters/medical_adviser/render_delivery.py -- loops
python3 assets_source/characters/medical_adviser/encode_delivery.py

制作環境: Blender 4.3.2 / MPFB 2.0.18 / Cycles OptiX / RTX 3080。
スクリプトはOptiX対応GPUを前提とする。他の環境ではdevice設定を変更。
素材の出典はSOURCE-LICENSES.txt。

Metroplex 交通担当 — 早川 直人 / Naoto Hayakawa
全身編集可能なBlenderモデル。163骨、52表情、テクスチャ内蔵。
4状態 × 96フレーム / 24fps / 各4秒。透明384px WebP、1024px PNG。
個別preview.htmlで4状態、停止、正面/側面/背面/全身を確認。

再現: civic_planner/fetch_dependencies.pyで依存を取得後、Blender 4.3 --background --factory-startup --python create_character.py
続いて animate_character.py、render_delivery.py -- loops / stills / views、python3 encode_delivery.py。
出典はSOURCE-LICENSES.txt。UIではWebPを使用し、静止時は384PNGを使用。

検証: Blender --background --factory-startup --python validate_model.py、python3 validate_delivery.py。

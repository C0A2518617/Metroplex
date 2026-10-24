桐生 正人
白髪交じりの短髪、角形の濃色眼鏡、濃灰スーツ、金のネクタイ、財政グラフのピン。

桐生 正人 / Masato Kiryu — Metroplex 経済・財政

Editable full-body Blender character. 163 bones, 52 facial keys, 4 reactions.
All textures packed. No MPFB addon needed to open the delivered model.
Transparent PNG/WebP assets for UI. Four states at 24 fps, 96 frames each.

Reproduction (Blender 4.3.2, dependencies cached in out/adviser-production/deps):
Blender --background --factory-startup --python create_model.py
Blender --background --factory-startup --python animate_model.py
Blender --background --factory-startup --python render_delivery.py -- loops
Blender --background --factory-startup --python render_delivery.py -- stills
Blender --background --factory-startup --python render_delivery.py -- views
python3 encode_delivery.py
Blender --background --factory-startup --python validate_model.py

目視検査: 正面・側面・背面・全身を renders/ に収録。髪と眼鏡のつる、服の貫通を確認。
検証結果: model-validation.json / animation-validation.json / preview-validation.json

After encoding: python3 finalize_delivery.py (checks and copies the 8 UI assets).

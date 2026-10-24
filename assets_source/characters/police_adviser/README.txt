Metroplex — 警察担当「佐伯 玲奈 / reina-saeki」
編集可能な全身モデル: reina-saeki.blend。Blender 4.3以降、MPFB導入不要。
骨163本、顔の表情キー52個、packed textures。preview.htmlで4状態・各視点を確認。
状態: calm/concern/urgent/pleased、各96frames/24fps/4秒。384px透明WebP。
1024px表情PNG、384pxアバターPNG、正面・側面・背面・全身PNG。
再生成: python3 assets_source/characters/civic_planner/fetch_dependencies.py
Blender --background --factory-startup --python-exit-code 1 --python assets_source/characters/police_adviser/create_character.py
同じフォルダの animate_character.py と render_delivery.py を同様に --python で実行。render_delivery.py には -- stills / views / loops を指定。
最後に python3 assets_source/characters/police_adviser/encode_delivery.py。OptiX対応GPUを想定。
SOURCE-LICENSES.txtに素材の出典。小さなUIで職種が分かる帽子と制服を制作。

外見: 紺の制帽と黒い前つば、黒茶のボブ、青紺の制服、肩章と胸章。
python3 assets_source/characters/police_adviser/copy_runtime.py で検証済み画像をworkplace/portraitsに配置。

透明度、フレーム数、帽子上の余白、runtime一致は verify_delivery.py で確認。

Metroplex — 消防担当「黒田 大地 / daichi-kuroda」
編集可能な全身モデル: daichi-kuroda.blend。Blender 4.3以降、MPFB導入不要。
骨163本、顔の表情キー52個、packed textures。preview.htmlで4状態・各視点を確認。
状態: calm/concern/urgent/pleased、各96frames/24fps/4秒。384px透明WebP。
1024px表情PNG、384pxアバターPNG、正面・側面・背面・全身PNG。
再生成: python3 assets_source/characters/civic_planner/fetch_dependencies.py
Blender --background --factory-startup --python-exit-code 1 --python assets_source/characters/fire_adviser/create_character.py
同じフォルダの animate_character.py と render_delivery.py を同様に --python で実行。render_delivery.py には -- stills / views / loops を指定。
最後に python3 assets_source/characters/fire_adviser/encode_delivery.py。OptiX対応GPUを想定。
SOURCE-LICENSES.txtに素材の出典。小さなUIで職種が分かる帽子と制服を制作。

外見: 黄色い消防ヘルメット、紺の制服、橙と銀の反射帯、肩の無線。
python3 assets_source/characters/fire_adviser/copy_runtime.py で検証済み画像をworkplace/portraitsに配置。

透明度、フレーム数、帽子上の余白、runtime一致は verify_delivery.py で確認。

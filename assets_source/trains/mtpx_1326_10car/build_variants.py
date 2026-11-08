"""Build 3/6/8/10-car GLB variants from the authored MTPX 1326 formation.

Run with the project bpy environment; output is an intermediate artifact, not
an installed gameplay vehicle. Each car and coupling stays a separate node.
"""
from pathlib import Path
import json
import bpy

ROOT = Path(__file__).resolve().parents[3]
SOURCE = Path(__file__).resolve().parent / 'mtpx_1326_10car.blend'
OUTPUT = ROOT / 'out' / 'train-1326-formations'
PITCH = 20.2
COUNTS = (3, 6, 8, 10)

bpy.ops.wm.open_mainfile(filepath=str(SOURCE))
OUTPUT.mkdir(parents=True, exist_ok=True)
report = []
for count in COUNTS:
    for lod in range(3):
        source = bpy.data.collections[f'FORMATION LOD{lod} | ten cars and nine joints']
        cars = [next(o for o in source.objects if o.name.startswith(f'Car {i:02} |'))
                for i in [*range(1, count), 10]]
        joints = [next(o for o in source.objects if o.name.startswith(f'Joint {i:02}–'))
                  for i in range(1, count)]
        variants = bpy.data.collections.new(f'Variant {count} LOD{lod}')
        bpy.context.scene.collection.children.link(variants)
        copies = []
        for position, obj in enumerate(cars):
            clone = obj.copy(); clone.data = obj.data
            clone.name = f'Car {position+1:02} | LOD{lod}'
            # The tail is sourced from car 10; relabel it for shorter sets.
            if position == count-1 and count != 10:
                for slot in clone.material_slots:
                    if slot.link == 'OBJECT' and slot.material:
                        name = slot.material.name
                        if name == 'Formation car number 10':
                            slot.material = bpy.data.materials[f'Formation car number {count:02}']
                        elif name == 'Formation serial 10':
                            slot.material = bpy.data.materials[f'Formation serial {count:02}']
            clone.location.y = (position - (count-1)/2) * PITCH
            variants.objects.link(clone); copies.append(clone)
        for position, obj in enumerate(joints):
            clone = obj.copy(); clone.data = obj.data
            original_centre = (position - 4) * PITCH
            target_centre = (position - (count-2)/2) * PITCH
            clone.location.y += target_centre - original_centre
            clone.name = f'Joint {position+1:02} | LOD{lod}'
            variants.objects.link(clone); copies.append(clone)
        bpy.ops.object.select_all(action='DESELECT')
        for obj in copies:
            obj.hide_set(False); obj.hide_viewport=False; obj.hide_render=False
            obj.select_set(True)
        bpy.context.view_layer.objects.active = copies[0]
        target = OUTPUT / f'mtpx_1326_{count}car_lod{lod}.glb'
        bpy.ops.export_scene.gltf(filepath=str(target), export_format='GLB',
            use_selection=True, export_extras=True)
        report.append({'cars':count,'lod':lod,'nodes':len(copies),'file':target.name})
        for obj in copies: bpy.data.objects.remove(obj, do_unlink=True)
        bpy.data.collections.remove(variants)
(OUTPUT/'manifest.json').write_text(json.dumps(report, indent=2), encoding='utf-8')

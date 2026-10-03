"""Derive a cheaper street-distance LOD from the optimized static character.

Run with Blender, with reference_man_180cm_optimized.blend open:
  blender -b reference_man_180cm_optimized.blend --python make_character_lod1.py
"""

import json
from pathlib import Path

import bpy


HERE = Path(__file__).resolve().parent
SOURCE = HERE / "reference_man_180cm_optimized.blend"
OUTPUT = HERE / "reference_man_180cm_lod1.blend"
PREVIEW = HERE / "reference_man_180cm_lod1.png"
REPORT = HERE / "reference_man_180cm_lod1.json"

if Path(bpy.data.filepath).resolve() != SOURCE.resolve():
    raise RuntimeError(f"Open {SOURCE} before running this script")

root = bpy.data.objects["MAN_180cm_OPTIMIZED"]


def triangles(obj):
    return sum(max(0, len(face.vertices) - 2) for face in obj.data.polygons)


before = sum(triangles(o) for o in root.children_recursive if o.type == "MESH")

# The largest budgets protect the coat silhouette, hair shape, adult hands and
# the face. Small buttons, seams and shoe trim get only enough geometry to read
# from a city camera. Material groups are kept for accurate flat colours.
budgets = {
    # This group contains the closed hair underlayer and many isolated wisps.
    # Collapsing the joined mesh opens the scalp, so retain its near geometry.
    "Hair • auburn": 38000,
    "Skin • warm peach": 5000,
    "Overcoat | connected": 5000,
    "Trousers • warm charcoal": 4000,
    "Mouth and nostril shadow": 900,
    "Hair • groove shadows": 1300,
    "Shirt • ochre mustard": 6600,
    "Tan laces and welt stitching": 700,
    "Hair • strand highlights": 1000,
    "Coat • petrol blue wool": 1800,
    "Antique brass": 2500,
    "Shoe soles": 1000,
    "Shoes • oxblood leather": 1500,
    "Coat • tailoring seams": 650,
    "Skin • ear and lid": 800,
    "Coat buttons • horn": 500,
    "Eyes • warm ivory": 600,
    "Coat • folded lapels": 900,
    "Natural nails": 350,
    "Trousers • seams": 350,
    "Shoes • navy vamp": 500,
    "Pupils": 400,
    "Lips • muted warm": 400,
    "Eyes • hazel": 400,
}

for obj in list(root.children_recursive):
    if obj.type != "MESH":
        continue
    current = triangles(obj)
    target = next((value for token, value in budgets.items() if token in obj.name), 500)
    if current <= target * 1.1:
        continue
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    modifier = obj.modifiers.new("Street-distance budget", "DECIMATE")
    modifier.ratio = max(0.001, target / current)
    bpy.ops.object.modifier_apply(modifier=modifier.name)

root.name = "MAN_180cm_LOD1"
root["lod_level"] = 1
root["source_file"] = SOURCE.name
bpy.context.scene.name = "Reference Man | street-distance LOD1"

after = sum(triangles(o) for o in root.children_recursive if o.type == "MESH")
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=str(OUTPUT))

scene = bpy.context.scene
formats = {item.identifier for item in scene.render.image_settings.bl_rna.properties["file_format"].enum_items}
if "PNG" not in formats:
    raise RuntimeError("PNG output is unavailable")
scene.render.image_settings.file_format = "PNG"
scene.render.resolution_percentage = 70
scene.render.filepath = str(PREVIEW)
bpy.ops.render.render(write_still=True)

report = {
    "source": SOURCE.name,
    "output": OUTPUT.name,
    "preview": PREVIEW.name,
    "before_triangles": before,
    "after_triangles": after,
    "reduction_from_original_percent": round(100 * (1 - after / 2465148), 1),
    "mesh_objects": len([o for o in root.children_recursive if o.type == "MESH"]),
    "rigged": False,
}
REPORT.write_text(json.dumps(report, indent=2), encoding="utf-8")
print(json.dumps(report, indent=2))

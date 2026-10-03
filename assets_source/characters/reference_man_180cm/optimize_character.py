"""Make a static, lower-cost presentation copy of the 180 cm reference man.

Run with Blender, with the refined source .blend open:
  blender -b reference_man_180cm.blend --python optimize_character.py

The authored source is never overwritten. This is a mesh/curve reduction pass,
not retopology or a walking rig. The output keeps the studio camera and lights.
"""

import json
from collections import defaultdict
from pathlib import Path

import bpy


HERE = Path(__file__).resolve().parent
SOURCE = HERE / "reference_man_180cm.blend"
OUTPUT = HERE / "reference_man_180cm_optimized.blend"
REPORT = HERE / "reference_man_180cm_optimized.json"
PREVIEW = HERE / "reference_man_180cm_optimized.png"
ROOT_NAME = "MAN_180cm_REFINED"

if Path(bpy.data.filepath).resolve() != SOURCE.resolve():
    raise RuntimeError(f"Open {SOURCE} before running this script")

root = bpy.data.objects[ROOT_NAME]
scene = bpy.context.scene
character = list(root.children_recursive)


def triangles(mesh):
    return sum(max(0, len(face.vertices) - 2) for face in mesh.polygons)


def character_stats():
    depsgraph = bpy.context.evaluated_depsgraph_get()
    count = 0
    vertices = 0
    tris = 0
    for obj in root.children_recursive:
        if obj.type not in {"MESH", "CURVE"}:
            continue
        ev = obj.evaluated_get(depsgraph)
        mesh = ev.to_mesh()
        if mesh is not None:
            count += 1
            vertices += len(mesh.vertices)
            tris += triangles(mesh)
            ev.to_mesh_clear()
    return {"objects": count, "vertices": vertices, "triangles": tris}


before = character_stats()

# Remove only detail that is much smaller than a projected pixel in ordinary
# street views. The swept underlayer and larger tapered clumps retain the hair
# outline; sparse fibres keep it from reading as a solid helmet.
for obj in character:
    if obj.type != "CURVE":
        continue
    curve = obj.data
    if obj.name.startswith("Swept hair strands"):
        stride = 20
    elif obj.name.startswith("Short auburn beard fibres"):
        stride = 30
    else:
        stride = 1
    if stride > 1:
        for index in reversed(range(len(curve.splines))):
            if index % stride:
                curve.splines.remove(curve.splines[index])
    if any(spline.type == "BEZIER" for spline in curve.splines):
        curve.resolution_u = min(curve.resolution_u, 4)
        curve.bevel_resolution = 0


def target_for(name, current):
    if name.startswith("Head and neck"):
        return 13000
    if name.startswith("Trousers | continuous"):
        return 9000
    if name.startswith("Overcoat | connected"):
        return 14000
    if "hand | fused" in name:
        return 3000
    if name.startswith("Hair | irregular"):
        return 5000
    if name.startswith("Mustard shirt | gathered"):
        return 3000
    if name.startswith("Derby leather upper"):
        return 1800
    if name.startswith("Tapered hair clump"):
        return min(current, 260)
    if name.startswith(("Swept hair strands", "Short auburn beard fibres")):
        return current
    return min(current, 900)


def select_only(obj):
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj


# Bake modifiers and curves into real meshes. The sculpted face, adult-sized
# hands, draped coat and folded collar are reduced by independent budgets.
for original in character:
    obj = bpy.data.objects.get(original.name)
    if obj is None or obj.type not in {"MESH", "CURVE"}:
        continue
    if obj.type == "CURVE":
        select_only(obj)
        bpy.ops.object.convert(target="MESH")
    elif obj.modifiers:
        depsgraph = bpy.context.evaluated_depsgraph_get()
        mesh = bpy.data.meshes.new_from_object(
            obj.evaluated_get(depsgraph), preserve_all_data_layers=True,
            depsgraph=depsgraph)
        obj.modifiers.clear()
        obj.data = mesh
    current = triangles(obj.data)
    target = target_for(obj.name, current)
    if current > target * 1.1:
        select_only(obj)
        decimate = obj.modifiers.new("Street-view polygon budget", "DECIMATE")
        decimate.ratio = max(0.001, min(1.0, target / current))
        bpy.ops.object.modifier_apply(modifier=decimate.name)


# One draw unit per material tuple. Keeping them separate in the source file
# would incur roughly two hundred object submissions per copy of the person.
groups = defaultdict(list)
for obj in root.children_recursive:
    if obj.type == "MESH":
        groups[tuple(mat.name if mat else "" for mat in obj.data.materials)].append(obj)
for key, group in groups.items():
    if len(group) < 2:
        continue
    select_only(group[0])
    for obj in group[1:]:
        obj.select_set(True)
    bpy.ops.object.join()
    group[0].name = "Character | " + (key[0] if key else "unassigned")

root.name = "MAN_180cm_OPTIMIZED"
root["source_file"] = SOURCE.name
root["intended_use"] = "Static near-view reference; no rig or walking animation"
root["lod_level"] = 0

# Drop old, unlinked copies from previous creation stages before saving.
keep = set(scene.objects)
for obj in list(bpy.data.objects):
    if obj not in keep:
        bpy.data.objects.remove(obj, do_unlink=True)
bpy.ops.outliner.orphans_purge(do_recursive=True)

after = character_stats()
scene.name = "Reference Man | optimized 180 cm"
bpy.ops.wm.save_as_mainfile(filepath=str(OUTPUT))

valid_formats = {item.identifier for item in scene.render.image_settings.bl_rna.properties["file_format"].enum_items}
if "PNG" not in valid_formats:
    raise RuntimeError("PNG output is unavailable")
scene.render.image_settings.file_format = "PNG"
scene.render.resolution_percentage = 70
scene.render.filepath = str(PREVIEW)
bpy.ops.render.render(write_still=True)

report = {
    "source": SOURCE.name,
    "output": OUTPUT.name,
    "preview": PREVIEW.name,
    "before": before,
    "after": after,
    "triangle_reduction_percent": round(100 * (1 - after["triangles"] / before["triangles"]), 1),
    "height_m": 1.8,
    "rigged": False,
}
REPORT.write_text(json.dumps(report, indent=2), encoding="utf-8")
print(json.dumps(report, indent=2))

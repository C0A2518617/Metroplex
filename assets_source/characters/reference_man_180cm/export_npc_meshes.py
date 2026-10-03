"""Bake the static Blender figure into Metroplex's small vertex-colour NPC meshes.

Run with Blender 4.3 or later:
  blender -b --python export_npc_meshes.py

The binary format is MNP1, version, vertex count, index count, followed by
12 float32 values per vertex (position, normal, colour, leg/arm gait weights)
and uint32 triangle indices. Positions are in metres, +Y up, +X forward.
"""

import json
import math
import struct
from pathlib import Path

import bpy


HERE = Path(__file__).resolve().parent
OUT = HERE.parents[1] / "models" / "reference_man_180cm"
OUT.mkdir(parents=True, exist_ok=True)
VERTEX = struct.Struct("<12f")
HEADER = struct.Struct("<4sIII")
INDEX = struct.Struct("<I")


def srgb(value):
    value = max(0.0, min(1.0, float(value)))
    return value * 12.92 if value <= 0.0031308 else 1.055 * value ** (1 / 2.4) - 0.055


def material_colour(material):
    if material is None:
        return (0.7, 0.7, 0.7, 1.0)
    base = material.diffuse_color
    if material.use_nodes:
        principled = next((node for node in material.node_tree.nodes
                           if node.type == "BSDF_PRINCIPLED"), None)
        if principled is not None:
            base = principled.inputs["Base Color"].default_value
    return tuple(srgb(base[i]) for i in range(3)) + (1.0,)


def gait_weights(name, x, height):
    label = name.lower()
    side = max(-1.0, min(1.0, x / 0.08))
    leg = 0.0
    arm = 0.0
    if any(token in label for token in ("trouser", "shoe", "derby", "sole", "laces", "vamp")):
        leg = side * max(0.0, min(1.0, (0.99 - height) / 0.72))
    if any(token in label for token in ("overcoat", "coat • petrol", "skin • warm", "natural nails")):
        sideways = max(0.0, min(1.0, (abs(x) - 0.17) / 0.12))
        down_arm = max(0.0, min(1.0, (1.48 - height) / 0.58))
        arm = side * sideways * down_arm if height > 0.82 else 0.0
    return leg, arm


def load_scene(name):
    bpy.ops.wm.open_mainfile(filepath=str(HERE / name))
    root = next(obj for obj in bpy.context.scene.objects if obj.type == "EMPTY"
                and obj.name.startswith("MAN_180cm_"))
    return root


LOD_TRIANGLE_BUDGETS = {
    # Keep the authored hair strands and face at near range. They carry the
    # expression and hairline; a scalp proxy looks visibly artificial here.
    "near": {
        "Hair • auburn": 20000, "Skin • warm peach": 5000,
        "Overcoat | connected": 3200, "Trousers • warm charcoal": 1500,
        "Shirt • ochre mustard": 900,
        "Hair • groove shadows": 1000,
        "Coat • petrol blue wool": 800, "Shoe soles": 400,
        "Tan laces and welt stitching": 250, "Mouth and nostril shadow": 200,
        "Coat • tailoring seams": 200, "Shoes • oxblood leather": 600,
        "Hair • strand highlights": 450, "Antique brass": 300,
        "Eyes • warm ivory": 600, "Coat • folded lapels": 600,
        "Trousers • seams": 100, "Eyes • hazel": 494,
        "Lips • muted warm": 100, "Pupils": 100,
        "Shoes • navy vamp": 300, "Coat buttons • horn": 400,
        "Skin • ear and lid": 800, "Natural nails": 100,
        "Coat • dark blue lining": 64,
    },
    # Mid/far are only selected when the character occupies a few dozen pixels
    # or less; small surface details cannot contribute to the final image.
    "mid": {
        "Hair • auburn": 500, "Skin • warm peach": 600,
        "Overcoat | connected": 1300, "Trousers • warm charcoal": 450,
        "Shirt • ochre mustard": 350, "Coat • petrol blue wool": 180,
        "Shoe soles": 100, "Shoes • oxblood leather": 110,
        "Coat • folded lapels": 160, "Shoes • navy vamp": 50,
        "Coat • dark blue lining": 64,
    },
    "far": {
        "Hair • auburn": 110, "Skin • warm peach": 115,
        "Overcoat | connected": 420, "Trousers • warm charcoal": 130,
        "Shirt • ochre mustard": 85, "Coat • petrol blue wool": 55,
        "Shoe soles": 30, "Shoes • oxblood leather": 35,
        "Coat • folded lapels": 50, "Coat • dark blue lining": 64,
    },
}


def make_hair_shells(root, lod):
    hair = next(obj for obj in root.children_recursive
                if obj.type == "MESH" and "Hair • auburn" in obj.name)
    # This source object contains hundreds of separate hair and beard tubes.
    # Edge collapse leaves a minimum of 16k disconnected triangles, while
    # voxel remeshing erases the scalp.  Closed convex shells for the scalp
    # and beard keep the defining auburn silhouette at a fraction of the cost.
    limits = {"near": (1400, 550), "mid": (330, 120), "far": (85, 28)}[lod]
    for part, above, limit in (("scalp", True, limits[0]),
                               ("beard", False, limits[1])):
        points = [tuple(vertex.co) for vertex in hair.data.vertices
                  if ((hair.matrix_world @ vertex.co).z >= 1.695) == above]
        mesh = bpy.data.meshes.new(f"{lod} {part} hair shell")
        mesh.from_pydata(points, [], [])
        mesh.update()
        obj = bpy.data.objects.new(f"{hair.name} {part}", mesh)
        bpy.context.collection.objects.link(obj)
        obj.parent = hair.parent
        obj.matrix_world = hair.matrix_world.copy()
        obj.data.materials.append(hair.data.materials[0])
        bpy.ops.object.select_all(action="DESELECT")
        obj.select_set(True)
        bpy.context.view_layer.objects.active = obj
        bpy.ops.object.mode_set(mode="EDIT")
        bpy.ops.mesh.select_all(action="SELECT")
        bpy.ops.mesh.convex_hull(delete_unused=True)
        bpy.ops.object.mode_set(mode="OBJECT")
        mesh.calc_loop_triangles()
        triangles = len(mesh.loop_triangles)
        if triangles > limit:
            modifier = obj.modifiers.new("Simplify hair shell", "DECIMATE")
            modifier.ratio = limit / triangles
            bpy.ops.object.modifier_apply(modifier=modifier.name)
        for polygon in mesh.polygons:
            polygon.use_smooth = True
    bpy.data.objects.remove(hair, do_unlink=True)


def subsample_detail_islands(obj, budget):
    """Keep complete hair strands and grooves instead of torn faces."""
    source = obj.data
    parent = list(range(len(source.vertices)))

    def find(vertex):
        while parent[vertex] != vertex:
            parent[vertex] = parent[parent[vertex]]
            vertex = parent[vertex]
        return vertex

    for polygon in source.polygons:
        first = polygon.vertices[0]
        for vertex in polygon.vertices[1:]:
            a, b = find(first), find(vertex)
            if a != b:
                parent[b] = a
    islands = {}
    for index, polygon in enumerate(source.polygons):
        islands.setdefault(find(polygon.vertices[0]), []).append(index)
    ordered = sorted(islands.values(), key=lambda faces: faces[0])
    total_triangles = sum(len(polygon.vertices) - 2 for polygon in source.polygons)
    interval = max(1, math.ceil(total_triangles / budget))
    kept_faces = sorted(index for group in ordered[::interval] for index in group)
    remap = {}
    vertices = []
    polygons = []
    for index in kept_faces:
        face = []
        for original in source.polygons[index].vertices:
            if original not in remap:
                remap[original] = len(vertices)
                vertices.append(tuple(source.vertices[original].co))
            face.append(remap[original])
        polygons.append(face)
    mesh = bpy.data.meshes.new(f"{obj.name} sparse detail")
    mesh.from_pydata(vertices, [], polygons)
    mesh.update()
    for material in source.materials:
        mesh.materials.append(material)
    for face, index in zip(mesh.polygons, kept_faces):
        face.material_index = source.polygons[index].material_index
        face.use_smooth = source.polygons[index].use_smooth
    obj.data = mesh


def reduce_scene(root, lod):
    if lod != "near":
        make_hair_shells(root, lod)
    budgets = LOD_TRIANGLE_BUDGETS[lod]
    for obj in list(root.children_recursive):
        if obj.type != "MESH":
            continue
        budget = next((count for token, count in budgets.items()
                       if token in obj.name), None)
        if budget is None:
            bpy.data.objects.remove(obj, do_unlink=True)
            continue
        if lod == "near" and any(token in obj.name for token in
                                 ("Hair • auburn", "Hair • groove shadows",
                                  "Hair • strand highlights")):
            subsample_detail_islands(obj, budget)
        if lod == "far" and "Overcoat | connected" in obj.name:
            # Make the low-poly shadow proxy a closed surface before collapse.
            bpy.ops.object.select_all(action="DESELECT")
            obj.select_set(True)
            bpy.context.view_layer.objects.active = obj
            obj.data.remesh_voxel_size = 0.008
            bpy.ops.object.voxel_remesh()
        obj.data.calc_loop_triangles()
        triangles = len(obj.data.loop_triangles)
        if triangles <= budget:
            continue
        bpy.ops.object.select_all(action="DESELECT")
        obj.select_set(True)
        bpy.context.view_layer.objects.active = obj
        modifier = obj.modifiers.new(f"{lod} crowd silhouette", "DECIMATE")
        modifier.ratio = max(0.001, min(1.0, budget / triangles))
        bpy.ops.object.modifier_apply(modifier=modifier.name)


def export(root, path):
    vertices = []
    indices = []
    for obj in sorted(root.children_recursive, key=lambda item: item.name):
        if obj.type != "MESH":
            continue
        mesh = obj.data
        mesh.calc_loop_triangles()
        materials = [material_colour(material) for material in mesh.materials]
        if not materials:
            materials = [(0.7, 0.7, 0.7, 1.0)]
        normal_matrix = obj.matrix_world.to_3x3().inverted().transposed()
        remap = {}
        for triangle in mesh.loop_triangles:
            material_index = mesh.polygons[triangle.polygon_index].material_index
            material_index = min(material_index, len(materials) - 1)
            for vertex_index in triangle.vertices:
                key = (vertex_index, material_index)
                if key not in remap:
                    vertex = mesh.vertices[vertex_index]
                    point = obj.matrix_world @ vertex.co
                    normal = (normal_matrix @ vertex.normal).normalized()
                    leg, arm = gait_weights(obj.name, point.x, point.z)
                    colour = materials[material_index]
                    # Two axis flips retain winding when Z-up Blender becomes
                    # Y-up Metroplex with the character facing local +X.
                    values = (-point.y, point.z, -point.x,
                              -normal.y, normal.z, -normal.x,
                              *colour, leg, arm)
                    remap[key] = len(vertices)
                    vertices.append(values)
                indices.append(remap[key])
    if not vertices or not indices or len(indices) % 3:
        raise RuntimeError(f"Invalid export: {path}")
    with path.open("wb") as output:
        output.write(HEADER.pack(b"MNP1", 1, len(vertices), len(indices)))
        for values in vertices:
            output.write(VERTEX.pack(*values))
        for index in indices:
            output.write(INDEX.pack(index))
    return {"file": path.name, "vertices": len(vertices),
            "triangles": len(indices) // 3, "bytes": path.stat().st_size}


report = {}
for lod in ("near", "mid", "far"):
    root = load_scene("reference_man_180cm_lod1.blend")
    reduce_scene(root, lod)
    report[lod] = export(root, OUT / f"{lod}.mnp")
(OUT / "manifest.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
print(json.dumps(report, indent=2))

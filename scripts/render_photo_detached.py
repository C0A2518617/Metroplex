"""Render exported production house meshes in Blender Cycles CPU.

blender -b -t 4 --python scripts/render_photo_detached.py -- out/photo-detached
Geometry, UVs and material flags are exported by metroplex_photo_detached_review.
Night is an emission-material illustration, not the DX12 room-light scheduler.
"""
import argparse
from pathlib import Path
import sys
import bpy
from mathutils import Vector

p = argparse.ArgumentParser()
p.add_argument('output', type=Path)
p.add_argument('--ids', default='37,1,38,43')
p.add_argument('--views', default='front,three-quarter,street,rear,compact,far,night,lineup')
p.add_argument('--samples', type=int, default=40)
p.add_argument('--lineup-ids', default='37,1,38,43')
p.add_argument('--lineup-offsets', default='14.5,4.2,-4.5,-12.7')
p.add_argument('--lineup-name', default='four-houses-lineup')
p.add_argument('--lineup-scale', type=float, default=40)
args = p.parse_args(sys.argv[sys.argv.index('--') + 1:])
root = args.output.resolve()
ids = [int(x) for x in args.ids.split(',')]
views = set(args.views.split(','))
bpy.ops.object.select_all(action='SELECT')
bpy.ops.object.delete(use_global=False)
scene = bpy.context.scene
scene.render.engine = 'CYCLES'
scene.cycles.device = 'CPU'
scene.cycles.samples = args.samples
scene.cycles.use_denoising = False
scene.cycles.seed = 3412
scene.render.resolution_percentage = 100
scene.world.use_nodes = True
bg = scene.world.node_tree.nodes.get('Background')
sun_data = bpy.data.lights.new('Fixed review sunlight', 'SUN')
sun = bpy.data.objects.new('Fixed review sunlight', sun_data)
bpy.context.collection.objects.link(sun)
sun.rotation_euler = (.42,-.55,-.6)
fill_data = bpy.data.lights.new('Review soft fill', 'AREA')
fill_data.shape = 'DISK'
fill_data.size = 12
fill = bpy.data.objects.new('Review soft fill', fill_data)
bpy.context.collection.objects.link(fill)
fill.location = (0,12,10)
fill.rotation_euler = (Vector((0,0,4))-fill.location).to_track_quat('-Z','Y').to_euler()
bpy.ops.mesh.primitive_plane_add(size=300, location=(0,0,-.04))
ground = bpy.context.object
mat = bpy.data.materials.new('Neutral review surface')
mat.diffuse_color = (.26,.29,.28,1)
ground.data.materials.append(mat)
cam_data = bpy.data.cameras.new('Matched metre framing')
cam = bpy.data.objects.new('Camera', cam_data)
bpy.context.collection.objects.link(cam)
scene.camera = cam
cam_data.type = 'ORTHO'
scene.view_settings.view_transform = 'Standard'
scene.view_settings.look = 'Medium High Contrast' if bpy.app.version < (4,0,0) else 'None'
scene.view_settings.exposure = .15

def load_mesh(slot, layer='near', offset=0, night=False):
    path = root / f'house-{slot}-{layer}.mesh'
    with path.open() as stream:
        n, k = map(int, stream.readline().split())
        rows = [stream.readline().split() for _ in range(n)]
        indices = list(map(int, stream.read().split()))
    assert len(indices) == k
    # Proper Y-up to Z-up rotation: preserves front elevation handedness.
    vertices = [(-float(r[0])+offset,float(r[2]),float(r[1])) for r in rows]
    faces = [tuple(indices[i:i+3]) for i in range(0,k,3)]
    mesh = bpy.data.meshes.new(path.stem)
    mesh.from_pydata(vertices, [], faces)
    mesh.update()
    obj = bpy.data.objects.new(f'Actual production house {slot} {layer}', mesh)
    bpy.context.collection.objects.link(obj)
    uv = mesh.uv_layers.new(name='Production UV')
    for loop in mesh.loops:
        r = rows[loop.vertex_index]
        uv.data[loop.index].uv = (float(r[9]),1-float(r[10]))
    materials = {}
    for poly in mesh.polygons:
        r = rows[poly.vertices[0]]
        color = tuple(float(x) for x in r[3:7])
        flags = int(r[8])
        tex_id = (flags >> 24) & 127
        key = (color, flags)
        if key not in materials:
            m = bpy.data.materials.new(str(key))
            m.use_nodes = True
            bs = m.node_tree.nodes.get('Principled BSDF')
            bs.inputs['Base Color'].default_value = color
            bs.inputs['Roughness'].default_value = ((flags >> 8) & 255)/255
            texture_path = root / 'textures' / f'{tex_id}.png'
            if tex_id:
                if not texture_path.exists():
                    raise RuntimeError(f'Missing production texture {texture_path}')
                tex = m.node_tree.nodes.new('ShaderNodeTexImage')
                tex.image = bpy.data.images.load(str(texture_path), check_existing=True)
                multiply = m.node_tree.nodes.new('ShaderNodeMixRGB')
                multiply.blend_type = 'MULTIPLY'
                multiply.inputs[0].default_value = 1
                multiply.inputs[2].default_value = color
                m.node_tree.links.new(tex.outputs['Color'],multiply.inputs[1])
                m.node_tree.links.new(multiply.outputs[0],bs.inputs['Base Color'])
            emission = ((flags >> 16) & 255)/255
            if night and emission:
                emission_socket = bs.inputs.get('Emission Color') or bs.inputs.get('Emission')
                emission_socket.default_value = (1,.65,.32,1)
                bs.inputs['Emission Strength'].default_value = 2.3*emission
            materials[key] = len(mesh.materials)
            mesh.materials.append(m)
        poly.material_index = materials[key]
    return obj

def render(name, objects, eye, target, scale, night=False, wide=False, perspective=False):
    bg.inputs['Color'].default_value = (.16,.22,.36,1) if night else (.65,.72,.80,1)
    bg.inputs['Strength'].default_value = .20 if night else .65
    sun_data.energy = .08 if night else 2
    fill_data.energy = 250 if night else 1600
    scene.render.resolution_x = 2100 if wide else 1000
    scene.render.resolution_y = 820 if wide else 1100
    cam.location = eye
    cam.rotation_euler = (Vector(target)-cam.location).to_track_quat('-Z','Y').to_euler()
    cam_data.type = 'PERSP' if perspective else 'ORTHO'
    cam_data.lens = 60
    cam_data.ortho_scale = scale
    scene.render.filepath = str(root/f'{name}-cpu.png')
    bpy.ops.render.render(write_still=True)
    for obj in objects:
        mesh = obj.data
        bpy.data.objects.remove(obj, do_unlink=True)
        bpy.data.meshes.remove(mesh)

for slot in ids:
    for view in ('front','three-quarter','street','rear','compact','far','night'):
        if view not in views or (view=='night' and slot!=43):
            continue
        layer = view if view in ('compact','far') else 'near'
        obj = load_mesh(slot, layer, night=view=='night')
        # All four use identical scale, target and view vectors for comparison.
        eye = (0,25,5.1) if view=='front' else (6.5,25,2.5) if view=='street' else (-16,-23,14) if view=='rear' else (16,24,15)
        render(f'house-{slot}-{view}',[obj],eye,(0,0,4.2 if view=='street' else 4.5),
               13.4 if view=='street' else 16,night=view=='night',perspective=view=='street')
if 'lineup' in views:
    # The front-facing camera's screen X runs opposite this scene's X.
    offsets = tuple(float(x) for x in args.lineup_offsets.split(','))
    lineup_ids = tuple(int(x) for x in args.lineup_ids.split(','))
    if len(offsets) != len(lineup_ids):
        raise ValueError('Lineup offsets must match lineup ids')
    objects = [load_mesh(slot,offset=x) for slot,x in zip(lineup_ids,offsets)]
    render(args.lineup_name,objects,(0,50,11),(0,0,4.4),args.lineup_scale,wide=True)

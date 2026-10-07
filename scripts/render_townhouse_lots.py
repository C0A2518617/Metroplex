"""Blender CPU comparison of production mesh exports; no native DX12 claim.
blender -b -t 4 --python scripts/render_townhouse_lots.py -- OUTPUT_DIR
Textures in OUTPUT_DIR/textures are optional. No missing image is invented.
"""
import bpy
import sys
from pathlib import Path
from mathutils import Vector
root = Path(sys.argv[sys.argv.index('--') + 1])
single = '--single' in sys.argv
bpy.ops.object.select_all(action='SELECT')
bpy.ops.object.delete(use_global=False)
scene = bpy.context.scene
scene.render.engine = 'CYCLES'
scene.cycles.device = 'CPU'
scene.cycles.samples = 64 if single else 32
scene.cycles.use_denoising = False
scene.cycles.seed = 44
scene.render.resolution_x = 1000
scene.render.resolution_y = 700
scene.render.resolution_percentage = 100
scene.world.use_nodes = True
bg = scene.world.node_tree.nodes.get('Background')
bg.inputs['Color'].default_value = (.65,.72,.80,1)
bg.inputs['Strength'].default_value = .65
sun_data = bpy.data.lights.new('Fixed daytime sun','SUN')
sun_data.energy = 2
sun = bpy.data.objects.new('Fixed daytime sun',sun_data)
bpy.context.collection.objects.link(sun)
sun.rotation_euler = (.42,-.55,-.6)
bpy.ops.mesh.primitive_plane_add(size=200,location=(0,0,-.025))
ground = bpy.context.object
mat = bpy.data.materials.new('Neutral review ground')
mat.diffuse_color = (.29,.31,.30,1)
ground.data.materials.append(mat)
cam_data = bpy.data.cameras.new('Identical daytime framing')
cam = bpy.data.objects.new('Camera',cam_data)
bpy.context.collection.objects.link(cam)
scene.camera = cam
cam_data.type = 'ORTHO'
cam_data.ortho_scale = 17.5
cam.location = (12,18,15)
cam.rotation_euler = (Vector((0,1.5,1.6))-cam.location).to_track_quat('-Z','Y').to_euler()
scene.view_settings.view_transform = 'Standard'
scene.view_settings.look = 'Medium High Contrast' if bpy.app.version < (4,0,0) else 'None'
scene.view_settings.exposure = 0
scene.view_settings.gamma = 1
if single:
    scene.render.resolution_x=1400
    scene.render.resolution_y=1200
    cam.location=(12,10,13)
    cam.rotation_euler=(Vector((.6,.1,1.5))-cam.location).to_track_quat('-Z','Y').to_euler()
    cam_data.ortho_scale=14.7

for path in sorted(root.glob('townhouse-*.mesh')):
    with path.open() as f:
        n,k = map(int,f.readline().split())
        rows = [f.readline().split() for _ in range(n)]
        indices = list(map(int,f.read().split()))
    verts = [(float(r[0]),float(r[2]),float(r[1])) for r in rows]
    faces = [(indices[i+2],indices[i+1],indices[i]) for i in range(0,k,3)]
    mesh = bpy.data.meshes.new(path.stem)
    mesh.from_pydata(verts,[],faces)
    mesh.update()
    obj = bpy.data.objects.new('Actual built-in 44 triangles',mesh)
    bpy.context.collection.objects.link(obj)
    uv = mesh.uv_layers.new(name='Production UV')
    for loop in mesh.loops:
        r = rows[loop.vertex_index]
        uv.data[loop.index].uv = (float(r[9]),1-float(r[10]))
    materials = {}
    for poly in mesh.polygons:
        r = rows[poly.vertices[0]]
        color = tuple(float(x) for x in r[3:7])
        tex_id = (int(r[8])>>24)&127
        is_car=len(r)>12 and float(r[12])==50
        if is_car: tex_id=0
        if not int(r[8]) & 0x80000000 and not is_car:
            tex_id = 0
            # Geometry is the production road; only its procedural shading
            # is approximated for Cycles, as disclosed on the contact sheet.
            h=float(r[1])
            color=(.40,.41,.39,1) if h>.10 else (.16,.18,.19,1)
        encoded = int(r[8])
        key = (color,tex_id,encoded & 0xffffff)
        if key not in materials:
            m = bpy.data.materials.new(str(key))
            m.use_nodes = True
            bs = m.node_tree.nodes.get('Principled BSDF')
            bs.inputs['Base Color'].default_value = color
            bs.inputs['Roughness'].default_value = ((encoded>>8)&255)/255 if encoded&0x80000000 else .9
            tex_path = root/'textures'/f'{tex_id}.png'
            if tex_id and tex_path.exists():
                tex = m.node_tree.nodes.new('ShaderNodeTexImage')
                tex.image = bpy.data.images.load(str(tex_path),check_existing=True)
                multiply = m.node_tree.nodes.new('ShaderNodeMixRGB')
                multiply.blend_type = 'MULTIPLY'
                multiply.inputs[0].default_value = 1
                multiply.inputs[2].default_value = color
                m.node_tree.links.new(tex.outputs['Color'],multiply.inputs[1])
                m.node_tree.links.new(multiply.outputs[0],bs.inputs['Base Color'])
            # Intentionally no night window scheduling/reflections emulation.
            # Protected glass and light tints remain production values.
            materials[key] = len(mesh.materials)
            mesh.materials.append(m)
        poly.material_index = materials[key]
    scene.render.filepath = str(root/(path.stem+'.png'))
    bpy.ops.render.render(write_still=True)
    if path.stem.endswith('roomy') and not single:
        original_location=cam.location.copy();original_rotation=cam.rotation_euler.copy()
        cam.location=(11,5,15)
        cam.rotation_euler=(Vector((2,-.6,.8))-cam.location).to_track_quat('-Z','Y').to_euler()
        cam_data.ortho_scale=12.5
        scene.render.filepath=str(root/(path.stem+'-close.png'))
        bpy.ops.render.render(write_still=True)
        cam.location=original_location;cam.rotation_euler=original_rotation;cam_data.ortho_scale=17.5
    bpy.data.objects.remove(obj,do_unlink=True)
    bpy.data.meshes.remove(mesh)

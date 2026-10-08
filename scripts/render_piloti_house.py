"""Render actual piloti production mesh exports with Blender Cycles CPU.
Usage: blender -b -t 4 --python scripts/render_piloti_house.py -- OUTPUT_DIR
Run metroplex_piloti_house_review assets_source OUTPUT_DIR first.
This is a CPU material/geometry review, not a native DX12 capture.
"""
import bpy
import sys
from pathlib import Path
from mathutils import Vector
root = Path(sys.argv[sys.argv.index('--') + 1])
bpy.ops.object.select_all(action='SELECT')
bpy.ops.object.delete(use_global=False)
scene = bpy.context.scene
scene.render.engine = 'CYCLES'
scene.cycles.device = 'CPU'
scene.cycles.samples = 64
scene.cycles.use_denoising = False
scene.cycles.seed = 81
scene.render.resolution_x = 1100
scene.render.resolution_y = 1250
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
fill_data=bpy.data.lights.new('Review front soft fill','AREA')
fill_data.energy=1600
fill_data.shape='DISK'
fill_data.size=9
fill=bpy.data.objects.new('Review front soft fill',fill_data)
bpy.context.collection.objects.link(fill)
fill.location=(0,12,9)
fill.rotation_euler=(Vector((0,0,4))-fill.location).to_track_quat('-Z','Y').to_euler()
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
cam_data.ortho_scale = 10.4
cam.location = (-10,15,10)
cam.rotation_euler = (Vector((0,-.2,2.7))-cam.location).to_track_quat('-Z','Y').to_euler()
scene.view_settings.view_transform = 'Standard'
scene.view_settings.look = 'Medium High Contrast' if bpy.app.version < (4,0,0) else 'None'
scene.view_settings.exposure = .35
scene.view_settings.gamma = 1
views = [
    ('piloti-near','wall-profile',(14,-.8,1.3),(0,-.8,1.3),11.2),
    ('piloti-near','rear-services',(0,-18,1.3),(0,-4.5,1.3),7.2),
    ('piloti-stair-cutaway','stair-cutaway',(8,-12,8),(.1,-2.7,3.5),8.6),
    ('piloti-with-van','front',(0,22,4.7),(0,0,4.7),11.0),
    ('piloti-with-van','three-quarter',(13,20,12),(0,0,4.3),13.6),
    ('piloti-near','rear',(-12,-20,11),(0,-.5,4.2),13.6),
    ('piloti-near','garage',(5,12,4.3),(-.3,.3,1.55),7.2),
    ('piloti-compact','compact',(13,20,12),(0,0,4.3),13.6),
    ('piloti-far','far',(13,20,12),(0,0,4.3),13.6),
]
if '--views' in sys.argv:
    wanted=set(sys.argv[sys.argv.index('--views')+1].split(','))
    views=[view for view in views if view[1] in wanted]
for stem,label,eye,target,scale in views:
    path=root/(stem+'.mesh')
    scene.render.resolution_x=1600 if label in {'wall-profile','rear-services'} else 1100
    scene.render.resolution_y=600 if label in {'wall-profile','rear-services'} else 1250
    cam.location=eye
    cam.rotation_euler=(Vector(target)-cam.location).to_track_quat('-Z','Y').to_euler()
    cam_data.ortho_scale=scale
    with path.open() as f:
        n,k = map(int,f.readline().split())
        rows = [f.readline().split() for _ in range(n)]
        indices = list(map(int,f.read().split()))
    # Proper Y-up to Z-up rotation (no mirrored facade).
    verts = [(-float(r[0]),float(r[2]),float(r[1])) for r in rows]
    faces = [(indices[i],indices[i+1],indices[i+2]) for i in range(0,k,3)]
    mesh = bpy.data.meshes.new(path.stem)
    mesh.from_pydata(verts,[],faces)
    mesh.update()
    obj = bpy.data.objects.new('Actual built-in 81 triangles',mesh)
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
        encoded = int(r[8])
        key = (color,tex_id,encoded & 0xffffff)
        if key not in materials:
            m = bpy.data.materials.new(str(key))
            m.use_nodes = True
            bs = m.node_tree.nodes.get('Principled BSDF')
            bs.inputs['Base Color'].default_value = color
            bs.inputs['Roughness'].default_value = ((encoded>>8)&255)/255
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
    scene.render.filepath = str(root/('piloti-'+label+'-cpu.png'))
    bpy.ops.render.render(write_still=True)
    bpy.data.objects.remove(obj,do_unlink=True)
    bpy.data.meshes.remove(mesh)

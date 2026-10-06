# Run with Blender Python. These are actual production mesh triangles.
# This CPU clay review does not reproduce the Windows/DX12 material pipeline.
import bpy,sys,math
from mathutils import Vector
args=sys.argv[sys.argv.index('--')+1:]; source,prefix=args[:2]
with open(source) as f:
 n,k=map(int,f.readline().split()); rows=[f.readline().split() for _ in range(n)]; idx=list(map(int,f.read().split()))
verts=[(float(r[0]),float(r[2]),float(r[1])) for r in rows]; faces=[tuple(idx[i:i+3]) for i in range(0,k,3)]
bpy.ops.object.select_all(action='SELECT');bpy.ops.object.delete(use_global=False)
m=bpy.data.meshes.new('Actual Metroplex generated triangles');m.from_pydata(verts,[],faces);m.update()
o=bpy.data.objects.new('Production commuter mesh',m);bpy.context.collection.objects.link(o)
mat=bpy.data.materials.new('Neutral clay, no texture');mat.diffuse_color=(.43,.43,.43,1);mat.use_nodes=True;bs=mat.node_tree.nodes.get('Principled BSDF');bs.inputs['Base Color'].default_value=(.43,.43,.43,1);bs.inputs['Roughness'].default_value=.48;o.data.materials.append(mat)
norm=[]
for r in rows:
 packed=int(r[7]); a=[((packed>>(j*10))&1023)/1023*2-1 for j in range(3)];norm.append((a[0],a[2],a[1]) if int(r[8])&32768 else (0,0,0))
# Coordinate conversion reflects orientation; reverse winding to preserve faces.
for p in m.polygons:p.flip();p.use_smooth=bool(int(rows[p.vertices[0]][8])&32768)
m.normals_split_custom_set_from_vertices(norm)
bpy.ops.mesh.primitive_plane_add(size=200,location=(0,0,-.01));ground=bpy.context.object
mg=bpy.data.materials.new('Ground');mg.diffuse_color=(.16,.17,.19,1);ground.data.materials.append(mg)
scene=bpy.context.scene;scene.render.engine='CYCLES';scene.cycles.samples=32;scene.cycles.use_denoising=False;scene.render.threads_mode='FIXED';scene.render.threads=4
scene.world.color=(.24,.24,.24)
for name,loc,power,size in [('Key',(4,9,15),2300,10),('Rim',(-5,-8,11),1900,8),('Front',(22,4,9),1300,7)]:
 data=bpy.data.lights.new(name,'AREA');data.energy=power;data.shape='DISK';data.size=size
 light=bpy.data.objects.new(name,data);bpy.context.collection.objects.link(light);light.location=loc;light.rotation_euler=(Vector((0,0,2))-light.location).to_track_quat('-Z','Y').to_euler()
camd=bpy.data.cameras.new('Identical review cameras');cam=bpy.data.objects.new('Camera',camd);bpy.context.collection.objects.link(cam);scene.camera=cam;camd.type='ORTHO'
scene.render.resolution_x=1000;scene.render.resolution_y=560;scene.render.resolution_percentage=100
scene.view_settings.view_transform='Standard';scene.view_settings.look='Medium High Contrast';scene.view_settings.exposure=0;scene.view_settings.gamma=1
for name,loc,target,scale in [('front',(35,0,2.55),(9.6,0,2.55),10.6),('side',(0,35,5.5),(0,0,2.2),22.5),('oblique',(28,26,13),(0,0,2),23.0),('roof',(1,6,36),(0,0,2),22.5)]:
 if len(args)>2 and name not in args[2:]:continue
 cam.location=loc;cam.rotation_euler=(Vector(target)-cam.location).to_track_quat('-Z','Y').to_euler();camd.ortho_scale=scale;scene.render.filepath=prefix+'-'+name+'.png';bpy.ops.render.render(write_still=True)

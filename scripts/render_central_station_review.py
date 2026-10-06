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
o=bpy.data.objects.new('Production Central station mesh',m);bpy.context.collection.objects.link(o)
mat=bpy.data.materials.new('Neutral clay, no texture');mat.diffuse_color=(.43,.43,.43,1);mat.use_nodes=True;bs=mat.node_tree.nodes.get('Principled BSDF');bs.inputs['Base Color'].default_value=(.43,.43,.43,1);bs.inputs['Roughness'].default_value=.48;o.data.materials.append(mat)
norm=[]
for r in rows:
 packed=int(r[7]); a=[((packed>>(j*10))&1023)/1023*2-1 for j in range(3)];norm.append((a[0],a[2],a[1]) if int(r[8])&32768 else (0,0,0))
# Coordinate conversion reflects orientation; reverse winding to preserve faces.
for p in m.polygons:p.flip();p.use_smooth=bool(int(rows[p.vertices[0]][8])&32768)
m.normals_split_custom_set_from_vertices(norm)
bpy.ops.mesh.primitive_plane_add(size=200,location=(0,0,-.01));ground=bpy.context.object
mg=bpy.data.materials.new('Ground');mg.diffuse_color=(.16,.17,.19,1);ground.data.materials.append(mg)
scene=bpy.context.scene;scene.render.engine='CYCLES';scene.cycles.samples=16;scene.cycles.use_denoising=False;scene.render.threads_mode='FIXED';scene.render.threads=4
scene.world.use_nodes=True
background=scene.world.node_tree.nodes.get('Background');background.inputs['Color'].default_value=(.45,.45,.45,1);background.inputs['Strength'].default_value=.6
sun_data=bpy.data.lights.new('Uniform review daylight','SUN');sun_data.energy=2.0
sun=bpy.data.objects.new('Uniform review daylight',sun_data);bpy.context.collection.objects.link(sun);sun.rotation_euler=(.45,-.35,-.45)
for name,loc,power,size in [('Key',(0,0,50),45000,30),('Rim',(-15,-30,20),25000,20),('Front',(10,25,15),18000,12),('Inspection fill',(-3,-6.3,7.2),95,2),('Hall fill',(-4,15.3,2.7),65,1.0),('Gate fill',(0,20,2.8),180,1.0)]:
 data=bpy.data.lights.new(name,'AREA');data.energy=power;data.shape='DISK';data.size=size
 light=bpy.data.objects.new(name,data);bpy.context.collection.objects.link(light);light.location=loc;light.rotation_euler=(Vector((0,17,1.2) if name=='Gate fill' else (-4,17,2.5) if name=='Hall fill' else (-1,-6.3,6) if name=='Inspection fill' else (0,0,2))-light.location).to_track_quat('-Z','Y').to_euler()
camd=bpy.data.cameras.new('Identical review cameras');cam=bpy.data.objects.new('Camera',camd);bpy.context.collection.objects.link(cam);scene.camera=cam;camd.type='ORTHO'
scene.render.resolution_x=1100;scene.render.resolution_y=680;scene.render.resolution_percentage=100
scene.view_settings.view_transform='Standard';scene.view_settings.look='Medium High Contrast';scene.view_settings.exposure=-2;scene.view_settings.gamma=1
for name,loc,target,scale in [
 ('overview',(125,110,110),(0,0,2),235),
 ('platform',(-15,-7.7,2.98),(-1,-6.3,4.6),0),
 ('stairs',(-4.,-6.3,6.0),(-1.4,-6.3,6.55),0),
 ('gates',(1,20,1.85),(0,16.8,1.0),0),
 ('opposite',(-3,-16.8,8.5),(0,-11.7,6.6),0),
 ('lift',(3,-6.3,2.85),(0,-6.3,2.2),0),
 ('hall-stair',(-4.15,15.25,1.87),(-4.15,17.5,1.5),0),
 ('hall-portal',(-4.15,19.03,7.34),(-1.45,18.7,6.5),0)]:
 if len(args)>2 and name not in args[2:]:continue
 camd.type='ORTHO' if scale else 'PERSP';camd.lens=23 if name=='platform' else 28
 camd.clip_start=.05;camd.clip_end=1000
 cam.location=loc;cam.rotation_euler=(Vector(target)-cam.location).to_track_quat('-Z','Y').to_euler()
 if scale:camd.ortho_scale=scale
 scene.render.filepath=prefix+'-'+name+'.png';bpy.ops.render.render(write_still=True)

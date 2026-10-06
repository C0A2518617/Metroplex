# Run with Blender Python. These are actual production mesh triangles.
# Vertex-colour diagnostic materials only; no DX12 shader or texture emulation.
import bpy,sys,math
from mathutils import Vector
args=sys.argv[sys.argv.index('--')+1:]; source,prefix=args[:2]
with open(source) as f:
 n,k=map(int,f.readline().split()); rows=[f.readline().split() for _ in range(n)]; idx=list(map(int,f.read().split()))
verts=[(float(r[0]),float(r[2]),float(r[1])) for r in rows]; faces=[tuple(idx[i:i+3]) for i in range(0,k,3)]
bpy.ops.object.select_all(action='SELECT');bpy.ops.object.delete(use_global=False)
m=bpy.data.meshes.new('Actual Metroplex generated triangles');m.from_pydata(verts,[],faces);m.update()
o=bpy.data.objects.new('Production Central station mesh',m);bpy.context.collection.objects.link(o)
materials={}
for poly in m.polygons:
 r=rows[poly.vertices[0]]; color=tuple(round(float(x),2) for x in r[3:6]); surface=(int(r[8])>>16)&255
 key=(color,surface)
 if key not in materials:
  mat=bpy.data.materials.new('Production tint '+str(key));mat.use_nodes=True
  bs=mat.node_tree.nodes.get('Principled BSDF');bs.inputs['Base Color'].default_value=(*color,1);bs.inputs['Roughness'].default_value=.55
  if surface in (5,7):bs.inputs['Emission Color'].default_value=(*color,1);bs.inputs['Emission Strength'].default_value=.4
  if surface==6:bs.inputs['Transmission Weight'].default_value=.65;bs.inputs['Roughness'].default_value=.12
  materials[key]=len(o.data.materials);o.data.materials.append(mat)
 poly.material_index=materials[key]

norm=[]
for r in rows:
 packed=int(r[7]); a=[((packed>>(j*10))&1023)/1023*2-1 for j in range(3)];norm.append((a[0],a[2],a[1]) if int(r[8])&32768 else (0,0,0))
# Coordinate conversion reflects orientation; reverse winding to preserve faces.
for p in m.polygons:p.flip();p.use_smooth=bool(int(rows[p.vertices[0]][8])&32768)
m.normals_split_custom_set_from_vertices(norm)
bpy.ops.mesh.primitive_plane_add(size=200,location=(0,0,-.01));ground=bpy.context.object
mg=bpy.data.materials.new('Ground');mg.diffuse_color=(.16,.17,.19,1);ground.data.materials.append(mg)
scene=bpy.context.scene;scene.render.engine='CYCLES';scene.cycles.samples=48;scene.cycles.use_denoising=False;scene.render.threads_mode='FIXED';scene.render.threads=4
scene.world.use_nodes=True
background=scene.world.node_tree.nodes.get('Background');background.inputs['Color'].default_value=(.45,.45,.45,1);background.inputs['Strength'].default_value=.6
sun_data=bpy.data.lights.new('Uniform review daylight','SUN');sun_data.energy=2.0
sun=bpy.data.objects.new('Uniform review daylight',sun_data);bpy.context.collection.objects.link(sun);sun.rotation_euler=(.45,-.35,-.45)
for name,loc,power,size in [('Key',(0,0,50),45000,30),('Rim',(-15,-30,20),25000,20),('Front',(10,25,15),18000,12),('Inspection fill',(-3,-6.3,7.2),95,2),('Hall fill',(-4,15.3,2.7),65,1.0),('Gate fill',(0,20,2.8),180,1.0),('Equipment fill',(-71,-8,3.4),80,2.0),('Bench fill',(-28,-8,3.4),90,2.0)]:
 data=bpy.data.lights.new(name,'AREA');data.energy=power;data.shape='DISK';data.size=size
 light=bpy.data.objects.new(name,data);bpy.context.collection.objects.link(light);light.location=loc;light.rotation_euler=(Vector((0,17,1.2) if name=='Gate fill' else (-4,17,2.5) if name=='Hall fill' else (-1,-6.3,6) if name=='Inspection fill' else (0,0,2))-light.location).to_track_quat('-Z','Y').to_euler()
camd=bpy.data.cameras.new('Identical review cameras');cam=bpy.data.objects.new('Camera',camd);bpy.context.collection.objects.link(cam);scene.camera=cam;camd.type='ORTHO'
scene.render.resolution_x=1100;scene.render.resolution_y=680;scene.render.resolution_percentage=100
scene.view_settings.view_transform='Filmic';scene.view_settings.look='Medium High Contrast';scene.view_settings.exposure=0;scene.view_settings.gamma=1
for name,loc,target,scale in [
 ('platform',(-33,-7.35,2.95),(-24,-6.3,2.4),0),
 ('equipment',(-73,-7.6,2.95),(-69.45,-6.3,3.15),0),
 ('stairs',(-4,-6.3,6.0),(-1.4,-6.3,6.55),0),
 ('hall',(5.8,24.2,2.3),(3.8,19.8,1.7),0),
 ('end',(-105,-10,2.6),(-99,-6.3,.75),0),
 ('local-platform',(-7,-4.4,2.95),(1,-4.6,2.5),0),
 ('local-equipment',(-21,-4.4,2.95),(-17,-4.2,3.),0)]:
 if len(args)>2 and name not in args[2:]:continue
 camd.type='ORTHO' if scale else 'PERSP';camd.lens=23 if name=='platform' else 28
 camd.clip_start=.05;camd.clip_end=1000
 cam.location=loc;cam.rotation_euler=(Vector(target)-cam.location).to_track_quat('-Z','Y').to_euler()
 if scale:camd.ortho_scale=scale
 scene.render.filepath=prefix+'-'+name+'.png';bpy.ops.render.render(write_still=True)

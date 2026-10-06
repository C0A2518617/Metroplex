# Blender CPU review of exported production triangles. No replacement geometry.
import bpy, sys, math
from mathutils import Vector
args=sys.argv[sys.argv.index('--')+1:]
source,prefix=args[:2]
with open(source) as f:
    n,k=map(int,f.readline().split())
    rows=[f.readline().split() for _ in range(n)]
    indices=list(map(int,f.read().split()))
verts=[(float(r[0]),float(r[2]),float(r[1])) for r in rows]
bpy.ops.object.select_all(action='SELECT');bpy.ops.object.delete(use_global=False)
objects=[]
for label,train in [('Track',False),('Train',True)]:
    faces=[]; materials=[]
    for i in range(0,k,3):
        ids=indices[i:i+3]
        if (int(rows[ids[0]][10])==31)!=train: continue
        # Show only actual running track and ties, excluding upright gantries.
        if not train and any(verts[j][2]>.5 for j in ids): continue
        faces.append(tuple(reversed(ids)))
        if train: materials.append(0)
        elif int(rows[ids[0]][9])&131072 or float(rows[ids[0]][3])>.5: materials.append(1)
        elif int(rows[ids[0]][9])&8192: materials.append(2)
        else: materials.append(3)
    mesh=bpy.data.meshes.new(label);mesh.from_pydata(verts,[],faces);mesh.update()
    obj=bpy.data.objects.new(label,mesh);bpy.context.collection.objects.link(obj);objects.append(obj)
    for name,color in [('Stainless',(.48,.52,.55,1)),('Rail steel',(.64,.67,.70,1)),('Ties',(.36,.34,.30,1)),('Track bed',(.23,.24,.22,1))]:
        mat=bpy.data.materials.get(name) or bpy.data.materials.new(name)
        mat.diffuse_color=color;mat.use_nodes=True
        bs=mat.node_tree.nodes.get('Principled BSDF');bs.inputs['Base Color'].default_value=color;bs.inputs['Roughness'].default_value=.65
        mesh.materials.append(mat)
    normals=[]
    for r in rows:
        packed=int(r[7]);xyz=[((packed>>(j*10))&1023)/1023*2-1 for j in range(3)]
        normals.append((xyz[0],xyz[2],xyz[1]) if int(r[8])&32768 else (0,0,0))
    for p,material in zip(mesh.polygons,materials):p.material_index=material;p.use_smooth=bool(int(rows[p.vertices[0]][8])&32768)
    mesh.normals_split_custom_set_from_vertices(normals)
scene=bpy.context.scene;scene.render.engine='CYCLES';scene.cycles.samples=24;scene.cycles.use_denoising=False
scene.render.threads_mode='FIXED';scene.render.threads=4;scene.world.color=(.32,.32,.32)
bpy.ops.mesh.primitive_plane_add(size=200,location=(0,0,-.22))
ground=bpy.context.object;mat=bpy.data.materials.new('Ground');mat.diffuse_color=(.14,.16,.18,1);ground.data.materials.append(mat)
for loc,energy,size in [((4,12,18),4200,14),((-8,-12,9),3200,12),((35,6,8),1800,10)]:
    data=bpy.data.lights.new('Review area','AREA');data.energy=energy;data.size=size
    light=bpy.data.objects.new('Review area',data);bpy.context.collection.objects.link(light);light.location=loc
    light.rotation_euler=(Vector((0,0,2))-light.location).to_track_quat('-Z','Y').to_euler()
data=bpy.data.cameras.new('Fixed cameras');cam=bpy.data.objects.new('Camera',data);bpy.context.collection.objects.link(cam);scene.camera=cam;data.type='ORTHO'
scene.render.resolution_x=1100;scene.render.resolution_y=650;scene.render.resolution_percentage=100
scene.view_settings.view_transform='Standard';scene.view_settings.look='Medium High Contrast';scene.view_settings.exposure=0
for name,loc,target,scale in [('oblique',(40,38,19),(0,0,1.5),69.),('front',(65,-1.55,2.1),(20,-1.55,2.1),9.0),('section',(55,-1.55,1.7),(5.4,-1.55,1.7),7.0)]:
    if len(args)>2 and name not in args[2:]:continue
    if name=='section':
        # Cut the exported triangles at a transverse inspection plane.
        import bmesh
        for obj in objects:
            bm=bmesh.new();bm.from_mesh(obj.data)
            bmesh.ops.bisect_plane(bm,geom=list(bm.verts)+list(bm.edges)+list(bm.faces),dist=.00001,plane_co=(5.8,0,0),plane_no=(1,0,0),clear_outer=True,clear_inner=False)
            bm.to_mesh(obj.data);bm.free()
    cam.location=loc;cam.rotation_euler=(Vector(target)-cam.location).to_track_quat('-Z','Y').to_euler();data.ortho_scale=scale
    scene.render.filepath=prefix+'-'+name+'.png';bpy.ops.render.render(write_still=True)

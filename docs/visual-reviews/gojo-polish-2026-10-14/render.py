"""Production mesh/UV reference render, Blender Cycles CPU, not Windows/DX12."""
import bpy,sys,json,math,hashlib,io,fcntl,os
from pathlib import Path
from mathutils import Vector
ROOT=Path(__file__).resolve().parents[3]
args=sys.argv[sys.argv.index('--')+1:];OUT=Path(args[0]);slot=int(args[1]);requested=args[2:]
lock=(OUT/'.render.lock').open('w');fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB);lock.write(str(os.getpid()));lock.flush()
cameras={c['name']:c for c in json.loads((OUT/'cameras.json').read_text())}
views=[('near-day','near','near',12),('near-night','near','near',21),('near-closed','near','near',3),('front-day','front','near',12),('rear-day','rear','near',12),('left-day','left','near',12),('right-day','right','near',12),('roof-day','roof','near',12),('medium-day','medium','near',12),('compact-day','near','compact',12),('compact-night','near','compact',21),('far-day','medium','far',12)]
if slot in (33,45,32):
 views += [("palette"+str(i)+"-day","near","palette"+str(i),12) for i in range(3)]
 views += [("route-day","roof","near",12),("far-night","medium","far",21),("far-closed","medium","far",3),("medium-night","medium","near",21),("medium-closed","medium","near",3),("compact-closed","near","compact",3)]
if slot==0:views=[('block-day','block','near',12)]
views += [('near-open-night','near','near',19.5),('street-day','street','near',12),('street-night','street','near',21),('actual-mid-day','actual-mid','compact',12),('actual-far-day','actual-far','far',12)]
if requested:views=[v for v in views if v[0] in requested]
textures=[l.split('|')[3] for l in (ROOT/'assets_source/textures/buildings/textures.manifest').read_text().splitlines() if l.startswith('texture|')]
records=json.loads((OUT/'renders.json').read_text()) if (OUT/'renders.json').exists() else []
for name,camera,layer,hour in views:
 loaded_textures={}
 bpy.ops.object.select_all(action='SELECT');bpy.ops.object.delete(use_global=False)
 scene=bpy.context.scene;scene.render.engine='CYCLES';scene.cycles.device='CPU';scene.cycles.samples=48;scene.cycles.use_denoising=False;scene.cycles.max_bounces=6;scene.cycles.diffuse_bounces=2;scene.cycles.glossy_bounces=2;scene.cycles.seed=71;scene.cycles.transparent_max_bounces=32
 scene.render.resolution_x=900;scene.render.resolution_y=1000;scene.render.resolution_percentage=100;scene.render.image_settings.file_format='PNG';scene.view_settings.view_transform='Standard';scene.view_settings.exposure=0
 night=hour<7 or hour>19
 scene.world.use_nodes=True;bg=scene.world.node_tree.nodes.get('Background');bg.inputs['Color'].default_value=(.22,.28,.4,1) if night else (.65,.72,.8,1);bg.inputs['Strength'].default_value=.10 if night else .65
 sun=bpy.data.lights.new('reference sun','SUN');sun.energy=.025 if night else 2.2;so=bpy.data.objects.new('sun',sun);bpy.context.collection.objects.link(so);so.rotation_euler=(.45,-.55,-.65)
 bpy.ops.mesh.primitive_plane_add(size=2000,location=(0,0,-.035));ground=bpy.context.object;gm=bpy.data.materials.new('neutral review ground');gm.diffuse_color=(.25,.28,.27,1);ground.data.materials.append(gm)
 path=OUT/('shop-'+layer+'.mesh')
 source_bytes=path.read_bytes();source_hash=hashlib.sha256(source_bytes).hexdigest()
 with io.StringIO(source_bytes.decode()) as f:n,k=map(int,f.readline().split());rows=[f.readline().split() for _ in range(n)];ix=list(map(int,f.read().split()))
 def schedule_state(schedule):
  if schedule==3:return 1
  opening,closing=((20,2) if schedule==1 else (8,22.5) if schedule==2 else (8,20))
  active=(opening<=hour<closing) if opening<closing else (hour>=opening or hour<closing)
  return 1 if active else 2 if closing<=hour<closing+.5 else 0
 def vertex_state(profile):return schedule_state((profile>>26)&3)
 def visible(i):
  profile=int(rows[i][7]);state=vertex_state(profile);role=0 if profile&0xf0000000==0x30000000 else (profile>>23)&7
  if profile&0xf0000000 not in (0x10000000,0x30000000):return True
  return state==1 if role==1 else state!=0 if role==2 else state==0 if role==3 else state!=1 if role==4 else True
 ix=[v for t in range(0,k,3) if visible(ix[t]) for v in ix[t:t+3]]
 mesh=bpy.data.meshes.new(name);mesh.from_pydata([(float(r[0]),float(r[2]),float(r[1])) for r in rows],[],[(ix[i],ix[i+2],ix[i+1]) for i in range(0,len(ix),3)]);mesh.update();obj=bpy.data.objects.new('production mesh',mesh);bpy.context.collection.objects.link(obj)
 uv=mesh.uv_layers.new(name='production UV');mats={}
 for poly in mesh.polygons:
  r=rows[poly.vertices[0]];color=tuple(float(v) for v in r[3:7]);profile,flags,asset=int(r[7]),int(r[8]),int(r[11]);ti=((flags>>24)&127)|(128 if asset&(1<<23) and asset&(1<<7) and not asset&(1<<30) else 0);glass=(asset&0x40000080)==0x40000080;role=(profile>>23)&7 if profile&0xf0000000==0x10000000 else 0
  key=(color,flags,asset,role,(profile>>26)&3)
  for li,vi in zip(poly.loop_indices,poly.vertices):rr=rows[vi];uv.data[li].uv=(float(rr[9]),1-float(rr[10]))
  if key not in mats:
   mat=bpy.data.materials.new(str(key));mat.use_nodes=True;nodes=mat.node_tree.nodes;links=mat.node_tree.links;bs=nodes.get('Principled BSDF');bs.inputs['Base Color'].default_value=color;bs.inputs['Roughness'].default_value=((flags>>8)&255)/255
   rgb=nodes.new('ShaderNodeRGB');rgb.outputs[0].default_value=color;albedo=rgb.outputs[0]
   if ti:
    source=ROOT/'assets_source/textures/buildings'/textures[ti-1]
    if source.read_bytes().startswith(b'version https://git-lfs'):raise RuntimeError('LFS pointer '+str(source))
    tex=nodes.new('ShaderNodeTexImage');tex.image=bpy.data.images.load(str(source),check_existing=True);tex.image.scale(512,512);loaded_textures[str(source.relative_to(ROOT))]={'sha256':hashlib.sha256(source.read_bytes()).hexdigest(),'decoded_size':[512,512]};mul=nodes.new('ShaderNodeMixRGB');mul.blend_type='MULTIPLY';mul.inputs[0].default_value=1;links.new(tex.outputs['Color'],mul.inputs[1]);links.new(albedo,mul.inputs[2]);albedo=mul.outputs[0]
   links.new(albedo,bs.inputs['Base Color'])
   if glass:
    trans=nodes.new('ShaderNodeBsdfTransparent');gloss=nodes.new('ShaderNodeBsdfGlossy');gloss.inputs['Color'].default_value=(.7,.8,.84,1);gloss.inputs['Roughness'].default_value=.18;mix=nodes.new('ShaderNodeMixShader');mix.inputs[0].default_value=.22;links.new(trans.outputs[0],mix.inputs[1]);links.new(gloss.outputs[0],mix.inputs[2]);links.new(mix.outputs[0],nodes.get('Material Output').inputs['Surface'])
   else:
    state=vertex_state(profile);light=(1 if state==1 else 0) if role==7 else (1 if state==1 else .5 if state==2 else 0)
    if role==6:light=1 if state==0 else 0
    emission=((flags>>16)&255)/255*3.1*light
    links.new(albedo,bs.inputs.get('Emission Color') or bs.inputs.get('Emission'));bs.inputs['Emission Strength'].default_value=emission
   if ti and asset&1 and not glass:
    threshold=nodes.new('ShaderNodeMath');threshold.operation='GREATER_THAN';threshold.inputs[1].default_value=((asset>>8)&255)/255;links.new(tex.outputs['Alpha'],threshold.inputs[0])
    transparent=nodes.new('ShaderNodeBsdfTransparent');masked=nodes.new('ShaderNodeMixShader');links.new(threshold.outputs[0],masked.inputs[0]);links.new(transparent.outputs[0],masked.inputs[1]);links.new(bs.outputs[0],masked.inputs[2]);links.new(masked.outputs[0],nodes.get('Material Output').inputs['Surface'])
   mats[key]=len(mesh.materials);mesh.materials.append(mat)
  poly.material_index=mats[key]
 if name=='route-day':
  # Diagnostic cutaway of actual mesh; remove geometry above head height to reveal floor route.
  import bmesh
  bm=bmesh.new();bm.from_mesh(mesh);bmesh.ops.delete(bm,geom=[f for f in bm.faces if any(v.co.z>2.10 for v in f.verts)],context='FACES');bm.to_mesh(mesh);bm.free()
  pts=json.loads((OUT/'route.json').read_text())['points'];rm=bpy.data.materials.new('diagnostic route cyan');rm.diffuse_color=(.04,.9,.7,1)
  for p,q in zip(pts,pts[1:]):
   curve=bpy.data.curves.new('reserved public path','CURVE');curve.dimensions='3D';curve.bevel_depth=.045;sp=curve.splines.new('POLY');sp.points.add(1)
   for v,t in zip(sp.points,(p,q)):v.co=(t[0],t[2],t[1]+.03,1)
   ob=bpy.data.objects.new('route diagnostic',curve);bpy.context.collection.objects.link(ob);ob.data.materials.append(rm)
  for p in pts:
   bpy.ops.mesh.primitive_uv_sphere_add(segments=12,ring_count=6,radius=.12,location=(p[0],p[2],p[1]+.1));bpy.context.object.data.materials.append(rm)
 # Reference illumination uses the same authored room bounds/fixture centre.
 # Cycles area-light shadows/indirect light differ from the bounded HLSL field.
 state=schedule_state(2 if slot in (32,33,45) else 0)
 if state and layer!='far' and slot!=0:
  lamp=bpy.data.lights.new('authored task fixture reference','AREA');lamp.energy=95 if state==1 else 45;lamp.shape='DISK';lamp.size=1.2;lamp.color=(1,.87,.68)
  lo=bpy.data.objects.new('task light',lamp);bpy.context.collection.objects.link(lo);lo.location=(-1,0,2.85) if slot==45 else (-5,6,3.4)
 caminfo=cameras[camera];cd=bpy.data.cameras.new('sanitized game camera');cam=bpy.data.objects.new('camera',cd);bpy.context.collection.objects.link(cam);scene.camera=cam;eye=caminfo['eye'];target=caminfo['target'];cam.location=(eye[0],eye[2],eye[1]);dest=Vector((target[0],target[2],target[1]));cam.rotation_euler=(dest-cam.location).to_track_quat('-Z','Y').to_euler();cd.type='PERSP';cd.sensor_fit='VERTICAL';cd.sensor_height=24;cd.lens=12/math.tan(caminfo['vertical_fov']/2);cd.clip_start=caminfo['near_clip'];cd.clip_end=10000
 scene.render.filepath=str(OUT/(name+'.png'));bpy.ops.render.render(write_still=True)
 assert hashlib.sha256(path.read_bytes()).hexdigest()==source_hash,'Input mesh changed while rendering'
 record={'loaded_textures':loaded_textures,'file':name+'.png','slot':slot,'hour':hour,'state':state,'mesh':path.name,'mesh_sha256':source_hash,'image_sha256':hashlib.sha256((OUT/(name+'.png')).read_bytes()).hexdigest(),'vertices':n,'visible_triangles':len(ix)//3,'camera':caminfo,'resolution':[900,1000],'renderer':'Blender '+bpy.app.version_string+' Cycles CPU','samples':48,'denoising':False,'max_bounces':6,'diagnostic_cutaway':name=='route-day','limits':'Mixed schedules resolved per vertex. Far-day enlarged for inspection; actual-mid/far use recorded game-camera distances. Actual production geometry, UV and visibility. Reference area lighting/glass/indirect shadows differ from DX12. Neutral ground, no city dressing. Native GPU unmeasured. Day12 / night21 / retail-closed03. 33 market0 and dining2; 45 entry2 and upper-night1; 32 retail0 and restaurant2; dark window subsets; common3.'}
 records=[r for r in records if r['file']!=record['file']]+[record];(OUT/'renders.json').write_text(json.dumps(records,indent=2))

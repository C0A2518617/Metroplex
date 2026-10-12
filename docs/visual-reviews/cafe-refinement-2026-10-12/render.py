import bpy,sys,json,math,hashlib
from pathlib import Path
from mathutils import Vector
ROOT=Path(__file__).resolve().parents[3]
import os
OUT=Path(os.environ['CAFE_REVIEW_DIR'])
old_revision=OUT.name=='before'
cams={c['name']:c for c in json.loads((OUT/'cameras.json').read_text())}
views=[('near-day','near','near',12),('near-night','near','near',21),('near-closed','near','near',1),('medium-day','medium','near',12),('medium-night','medium','near',21),('front-day','front','near',12),('front-night','front','near',21),('rear-day','rear','near',12),('far-lod-day','medium','far',12),('compact-near-day','near','compact',12),('front-closed','front','near',1),('front-closing','front','near',22.75),('far-lod-closed','near','far',1),('compact-night','near','compact',21)]
requested=sys.argv[sys.argv.index('--')+1:] if '--' in sys.argv else []
if requested:views=[v for v in views if v[0] in requested]
textures=[l.split('|')[3] for l in (ROOT/'assets_source/textures/buildings/textures.manifest').read_text().splitlines() if l.startswith('texture|')]
def texindex(flags,asset):return ((flags>>24)&127)| (128 if asset&(1<<23) and asset&(1<<7) and not asset&(1<<30) else 0)
def smooth(a,b,x):
 t=max(0,min(1,(x-a)/(b-a)));return t*t*(3-2*t)
def lamp(p,n,s,power):
 d=Vector(s)-p;d2=d.length_squared;direction=d/math.sqrt(max(d2,.01));return power*(.22+.78*abs(n.dot(direction)))*smooth(-.1,.55,direction.y)/(.55+d2)
def irradiance(p,n,night):
 x,y,z=p;light=0
 if abs(x)<2.255 and -2.96<z<3.005 and .13<y<2.96:
  light=.13+sum(lamp(p,n,s,power) for s,power in [((-1.86,2.08,2.48),1.2),((-.96,2.08,2.48),1.2),((-1.25,2.17,-1.58),1.9)])
 if z>3.005 and y<2.96:
  light+=lamp(p,n,(1.34,2.47,3.20),1.3)*(1-smooth(3.20,3.8,z))
  if y>2.35 and z<3.24:light+=.50*(1-smooth(1.20,1.50,abs(x+1)))
  if y<.25:light+=.45*abs(n.y)*(1-smooth(1.22,1.65,abs(x+1)))*(1-smooth(3.10,3.55,z))
  light*=night
 return light
records=[r for r in json.loads((OUT/'render-evidence.json').read_text()) if r['file'] not in {v[0]+'.png' for v in views}] if (OUT/'render-evidence.json').exists() else []
for name,camera,layer,hour in views:
 bpy.ops.object.select_all(action='SELECT');bpy.ops.object.delete(use_global=False)
 scene=bpy.context.scene;scene.render.engine='CYCLES';scene.cycles.device='CPU';scene.cycles.samples=24;scene.cycles.use_denoising=False;scene.cycles.use_adaptive_sampling=True;scene.cycles.adaptive_threshold=.03;scene.cycles.seed=9
 scene.render.resolution_x=1280;scene.render.resolution_y=720;scene.render.resolution_percentage=100;scene.render.image_settings.file_format='PNG';scene.view_settings.view_transform='Standard';scene.view_settings.exposure=0
 night=1 if hour<7 or hour>19 else 0;state=1 if 8<=hour<22.5 else 2 if 22.5<=hour<23 else 0;opening=1 if state==1 else .5 if state==2 else 0
 scene.world.use_nodes=True;bg=scene.world.node_tree.nodes.get('Background');bg.inputs['Color'].default_value=(.22,.28,.40,1) if night else (.65,.72,.8,1);bg.inputs['Strength'].default_value=.13 if night else .65
 sun=bpy.data.lights.new(name+' sun','SUN');sun.energy=.035 if night else 2.2;so=bpy.data.objects.new('sun',sun);bpy.context.collection.objects.link(so);so.rotation_euler=(.45,-.55,-.65)
 bpy.ops.mesh.primitive_plane_add(size=200,location=(0,0,-.04));ground=bpy.context.object;gm=bpy.data.materials.new('neutral review ground');gm.diffuse_color=(.25,.28,.27,1);ground.data.materials.append(gm)
 path=OUT/('cafe-'+layer+'.mesh')
 with path.open() as f:n,k=map(int,f.readline().split());rows=[f.readline().split() for _ in range(n)];ix=list(map(int,f.read().split()))
 assert k==len(ix)
 def visible(i):
  packed=int(rows[i][7]);role=0 if packed&0xf0000000==0x30000000 else (packed>>23)&7
  if packed&0xf0000000 not in (0x10000000,0x30000000):return True
  return state==1 if role==1 else state!=0 if role==2 else state==0 if role==3 else state!=1 if role==4 else True
 ix=[v for t in range(0,len(ix),3) if visible(ix[t]) for v in ix[t:t+3]];k=len(ix)
 # Subdivide only the review adapter's interpolation domain. Production counts
 # and hashes remain recorded; this approximates per-pixel bounded HLSL lighting.
 def decode(r):
  packed=int(r[7])
  if packed&0xc0000000==0x80000000:return Vector([((packed>>(axis*10))&1023)/1023*16-8 for axis in range(3)])
  return Vector([(packed&255)/255*16-8,((packed>>8)&127)/127*8,((packed>>15)&255)/255*16-8])
 refined=[];locals_refined=[];refined_ix=[]
 def midpoint(a,b):
  ra,pa=a;rb,pb=b;r=list(ra)
  for k in (0,1,2,3,4,5,6,9,10):r[k]=(float(ra[k])+float(rb[k]))*.5
  return r,(pa+pb)*.5
 def emit(a,b,c,level):
  if level:
   ab=midpoint(a,b);bc=midpoint(b,c);ca=midpoint(c,a)
   for tri in ((a,ab,ca),(ab,b,bc),(ca,bc,c),(ab,bc,ca)):emit(*tri,level-1)
  else:
   for r,p in (a,b,c):refined_ix.append(len(refined));refined.append(r);locals_refined.append(p)
 for t in range(0,k,3):emit(*[(rows[v],decode(rows[v])) for v in ix[t:t+3]],2)
 rows=refined;ix=refined_ix;render_k=len(ix)
 mesh=bpy.data.meshes.new(name);mesh.from_pydata([(float(r[0]),float(r[2]),float(r[1])) for r in rows],[],[(ix[i],ix[i+2],ix[i+1]) for i in range(0,render_k,3)]);mesh.update();obj=bpy.data.objects.new(name,mesh);bpy.context.collection.objects.link(obj)
 uv=mesh.uv_layers.new(name='production UV');lighting=mesh.color_attributes.new(name='native bounded light',type='FLOAT_COLOR',domain='CORNER');uv=mesh.uv_layers['production UV'];lighting=mesh.color_attributes['native bounded light'];mats={}
 for poly in mesh.polygons:
  r=rows[poly.vertices[0]];color=tuple(float(x) for x in r[3:7]);flags,asset=int(r[8]),int(r[11]);ti=texindex(flags,asset);glass=(asset&0x40000080)==0x40000080;key=(color,flags,asset)
  local=[]
  for vi in poly.vertices:
   local.append(locals_refined[vi])
  normal=(local[1]-local[0]).cross(local[2]-local[0]);normal.normalize()
  for li,vi,p in zip(poly.loop_indices,poly.vertices,local):
   rr=rows[vi];uv.data[li].uv=(float(rr[9]),1-float(rr[10]));is_cafe=(int(rr[7])&0xf0000000) in (0x10000000,0x30000000) or (int(rr[7])&0xc0000000)==0x80000000
   power=irradiance(p,normal,night) if is_cafe and not glass and state==1 else 0
   if is_cafe and not glass and state==2 and abs(p.x)<2.255 and -2.96<p.z<3.005 and .13<p.y<2.96:power=.065+lamp(p,normal,(-1.25,2.17,-1.58),.95)
   packed=int(rr[7]);role=0 if packed&0xf0000000==0x30000000 else (packed>>23)&7
   light_factor=(1 if state==1 else 0) if role==7 else opening
   if old_revision:
    light_factor=smooth(7.5,8,hour)*(1-smooth(22.5,23,hour))
    power=irradiance(p,normal,night)*light_factor if is_cafe and not glass else 0
   emission=((flags>>16)&255)/255*3.1*max(night,.16)*light_factor*(night if p.z>3.005 else 1) if is_cafe else 0
   lighting.data[li].color=(power+emission,.77*power+.81*emission,.51*power+.54*emission,1)
  if key not in mats:
   mat=bpy.data.materials.new(str(key));mat.use_nodes=True;nodes=mat.node_tree.nodes;links=mat.node_tree.links;bs=nodes.get('Principled BSDF');bs.inputs['Base Color'].default_value=color;bs.inputs['Roughness'].default_value=((flags>>8)&255)/255
   rgb=nodes.new('ShaderNodeRGB');rgb.outputs[0].default_value=color;albedo=rgb.outputs[0]
   if ti:
    source=ROOT/'assets_source/textures/buildings'/textures[ti-1]
    if source.read_bytes().startswith(b'version https://git-lfs'):raise RuntimeError('LFS pointer '+str(source))
    tex=nodes.new('ShaderNodeTexImage');tex.image=bpy.data.images.load(str(OUT/'textures'/f'{ti}.png'),check_existing=True);mul=nodes.new('ShaderNodeMixRGB');mul.blend_type='MULTIPLY';mul.inputs[0].default_value=1;links.new(tex.outputs['Color'],mul.inputs[1]);links.new(albedo,mul.inputs[2]);albedo=mul.outputs[0]
   links.new(albedo,bs.inputs['Base Color'])
   if glass:
    trans=nodes.new('ShaderNodeBsdfTransparent');gloss=nodes.new('ShaderNodeBsdfGlossy');gloss.inputs['Color'].default_value=(.7,.8,.84,1);gloss.inputs['Roughness'].default_value=.18;fresnel=nodes.new('ShaderNodeFresnel');fresnel.inputs['IOR'].default_value=1.5;mult=nodes.new('ShaderNodeMath');mult.operation='MULTIPLY_ADD';mult.inputs[1].default_value=.72;mult.inputs[2].default_value=.18;links.new(fresnel.outputs[0],mult.inputs[0]);mix=nodes.new('ShaderNodeMixShader');links.new(mult.outputs[0],mix.inputs[0]);links.new(trans.outputs[0],mix.inputs[1]);links.new(gloss.outputs[0],mix.inputs[2]);links.new(mix.outputs[0],nodes.get('Material Output').inputs['Surface'])
   else:
    att=nodes.new('ShaderNodeVertexColor');att.layer_name='native bounded light';mul=nodes.new('ShaderNodeMixRGB');mul.blend_type='MULTIPLY';mul.inputs[0].default_value=1;links.new(albedo,mul.inputs[1]);links.new(att.outputs['Color'],mul.inputs[2]);links.new(mul.outputs[0],bs.inputs.get('Emission Color') or bs.inputs.get('Emission'));bs.inputs['Emission Strength'].default_value=1
   mats[key]=len(mesh.materials);mesh.materials.append(mat)
  poly.material_index=mats[key]
 caminfo=cams[camera];cd=bpy.data.cameras.new('native game camera');cam=bpy.data.objects.new('camera',cd);bpy.context.collection.objects.link(cam);scene.camera=cam;eye=caminfo['eye'];target=caminfo['target'];cam.location=(eye[0],eye[2],eye[1]);dest=Vector((target[0],target[2],target[1]));cam.rotation_euler=(dest-cam.location).to_track_quat('-Z','Y').to_euler();cd.type='PERSP';cd.sensor_fit='VERTICAL';cd.sensor_height=24;cd.lens=12/math.tan(caminfo['vertical_fov']/2);cd.clip_start=caminfo['near_clip'];cd.clip_end=10000
 scene.render.filepath=str(OUT/(name+'.png'));bpy.ops.render.render(write_still=True)
 records.append({'revision':1 if old_revision else 2,'file':name+'.png','hour':hour,'opening_factor':opening,'mesh':path.name,'vertices':n,'triangles':k//3,'mesh_sha256':hashlib.sha256(path.read_bytes()).hexdigest(),'camera':caminfo,'resolution':[1280,720],'uncropped':True,'renderer':'Blender '+bpy.app.version_string+' Cycles CPU','samples':24,'limitation':'Production mesh and UV; Production operation metadata controls triangle visibility; legacy revision1 retains its original lighting schedule. Native cafe bounded light evaluated on 2-level tessellated triangles and interpolated, not HLSL per pixel. Local procedural surface wear is not reproduced by this adapter. Cycles sunlight, indirect light, glass reflection, tone map differ from DX12. Neutral ground only; no road/sidewalk/street fixture, no Windows acceptance.'})
 (OUT/'render-evidence.json').write_text(json.dumps(records,indent=2))

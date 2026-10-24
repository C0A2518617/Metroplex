"""Build 黒田 大地, Metroplex fire adviser, with fitted original headgear."""
import bpy
import sys
import math
import json
from pathlib import Path
from mathutils import Vector

SOURCE = Path(__file__).resolve().parent
PROJECT = SOURCE.parents[2]
WORK = PROJECT / 'out/fire-adviser-production'
WORK.mkdir(parents=True,exist_ok=True)
DEPS = PROJECT / 'out/adviser-production/deps'
OUTPUT = SOURCE / 'renders'
OUTPUT.mkdir(parents=True, exist_ok=True)
sys.path.insert(0, str(DEPS / 'mpfb/mpfb2-2.0.18/src'))
_extension_path = bpy.utils.extension_path_user
def local_extension_path(package, *, path='', create=False):
    if package == 'mpfb':
        folder = WORK / 'mpfb-user' / path
        folder.mkdir(parents=True, exist_ok=True)
        return str(folder)
    return _extension_path(package, path=path, create=create)
bpy.utils.extension_path_user = local_extension_path
bpy.context.preferences.addons.new().module = 'mpfb'
import mpfb
mpfb.register()
from mpfb.services.humanservice import HumanService
from mpfb.services.targetservice import TargetService
from mpfb.entities.clothes.mhclo import Mhclo

# A new background process owns this scene; no user's open scene is modified.
bpy.ops.object.select_all(action='SELECT')
bpy.ops.object.delete(use_global=False)
scene = bpy.context.scene
bpy.context.preferences.filepaths.save_version=0
macro = TargetService.get_default_macro_info_dict()
macro.update(gender=1.0, age=0.73, muscle=0.60, weight=0.61, height=0.55)
macro['race'] = {'asian':0.9, 'caucasian':0.1, 'african':0.0}
body = HumanService.create_human(macro_detail_dict=macro)
body.name = 'Daichi_Kuroda.Body'
targets = DEPS / 'mpfb/mpfb2-2.0.18/src/mpfb/data/targets'
for name, value in [('head/head-round',0.04),('head/head-scale-horiz-incr',0.23),('head/head-age-incr',0.13)]:
    TargetService.load_target(body, str(targets / (name+'.target.gz')), weight=value)
TargetService.bake_targets(body)
rig = HumanService.add_builtin_rig(body, 'default')
rig.name = 'Daichi_Kuroda.Rig'
rig.show_in_front = True
rig['character'] = '黒田 大地 / daichi-kuroda — 消防'
rig['role'] = 'Metroplex fire adviser'
body['macro_design'] = json.dumps(macro)

SYSTEM = DEPS / 'makehuman_system_assets'
assets = []
def asset(path, kind, subdivision=2):
    ob = HumanService.add_mhclo_asset(str(path),body,asset_type=kind,subdiv_levels=subdivision,material_type='MAKESKIN')
    assets.append((ob, path, kind))
    return ob

HumanService.set_character_skin(str(SYSTEM/'skins/middleage_asian_male/middleage_asian_male.mhmat'),body,skin_type='MAKESKIN',material_instances=False)
eyes = asset(SYSTEM/'eyes/high-poly/high-poly.mhclo','Eyes',1)
hair = asset(SYSTEM/'hair/short04/short04.mhclo','Hair',2)
brows = asset(SYSTEM/'eyebrows/eyebrow004/eyebrow004.mhclo','Eyebrows',2)
lashes = asset(SYSTEM/'eyelashes/eyelashes01/eyelashes01.mhclo','Eyelashes',1)
teeth = asset(SYSTEM/'teeth/teeth_base/teeth_base.mhclo','Teeth',1)
suit = asset(DEPS/'suits01/clothes/toigo_male_suit_tie_and_jacket/toigo_male_suit_tie_and_jacket.mhclo','Clothes',2)
shoes = asset(SYSTEM/'clothes/shoes01/shoes01.mhclo','Clothes',1)

def principal(material):
    return next(n for n in material.node_tree.nodes if n.type=='BSDF_PRINCIPLED')
def material(name, color, roughness=.5, metallic=0):
    mat=bpy.data.materials.new(name);mat.use_nodes=True
    p=principal(mat);p.inputs['Base Color'].default_value=(*color,1)
    p.inputs['Roughness'].default_value=roughness;p.inputs['Metallic'].default_value=metallic
    return mat

# Physically scaled skin scattering and subtle pores, while retaining authored UV color.
skin=body.data.materials[0];skin.name='Skin · warm porcelain / subtle pores'
p=principal(skin);nt=skin.node_tree
p.inputs['Roughness'].default_value=.48
p.inputs['Subsurface Weight'].default_value=.075
p.inputs['Subsurface Radius'].default_value=(1.0,.42,.22)
p.inputs['Subsurface Scale'].default_value=.007
noise=nt.nodes.new('ShaderNodeTexNoise');noise.inputs['Scale'].default_value=720
noise.inputs['Detail'].default_value=2.5
bump=nt.nodes.new('ShaderNodeBump');bump.inputs['Strength'].default_value=.14;bump.inputs['Distance'].default_value=.00018
nt.links.new(noise.outputs['Fac'],bump.inputs['Height']);nt.links.new(bump.outputs['Normal'],p.inputs['Normal'])
for ob in [eyes,teeth]:
    for mat in ob.data.materials:
        p=principal(mat);p.inputs['Roughness'].default_value=.22 if ob==eyes else .34
        p.inputs['Coat Weight'].default_value=.25 if ob==eyes else .05
for ob in [hair,brows,lashes]:
    for mat in ob.data.materials:
        p=principal(mat);p.inputs['Roughness'].default_value=.48
        p.inputs['Specular IOR Level'].default_value=.28

# Separate the authored garment components, preserving the jacket's whole hem.
cloth=material('Jacket · forest wool',(.018,.036,.065),.76)
shirt=material('Shirt · warm ivory',(.055,.075,.105),.7)
tie=material('Tie · muted ochre silk',(.025,.04,.065),.43)
trouser=material('Trousers · charcoal',(.025,.033,.034),.8)
for mat in [cloth,shirt,trouser]:
    nt=mat.node_tree;p=principal(mat)
    n=nt.nodes.new('ShaderNodeTexNoise');n.inputs['Scale'].default_value=950;n.inputs['Detail'].default_value=2
    b=nt.nodes.new('ShaderNodeBump');b.inputs['Strength'].default_value=.2;b.inputs['Distance'].default_value=.00015
    nt.links.new(n.outputs['Fac'],b.inputs['Height']);nt.links.new(b.outputs['Normal'],p.inputs['Normal'])
original=suit.data.materials[0]
suit.data.materials.clear()
for mat in [cloth,shirt,tie,trouser,original]:suit.data.materials.append(mat)
parents=list(range(len(suit.data.vertices)))
def component(i):
    while parents[i]!=i:parents[i]=parents[parents[i]];i=parents[i]
    return i
for edge in suit.data.edges:parents[component(edge.vertices[0])]=component(edge.vertices[1])
components={}
for vertex in suit.data.vertices:components.setdefault(component(vertex.index),[]).append(vertex.co)
component_material={}
for group,coords in components.items():
    low=min(v.z for v in coords);high=max(v.z for v in coords);width=max(v.x for v in coords)-min(v.x for v in coords)
    component_material[group]=3 if low<.4 else (0 if width>.3 else (1 if width>.1 else (4 if high<1.1 else 2)))
for poly in suit.data.polygons:poly.material_index=component_material[component(poly.vertices[0])]

# FACS-like facial keys are authored offsets on MakeHuman's stable vertex layout.
for path in sorted((DEPS/'faceunits01/targets/faceunits').glob('*.target')):
    TargetService.load_target(body,str(path),name=path.stem)
# Transfer facial movement to eyebrows, eyelashes and teeth through MHCLO correspondence.
for ob,path,kind in assets:
    if kind not in ['Eyebrows','Eyelashes','Teeth']:continue
    mapping=Mhclo();mapping.load(str(path))
    ob.shape_key_add(name='Basis')
    for source in body.data.shape_keys.key_blocks:
        if source.name=='Basis':continue
        offsets=[]
        for i,m in mapping.verts.items():
            ids=m['verts'];ws=m['weights']
            delta=sum(((source.data[v].co-body.data.vertices[v].co)*w for v,w in zip(ids,ws)),Vector())
            if delta.length>1e-7:offsets.append((i,delta))
        if not offsets:continue
        key=ob.shape_key_add(name=source.name)
        for i,delta in offsets:key.data[i].co+=delta
        drv=key.driver_add('value').driver
        var=drv.variables.new();var.name='face';var.type='SINGLE_PROP'
        var.targets[0].id_type='KEY';var.targets[0].id=body.data.shape_keys
        var.targets[0].data_path=f'key_blocks["{source.name}"].value'
        drv.expression='face'
sub=body.modifiers.new('Portrait subdivision','SUBSURF');sub.levels=2;sub.render_levels=2
for poly in body.data.polygons:poly.use_smooth=True

ROLE='fire'

# Restrained posture; elbows relaxed instead of the original A-pose.
for side,sign in [('L',1),('R',-1)]:
    bone=rig.pose.bones['upperarm01.'+side]
    rest=bone.bone.matrix_local.to_quaternion()
    direction=(bone.bone.tail_local-bone.bone.head_local).normalized()
    delta=direction.rotation_difference(Vector((sign*.16,-.03,-1)).normalized())
    bone.rotation_mode='QUATERNION';bone.rotation_quaternion=rest.inverted()@delta@rest


# Original safety equipment, fitted around the actual head and garment.
eye_z=rig.data.bones['eye.L'].head_local.z
navy=material('Uniform hardware · midnight',(.012,.022,.043),.48)
gold=material('Abstract municipal insignia · brushed brass',(.62,.36,.055),.33,.7)
orange=material('Fire reflective band · rescue orange',(.95,.21,.015),.5)
silver=material('Reflective silver stripe',(.58,.65,.67),.38,.4)
black=material('Visor · black leather',(.008,.011,.015),.3)
helmet=material('Fire helmet · warm safety yellow',(.87,.55,.035),.34)
def parent_bone(ob,bone='head'):
    bpy.context.view_layer.update();world=ob.matrix_world.copy();ob.parent=rig;ob.parent_type='BONE';ob.parent_bone=bone
    bpy.context.view_layer.update();ob.matrix_world=world
def mesh_object(name,verts,faces,mat,bone='head'):
    data=bpy.data.meshes.new(name);data.from_pydata(verts,[],faces);data.materials.append(mat)
    ob=bpy.data.objects.new(name,data);scene.collection.objects.link(ob)
    for f in data.polygons:f.use_smooth=True
    parent_bone(ob,bone);return ob
def box(name,point,size,mat,bone='spine01',bevel=.002):
    bpy.ops.mesh.primitive_cube_add(size=1,location=point);ob=bpy.context.object;ob.name=name;ob.dimensions=size
    bpy.ops.object.transform_apply(location=False,rotation=False,scale=True);ob.data.materials.append(mat)
    m=ob.modifiers.new('Manufactured soft edges','BEVEL');m.width=bevel;m.segments=3;parent_bone(ob,bone);return ob
def tube(name,pts,radius,mat,bone='head',closed=False):
    d=bpy.data.curves.new(name,'CURVE');d.dimensions='3D';d.bevel_depth=radius;d.bevel_resolution=4
    spl=d.splines.new('BEZIER');spl.bezier_points.add(len(pts)-1)
    for b,c in zip(spl.bezier_points,pts):b.co=c;b.handle_left_type='AUTO';b.handle_right_type='AUTO'
    spl.use_cyclic_u=closed;o=bpy.data.objects.new(name,d);scene.collection.objects.link(o);d.materials.append(mat);parent_bone(o,bone);return o
def shell(name,rx,ry,z,height,mat):
    verts=[];faces=[];n=64;rows=13
    for j in range(rows):
        theta=(j+.1)/rows*math.pi/2
        for i in range(n):
            a=i*math.tau/n;verts.append((rx*math.cos(theta)*math.cos(a),.025+ry*math.cos(theta)*math.sin(a),z+height*math.sin(theta)))
    for j in range(rows-1):
        for i in range(n):a=j*n+i;b=j*n+(i+1)%n;faces.append((a,b,b+n,a+n))
    faces.append(tuple(range((rows-1)*n,rows*n)))
    o=mesh_object(name,verts,faces,mat);s=o.modifiers.new('Shell thickness','SOLIDIFY');s.thickness=.004
    return o
def brim(name,rx,ry,z,mat,front_only=False):
    verts=[];faces=[];n=64
    for j in range(2):
        for i in range(n+1):
            a=(-math.pi+.28+i*(math.pi-.56)/n) if front_only else i*math.tau/n
            r=1 if j else .71
            verts.append((rx*r*math.cos(a),.025+ry*r*math.sin(a),z-.012*max(0,-math.sin(a))*(j)))
    for i in range(n):faces.append((i,i+1,n+2+i,n+1+i))
    o=mesh_object(name,verts,faces,mat);s=o.modifiers.new('Brim thickness','SOLIDIFY');s.thickness=.004
    b=o.modifiers.new('Rounded brim edge','BEVEL');b.width=.002;b.segments=3;return o
# Clip only the top hair which is fully covered by opaque headgear.
hair_visible=hair.vertex_groups.new(name='Hair below hat band')
hair_visible.add([v.index for v in hair.data.vertices if v.co.z<eye_z+.105],1,'REPLACE')
mask=hair.modifiers.new('Hair tucked beneath fitted cap','MASK');mask.vertex_group=hair_visible.name
hair.modifiers.move(len(hair.modifiers)-1,0)
bpy.context.view_layer.update();surface=suit.evaluated_get(bpy.context.evaluated_depsgraph_get())
def contact(x,z,front=True,offset=.006):
    hit,p,n,_=surface.ray_cast(Vector((x,-1 if front else 1,z)),Vector((0,1 if front else -1,0)))
    return (x,p.y+(-offset if front else offset) if hit else (-.12 if front else .12),z)
def ribbon(name,z,width,height,mat,front=True):
    verts=[];faces=[];n=65
    # Continuous reflective tape: silver is an inlaid material region, not an
    # overlapping mesh. A smoothed garment envelope bridges the lapel seams.
    offsets=[-height/2,-.006,.006,height/2]
    for dz in offsets:
        raw=[contact(-width/2+width*i/(n-1),z+dz,front,.004)[1] for i in range(n)]
        envelope=[(min if front else max)(raw[max(0,i-4):min(n,i+5)]) for i in range(n)]
        smooth=[sum(envelope[max(0,i-3):min(n,i+4)])/len(envelope[max(0,i-3):min(n,i+4)]) for i in range(n)]
        for i in range(n):verts.append((-width/2+width*i/(n-1),smooth[i],z+dz))
    for j in range(3):
        for i in range(n-1):faces.append((j*n+i,j*n+i+1,(j+1)*n+i+1,(j+1)*n+i))
    o=mesh_object(name,verts,faces,mat,'spine01');o.data.materials.append(silver)
    for f in o.data.polygons:f.material_index=1 if f.index//(n-1)==1 else 0
    o.modifiers.new('Tape thickness','SOLIDIFY').thickness=.0008
    return o
if ROLE=='fire':
    shell('Fire helmet · protective shell',.116,.139,eye_z+.068,.136,helmet)
    brim('Fire helmet · broad rear brim',.141,.178,eye_z+.067,helmet)
    # Raised longitudinal protective comb, not a floating ornament.
    tube('Fire helmet · reinforced crown ridge',[(0,y,eye_z+.068+.136*math.sqrt(1-((y-.025)/.139)**2)+.003) for y in [-.10,-.06,0,.06,.12]],.007,helmet)
    tube('Fire helmet · black edge',[(.142*math.cos(a),.025+.178*math.sin(a),eye_z+.067-.012*max(0,-math.sin(a))) for a in [i*math.tau/48 for i in range(48)]],.003,black,closed=True)
    box('Fire helmet · front shield',(0,-.108,eye_z+.118),(.041,.007,.044),navy,'head',.007)
    box('Fire helmet · brass rank',(0,-.113,eye_z+.118),(.008,.002,.025),gold,'head')
    for front in [True,False]:
        ribbon('Fire uniform · orange chest tape',eye_z-.32,.34,.041,orange,front)
    for side in [-1,1]:
        x=side*.126
        verts=[];faces=[];n=25
        for j in range(n):
            z=eye_z-.185-j/(n-1)*.115
            for edge in [-1,1]:verts.append(contact(x+edge*.011,z))
        for j in range(n-1):faces.append((j*2,j*2+1,j*2+3,j*2+2))
        stripe=mesh_object('Fire uniform · flat shoulder reflective tape',verts,faces,orange,'spine01')
        stripe.modifiers.new('Tape thickness','SOLIDIFY').thickness=.0008
    radio=Vector(contact(-.10,eye_z-.225));box('Fire uniform · shoulder radio',radio,(.035,.02,.056),navy)
    tube('Fire radio · antenna',[radio+Vector((-.009,0,.025)),radio+Vector((-.009,0,.075))],.002,black,'spine01')
else:
    shell('Police cap · shaped navy crown',.107,.129,eye_z+.072,.089,cloth)
    brim('Police cap · polished peaked visor',.119,.166,eye_z+.071,black,True)
    tube('Police cap · gold piping',[(.107*math.cos(a),.025+.129*math.sin(a),eye_z+.076) for a in [i*math.tau/48 for i in range(48)]],.0018,gold,closed=True)
    box('Police cap · municipal crest',(0,-.108,eye_z+.112),(.027,.005,.032),gold,'head',.005)
    box('Police cap · crest center',(0,-.112,eye_z+.112),(.010,.002,.015),navy,'head')
    for side in [-1,1]:
        p=Vector(contact(side*.134,eye_z-.178));o=box('Police uniform · epaulette',p,(.055,.007,.015),navy)
        for dx in [-.014,0,.014]:box('Police uniform · rank bar',p+Vector((dx,-.005,0)),(.005,.002,.012),gold)
    p=Vector(contact(-.105,eye_z-.26));box('Police uniform · identity plaque',p,(.045,.003,.012),silver)
    p=Vector(contact(.10,eye_z-.245));box('Police uniform · abstract shield badge',p,(.028,.005,.038),gold,bevel=.007)
    box('Police uniform · badge center',p+Vector((0,-.003,0)),(.010,.002,.018),navy)

eye_centers=[rig.data.bones['eye.'+side].head_local.copy() for side in ['L','R']]
# Align the hat with the anatomical skull center (eyes are forward of origin).
# The skull's measured Y span is about -0.147..+0.071, centered behind the brow.
for ob in list(scene.objects):
    if ob.name.startswith(('Fire helmet','Police cap')):
        world=ob.matrix_world.copy();world.translation.y-=.055;ob.matrix_world=world

# Portrait camera, soft studio key, fill and an edge light.
def aim(ob,point):ob.rotation_euler=(Vector(point)-ob.location).to_track_quat('-Z','Y').to_euler()
def area(name,location,power,color,size,point):
    data=bpy.data.lights.new(name,'AREA');data.energy=power;data.color=color;data.shape='DISK';data.size=size
    ob=bpy.data.objects.new(name,data);scene.collection.objects.link(ob);ob.location=location;aim(ob,point)
    return ob
eye_z=sum(v.z for v in eye_centers)/2
focus=Vector((0,-.04,eye_z-.085))
bpy.ops.object.camera_add(location=(.32,-1.45,eye_z+.015))
camera=bpy.context.object;camera.name='Portrait Camera';camera.data.type='ORTHO';camera.data.ortho_scale=.66
aim(camera,focus);scene.camera=camera
area('Key · warm softbox',(-.55,-.8,eye_z+.55),22,(1,.91,.83),.55,focus)
area('Fill · cool softbox',(.6,-.45,eye_z+.15),5,(.72,.86,1),.6,focus)
area('Rim · warm edge',(.25,.45,eye_z+.4),14,(1,.85,.67),.4,focus)
scene.world.color=(.17,.17,.17)
scene.render.engine='CYCLES'
prefs=bpy.context.preferences.addons['cycles'].preferences
prefs.compute_device_type='OPTIX';prefs.get_devices()
for d in prefs.devices:d.use=d.type=='OPTIX'
scene.cycles.device='GPU';scene.cycles.samples=48;scene.cycles.use_denoising=True
scene.cycles.transparent_max_bounces=12
scene.render.resolution_x=768;scene.render.resolution_y=768;scene.render.resolution_percentage=100
scene.render.image_settings.file_format='PNG';scene.render.image_settings.color_mode='RGBA'
scene.render.film_transparent=True
scene.view_settings.view_transform='AgX'
scene.view_settings.look='AgX - Medium High Contrast'
scene.view_settings.exposure=-.5
scene.render.fps=24
scene.frame_start=1;scene.frame_end=96
scene['production_notes']='Original fire adviser; MPFB human and CC0 assets. Portrait-first full-body rig. See SOURCE-LICENSES.txt.'
bpy.ops.file.pack_all()
bpy.ops.wm.save_as_mainfile(filepath=str(WORK/'character-base.blend'))
scene['eye_z']=eye_z
scene['character']='黒田 大地'
scene['department']='消防'
bpy.ops.wm.save_as_mainfile(filepath=str(WORK/'character-base.blend'))
print('BASE COMPLETE',flush=True)

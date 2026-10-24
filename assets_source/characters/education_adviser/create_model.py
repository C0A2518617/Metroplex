"""Create 藤本 結衣 as an editable Metroplex adviser using MPFB and Blender.
Dependencies are cached by ../civic_planner/fetch_dependencies.py.
"""
import bpy
import sys
import math
import json
from pathlib import Path
from mathutils import Vector

SOURCE = Path(__file__).resolve().parent
PROJECT = SOURCE.parents[2]
WORK = PROJECT / 'out/education-adviser-production'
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
macro.update(gender=0.0, age=.52, muscle=.28, weight=.48, height=.48)
macro['race'] = {'asian':0.9, 'caucasian':0.1, 'african':0.0}
body = HumanService.create_human(macro_detail_dict=macro)
body.name = 'Yui_Fujimoto.Body'
targets = DEPS / 'mpfb/mpfb2-2.0.18/src/mpfb/data/targets'
for name, value in [('head/head-round',.24),('head/head-scale-vert-decr',.10),('nose/nose-scale-horiz-decr',.12),('chin/chin-width-decr',.10)]:
    TargetService.load_target(body, str(targets / (name+'.target.gz')), weight=value)
TargetService.bake_targets(body)
rig = HumanService.add_builtin_rig(body, 'default')
rig.name = 'Yui_Fujimoto.Rig'
rig.show_in_front = True
rig['character'] = '藤本 結衣 / Yui Fujimoto — 教育'
rig['role'] = 'Metroplex original 教育 adviser'
body['macro_design'] = json.dumps(macro)

SYSTEM = DEPS / 'makehuman_system_assets'
assets = []
def asset(path, kind, subdivision=2):
    ob = HumanService.add_mhclo_asset(str(path),body,asset_type=kind,subdiv_levels=subdivision,material_type='MAKESKIN')
    assets.append((ob, path, kind))
    return ob

HumanService.set_character_skin(str(SYSTEM/'skins/middleage_asian_female/middleage_asian_female.mhmat'),body,skin_type='MAKESKIN',material_instances=False)
eyes = asset(SYSTEM/'eyes/high-poly/high-poly.mhclo','Eyes',1)
hair = asset(SYSTEM/'hair/short03/short03.mhclo','Hair',2)
brows = asset(SYSTEM/'eyebrows/eyebrow010/eyebrow010.mhclo','Eyebrows',2)
lashes = asset(SYSTEM/'eyelashes/eyelashes01/eyelashes01.mhclo','Eyelashes',1)
teeth = asset(SYSTEM/'teeth/teeth_base/teeth_base.mhclo','Teeth',1)
suit = asset(DEPS/'suits01/clothes/toigo_female_suit_2/toigo_female_suit_2.mhclo','Clothes',2)
shoes = asset(SYSTEM/'clothes/shoes03/shoes03.mhclo','Clothes',1)

# Gently sweep the whole front of the short bob above both eyes.
# A continuous front-to-back gradient avoids a detached curl or a hard seam.
eye_y=rig.data.bones['eye.L'].head_local.y
for v in hair.data.vertices:
    amount=max(0,min(1,(eye_y-.005-v.co.y)/.08))
    amount=amount*amount*(3-2*amount)
    v.co.z+=.085*amount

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
        p=principal(mat);p.inputs['Roughness'].default_value=.68
        p.inputs['Specular IOR Level'].default_value=.12

# Separate the authored garment components, preserving the jacket's whole hem.
cloth=material('Jacket · forest wool',(.14,.045,.23),.76)
shirt=material('Shirt · warm ivory',(.78,.75,.68),.7)
tie=material('Tie · muted ochre silk',(.20,.065,.24),.43)
trouser=material('Trousers · charcoal',(.038,.027,.055),.8)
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
# Remove the original formal necktie to reveal the cream collared blouse.
vg=suit.vertex_groups.new(name='Hide formal necktie')
ids=[v.index for v in suit.data.vertices if len(components[component(v.index)])>500 and max(x.x for x in components[component(v.index)])-min(x.x for x in components[component(v.index)])<.08]
if ids:
    vg.add(ids,1,'REPLACE');mask=suit.modifiers.new('Remove necktie','MASK');mask.vertex_group=vg.name;mask.invert_vertex_group=True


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

# Round bronze spectacles are modelled curves, including bridge and temple arms.
bronze=material('Spectacles · brushed antique bronze',(.23,.14,.065),.28,.75)
def curve(name,points,radius,mat,cyclic=False):
    data=bpy.data.curves.new(name,'CURVE');data.dimensions='3D';data.resolution_u=12
    data.bevel_depth=radius;data.bevel_resolution=4
    spl=data.splines.new('BEZIER');spl.bezier_points.add(len(points)-1)
    for b,co in zip(spl.bezier_points,points):b.co=co;b.handle_left_type='AUTO';b.handle_right_type='AUTO'
    spl.use_cyclic_u=cyclic
    ob=bpy.data.objects.new(name,data);scene.collection.objects.link(ob);data.materials.append(mat)
    return ob
def head_parent(ob):
    # Preserve world rest placement while following the head's posed transform.
    bpy.context.view_layer.update();world=ob.matrix_world.copy()
    ob.parent=rig;ob.parent_type='BONE';ob.parent_bone='head'
    bpy.context.view_layer.update();ob.matrix_world=world
eye_centers=[rig.data.bones['eye.'+side].head_local.copy() for side in ['L','R']]
print('EYES', [list(v) for v in eye_centers],flush=True)
for center in eye_centers:
    cx,cy,cz=center;cy-=.031;cz-=.006
    pts=[(cx+.0255*math.cos(t),cy+.002*math.cos(t)**2,cz+.0215*math.sin(t)) for t in [i*math.tau/16 for i in range(16)]]
    head_parent(curve('Spectacles.Rim',pts,.00125,bronze,True))
    side=1 if cx>0 else -1
    head_parent(curve('Spectacles.Temple',[(cx+side*.025,cy,cz+.005),(side*.078,cy+.035,cz+.006),(side*.080,cy+.14,cz+.003),(side*.076,cy+.153,cz-.014)],.0012,bronze))
left,right=sorted(eye_centers,key=lambda v:v.x)
y=min(left.y,right.y)-.032;z=(left.z+right.z)/2+.002
head_parent(curve('Spectacles.Bridge',[(left.x+.024,y,z),(0,y-.004,z+.007),(right.x-.024,y,z)],.0012,bronze))
padmat=material('Spectacles · silicone nose pads',(.3,.26,.19),.38)
for side in [-1,1]:
    head_parent(curve('Spectacles.PadStem',[(side*.011,y,z-.006),(side*.010,y+.008,z-.009),(side*.012,y+.014,z-.010)],.0006,bronze))
    bpy.ops.mesh.primitive_uv_sphere_add(segments=16,ring_count=8,radius=1,location=(side*.012,y+.014,z-.010))
    pad=bpy.context.object;pad.name='Spectacles.NosePad';pad.scale=(.002,.001,.004);pad.data.materials.append(padmat)
    for poly in pad.data.polygons:poly.use_smooth=True
    head_parent(pad)

# Restrained posture; elbows relaxed instead of the original A-pose.
for side,sign in [('L',1),('R',-1)]:
    bone=rig.pose.bones['upperarm01.'+side]
    rest=bone.bone.matrix_local.to_quaternion()
    direction=(bone.bone.tail_local-bone.bone.head_local).normalized()
    delta=direction.rotation_difference(Vector((sign*.16,-.03,-1)).normalized())
    bone.rotation_mode='QUATERNION';bone.rotation_quaternion=rest.inverted()@delta@rest

# Portrait camera, soft studio key, fill and an edge light.
def aim(ob,point):ob.rotation_euler=(Vector(point)-ob.location).to_track_quat('-Z','Y').to_euler()
def area(name,location,power,color,size,point):
    data=bpy.data.lights.new(name,'AREA');data.energy=power;data.color=color;data.shape='DISK';data.size=size
    ob=bpy.data.objects.new(name,data);scene.collection.objects.link(ob);ob.location=location;aim(ob,point)
    return ob
eye_z=sum(v.z for v in eye_centers)/2
focus=Vector((0,-.015,eye_z-.10))
bpy.ops.object.camera_add(location=(.32,-1.45,eye_z+.015))
camera=bpy.context.object;camera.name='Portrait Camera';camera.data.type='ORTHO';camera.data.ortho_scale=.50
aim(camera,focus);scene.camera=camera
area('Key · warm softbox',(-.55,-.8,eye_z+.55),22,(1,.91,.83),.55,focus)
area('Fill · cool softbox',(.6,-.45,eye_z+.15),5,(.72,.86,1),.6,focus)
area('Rim · warm edge',(.25,.45,eye_z+.4),14,(1,.85,.67),.4,focus)
scene.world.color=(.17,.17,.17)
scene.render.engine='CYCLES'
prefs=bpy.context.preferences.addons['cycles'].preferences
prefs.compute_device_type='OPTIX';prefs.get_devices()
for d in prefs.devices:d.use=d.type=='OPTIX'
scene.cycles.device='GPU';scene.cycles.samples=64;scene.cycles.use_denoising=True
scene.cycles.transparent_max_bounces=12
scene.render.resolution_x=768;scene.render.resolution_y=768;scene.render.resolution_percentage=100
scene.render.image_settings.file_format='PNG';scene.render.image_settings.color_mode='RGBA'
scene.render.film_transparent=True
scene.view_settings.view_transform='AgX'
scene.view_settings.look='AgX - Medium High Contrast'
scene.view_settings.exposure=-.5
scene.render.fps=24
scene.frame_start=1;scene.frame_end=96
scene['eye_z']=eye_z
scene['production_notes']='Original Yui Fujimoto adviser; MPFB human and CC0 assets. Portrait-first full-body rig. See SOURCE-LICENSES.txt.'
bpy.ops.file.pack_all()
bpy.ops.wm.save_as_mainfile(filepath=str(WORK/'character-base.blend'))
print('BASE MODEL COMPLETE',flush=True)

"""Build the Metroplex civic planner using MPFB 2.0.18 and Blender 4.3.

Run with Blender --background --factory-startup --python this_file.py.
Dependencies are downloaded by fetch_dependencies.py into out/adviser-production.
"""
import bpy
import sys
import math
import json
from pathlib import Path
from mathutils import Vector

SOURCE = Path(__file__).resolve().parent
PROJECT = SOURCE.parents[2]
WORK = PROJECT / 'out/transport-adviser-production'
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
macro.update(gender=1.0, age=0.83, muscle=0.32, weight=0.53, height=0.50)
macro['race'] = {'asian':0.9, 'caucasian':0.1, 'african':0.0}
body = HumanService.create_human(macro_detail_dict=macro)
body.name = 'Naoto_Hayakawa.Body'
targets = DEPS / 'mpfb/mpfb2-2.0.18/src/mpfb/data/targets'
for name, value in [('head/head-round',0.02),('head/head-scale-horiz-incr',-0.04),('head/head-age-incr',0.42)]:
    TargetService.load_target(body, str(targets / (name+'.target.gz')), weight=value)
TargetService.bake_targets(body)
rig = HumanService.add_builtin_rig(body, 'default')
rig.name = 'Naoto_Hayakawa.Rig'
rig.show_in_front = True
rig['character'] = '早川 直人 / Naoto Hayakawa — 交通'
rig['role'] = 'Metroplex original 交通 adviser'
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
cloth=material('Transport uniform · midnight navy',(.012,.027,.052),.76)
shirt=material('Transport shirt · ivory',(.70,.76,.72),.7)
tie=material('Transport tie · jade',(.035,.29,.27),.43)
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

# Round bronze spectacles are modelled curves, including bridge and temple arms.
bronze=material('Spectacles · brushed titanium',(.26,.34,.36),.28,.75)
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
    pts=[(cx+.0255*math.copysign(abs(math.cos(t))**.45,math.cos(t)),cy+.002*math.cos(t)**2,cz+.014*math.copysign(abs(math.sin(t))**.45,math.sin(t))) for t in [i*math.tau/16 for i in range(16)]]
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

# Profession equipment is new geometry, attached to its anatomically relevant bone.
department='交通'
eye_z=sum(v.z for v in eye_centers)/2
# Remove hair concealed by the hat rather than allowing alpha cards to pierce it.
hair_visible=hair.vertex_groups.new(name='Hair visible below headgear')
hair_visible.add([v.index for v in hair.data.vertices if v.co.z<eye_z+.026],1,'REPLACE')
# Fitted shell encloses the authored hair without clipping away the hairline.
# A cropped-hair underlayer closes the scalp visible between authored hair cards.
scalp_mat=material('Hair · close cropped underlayer',(.12,.15,.16),.83)
scalp_vertices=[v.co+v.normal*.0008 for v in body.data.vertices]
body_group=body.vertex_groups['body'].index
body_ids={v.index for v in body.data.vertices if any(g.group==body_group and g.weight>.5 for g in v.groups)}
scalp_faces=[tuple(p.vertices) for p in body.data.polygons if all(i in body_ids and body.data.vertices[i].co.z>eye_z+.008 and body.data.vertices[i].co.y>-.061 and abs(body.data.vertices[i].co.x)<.079 for i in p.vertices)]
scalp_mesh=bpy.data.meshes.new('Close cropped scalp hair');scalp_mesh.from_pydata(scalp_vertices,[],scalp_faces);scalp_mesh.materials.append(scalp_mat)
scalp=bpy.data.objects.new('Hair · close cropped scalp',scalp_mesh);scene.collection.objects.link(scalp)
for p in scalp_mesh.polygons:p.use_smooth=True
su=scalp.modifiers.new('Smooth cropped hair','SUBSURF');su.levels=2;su.render_levels=2
bpy.context.view_layer.update();scalp_world=scalp.matrix_world.copy();scalp.parent=rig;scalp.parent_type='BONE';scalp.parent_bone='head'
bpy.context.view_layer.update();scalp.matrix_world=scalp_world

def attach(ob,bone='head'):
    # MakeHuman's skull is centered behind the eyes at Y=-0.04, not Y=0.
    # Align the helmet/cap shell with that anatomical center.
    if bone=='head':ob.location.y-=.045
    bpy.context.view_layer.update();world=ob.matrix_world.copy();ob.parent=rig;ob.parent_type='BONE';ob.parent_bone=bone
    bpy.context.view_layer.update();ob.matrix_world=world
def propcurve(name,points,radius,mat,cyclic=False,bone='head'):
    d=bpy.data.curves.new(name,'CURVE');d.dimensions='3D';d.resolution_u=16;d.bevel_depth=radius;d.bevel_resolution=4
    sp=d.splines.new('BEZIER');sp.bezier_points.add(len(points)-1)
    for p,co in zip(sp.bezier_points,points):p.co=co;p.handle_left_type='AUTO';p.handle_right_type='AUTO'
    sp.use_cyclic_u=cyclic;o=bpy.data.objects.new(name,d);scene.collection.objects.link(o);d.materials.append(mat);attach(o,bone);return o
def propbox(name,location,size,mat,bone='spine01'):
    bpy.ops.mesh.primitive_cube_add(size=1,location=location);o=bpy.context.object;o.name=name;o.dimensions=size
    bpy.ops.object.transform_apply(location=False,rotation=False,scale=True);o.data.materials.append(mat)
    be=o.modifiers.new('Rounded equipment edges','BEVEL');be.width=.0015;be.segments=3;attach(o,bone);return o
def shell(name,rings,mat,bone='head'):
    # rings: (x radius,y radius,z,y center), front is negative Y.
    vs=[];fs=[];n=96
    for rx,ry,z,cy in rings:
        vs.extend((rx*math.cos(i*math.tau/n),cy+ry*math.sin(i*math.tau/n),z) for i in range(n))
    for j in range(len(rings)-1):
        for i in range(n):a=j*n+i;b=j*n+(i+1)%n;fs.append((a,b,b+n,a+n))
    fs.append(tuple(range((len(rings)-1)*n,len(rings)*n)))
    me=bpy.data.meshes.new(name);me.from_pydata(vs,[],fs);me.materials.append(mat)
    o=bpy.data.objects.new(name,me);scene.collection.objects.link(o)
    for p in me.polygons:p.use_smooth=True
    so=o.modifiers.new('Shell thickness','SOLIDIFY');so.thickness=.0015
    attach(o,bone);return o
def disc(name,location,radius,mat,bone='head'):
    bpy.ops.mesh.primitive_cylinder_add(vertices=48,radius=radius,depth=.002,location=location,rotation=(math.pi/2,0,0))
    o=bpy.context.object;o.name=name;o.data.materials.append(mat);be=o.modifiers.new('Fine edge','BEVEL');be.width=.0008;be.segments=3;attach(o,bone);return o
bpy.context.view_layer.update();ev=suit.evaluated_get(bpy.context.evaluated_depsgraph_get())
def chest(x,z,offset=.005):
    hit,p,_,_=ev.ray_cast(Vector((x,-1,z)),Vector((0,1,0)));return(x,p.y-offset if hit else -.12,z)
gold=material('Equipment · warm metal',(.56,.40,.12),.32,.7)
silver=material('Equipment · satin alloy',(.45,.53,.54),.3,.7)
navy=material('Equipment · dark navy',(.012,.028,.045),.74)
jade=material('Equipment · bureau jade',(.025,.32,.29),.61)
if department=='設備':
    yellow=material('Helmet · safety yellow',(.9,.57,.025),.36)
    dark=material('Helmet · graphite suspension',(.022,.029,.032),.65)
    # Shell starts above the brow and encloses the skull, with a short forward visor.
    shell('Helmet.Shell',[(.097,.133,eye_z+.038,.008),(.103,.137,eye_z+.073,.008),(.094,.119,eye_z+.12,.014),(.069,.086,eye_z+.16,.018),(.025,.031,eye_z+.184,.018),(.001,.001,eye_z+.187,.018)],yellow)
    shell('Helmet.Brim',[(.097,.133,eye_z+.041,.008),(.115,.158,eye_z+.036,.0),(.116,.160,eye_z+.032,.0),(.097,.133,eye_z+.035,.008)],yellow)
    propcurve('Helmet.SuspensionBand',[(.094*math.cos(i*math.tau/32),.008+.131*math.sin(i*math.tau/32),eye_z+.031) for i in range(32)],.003,dark,True)
    for x in [-.032,.032]:
        propcurve('Helmet.ReinforcingRib',[(x,-.08,eye_z+.096),(x,-.055,eye_z+.157),(x,.02,eye_z+.181),(x,.082,eye_z+.143)],.003,yellow)
    disc('Helmet.UtilitySeal',(0,-.13,eye_z+.085),.017,navy)
    propcurve('Helmet.UtilityBolt',[(-.002,-.132,eye_z+.096),(-.008,-.132,eye_z+.084),(.003,-.132,eye_z+.084),(-.003,-.132,eye_z+.073)],.0018,yellow)
    reflective=material('Workwear · reflective pale lime',(.59,.68,.37),.65)
    for side in [-1,1]:
        x=side*.105
        propcurve('Workwear.ReflectiveChest',[chest(x-.032,eye_z-.25),chest(x,eye_z-.25),chest(x+.032,eye_z-.25)],.005,reflective,bone='spine01')
        propbox('Workwear.Pocket',chest(x,eye_z-.30,.006),(.067,.003,.052),cloth)
    for i in range(3):
        x=-.094+i*.012
        propcurve('Workwear.ToolPen',[chest(x,eye_z-.254,.012),chest(x,eye_z-.313,.012)],.0025,silver if i==0 else navy,bone='spine01')
    propbox('Workwear.UtilityBadge',chest(.105,eye_z-.20,.01),(.04,.003,.027),navy)
    propcurve('Workwear.UtilityGlyph',[chest(.093,eye_z-.201,.013),chest(.105,eye_z-.19,.013),chest(.117,eye_z-.201,.013)],.002,reflective,bone='spine01')
else:
    # A low cylindrical transport cap, jade band and restrained soft peak.
    shell('Transport.CapCrown',[(.094,.132,eye_z+.038,.008),(.101,.139,eye_z+.078,.008),(.104,.134,eye_z+.116,.012),(.088,.113,eye_z+.137,.015),(.001,.001,eye_z+.143,.015)],navy)
    shell('Transport.CapBand',[(.095,.133,eye_z+.037,.008),(.098,.137,eye_z+.067,.008)],jade)
    # Original curved peak projects forward without covering the eyes.
    vs=[];fs=[]
    for j in range(9):
        t=j/8
        for i in range(33):
            a=-math.pi/2+i*math.pi/32
            x=.099*math.sin(a);y=-.078-math.cos(a)*(.05+.042*t);z=eye_z+.037-.008*t*math.cos(a)
            vs.append((x,y,z))
    for j in range(8):
        for i in range(32):a=j*33+i;fs.append((a,a+1,a+34,a+33))
    me=bpy.data.meshes.new('Transport cap peak');me.from_pydata(vs,[],fs);me.materials.append(navy)
    o=bpy.data.objects.new('Transport.CapPeak',me);scene.collection.objects.link(o);so=o.modifiers.new('Peak thickness','SOLIDIFY');so.thickness=.003
    sub=o.modifiers.new('Peak softness','SUBSURF');sub.levels=2;attach(o)
    for p in me.polygons:p.use_smooth=True
    propcurve('Transport.CapPiping',[(.099*math.cos(i*math.tau/48),.008+.138*math.sin(i*math.tau/48),eye_z+.069) for i in range(48)],.0012,silver,True)
    disc('Transport.CapBadge',(0,-.131,eye_z+.102),.014,silver)
    for x in [-.004,.004]:propcurve('Transport.RouteTrack',[(x,-.134,eye_z+.093),(x,-.134,eye_z+.111)],.0012,jade)
    for z in [-.005,0,.005]:propcurve('Transport.RouteSleeper',[(-.006,-.134,eye_z+.102+z),(.006,-.134,eye_z+.102+z)],.001,jade)
    for side in [-1,1]:
        propbox('Transport.Epaulette',chest(side*.14,eye_z-.17,.008),(.044,.005,.018),jade)
        disc('Transport.EpauletteButton',chest(side*.14,eye_z-.17,.013),.004,silver,'spine01')
    propbox('Transport.BureauBadge',chest(.105,eye_z-.25,.012),(.047,.003,.028),jade)
    for x in [.095,.11]:propcurve('Transport.BadgeRoute',[chest(x,eye_z-.259,.016),chest(x,eye_z-.24,.016)],.0012,silver,bone='spine01')
    # Salt-and-pepper hair tint retains alpha from the authored hair texture.
    for mat in hair.data.materials:
        nt=mat.node_tree;p=principal(mat);link=next((l for l in nt.links if l.to_node==p and l.to_socket==p.inputs['Base Color']),None)
        if link:
            source=link.from_socket;nt.links.remove(link);mix=nt.nodes.new('ShaderNodeMixRGB');mix.blend_type='MIX';mix.inputs[0].default_value=.63;mix.inputs[2].default_value=(.34,.37,.38,1)
            nt.links.new(source,mix.inputs[1]);nt.links.new(mix.outputs[0],p.inputs['Base Color'])


# Portrait camera, soft studio key, fill and an edge light.
def aim(ob,point):ob.rotation_euler=(Vector(point)-ob.location).to_track_quat('-Z','Y').to_euler()
def area(name,location,power,color,size,point):
    data=bpy.data.lights.new(name,'AREA');data.energy=power;data.color=color;data.shape='DISK';data.size=size
    ob=bpy.data.objects.new(name,data);scene.collection.objects.link(ob);ob.location=location;aim(ob,point)
    return ob
eye_z=sum(v.z for v in eye_centers)/2
focus=Vector((0,-.015,eye_z-.105))
bpy.ops.object.camera_add(location=(.32,-1.45,eye_z+.015))
camera=bpy.context.object;camera.name='Portrait Camera';camera.data.type='ORTHO';camera.data.ortho_scale=.61
aim(camera,focus);scene.camera=camera
area('Key · warm softbox',(-.55,-.8,eye_z+.55),22,(1,.91,.83),.55,focus)
area('Fill · cool softbox',(.6,-.45,eye_z+.15),5,(.72,.86,1),.6,focus)
area('Rim · warm edge',(.25,.45,eye_z+.4),14,(1,.85,.67),.4,focus)
scene.world.color=(.17,.17,.17)
scene.render.engine='CYCLES'
prefs=bpy.context.preferences.addons['cycles'].preferences
prefs.compute_device_type='OPTIX';prefs.get_devices()
for d in prefs.devices:d.use=d.type=='OPTIX'
scene.cycles.device='GPU';scene.cycles.samples=32;scene.cycles.use_denoising=True
scene.cycles.transparent_max_bounces=12
scene.render.resolution_x=512;scene.render.resolution_y=512;scene.render.resolution_percentage=100
scene.render.image_settings.file_format='PNG';scene.render.image_settings.color_mode='RGBA'
scene.render.film_transparent=True
scene.view_settings.view_transform='AgX'
scene.view_settings.look='AgX - Medium High Contrast'
scene.view_settings.exposure=-.5
scene.render.fps=24
scene.frame_start=1;scene.frame_end=96
scene['production_notes']='Original Naoto Hayakawa adviser; MPFB human and CC0 assets. Portrait-first full-body rig. See SOURCE-LICENSES.txt.'
bpy.ops.file.pack_all()
bpy.ops.wm.save_as_mainfile(filepath=str(WORK/'character-base.blend'))
scene.render.filepath=str(WORK/'first-look.png')
bpy.ops.render.render(write_still=True)
print('RENDER COMPLETE',scene.render.filepath,flush=True)

"""Build Dr. Aoi Tachibana, Metroplex's public-health adviser (Blender 4.3)."""
import bpy,sys,math,json
from pathlib import Path
from mathutils import Vector
from mathutils.bvhtree import BVHTree

ROOT=Path(__file__).resolve().parent
PROJECT=ROOT.parents[2]
WORK=PROJECT/'out/medical-adviser-production';WORK.mkdir(parents=True,exist_ok=True)
DEPS=PROJECT/'out/adviser-production/deps'
OUT=ROOT/'renders';OUT.mkdir(exist_ok=True)
sys.path.insert(0,str(DEPS/'mpfb/mpfb2-2.0.18/src'))
original_path=bpy.utils.extension_path_user
def extension_path(package,*,path='',create=False):
    if package=='mpfb':
        result=WORK/'mpfb-user'/path;result.mkdir(parents=True,exist_ok=True);return str(result)
    return original_path(package,path=path,create=create)
bpy.utils.extension_path_user=extension_path
bpy.context.preferences.addons.new().module='mpfb'
import mpfb
mpfb.register()
from mpfb.services.humanservice import HumanService
from mpfb.services.targetservice import TargetService
from mpfb.entities.clothes.mhclo import Mhclo

bpy.ops.object.select_all(action='SELECT');bpy.ops.object.delete(use_global=False)
scene=bpy.context.scene;bpy.context.preferences.filepaths.save_version=0
macro=TargetService.get_default_macro_info_dict()
macro.update(gender=0.0,age=.62,muscle=.36,weight=.48,height=.53,cupsize=.3,firmness=.5)
macro['race']={'asian':.92,'caucasian':.08,'african':0}
body=HumanService.create_human(macro_detail_dict=macro);body.name='Aoi_Tachibana.Body'
targets=DEPS/'mpfb/mpfb2-2.0.18/src/mpfb/data/targets'
for name,value in [('head/head-round',.13),('head/head-scale-horiz-incr',.08)]:
    TargetService.load_target(body,str(targets/(name+'.target.gz')),weight=value)
TargetService.bake_targets(body)
rig=HumanService.add_builtin_rig(body,'default');rig.name='Aoi_Tachibana.Rig';rig.show_in_front=True
rig['character']='橘 葵 / Dr. Aoi Tachibana — Public Health'
rig['role']='Metroplex medical adviser'
body['macro_design']=json.dumps(macro)
SYSTEM=DEPS/'makehuman_system_assets'
assets=[]
def asset(path,kind,subdivision=2):
    ob=HumanService.add_mhclo_asset(str(path),body,asset_type=kind,subdiv_levels=subdivision,material_type='MAKESKIN')
    assets.append((ob,path,kind));return ob
HumanService.set_character_skin(str(SYSTEM/'skins/middleage_asian_female/middleage_asian_female.mhmat'),body,skin_type='MAKESKIN',material_instances=False)
eyes=asset(SYSTEM/'eyes/high-poly/high-poly.mhclo','Eyes',1)
hair=asset(SYSTEM/'hair/ponytail01/ponytail01.mhclo','Hair',2)
brows=asset(SYSTEM/'eyebrows/eyebrow010/eyebrow010.mhclo','Eyebrows',2)
lashes=asset(SYSTEM/'eyelashes/eyelashes01/eyelashes01.mhclo','Eyelashes',1)
teeth=asset(SYSTEM/'teeth/teeth_base/teeth_base.mhclo','Teeth',1)
coat=asset(DEPS/'suits01/clothes/toigo_female_suit_2/toigo_female_suit_2.mhclo','Clothes',2)
shoes=asset(SYSTEM/'clothes/shoes03/shoes03.mhclo','Clothes',1)

def principal(mat):return next(n for n in mat.node_tree.nodes if n.type=='BSDF_PRINCIPLED')
def material(name,color,rough=.5,metal=0):
    mat=bpy.data.materials.new(name);mat.use_nodes=True;p=principal(mat)
    p.inputs['Base Color'].default_value=(*color,1);p.inputs['Roughness'].default_value=rough;p.inputs['Metallic'].default_value=metal
    return mat
def texture_bump(mat,scale=800,strength=.15,distance=.00015):
    nt=mat.node_tree;n=nt.nodes.new('ShaderNodeTexNoise');n.inputs['Scale'].default_value=scale;n.inputs['Detail'].default_value=2
    bump=nt.nodes.new('ShaderNodeBump');bump.inputs['Strength'].default_value=strength;bump.inputs['Distance'].default_value=distance
    nt.links.new(n.outputs['Fac'],bump.inputs['Height']);nt.links.new(bump.outputs['Normal'],principal(mat).inputs['Normal'])
skin=body.data.materials[0];skin.name='Skin · warm natural complexion'
p=principal(skin);p.inputs['Roughness'].default_value=.5;p.inputs['Subsurface Weight'].default_value=.08
p.inputs['Subsurface Radius'].default_value=(1,.42,.22);p.inputs['Subsurface Scale'].default_value=.007
texture_bump(skin,720,.12,.00016)
for ob in [eyes,teeth]:
    for mat in ob.data.materials:
        p=principal(mat);p.inputs['Roughness'].default_value=.22 if ob==eyes else .35
        p.inputs['Coat Weight'].default_value=.22 if ob==eyes else .04
for ob in [hair,brows,lashes]:
    for mat in ob.data.materials:
        p=principal(mat);p.inputs['Roughness'].default_value=.58;p.inputs['Specular IOR Level'].default_value=.16

white=material('Coat · clinical white cotton',(.72,.76,.78),.8)
teal=material('Scrubs · surgical teal',(.015,.18,.19),.77)
trouser=material('Trousers · deep blue green',(.012,.043,.05),.8)
button=material('Coat buttons · matte pearl',(.64,.7,.72),.48)
for mat in [white,teal,trouser]:texture_bump(mat,900,.16,.00012)
coat.data.materials.clear()
for mat in [white,teal,trouser,button]:coat.data.materials.append(mat)
parent=list(range(len(coat.data.vertices)))
def component(i):
    while parent[i]!=i:parent[i]=parent[parent[i]];i=parent[i]
    return i
for edge in coat.data.edges:parent[component(edge.vertices[0])]=component(edge.vertices[1])
groups={}
for v in coat.data.vertices:groups.setdefault(component(v.index),[]).append(v.index)
group_material={}
hidden_garment_vertices=[]
eye_z=rig.data.bones['eye.L'].head_local.z
for group,ids in groups.items():
    coords=[coat.data.vertices[i].co for i in ids]
    low=min(v.z for v in coords);high=max(v.z for v in coords);width=max(v.x for v in coords)-min(v.x for v in coords)
    # Authored suit components are adapted into a long white clinical coat,
    # teal undershirt and plain trousers. The collar is simplified below.
    index=2 if low<.4 else (0 if width>.3 else (1 if width>.09 else 3))
    group_material[group]=index
    if len(ids)>500 and width<.08 and low>1.0:
        hidden_garment_vertices.extend(ids) # Remove the formal necktie.
    if index==1:hidden_garment_vertices.extend(ids) # Replaced by a clinical V-neck panel.
    if index==0:
        for i in ids:
            v=coat.data.vertices[i]
            if v.co.z<eye_z-.43 and abs(v.co.x)<.22:
                drop=max(0,eye_z-.43-v.co.z)
                v.co.z-=drop*.55
                flare=1+min(.32,drop*.9)
                v.co.x*=flare;v.co.y*=flare
    print('GARMENT',len(ids),round(low,3),round(high,3),round(width,3),index,flush=True)
for poly in coat.data.polygons:poly.material_index=group_material[component(poly.vertices[0])]
visible=coat.vertex_groups.new(name='Clinical uniform · no tie')
visible.add([v.index for v in coat.data.vertices if v.index not in set(hidden_garment_vertices)],1,'REPLACE')
mask=coat.modifiers.new('Remove necktie','MASK');mask.vertex_group=visible.name
coat.modifiers.move(len(coat.modifiers)-1,0)
# Restore the skin newly exposed by the V neckline; the original shirt hid it.
deleted=body.vertex_groups.get('Delete.toigo_female_suit_2')
if deleted:
    deleted.remove([v.index for v in body.data.vertices if abs(v.co.x)<.085 and v.co.y<-.01 and v.co.z>eye_z-.30])

# All facial keys remain editable, with brows/lashes/teeth following the face.
for path in sorted((DEPS/'faceunits01/targets/faceunits').glob('*.target')):
    TargetService.load_target(body,str(path),name=path.stem)
for ob,path,kind in assets:
    if kind not in ['Eyebrows','Eyelashes','Teeth']:continue
    mapping=Mhclo();mapping.load(str(path));ob.shape_key_add(name='Basis')
    for source in body.data.shape_keys.key_blocks:
        if source.name=='Basis':continue
        offsets=[]
        for i,m in mapping.verts.items():
            delta=sum(((source.data[v].co-body.data.vertices[v].co)*w for v,w in zip(m['verts'],m['weights'])),Vector())
            if delta.length>1e-7:offsets.append((i,delta))
        if not offsets:continue
        key=ob.shape_key_add(name=source.name)
        for i,delta in offsets:key.data[i].co+=delta
        drv=key.driver_add('value').driver;var=drv.variables.new();var.name='face';var.type='SINGLE_PROP'
        var.targets[0].id_type='KEY';var.targets[0].id=body.data.shape_keys
        var.targets[0].data_path=f'key_blocks["{source.name}"].value';drv.expression='face'
sub=body.modifiers.new('Portrait subdivision','SUBSURF');sub.levels=2;sub.render_levels=2
for poly in body.data.polygons:poly.use_smooth=True

def attach(ob,bone='spine01'):
    bpy.context.view_layer.update();world=ob.matrix_world.copy();ob.parent=rig;ob.parent_type='BONE';ob.parent_bone=bone
    bpy.context.view_layer.update();ob.matrix_world=world
def curve(name,points,radius,mat):
    data=bpy.data.curves.new(name,'CURVE');data.dimensions='3D';data.resolution_u=16;data.bevel_depth=radius;data.bevel_resolution=4
    spline=data.splines.new('BEZIER');spline.bezier_points.add(len(points)-1)
    for p,co in zip(spline.bezier_points,points):p.co=co;p.handle_left_type='AUTO';p.handle_right_type='AUTO'
    ob=bpy.data.objects.new(name,data);scene.collection.objects.link(ob);data.materials.append(mat);attach(ob);return ob
def sphere(name,location,scale,mat):
    bpy.ops.mesh.primitive_uv_sphere_add(segments=24,ring_count=16,radius=1,location=location)
    ob=bpy.context.object;ob.name=name;ob.scale=scale;ob.data.materials.append(mat)
    for poly in ob.data.polygons:poly.use_smooth=True
    attach(ob);return ob
def box(name,location,size,mat,bevel=.001):
    bpy.ops.mesh.primitive_cube_add(size=1,location=location);ob=bpy.context.object;ob.name=name;ob.dimensions=size
    bpy.ops.object.transform_apply(location=False,rotation=False,scale=True);ob.data.materials.append(mat)
    if bevel:m=ob.modifiers.new('Soft edges','BEVEL');m.width=bevel;m.segments=3
    attach(ob);return ob

# A fitted, smooth V-neck replaces the original suit blouse and collar.
body_group=body.vertex_groups['body'].index
body_ids={v.index for v in body.data.vertices if any(g.group==body_group and g.weight>.5 for g in v.groups)}
body_bvh=BVHTree.FromPolygons([v.co for v in body.data.vertices],
    [list(p.vertices) for p in body.data.polygons if all(i in body_ids for i in p.vertices)])
bpy.context.view_layer.update()
coat_for_scrubs=coat.evaluated_get(bpy.context.evaluated_depsgraph_get())
def scrub_point(x,z):
    location,_,_,_=body_bvh.ray_cast(Vector((x,-1,z)),Vector((0,1,0)))
    y=location.y-.004 if location else -.12
    hit,p,n,_=coat_for_scrubs.ray_cast(Vector((x,-1,z)),Vector((0,1,0)))
    if hit and n.y<-.15:y=max(y,p.y+.003)
    return (x,y,z)
verts=[];faces=[];columns=49;rows=25
for j in range(rows):
    for i in range(columns):
        u=-1+2*i/(columns-1);v=j/(rows-1);x=u*(.07+.04*v)
        top=eye_z-.19+abs(u*.07)*.9
        z=top+(eye_z-.52-top)*v
        verts.append(scrub_point(x,z))
for j in range(rows-1):
    for i in range(columns-1):
        k=j*columns+i;faces.append((k,k+columns,k+columns+1,k+1))
mesh=bpy.data.meshes.new('Clinical scrub top');mesh.from_pydata(verts,[],faces);mesh.materials.append(teal)
scrubs=bpy.data.objects.new('Clinical scrubs · V-neck',mesh);scene.collection.objects.link(scrubs)
for p in mesh.polygons:p.use_smooth=True
sub=scrubs.modifiers.new('Smooth fitted fabric','SUBSURF');sub.levels=1;sub.render_levels=2
solid=scrubs.modifiers.new('Fabric thickness','SOLIDIFY');solid.thickness=.001
attach(scrubs)

# Fit the medical accessories to the actual garment surface, rather than to
# arbitrary coordinates. White shoulders + dark stethoscope form the UI cue.
bpy.context.view_layer.update();depsgraph=bpy.context.evaluated_depsgraph_get()
evaluated=coat.evaluated_get(depsgraph);skin_surface=body.evaluated_get(depsgraph)
def surface(x,z,offset=.007):
    contacts=[]
    for mesh in [evaluated,skin_surface]:
        hit,p,_,_=mesh.ray_cast(Vector((x,-1,z)),Vector((0,1,0)))
        if hit:contacts.append(p.y)
    return (x,min(contacts)-offset if contacts else -.10,z)
sys.path.insert(0,str(ROOT))
from stethoscope import build_stethoscope
build_stethoscope(rig,body,coat,eye_z)
steel=bpy.data.materials['Stethoscope · brushed stainless steel']

# An ID badge and two pens reinforce the profession without microscopic text.
badge_center=Vector(surface(-.09,eye_z-.24,.01))
box('Clinical ID badge',badge_center,(.035,.003,.047),white,.002)
box('Clinical ID · teal header',badge_center+Vector((0,-.002,.017)),(.033,.001,.008),teal,.0005)
box('Clinical ID · medical plus vertical',badge_center+Vector((0,-.002,0)),(.004,.001,.016),teal,.0004)
box('Clinical ID · medical plus horizontal',badge_center+Vector((0,-.002,0)),(.016,.001,.004),teal,.0004)
for x in [.097,.108]:
    curve('Coat.Pen',[surface(x,eye_z-.22,.008),surface(x,eye_z-.267,.008)],.0018,teal if x<.1 else steel)

# Rest posture uses a relaxed upper-arm angle, preserving the fitted garment.
for side,sign in [('L',1),('R',-1)]:
    bone=rig.pose.bones['upperarm01.'+side];rest=bone.bone.matrix_local.to_quaternion()
    direction=(bone.bone.tail_local-bone.bone.head_local).normalized()
    delta=direction.rotation_difference(Vector((sign*.16,-.03,-1)).normalized())
    bone.rotation_mode='QUATERNION';bone.rotation_quaternion=rest.inverted()@delta@rest
def aim(ob,point):ob.rotation_euler=(Vector(point)-ob.location).to_track_quat('-Z','Y').to_euler()
def area(name,location,power,color,size,point):
    data=bpy.data.lights.new(name,'AREA');data.energy=power;data.color=color;data.shape='DISK';data.size=size
    ob=bpy.data.objects.new(name,data);scene.collection.objects.link(ob);ob.location=location;aim(ob,point)
focus=Vector((0,-.02,eye_z-.13))
bpy.ops.object.camera_add(location=(.22,-1.5,eye_z+.005));camera=bpy.context.object;camera.name='Portrait Camera'
camera.data.type='ORTHO';camera.data.ortho_scale=.52;aim(camera,focus);scene.camera=camera
area('Key softbox',(-.55,-.8,eye_z+.5),22,(1,.93,.86),.6,focus)
area('Fill softbox',(.6,-.45,eye_z+.1),7,(.8,.9,1),.6,focus)
area('Hair rim',(.2,.45,eye_z+.4),10,(.8,.93,1),.4,focus)
scene.render.engine='CYCLES';prefs=bpy.context.preferences.addons['cycles'].preferences
prefs.compute_device_type='OPTIX';prefs.get_devices()
for d in prefs.devices:d.use=d.type=='OPTIX'
scene.cycles.device='GPU';scene.cycles.samples=96;scene.cycles.use_denoising=True;scene.cycles.transparent_max_bounces=12
scene.render.resolution_x=1024;scene.render.resolution_y=1024;scene.render.resolution_percentage=100
scene.render.image_settings.file_format='PNG';scene.render.image_settings.color_mode='RGBA';scene.render.film_transparent=True
scene.view_settings.view_transform='AgX';scene.view_settings.look='AgX - Medium High Contrast';scene.view_settings.exposure=-.6
scene['character']='橘 葵 / Dr. Aoi Tachibana';scene['department']='医療 / Public Health';scene['eye_z']=eye_z
scene['production_notes']='MPFB-based original medical adviser; custom clinical accessories and garment adaptation. See SOURCE-LICENSES.txt.'
bpy.ops.file.pack_all();bpy.ops.wm.save_as_mainfile(filepath=str(WORK/'doctor-base.blend'))
scene.render.filepath=str(WORK/'first-look.png');bpy.ops.render.render(write_still=True)
print('FIRST LOOK COMPLETE',flush=True)

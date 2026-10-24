"""Refine, animate and render the editable adviser. No MPFB installation needed."""
import bpy, math, json, sys
from pathlib import Path
from mathutils import Vector

ROOT=Path(__file__).resolve().parent
PROJECT=ROOT.parents[2]
OUT=ROOT/'renders';OUT.mkdir(exist_ok=True)
WORK=PROJECT/'out/adviser-production'
bpy.ops.wm.open_mainfile(filepath=str(WORK/'planner-base.blend'))
scene=bpy.context.scene
bpy.context.preferences.filepaths.save_version=0
prefs=bpy.context.preferences.addons['cycles'].preferences
prefs.compute_device_type='OPTIX';prefs.get_devices()
for device in prefs.devices:device.use=device.type=='OPTIX'
scene.cycles.device='GPU'
body=bpy.data.objects['Ren_Mori.Body'];rig=bpy.data.objects['Ren_Mori.Rig']
keys=body.data.shape_keys.key_blocks

def pshader(mat):return next(n for n in mat.node_tree.nodes if n.type=='BSDF_PRINCIPLED')
def material(name,color,roughness=.5,metallic=0):
    m=bpy.data.materials.new(name);m.use_nodes=True;p=pshader(m)
    p.inputs['Base Color'].default_value=(*color,1);p.inputs['Roughness'].default_value=roughness;p.inputs['Metallic'].default_value=metallic
    return m

hair=bpy.data.objects['Ren_Mori.short04'];hp=pshader(hair.data.materials[0])
hp.inputs['Roughness'].default_value=.67;hp.inputs['Specular IOR Level'].default_value=.10
nt=hair.data.materials[0].node_tree
texture=next(n for n in nt.nodes if n.type=='TEX_IMAGE')
bump=nt.nodes.new('ShaderNodeBump');bump.inputs['Strength'].default_value=.22;bump.inputs['Distance'].default_value=.0006
nt.links.new(texture.outputs['Color'],bump.inputs['Height']);nt.links.new(bump.outputs['Normal'],hp.inputs['Normal'])
scene.objects['Rim · warm edge'].data.energy=9
pshader(bpy.data.materials['Tie · muted ochre silk']).inputs['Roughness'].default_value=.62

# Add a small enamel city crest to the jacket, conformed to its posed surface.
suit=bpy.data.objects['Ren_Mori.toigo_male_suit_tie_and_jacket']
bpy.context.view_layer.update()
evaluated=suit.evaluated_get(bpy.context.evaluated_depsgraph_get())
hit,pos,normal,_=evaluated.ray_cast(Vector((.092,-1,1.30)),Vector((0,1,0)))
if hit:
    origin=pos+Vector((0,-.003,0))
    bronze=bpy.data.materials['Spectacles · brushed antique bronze']
    enamel=material('Pin · deep green enamel',(.012,.042,.035),.3,.12)
    def parent_chest(ob):
        bpy.context.view_layer.update();world=ob.matrix_world.copy()
        ob.parent=rig;ob.parent_type='BONE';ob.parent_bone='spine01'
        bpy.context.view_layer.update();ob.matrix_world=world
    bpy.ops.mesh.primitive_cylinder_add(vertices=48,radius=.0105,depth=.002,location=origin,rotation=(math.pi/2,0,0))
    pin=bpy.context.object;pin.name='City Crest · bronze bezel';pin.data.materials.append(bronze)
    bevel=pin.modifiers.new('Jewellery edge','BEVEL');bevel.width=.0007;bevel.segments=3;parent_chest(pin)
    bpy.ops.mesh.primitive_cylinder_add(vertices=48,radius=.0088,depth=.001,location=origin+Vector((0,-.0015,0)),rotation=(math.pi/2,0,0))
    pin=bpy.context.object;pin.name='City Crest · enamel';pin.data.materials.append(enamel);parent_chest(pin)
    for x,h in [(-.004,.007),(0,.011),(.004,.005)]:
        bpy.ops.mesh.primitive_cube_add(size=1,location=origin+Vector((x,-.0025,-.004+h/2)))
        bar=bpy.context.object;bar.name='City Crest · skyline';bar.dimensions=(.0025,.001,h);bar.data.materials.append(bronze)
        bpy.ops.object.transform_apply(location=False,rotation=False,scale=True);parent_chest(bar)

# Clear lenses with a restrained surface reflection; no magnification of the eyes.
lens=bpy.data.materials.new('Spectacles · clear lens coating');lens.use_nodes=True
nt=lens.node_tree;nt.nodes.clear()
out=nt.nodes.new('ShaderNodeOutputMaterial');mix=nt.nodes.new('ShaderNodeMixShader')
transparent=nt.nodes.new('ShaderNodeBsdfTransparent');surface=nt.nodes.new('ShaderNodeBsdfPrincipled')
surface.inputs['Base Color'].default_value=(.7,.86,.9,1);surface.inputs['Roughness'].default_value=.08
mix.inputs[0].default_value=.025
nt.links.new(transparent.outputs[0],mix.inputs[1]);nt.links.new(surface.outputs[0],mix.inputs[2]);nt.links.new(mix.outputs[0],out.inputs[0])
for side in ['L','R']:
    c=rig.data.bones['eye.'+side].head_local.copy();c.y-=.031;c.z-=.006
    pts=[(c.x+.0248*math.cos(i*math.tau/64),c.y+.001,c.z+.0208*math.sin(i*math.tau/64)) for i in range(64)]
    mesh=bpy.data.meshes.new('Optical lens');mesh.from_pydata(pts,[],[list(range(64))]);mesh.materials.append(lens)
    ob=bpy.data.objects.new('Spectacles.Lens.'+side,mesh);scene.collection.objects.link(ob)
    bpy.context.view_layer.update();world=ob.matrix_world.copy();ob.parent=rig;ob.parent_type='BONE';ob.parent_bone='head'
    bpy.context.view_layer.update();ob.matrix_world=world

STATES={
 'calm':{'mouthClose':.07,'mouthSmileLeft':.28,'mouthSmileRight':.28},
 'concern':{'mouthClose':.10,'browInnerUp':.85,'browDownLeft':.1,'browDownRight':.1,'mouthFrownLeft':.30,'mouthFrownRight':.30},
 'urgent':{'mouthClose':.1,'browDownLeft':.62,'browDownRight':.62,'eyeWideLeft':.24,'eyeWideRight':.24,'mouthPressLeft':.20,'mouthPressRight':.20,'mouthFrownLeft':.15,'mouthFrownRight':.15},
 'pleased':{'mouthClose':.06,'mouthSmileLeft':.72,'mouthSmileRight':.72,'cheekSquintLeft':.25,'cheekSquintRight':.25,'eyeSquintLeft':.10,'eyeSquintRight':.10,'browOuterUpLeft':.12,'browOuterUpRight':.12}
}
LABELS={'calm':'平常','concern':'心配','urgent':'危機','pleased':'喜び'}
manifest={'character':'森 蓮','romanized':'Ren Mori','department':'都市計画','fps':24,'framesPerState':96,'states':{}}

# Separate clips on one labelled timeline make inspection and export straightforward.
head=rig.pose.bones['head'];head.rotation_mode='XYZ'
spine=rig.pose.bones['spine02'];spine.rotation_mode='XYZ'
eye_bones=[rig.pose.bones['eye.'+s] for s in ['L','R']]
eye_rest={}
for bone in eye_bones:
    rest=bone.bone.matrix_local.to_quaternion()
    direction=(bone.bone.tail_local-bone.bone.head_local).normalized()
    desired=(scene.camera.location-bone.bone.head_local).normalized()
    eye_rest[bone.name]=rest.inverted()@direction.rotation_difference(desired)@rest
    bone.rotation_mode='QUATERNION';bone.rotation_quaternion=(1,0,0,0)

rig.animation_data_clear();body.data.shape_keys.animation_data_clear()
scene.timeline_markers.clear()
for index,(name,expression) in enumerate(STATES.items()):
    start=index*96+1;end=start+95
    scene.timeline_markers.new(name,frame=start)
    manifest['states'][name]={'label':LABELS[name],'start':start,'end':end,'poster':f'{name}.png','animation':f'{name}.webp','expression':expression}
    for local in range(97):
        # The final boundary is represented by the next clip's first frame.
        if local==96:continue
        frame=start+local;t=local/96*math.tau
        for key in keys:
            if key.name=='Basis':continue
            key.value=expression.get(key.name,0)
        # A quick natural blink, with the expression preserved underneath.
        blink=max(0,1-abs(local-57)/3)**1.2
        keys['eyeBlinkLeft'].value=blink*.98;keys['eyeBlinkRight'].value=blink*.98
        for key in keys:
            if key.name!='Basis':key.keyframe_insert(data_path='value',frame=frame,group='Facial expression')
        tilt={'calm':-.8,'concern':3.0,'urgent':-.8,'pleased':-2.0}[name]
        nod=(math.sin(t)*.65)+(math.sin(t*2)*.5 if name=='pleased' else 0)
        head.rotation_euler=(math.radians(nod),math.radians(tilt+math.sin(t)*.4),math.radians(math.sin(t)*.7))
        head.keyframe_insert('rotation_euler',frame=frame,group='Head · expression and idle')
        spine.rotation_euler=(math.radians(math.sin(t)*.25),0,math.radians(math.sin(t)*.12))
        spine.keyframe_insert('rotation_euler',frame=frame,group='Breathing')
for action in [rig.animation_data.action,body.data.shape_keys.animation_data.action]:
    action.name='Ren Mori · four adviser states'
    for fc in action.fcurves:
        for k in fc.keyframe_points:k.interpolation='LINEAR'
scene.frame_start=1;scene.frame_end=384;scene.frame_set(1)
scene.render.fps=24;scene.cycles.samples=128
scene.render.resolution_x=1024;scene.render.resolution_y=1024
scene['state_manifest']=json.dumps(manifest,ensure_ascii=False)

# Configure opening view and keep lighting/camera helpers out of the editing viewport.
for ob in scene.objects:
    if ob.type in {'LIGHT','CAMERA'}:ob.hide_set(True)
bpy.ops.object.select_all(action='DESELECT');body.select_set(True);bpy.context.view_layer.objects.active=body
for screen in bpy.data.screens:
    for area in screen.areas:
        if area.type=='VIEW_3D':
            area.spaces.active.region_3d.view_perspective='CAMERA'
            area.spaces.active.shading.type='MATERIAL'
scene.camera.hide_set(False)
scene.render.filepath=str(OUT/'calm.png')
bpy.ops.file.pack_all()
bpy.ops.wm.save_as_mainfile(filepath=str(ROOT/'ren-mori.blend'))
(ROOT/'states.json').write_text(json.dumps(manifest,ensure_ascii=False,indent=2),encoding='utf-8')

mode=sys.argv[sys.argv.index('--')+1] if '--' in sys.argv else 'stills'
if mode=='stills':
    for name,state in manifest['states'].items():
        scene.frame_set(state['start'])
        scene.render.filepath=str(OUT/(name+'.png'))
        bpy.ops.render.render(write_still=True)
        print('POSTER',name,flush=True)
print('FINISHED',mode,flush=True)

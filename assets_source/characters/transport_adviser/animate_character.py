"""Author four adviser reactions, then save a standalone editable model."""
import bpy,math,json,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parent
WORK=ROOT.parents[2]/'out/transport-adviser-production'
OUT=ROOT/'renders'
bpy.ops.wm.open_mainfile(filepath=str(WORK/'character-base.blend'))
bpy.context.preferences.filepaths.save_version=0
scene=bpy.context.scene;rig=bpy.data.objects['Naoto_Hayakawa.Rig'];body=bpy.data.objects['Naoto_Hayakawa.Body']
scene['eye_z']=rig.data.bones['eye.L'].head_local.z
keys=body.data.shape_keys.key_blocks
states={
 'calm':{'mouthClose':.08,'mouthSmileLeft':.28,'mouthSmileRight':.28},
 'concern':{'mouthClose':.1,'browInnerUp':.65,'mouthFrownLeft':.25,'mouthFrownRight':.25},
 'urgent':{'mouthClose':.1,'browInnerUp':.25,'browDownLeft':.4,'browDownRight':.4,'eyeWideLeft':.12,'eyeWideRight':.12,'mouthPressLeft':.15,'mouthPressRight':.15},
 'pleased':{'mouthClose':.06,'mouthSmileLeft':.70,'mouthSmileRight':.70,'cheekSquintLeft':.24,'cheekSquintRight':.24,'eyeSquintLeft':.08,'eyeSquintRight':.08}
}
manifest={'character':'早川 直人','romanized':'Naoto Hayakawa','department':'交通','fps':24,'framesPerState':96,'states':{}}
labels={'calm':'平常','concern':'心配','urgent':'緊急','pleased':'改善'}
head=rig.pose.bones['head'];head.rotation_mode='XYZ'
spine=rig.pose.bones['spine02'];spine.rotation_mode='XYZ'
for index,(name,expression) in enumerate(states.items()):
    start=index*96+1;end=start+95;scene.timeline_markers.new(name,frame=start)
    manifest['states'][name]={'label':labels[name],'start':start,'end':end,'poster':name+'.png','animation':name+'.webp','expression':expression}
    for local in range(96):
        frame=start+local;t=local/96*math.tau
        for key in keys:
            if key.name=='Basis':continue
            key.value=expression.get(key.name,0)
            if key.name in ['eyeBlinkLeft','eyeBlinkRight']:key.value=max(0,1-abs(local-59)/3)**1.2*.98
            key.keyframe_insert('value',frame=frame,group='Adviser expressions')
        tilt={'calm':-.5,'concern':1.8,'urgent':0,'pleased':-.7}[name]
        nod=math.sin(t)*.45+(math.sin(t*2)*.35 if name=='pleased' else 0)
        head.rotation_euler=(math.radians(nod),math.radians(tilt+math.sin(t)*.25),math.radians(math.sin(t)*.4))
        head.keyframe_insert('rotation_euler',frame=frame,group='Reassuring nod and idle')
        spine.rotation_euler=(math.radians(math.sin(t)*.18),0,0);spine.keyframe_insert('rotation_euler',frame=frame,group='Breathing')
for action in [rig.animation_data.action,body.data.shape_keys.animation_data.action]:
    action.name='Naoto Hayakawa · four adviser states'
    for fc in action.fcurves:
        for point in fc.keyframe_points:point.interpolation='LINEAR'
scene.frame_start=1;scene.frame_end=384;scene.render.fps=24;scene.frame_set(1)
scene['state_manifest']=json.dumps(manifest,ensure_ascii=False)
for ob in scene.objects:
    if ob.type=='LIGHT':ob.hide_set(True)
bpy.ops.object.select_all(action='DESELECT');body.select_set(True);bpy.context.view_layer.objects.active=body
for screen in bpy.data.screens:
    for area in screen.areas:
        if area.type=='VIEW_3D':area.spaces.active.region_3d.view_perspective='CAMERA'
bpy.ops.file.pack_all();bpy.ops.wm.save_as_mainfile(filepath=str(ROOT/'naoto-hayakawa.blend'))
(ROOT/'states.json').write_text(json.dumps(manifest,ensure_ascii=False,indent=2),encoding='utf-8')
print('EDITABLE DEPARTMENT ADVISER SAVED',flush=True)

"""Render portrait loops and inspection views from the self-contained .blend."""
import bpy,sys,math,json
from pathlib import Path
from mathutils import Vector
ROOT=Path(__file__).resolve().parent
WORK=ROOT.parents[2]/'out/police-adviser-production'
OUT=ROOT/'renders'
mode=sys.argv[sys.argv.index('--')+1] if '--' in sys.argv else 'loops'
bpy.ops.wm.open_mainfile(filepath=str(ROOT/'reina-saeki.blend'))
scene=bpy.context.scene
prefs=bpy.context.preferences.addons['cycles'].preferences
prefs.compute_device_type='OPTIX';prefs.get_devices()
for device in prefs.devices:device.use=device.type=='OPTIX'
scene.cycles.device='GPU'
scene.render.use_persistent_data=True
manifest=json.loads((ROOT/'states.json').read_text(encoding='utf-8'))
camera=scene.camera
def aim(point):camera.rotation_euler=(Vector(point)-camera.location).to_track_quat('-Z','Y').to_euler()
if mode in ['loops','check']:
    eye_z=bpy.data.objects['Reina_Saeki.Rig'].data.bones['eye.L'].head_local.z
    aim((0,-.04,eye_z-.085));camera.data.ortho_scale=.50
    scene.render.resolution_x=384;scene.render.resolution_y=384;scene.cycles.samples=48
    directory=WORK/'frames';directory.mkdir(exist_ok=True)
    frame_list=[1,58,97,193,289] if mode=='check' else range(1,385)
    for frame in frame_list:
        target=directory/f'{frame:04d}.png'
        scene.frame_set(frame);scene.render.filepath=str(target)
        bpy.ops.render.render(write_still=True)
        print('FRAME',frame,flush=True)
elif mode=='stills':
    eye_z=scene['eye_z'];aim((0,-.04,eye_z-.085));camera.data.ortho_scale=.50
    scene.cycles.samples=128;scene.render.resolution_x=1024;scene.render.resolution_y=1024
    for name,state in manifest['states'].items():
        scene.frame_set(state['start']);scene.render.filepath=str(OUT/(name+'.png'))
        bpy.ops.render.render(write_still=True)
elif mode in ['views','full-body']:
    scene.frame_set(1);scene.cycles.samples=128
    scene.render.resolution_x=1024;scene.render.resolution_y=1024
    eye_z=scene['eye_z'];center=Vector((0,-.035,eye_z-.085))
    for name,angle in ([] if mode=='full-body' else [('front',0),('profile',90),('back',180)]):
        a=math.radians(angle);camera.location=(1.5*math.sin(a),-1.5*math.cos(a),eye_z+.015)
        aim(center);camera.data.ortho_scale=.50
        scene.render.filepath=str(OUT/(name+'.png'));bpy.ops.render.render(write_still=True)
    camera.location=(.8,-3.2,.9);aim((0,0,.77));camera.data.ortho_scale=1.70
    scene.render.resolution_x=768;scene.render.resolution_y=1024
    scene.render.filepath=str(OUT/'full-body.png');bpy.ops.render.render(write_still=True)
print('DELIVERY RENDER DONE',mode,flush=True)

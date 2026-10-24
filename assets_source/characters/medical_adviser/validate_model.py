"""Reopen the packaged model in Blender without MPFB and check its dependencies."""
import bpy,json
from pathlib import Path
ROOT=Path(__file__).resolve().parent
bpy.ops.wm.open_mainfile(filepath=str(ROOT/'aoi-tachibana.blend'))
body=bpy.data.objects['Aoi_Tachibana.Body'];rig=bpy.data.objects['Aoi_Tachibana.Rig']
report={'bones':len(rig.data.bones),'facialKeys':len(body.data.shape_keys.key_blocks)-1,
 'frames':[bpy.context.scene.frame_start,bpy.context.scene.frame_end],'fps':bpy.context.scene.render.fps,
 'markers':{m.name:m.frame for m in bpy.context.scene.timeline_markers},
 'packedTextures':[i.name for i in bpy.data.images if i.packed_file],
 'missingTextures':[i.name for i in bpy.data.images if i.source=='FILE' and not i.packed_file],
 'missingDriverTargets':[],'clinicalProps':[o.name for o in bpy.data.objects if o.name.startswith(('Stethoscope.','Clinical ID','Clinical scrub'))]}
for ob in bpy.data.objects:
    if ob.type=='MESH' and ob.data.shape_keys and ob.data.shape_keys.animation_data:
        for fc in ob.data.shape_keys.animation_data.drivers:
            for variable in fc.driver.variables:
                for target in variable.targets:
                    if not target.id:report['missingDriverTargets'].append(ob.name)
assert report['bones']==163 and report['facialKeys']==52
assert report['frames']==[1,384] and report['fps']==24
assert not report['missingTextures'] and not report['missingDriverTargets']
assert len(report['clinicalProps'])>=8
(ROOT/'model-validation.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps(report,ensure_ascii=False))

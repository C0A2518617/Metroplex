"""Select a portable occupancy/light variant without rebuilding the geometry."""
from pathlib import Path
import argparse, json
import bpy
from appearance import set_appearance

HERE=Path(__file__).resolve().parent
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--crowd',type=float,default=100,help='0..200 percent, nearest authored 25-percent texture')
parser.add_argument('--lights',choices=('on','off'),default='on')
parser.add_argument('--interior',choices=('on','off'),default='on')
parser.add_argument('--display',choices=('on','off'),default='on')
parser.add_argument('--output',type=Path,required=True,help='Directory for configured GLBs, Blend and manifest')
args=parser.parse_args()
if not 0<=args.crowd<=200:parser.error('--crowd must be in 0..200')
args.output=args.output.resolve()
if args.output==HERE:parser.error('Choose a variant directory, not the original asset directory')
args.output.mkdir(parents=True,exist_ok=True)
bpy.ops.wm.open_mainfile(filepath=str(HERE/'mtpx_1326_car01.blend'))
bpy.context.preferences.filepaths.save_version=0
step=set_appearance(args.crowd,args.lights=='on',args.interior=='on',args.display=='on')
for lod in range(3):
    bpy.ops.object.select_all(action='DESELECT')
    ob=bpy.data.objects[f'MTPX_1326_Car01_LOD{lod}'];ob.hide_set(False);ob.select_set(True)
    bpy.context.view_layer.objects.active=ob
    bpy.ops.export_scene.gltf(filepath=str(args.output/f'mtpx_1326_car01_lod{lod}.glb'),
                            export_format='GLB',use_selection=True,export_yup=True,export_materials='EXPORT')
    ob.hide_set(lod!=0)
bpy.ops.wm.save_as_mainfile(filepath=str(args.output/'mtpx_1326_car01.blend'))
(args.output/'appearance.json').write_text(json.dumps({'crowd_percent':args.crowd,'texture_step':step,
    'lights':args.lights,'interior':args.interior,'display':args.display,
    'lod2':'Opaque distance proxy; passenger silhouettes intentionally omitted.'},indent=2),encoding='utf-8')
print('CONFIGURED',args.output)

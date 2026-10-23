"""Grocery revision3 operational review using real exported production meshes.
No Git/Library upload. CPU images do not validate native DX12 lighting.
"""
import argparse
import hashlib
import json
import math
import re
from pathlib import Path
import shutil
import subprocess
import sys
sys.path.insert(0, str(Path(__file__).resolve().parent))
from review_grocery import ROOT, CPU_BASIS, prepare_textures, source_identity as base_identity
from grocery_material_contract import decode_texture_index, review_uv

STATES = {'day-open':(12.,1),'night-open':(19.5,1),'closing':(20.25,2),'closed':(1.,0)}

def source_identity():
    result=base_identity()
    for relative in ('scripts/review_grocery_operations.py','shaders/retail_operations.h','engine/assets/grocery_operations.h','tools/grocery_operations_review.cpp','cmake/MetroplexShaders.cmake'):
        p=ROOT/relative
        if not p.exists(): raise RuntimeError(f'Missing operational contract: {p}')
        result[relative]=hashlib.sha256(p.read_bytes()).hexdigest()
    return result

def retail_role(row):
    profile,asset=int(row[7]),int(row[11])
    return (profile>>23)&7 if asset&(1<<31) and profile>>28==1 else None

def row_state(row,hour):
    schedule=(int(row[7])>>26)&3
    opened,closed,duration={0:(480,1200,30),1:(1200,120,30)}.get(schedule,(0,0,0))
    if opened==closed: return 0
    if not math.isfinite(hour): return 0
    h=hour%24
    if h>=24: h=23.9999980926513671875
    def within(start,end):
        if start==end: return False
        return start<=h<end if start<end else h>=start or h<end
    return 1 if within(opened/60,closed/60) else 2 if within(closed/60,((closed+duration)%1440)/60) else 0

def visible_role(row,hour):
    state=row_state(row,hour)
    role=retail_role(row)
    return role not in (1,2,3,4) or (role==1 and state==1) or (role==2 and state in (1,2)) or (role==3 and state==0) or (role==4 and state in (0,2))

def emission_factor(role,state):
    if role==6: return 1. if state==0 else 0.
    if role==7: return 1. if state==1 else 0.
    return {0:0.,1:1.,2:.5}[state]

def sign_wash_intensity_scale():
    header=(ROOT/'shaders/retail_operations.h').read_text()
    values=re.findall(r'^\s*#define\s+RETAIL_SIGN_WASH_INTENSITY_SCALE\s+([0-9]+(?:\.[0-9]*)?|\.[0-9]+)\s*$',header,re.MULTILINE)
    if len(values)!=1: raise ValueError('Missing or ambiguous shared sign-wash scalar')
    value=float(values[0])
    if not 0<=value<=1: raise ValueError('Sign-wash scalar outside supported range')
    return value


def add_fixture_lights(bpy,rows,state,night):
    # Positions supplied by the geometry author; each must be backed by actual
    # emissive production vertices. These small local lights approximate native
    # fixture irradiance, never substitute an unbounded entrance floodlight.
    from mathutils import Vector
    fixtures=[
        ('produce-left',7,(-1.60,2.4175,2.40),(-1.1,.45,2.54),26,.36),
        ('produce-right',7,(1.10,2.4175,2.40),(1.1,.45,2.54),26,.36),
        ('ceiling-left',5,(-.92,2.645,-.25),(-.92,.5,-.25),18,.18),
        ('ceiling-right',7,(.72,2.645,-.25),(.72,.5,-.25),18,.18),
        ('shelf',5,(-1.17,2.595,-1.91),(-1.17,1.,-1.75),12,.68),
        ('sign-left',7,(-.82,3.0975,1.81),(-.25,2.92,1.67),7,.19),
        ('sign-right',7,(.32,3.0975,1.81),(-.25,2.92,1.67),7,.19),
        ('security',6,(.45,2.325,-2.195),(.45,.2,-2.8),3,.16)]
    sign_scale=sign_wash_intensity_scale()
    lights=[]
    for name,role,position,target,watts,size in fixtures:
        factor=emission_factor(role,state)
        if not night or factor==0: continue
        matching=[r for r in rows if retail_role(r)==role and ((int(r[8])>>16)&255)>0
            and all(abs(float(r[i])-position[i]) < (size*.6+.04 if i==0 else .065) for i in range(3))]
        if not matching: continue # Far may omit tiny lenses; never invent them.
        center=[(min(float(r[i]) for r in matching)+max(float(r[i]) for r in matching))*.5 for i in range(3)]
        data=bpy.data.lights.new('Actual fixture approximation '+name,'AREA')
        data.energy=watts*factor*(sign_scale if name.startswith('sign-') else 1.0);data.size=size;data.color=(1.,.82,.62)
        data.shape='DISK' if name.startswith('ceiling-') else 'RECTANGLE'
        if data.shape=='RECTANGLE': data.size_y=.10 if name=='shelf' else .055 if name.startswith('produce-') else .05
        light=bpy.data.objects.new(data.name,data);bpy.context.collection.objects.link(light)
        light.location=(center[0],center[2],center[1]-.012)
        destination=Vector((target[0],target[2],target[1]))
        light.rotation_euler=(destination-light.location).to_track_quat('-Z','Y').to_euler()
        lights.append(light)
    return lights


def render(args):
    import bpy
    from mathutils import Vector
    from bpy_extras.object_utils import world_to_camera_view
    import math
    out = args.output.resolve()
    bpy.ops.object.select_all(action='SELECT')
    bpy.ops.object.delete(use_global=False)
    scene = bpy.context.scene
    scene.render.engine = 'CYCLES'
    scene.cycles.device = 'CPU'
    scene.cycles.samples = args.samples
    scene.cycles.use_adaptive_sampling = True
    scene.cycles.adaptive_min_samples = 4
    scene.cycles.adaptive_threshold = .03
    scene.cycles.seed = 44
    scene.cycles.use_denoising = False  # Distribution Blender may omit OpenImageDenoise.
    scene.render.resolution_x = 1000
    scene.render.resolution_y = 1000
    scene.render.resolution_percentage = 100
    scene.world.use_nodes = True
    bg = scene.world.node_tree.nodes.get('Background')
    bg.inputs['Color'].default_value = (.65, .72, .80, 1)
    scene.view_settings.view_transform = 'Standard'
    scene.view_settings.exposure = 0
    sun_data = bpy.data.lights.new('Sun', 'SUN')
    sun = bpy.data.objects.new('Sun', sun_data)
    bpy.context.collection.objects.link(sun)
    sun.rotation_euler = (.45, -.55, -.65)
    fill_data = bpy.data.lights.new('Fill', 'AREA')
    fill_data.size = 14
    fill = bpy.data.objects.new('Fill', fill_data)
    bpy.context.collection.objects.link(fill)
    fill.location = (0, 14, 12)
    fill.rotation_euler = (Vector((0, 0, 4)) - fill.location).to_track_quat('-Z', 'Y').to_euler()
    bpy.ops.mesh.primitive_plane_add(size=200, location=(0, 0, -.02))
    ground = bpy.context.object
    mat = bpy.data.materials.new('Ground')
    mat.diffuse_color = (.24, .27, .26, 1)
    ground.data.materials.append(mat)
    cam_data = bpy.data.cameras.new('Camera')
    cam = bpy.data.objects.new('Camera', cam_data)
    bpy.context.collection.objects.link(cam)
    scene.camera = cam
    materials = {}
    records = []
    capture_sources = source_identity()
    capture_textures = json.loads((out / "texture-evidence.json").read_text())
    for slot in args.slots:
        metric_path = out / f'grocery-{slot}-metrics.txt'
        metric = dict(line.split('=', 1) for line in metric_path.read_text().splitlines() if '=' in line)
        with (out / f'grocery-{slot}-near.mesh').open() as probe:
            count, _ = map(int, probe.readline().split())
            points = [list(map(float, probe.readline().split()[:3])) for _ in range(count)]
        if args.comparison:
            with (out / f'grocery-{slot}-revision2.mesh').open() as probe:
                count, _ = map(int, probe.readline().split())
                points += [list(map(float, probe.readline().split()[:3])) for _ in range(count)]
        maximum = max(p[1] for p in points)
        width = max(p[0] for p in points) - min(p[0] for p in points)
        depth = max(p[2] for p in points) - min(p[2] for p in points)
        height = maximum * .5
        span = max(width, depth, maximum) * 1.45
        views = args.views + ([p.stem.removeprefix(f'grocery-{slot}-') for p in sorted(out.glob(f'grocery-{slot}-palette-*.mesh'))] if args.palettes else [])
        for view in views:
            state_name, camera_view = view.split(':')
            hour, state = STATES[state_name]
            night = state_name != 'day-open'
            layer = 'revision2' if args.legacy else camera_view if camera_view in ('far','compact') else 'near'
            with (out / f'grocery-{slot}-{layer}.mesh').open() as stream:
                n, k = map(int, stream.readline().split())
                rows = [stream.readline().split() for _ in range(n)]
                indices = list(map(int, stream.read().split()))
            assert len(indices) == k
            encoded_rows=[r for r in rows if retail_role(r) is not None]
            if args.legacy and encoded_rows: raise ValueError('Revision2 must not acquire operational metadata')
            if not args.legacy and (not encoded_rows or int(metric['revision'])!=getattr(args,'expected_revision',3)): raise ValueError('Need production revision3 metadata')
            if any((int(r[7])>>26)&3 for r in encoded_rows): raise ValueError('ID8 capture expects its authored schedule0')
            source_triangle_count = k // 3
            indices = [j for i in range(0,k,3) if visible_role(rows[indices[i]],hour) for j in indices[i:i+3]]
            k = len(indices)
            mesh = bpy.data.meshes.new(f'grocery-{slot}-{layer}')
            # Native +Z facade UVs already follow the left-handed production view.
            # Exchange Y/Z without mirroring X; reverse triangle winding because
            # this basis change has determinant -1. Production UVs stay untouched.
            mesh.from_pydata([(float(r[0]), float(r[2]), float(r[1])) for r in rows], [], [(indices[i], indices[i+2], indices[i+1]) for i in range(0, k, 3)])
            mesh.update()
            obj = bpy.data.objects.new(mesh.name, mesh)
            bpy.context.collection.objects.link(obj)
            uv = mesh.uv_layers.new(name='Production UV')
            for loop in mesh.loops:
                r = rows[loop.vertex_index]
                u, v = review_uv(float(r[9]), float(r[10]), int(r[8]), int(r[11]), night)
                uv.data[loop.index].uv = (u, 1 - v)
            slots = {}
            for poly in mesh.polygons:
                r = rows[poly.vertices[0]]
                color = tuple(float(c) for c in r[3:7])
                flags, asset = int(r[8]), int(r[11])
                tex_id = decode_texture_index(flags, asset)
                role = retail_role(r)
                factor = emission_factor(role,row_state(r,hour)) if role is not None else 1.0
                key = (color, flags, asset, night, factor)
                if key not in materials:
                    m = bpy.data.materials.new(str(key))
                    m.use_nodes = True
                    bs = m.node_tree.nodes.get('Principled BSDF')
                    bs.inputs['Base Color'].default_value = color
                    bs.inputs['Roughness'].default_value = ((flags >> 8) & 255) / 255
                    if tex_id:
                        path = out / 'textures' / f'{tex_id}.png'
                        if not path.is_file():
                            raise RuntimeError(f'Missing production texture slice {tex_id}')
                        tex = m.node_tree.nodes.new('ShaderNodeTexImage')
                        tex.image = bpy.data.images.load(str(path), check_existing=True)
                        mul = m.node_tree.nodes.new('ShaderNodeMixRGB')
                        mul.blend_type = 'MULTIPLY'
                        mul.inputs[0].default_value = 1
                        mul.inputs[2].default_value = color
                        m.node_tree.links.new(tex.outputs['Color'], mul.inputs[1])
                        m.node_tree.links.new(mul.outputs[0], bs.inputs['Base Color'])
                    if asset & 0x40000080 == 0x40000080:
                        # Match native straight-alpha pane coverage; transparent
                        # shader mixing avoids pretending opaque panes transmit.
                        transparent = m.node_tree.nodes.new('ShaderNodeBsdfTransparent')
                        mix = m.node_tree.nodes.new('ShaderNodeMixShader')
                        mix.inputs[0].default_value = color[3]
                        m.node_tree.links.new(transparent.outputs[0], mix.inputs[1])
                        m.node_tree.links.new(bs.outputs[0], mix.inputs[2])
                        m.node_tree.links.new(mix.outputs[0], m.node_tree.nodes.get('Material Output').inputs['Surface'])
                    emission = ((flags >> 16) & 255) / 255
                    if night and emission > .05:
                        if tex_id == 145 or (role == 7 and tex_id):
                            m.node_tree.links.new(mul.outputs[0], bs.inputs['Emission Color'])
                        else:
                            bs.inputs['Emission Color'].default_value = (1, .78, .42, 1)
                        bs.inputs['Emission Strength'].default_value = 3 * emission * factor
                    materials[key] = m
                if key not in slots:
                    slots[key] = len(mesh.materials)
                    mesh.materials.append(materials[key])
                poly.material_index = slots[key]
            fixture_lights = add_fixture_lights(bpy, rows, state, night) if not args.legacy else []
            entrance_z = 1.55
            cameras = {
                'front': (0, span * 1.8, height), 'rear': (0, -span * 1.8, height),
                'left': (-span * 1.8, 0, height), 'right': (span * 1.8, 0, height),
                'entry': (.35, entrance_z+7.65, 1.65),
                'other-oblique': (-span * .9, span * 1.35, height + span * .65),
                'roof': (0, -.001, span * 2), 'street': (4.2, 7.2, 1.65),
            }
            cam.location = cameras.get(camera_view, (span * .9, span * 1.35, height + span * .65))
            target = Vector((-.25, entrance_z-.55, 1.5)) if camera_view == 'entry' else Vector((0, 0, 0 if camera_view == 'roof' else height))
            cam.rotation_euler = (target - cam.location).to_track_quat('-Z', 'Y').to_euler()
            cam_data.type = 'PERSP' if camera_view in ('street', 'entry') else 'ORTHO'
            cam_data.lens = 45
            cam_data.ortho_scale = span if camera_view in ('three-quarter', 'other-oblique', 'compact', 'far', 'night') else max(width, depth) * 1.2 if camera_view == 'roof' else max(maximum, width, depth) * 1.16
            bg.inputs['Strength'].default_value = .15 if night else .65
            sun_data.energy = .04 if night else 2.2
            fill_data.energy = 180 if night else 1600
            suffix = '-before' if args.legacy else '-comparison' if args.comparison else ''
            scene.render.filepath = str(out / f'grocery-{slot}-{state_name}-{camera_view}{suffix}-cpu.png')
            bpy.ops.render.render(write_still=True)
            # Bounds come from this exact production mesh and its capture camera.
            # Only the overview layout crops around them; evidence frames stay intact.
            projected = [world_to_camera_view(scene, cam, obj.matrix_world @ vertex.co) for vertex in mesh.vertices]
            model_bounds = [max(0, math.floor(min(v.x for v in projected) * scene.render.resolution_x)),
                max(0, math.floor((1 - max(v.y for v in projected)) * scene.render.resolution_y)),
                min(scene.render.resolution_x, math.ceil(max(v.x for v in projected) * scene.render.resolution_x)),
                min(scene.render.resolution_y, math.ceil((1 - min(v.y for v in projected)) * scene.render.resolution_y))]
            records.append({'source_sha256': capture_sources, 'texture_identity': capture_textures, 'slot': slot, 'view': view, 'binding_seed': int(metric['preview_seed']), 'appearance': 'legacy runtime seed styling' if args.legacy else layer.removeprefix('palette-') if layer.startswith('palette-') else metric['appearance'], 'mesh_scope': 'legacy runtime body and architectural lot on preserved old reservation' if args.legacy else 'palette body only' if layer.startswith('palette-') else metric.get('mesh_scope', 'production body and authored lot; shared props Near/Compact only'), 'revision': 2 if args.legacy else getattr(args,'expected_revision',3), 'hour':hour, 'sign_wash_intensity_scale':sign_wash_intensity_scale(), 'operational_state':state, 'source_triangles':source_triangle_count, 'visible_triangles':k//3, 'visible_role_triangles':{str(role):sum(1 for i in range(0,k,3) if retail_role(rows[indices[i]])==role) for role in [None,0,1,2,3,4,5,6,7]}, 'fixture_lights':[{ 'name':light.name,'location':list(light.location),'watts':light.data.energy,'shape':light.data.shape,'width':light.data.size,'depth':light.data.size_y if light.data.shape=='RECTANGLE' else light.data.size} for light in fixture_lights], 'mesh': f'grocery-{slot}-{layer}.mesh',
                'render_file': Path(scene.render.filepath).name, 'mesh_sha256': hashlib.sha256((out / f'grocery-{slot}-{layer}.mesh').read_bytes()).hexdigest(),
                'coordinate_adapter': CPU_BASIS, 'model_pixel_bounds': model_bounds, 'camera_position': list(cam.location),
                'native_camera_position': [cam.location.x, cam.location.z, cam.location.y], 'camera_target': list(target),
                'projection': cam_data.type, 'ortho_scale': cam_data.ortho_scale,
                'resolution': [scene.render.resolution_x, scene.render.resolution_y],
                'samples': args.samples, 'adaptive_sampling': True, 'adaptive_min_samples': 4, 'adaptive_threshold': .03, 'cycles_seed': 44, 'night': night,
                'sun_energy': sun_data.energy, 'world_strength': bg.inputs['Strength'].default_value,
                'renderer': 'Blender '+bpy.app.version_string+' Cycles CPU',
                'limitation': 'Actual production geometry/UV/texture slices; CPU material/lighting approximation with discrete day/night interior tiles, operational role/schedule decoded from production metadata; bounded CPU fixture approximation, no Windows DX12 or GPU timing verification'})
            for light in fixture_lights:
                bpy.data.objects.remove(light,do_unlink=True)
            bpy.data.objects.remove(obj, do_unlink=True)
            bpy.data.meshes.remove(mesh)

    evidence = out / ('render-evidence-before.json' if args.legacy else 'render-evidence.json')
    # A correction can recapture one building or view without losing the other
    # final records. Archive validation still rejects every stale mesh digest.
    retained = json.loads(evidence.read_text()) if evidence.exists() else []
    merged = {(r['slot'], r['view']): r for r in retained}
    merged.update({(r['slot'], r['view']): r for r in records})
    evidence.write_text(json.dumps(list(merged.values()), indent=2))

def archive_results(args):
    from PIL import Image, ImageOps, ImageDraw, ImageFont
    out=args.output; dest=args.archive;dest.mkdir(parents=True,exist_ok=True)
    current=json.loads((out/'render-evidence.json').read_text())
    before=json.loads((out/'render-evidence-before.json').read_text())
    if len(current)!=16 or len(before)!=4: raise ValueError('Require 16 current and4 archived revision2 frames')
    identity=source_identity();textures=json.loads((out/'texture-evidence.json').read_text())
    for index,t in textures.items():
        source=ROOT/'assets_source/textures/buildings'/t['source']
        if hashlib.sha256(source.read_bytes()).hexdigest()!=t['source_sha256'] or hashlib.sha256((out/'textures'/f'{index}.png').read_bytes()).hexdigest()!=t['render_png_sha256']:
            raise ValueError('Changed source/render texture')
    cameras={}
    manifest=[]
    for r in current+before:
        if r['source_sha256']!=identity or r['texture_identity']!=textures or r['samples']!=32: raise ValueError('Stale/nonfinal capture')
        if hashlib.sha256((out/r['mesh']).read_bytes()).hexdigest()!=r['mesh_sha256']: raise ValueError('Changed mesh')
        view=r['view'].split(':')[1]
        camera={k:r[k] for k in ('camera_position','camera_target','projection','ortho_scale','resolution')}
        if view in cameras and camera!=cameras[view]: raise ValueError('Unmatched comparison camera')
        cameras[view]=camera
        src=out/r['render_file'];dst=dest/src.with_suffix('.jpg').name
        with Image.open(src) as im: im.convert('RGB').save(dst,quality=94,subsampling=0)
        manifest.append({'file':dst.name,'sha256':hashlib.sha256(dst.read_bytes()).hexdigest(),'png_sha256':hashlib.sha256(src.read_bytes()).hexdigest(),'mesh_sha256':r['mesh_sha256']})
    font=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf',22)
    lookup={r['view']:r for r in current}
    sheet=Image.new('RGB',(1600,1740),'#e6e9e7');draw=ImageDraw.Draw(sheet)
    draw.text((15,12),'ID8 revision3 / production meshes / Cycles CPU (not DX12)',fill='#182322',font=font)
    for i,(state,(hour,_)) in enumerate(STATES.items()):
        col,row=i%2,i//2;r=lookup[state+':entry']
        with Image.open(out/r['render_file']) as im: sheet.paste(ImageOps.contain(im.convert('RGB'),(800,800)),(col*800,60+row*840))
        draw.text((col*800+18,863+row*840),f'{state} / {int(hour):02d}:{round((hour%1)*60):02d} / entry',fill='#182322',font=font)
    sheet.save(dest/'grocery-operations-overview.jpg',quality=94,subsampling=0)
    for frames,label in ((current,'current'),(before,'revision2')):
        contact=Image.new('RGB',(1600,((len(frames)+3)//4)*440),'#e6e9e7');d=ImageDraw.Draw(contact)
        for i,r in enumerate(frames):
            with Image.open(out/r['render_file']) as im: contact.paste(ImageOps.contain(im.convert('RGB'),(400,400)),((i%4)*400,(i//4)*440))
            d.text(((i%4)*400+8,(i//4)*440+406),r['view']+' / CPU',fill='#182322',font=font)
        contact.save(dest/f'grocery-operations-{label}-contact.jpg',quality=94,subsampling=0)
    for name in ('render-evidence.json','render-evidence-before.json','texture-evidence.json','grocery-8-metrics.txt','validation.log'): shutil.copy2(out/name,dest/name)
    (dest/'archive-manifest.json').write_text(json.dumps({'sources':identity,'images':manifest,'scope':'CPU material/light approximation, not Windows/DX12'},indent=2))


def main():
    argv=sys.argv[sys.argv.index('--')+1:] if '--' in sys.argv else sys.argv[1:]
    p=argparse.ArgumentParser()
    p.add_argument('--output',type=Path,default=ROOT/'out/visual-reviews/grocery-operations')
    p.add_argument('--archive',type=Path,default=ROOT/'out/visual_review/legacy/grocery-operations-2026-10-11')
    p.add_argument('--samples',type=int,default=32);p.add_argument('--threads',type=int,default=2)
    p.add_argument('--blender',action='store_true');p.add_argument('--before',dest='legacy',action='store_true')
    p.add_argument('--archive-only',action='store_true')
    p.add_argument('--views',nargs='+');a=p.parse_args(argv)
    a.output=a.output.resolve();a.output.mkdir(parents=True,exist_ok=True)
    a.slots=[8];a.palettes=False;a.comparison=True
    if a.views is None:
        a.views=[state+':'+view for state in (('day-open','night-open') if a.legacy else STATES) for view in (('entry','three-quarter') if a.legacy else ('entry','three-quarter','far'))]
        if not a.legacy: a.views += ['night-open:rear','closed:rear','closing:compact','closed:compact']
    if a.archive_only: archive_results(a);return
    if a.blender: render(a);return
    prepare_textures(a.output)
    command=[shutil.which('blender') or 'blender','-b','-t',str(a.threads),'--python-exit-code','1','--python',str(Path(__file__).resolve()),'--','--blender','--output',str(a.output),'--samples',str(a.samples),'--views',*a.views]
    if a.legacy: command.append('--before')
    with (a.output/('cycles-before.log' if a.legacy else 'cycles-operations.log')).open('w') as log: subprocess.run(command,stdout=log,stderr=subprocess.STDOUT,check=True)

if __name__=='__main__':main()

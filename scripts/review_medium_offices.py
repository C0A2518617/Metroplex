"""Render the actual medium-office meshes with verified production textures.

python3 scripts/review_medium_offices.py --views three-quarter front rear
The Blender and DX12 images are separate evidence, not interchangeable.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]


def options():
    args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else sys.argv[1:]
    p = argparse.ArgumentParser()
    p.add_argument('--output', type=Path, default=ROOT / 'out/visual-reviews/medium-offices')
    p.add_argument('--views', nargs='+', default=['front', 'three-quarter', 'rear', 'left', 'right', 'roof', 'street', 'night-front', 'night-three-quarter', 'night-rear', 'night-left', 'night-right', 'night-roof', 'night-street', 'compact', 'far'])
    p.add_argument('--samples', type=int, default=32)
    p.add_argument('--threads', type=int, default=8)
    p.add_argument('--slots', type=int, nargs='+', default=[25,26,27,42,51,52,54,70,71])
    p.add_argument('--blender', action='store_true')
    p.add_argument('--archive', type=Path, help='Destination for compact JPEG review evidence')
    p.add_argument('--archive-only', action='store_true', help='Package finished render evidence without rendering')
    p.add_argument('--palettes', action='store_true', help='Also render each authored palette at the shared oblique camera (body only)')
    p.add_argument('--reuse-exports', action='store_true')
    p.add_argument('--before', dest='legacy', action='store_true', help='Render archived revision 1 meshes')
    p.add_argument('--comparison', action='store_true', help='Fit the same camera to both old and new bounds')
    return p.parse_args(args)


def prepare_textures(out):
    from PIL import Image
    # GPU slices follow manifest order, independently of the public texture ID.
    textures = [line.split('|')[3] for line in (ROOT / 'assets_source/textures/buildings/textures.manifest').read_text(encoding='utf-8').splitlines() if line.startswith('texture|')]
    used = set()
    for path in out.glob('office-*.mesh'):
        with path.open() as stream:
            count, _ = map(int, stream.readline().split())
            for _ in range(count):
                used.add((int(stream.readline().split()[8]) >> 24) & 127)
    (out / 'textures').mkdir(exist_ok=True)
    for index in sorted(used - {0}):
        source = ROOT / 'assets_source/textures/buildings' / textures[index - 1]
        if source.read_bytes().startswith(b'version https://git-lfs'):
            raise RuntimeError(f'Texture is an LFS pointer: {source}')
        with Image.open(source) as im:
            im.save(out / 'textures' / f'{index}.png')
    (out / 'texture-evidence.json').write_text(json.dumps({str(i): {'source': textures[i - 1], 'source_sha256': hashlib.sha256((ROOT / 'assets_source/textures/buildings' / textures[i - 1]).read_bytes()).hexdigest(), 'render_png_sha256': hashlib.sha256((out / 'textures' / f'{i}.png').read_bytes()).hexdigest()} for i in sorted(used - {0})}, indent=2), encoding='utf-8')


def render(args):
    import bpy
    from mathutils import Vector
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
    for slot in args.slots:
        metric_path = out / f'office-{slot}-metrics.txt'
        metric = dict(line.split('=', 1) for line in metric_path.read_text().splitlines() if '=' in line)
        with (out / f'office-{slot}-near.mesh').open() as probe:
            count, _ = map(int, probe.readline().split())
            points = [list(map(float, probe.readline().split()[:3])) for _ in range(count)]
        if args.comparison:
            with (out / f'office-{slot}-before.mesh').open() as probe:
                count, _ = map(int, probe.readline().split())
                points += [list(map(float, probe.readline().split()[:3])) for _ in range(count)]
        maximum = max(p[1] for p in points)
        width = max(p[0] for p in points) - min(p[0] for p in points)
        depth = max(p[2] for p in points) - min(p[2] for p in points)
        height = maximum * .5
        span = max(width, depth, maximum) * 1.45
        views = args.views + ([p.stem.removeprefix(f'office-{slot}-') for p in sorted(out.glob(f'office-{slot}-palette-*.mesh'))] if args.palettes else [])
        for view in views:
            night = view == 'night' or view.startswith('night-')
            camera_view = view.removeprefix('night-')
            layer = 'before' if args.legacy else view if view in ('compact', 'far') or view.startswith('palette-') else 'near'
            with (out / f'office-{slot}-{layer}.mesh').open() as stream:
                n, k = map(int, stream.readline().split())
                rows = [stream.readline().split() for _ in range(n)]
                indices = list(map(int, stream.read().split()))
            assert len(indices) == k
            mesh = bpy.data.meshes.new(f'office-{slot}-{layer}')
            # Y/Z exchange and X reversal together preserve orientation.
            mesh.from_pydata([(-float(r[0]), float(r[2]), float(r[1])) for r in rows], [], [tuple(indices[i:i + 3]) for i in range(0, k, 3)])
            mesh.update()
            obj = bpy.data.objects.new(mesh.name, mesh)
            bpy.context.collection.objects.link(obj)
            uv = mesh.uv_layers.new(name='Production UV')
            for loop in mesh.loops:
                r = rows[loop.vertex_index]
                uv.data[loop.index].uv = (float(r[9]), 1 - float(r[10]))
            slots = {}
            for poly in mesh.polygons:
                r = rows[poly.vertices[0]]
                color = tuple(float(c) for c in r[3:7])
                flags, asset = int(r[8]), int(r[11])
                tex_id = (flags >> 24) & 127
                key = (color, flags, asset, night)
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
                        bs.inputs['Emission Color'].default_value = (1, .78, .42, 1)
                        bs.inputs['Emission Strength'].default_value = 3 * emission
                    materials[key] = m
                if key not in slots:
                    slots[key] = len(mesh.materials)
                    mesh.materials.append(materials[key])
                poly.material_index = slots[key]
            cameras = {
                'front': (0, span * 1.8, height), 'rear': (0, -span * 1.8, height),
                'left': (span * 1.8, 0, height), 'right': (-span * 1.8, 0, height),
                'roof': (0, -.001, span * 2), 'street': (span * .25, span * 1.8, 1.65),
            }
            cam.location = cameras.get(camera_view, (span * .9, span * 1.35, height + span * .65))
            target = Vector((0, 0, 0 if camera_view == 'roof' else height))
            cam.rotation_euler = (target - cam.location).to_track_quat('-Z', 'Y').to_euler()
            cam_data.type = 'PERSP' if camera_view == 'street' else 'ORTHO'
            cam_data.lens = 45
            cam_data.ortho_scale = span if camera_view in ('three-quarter', 'compact', 'far', 'night') or view.startswith('palette-') else max(width, depth) * 1.2 if camera_view == 'roof' else max(maximum, width, depth) * 1.16
            bg.inputs['Strength'].default_value = .15 if night else .65
            sun_data.energy = .04 if night else 2.2
            fill_data.energy = 180 if night else 1600
            suffix = '-before' if args.legacy else '-comparison' if args.comparison else ''
            scene.render.filepath = str(out / f'office-{slot}-{view}{suffix}-cpu.png')
            bpy.ops.render.render(write_still=True)
            records.append({'slot': slot, 'view': view, 'binding_seed': int(metric['preview_seed']), 'appearance': 'legacy runtime seed styling' if args.legacy else layer.removeprefix('palette-') if layer.startswith('palette-') else metric['appearance'], 'mesh_scope': 'legacy runtime body and architectural lot on preserved old reservation' if args.legacy else 'palette body only' if layer.startswith('palette-') else metric.get('mesh_scope', 'production body and authored lot; shared props Near/Compact only'), 'revision': 1 if args.legacy else 2, 'mesh': f'office-{slot}-{layer}.mesh',
                'render_file': Path(scene.render.filepath).name, 'mesh_sha256': hashlib.sha256((out / f'office-{slot}-{layer}.mesh').read_bytes()).hexdigest(),
                'camera_position': list(cam.location), 'camera_target': list(target),
                'projection': cam_data.type, 'ortho_scale': cam_data.ortho_scale,
                'resolution': [scene.render.resolution_x, scene.render.resolution_y],
                'samples': args.samples, 'adaptive_sampling': True, 'adaptive_min_samples': 4, 'adaptive_threshold': .03, 'cycles_seed': 44, 'night': night,
                'sun_energy': sun_data.energy, 'world_strength': bg.inputs['Strength'].default_value,
                'renderer': 'Blender '+bpy.app.version_string+' Cycles CPU',
                'limitation': 'CPU material approximation; no Windows DX12, GPU timing or native lighting verification'})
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
    if args.archive is None:
        raise ValueError('--archive-only requires --archive')
    out, destination = args.output.resolve(), args.archive.resolve()
    destination.mkdir(parents=True, exist_ok=True)
    current = json.loads((out / 'render-evidence.json').read_text())
    previous = json.loads((out / 'render-evidence-before.json').read_text())
    if len(current) != 171 or len(previous) != 27:
        raise ValueError('Expected all 171 current (16 views + 3 palettes per building) and 27 legacy final frames')
    by_view = {(r['slot'], r['view']): r for r in current}
    camera_keys = ('camera_position', 'camera_target', 'projection', 'ortho_scale', 'resolution', 'samples')
    for slot in args.slots:
        for view in ('front', 'three-quarter', 'rear', 'left', 'right', 'roof', 'street'):
            day, night = by_view[(slot, view)], by_view[(slot, 'night-' + view)]
            for key in camera_keys:
                if day[key] != night[key]:
                    raise ValueError(f'Day/night camera mismatch: {slot} {view} {key}')
    for record in previous:
        matching = by_view[(record['slot'], record['view'])]
        for key in camera_keys:
            if record[key] != matching[key]:
                raise ValueError(f'Before/after camera mismatch: {record["slot"]} {key}')
    manifest = {'renderer_scope': 'Blender Cycles CPU, not Windows DX12',
        'base_commit_at_capture': subprocess.check_output(['git','rev-parse','HEAD'], cwd=ROOT, text=True).strip(),
        'jpeg_quality': 94, 'images': [], 'source_sha256': {}}
    for record in current + previous:
        if record['samples'] != 32 or record.get('adaptive_sampling') is not True or record.get('adaptive_min_samples') != 4 or record.get('adaptive_threshold') != .03 or hashlib.sha256((out / record['mesh']).read_bytes()).hexdigest() != record['mesh_sha256']:
            raise ValueError('Stale mesh or non-final sampling in render evidence')
        source = out / record['render_file']
        target = destination / source.with_suffix('.jpg').name
        with Image.open(source) as im:
            im.convert('RGB').save(target, quality=94, subsampling=0)
        manifest['images'].append({'file': target.name, 'jpeg_sha256': hashlib.sha256(target.read_bytes()).hexdigest(),
            'raw_png_file': source.name, 'raw_png_sha256': hashlib.sha256(source.read_bytes()).hexdigest(),
            'mesh_file': record['mesh'], 'mesh_sha256': record['mesh_sha256']})
    # Rebuild complete sheets from the merged evidence: the latest render may
    # have recaptured only a subset after a correction.
    for records, suffix in ((current, 'comparison'), (previous, 'before')):
        for slot in args.slots:
            frames = [r for r in records if r['slot'] == slot]
            sheet = Image.new('RGB', (1600, ((len(frames)+3)//4)*430), '#e6e9e7')
            labels = ImageDraw.Draw(sheet)
            for i, record in enumerate(frames):
                with Image.open(out / record['render_file']) as im:
                    sheet.paste(ImageOps.contain(im.convert('RGB'), (400,400)), ((i%4)*400,(i//4)*430))
                labels.text(((i%4)*400+12,(i//4)*430+405), f"ID {slot} / {record['view']} / Cycles CPU", fill='#182322')
            sheet.save(destination / f'office-{slot}-{suffix}-contact.jpg', quality=94)
    for name in ('render-evidence.json','render-evidence-before.json','texture-evidence.json','validation.log'):
        shutil.copy2(out / name, destination / name)
    for source in out.glob('office-*-metrics.txt'):
        shutil.copy2(source, destination / source.name)
    sources = list((ROOT / 'engine/assets').glob('medium_office*')) + [
        ROOT/'engine/assets/growable_buildings.cpp', ROOT/'engine/assets/photo_building_sites.h',
        ROOT/'engine/building/direct_construction.h', ROOT/'engine/building/parcel_building.cpp',
        ROOT/'engine/graphics/asset_preview.cpp', ROOT/'engine/graphics/growable_building_mesh.cpp',
        ROOT/'engine/graphics/photo_detached_lot.h', ROOT/'tools/medium_office_review.cpp', Path(__file__).resolve()]
    for source in sources:
        manifest['source_sha256'][str(source.relative_to(ROOT))] = hashlib.sha256(source.read_bytes()).hexdigest()
    overview = Image.new('RGB', (1800, 2110), '#e6e9e7')
    draw = ImageDraw.Draw(overview)
    font_path = '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf'
    title_font = ImageFont.truetype(font_path, 38)
    label_font = ImageFont.truetype(font_path, 23)
    note_font = ImageFont.truetype(font_path, 19)
    draw.text((24,20), 'METROPLEX / NINE MEDIUM OFFICES', font=title_font, fill='#182322')
    draw.text((26,72), 'Revision 2 | Actual production meshes | Blender Cycles CPU | 2026-10-11', font=label_font, fill='#354643')
    names = ['Metro Business Center','Harbor Offices','Crescent Tech','Split Atrium Offices','Local Business House','Rail Side Studio','Canal Office Block','Horizontal Office House','Civic L Offices']
    for i, slot in enumerate((25,26,27,42,51,52,54,70,71)):
        with Image.open(out/f'office-{slot}-three-quarter-comparison-cpu.png') as im:
            overview.paste(ImageOps.contain(im.convert('RGB'), (600,600)), ((i%3)*600,120+(i//3)*650))
        draw.text(((i%3)*600+18,120+(i//3)*650+606), f'{slot}  {names[i]}', font=label_font, fill='#182322')
    draw.text((26,2076), 'Individual cameras fit each old/new pair. CPU material approximation; Windows / DX12 remains unverified.', font=note_font, fill='#354643')
    overview.save(destination/'medium-offices-overview.jpg',quality=94,subsampling=0)
    (destination/'archive-manifest.json').write_text(json.dumps(manifest,indent=2))
    print(f'Archived 198 JPEG frames, contact sheets, overview and evidence in {destination}')


def main():
    args = options()
    args.output = args.output.resolve()
    args.output.mkdir(parents=True, exist_ok=True)
    if args.archive_only:
        archive_results(args)
        return
    if args.blender:
        render(args)
        return
    if not args.reuse_exports:
        subprocess.run([str(next(p for p in [ROOT / 'build/web-ui-release/bin/metroplex_medium_office_review', ROOT / 'build/web-ui-release/bin/metroplex_medium_office_review.exe'] if p.exists())), str(ROOT / 'assets_source'), str(args.output)], check=True)
    prepare_textures(args.output)
    blender = shutil.which('blender')
    if not blender:
        raise RuntimeError('Blender is required')
    command = [blender, '-b', '-t', str(args.threads), '--python', str(Path(__file__).resolve()), '--', '--blender', '--output', str(args.output), '--samples', str(args.samples), '--views', *args.views, '--slots', *map(str,args.slots)]
    if args.palettes:
        command += ['--palettes']
    if args.legacy:
        command += ['--before']
    if args.comparison:
        command += ['--comparison']
    with (args.output / ('cycles-before.log' if args.legacy else 'cycles-comparison.log' if args.comparison else 'cycles.log')).open('w', encoding='utf-8') as log:
        subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, check=True)
    from PIL import Image, ImageOps, ImageDraw
    rendered_count = 0
    for slot in args.slots:
        suffix = '-before' if args.legacy else '-comparison' if args.comparison else ''
        views = args.views + ([p.stem.removeprefix(f'office-{slot}-') for p in sorted(args.output.glob(f'office-{slot}-palette-*.mesh'))] if args.palettes else [])
        paths = [args.output / f'office-{slot}-{view}{suffix}-cpu.png' for view in views]
        rendered_count += len(paths)
        sheet = Image.new('RGB', (4*400, ((len(paths)+3)//4)*430), '#e6e9e7')
        draw = ImageDraw.Draw(sheet)
        for i, path in enumerate(paths):
            with Image.open(path) as im: sheet.paste(ImageOps.contain(im.convert('RGB'), (400,400)), ((i%4)*400,(i//4)*430))
            draw.text(((i%4)*400+12,(i//4)*430+405), f'ID {slot} / {views[i]} / Cycles CPU', fill='#182322')
        sheet.save(args.output / f'office-{slot}{suffix}-contact.jpg', quality=94)
    print(f'Rendered {rendered_count} images in {args.output}', flush=True)


if __name__ == '__main__':
    main()

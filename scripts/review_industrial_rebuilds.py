"""Render the actual industrial meshes with verified production textures.

python3 scripts/review_industrial_rebuilds.py --views three-quarter front rear
The Blender and DX12 images are separate evidence, not interchangeable.
"""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]


def options():
    args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else sys.argv[1:]
    p = argparse.ArgumentParser()
    p.add_argument('--output', type=Path, default=ROOT / 'out/visual-reviews/industrial-rebuilds')
    p.add_argument('--views', nargs='+', default=['front', 'three-quarter', 'rear', 'left', 'right', 'roof', 'street', 'night', 'compact', 'far'])
    p.add_argument('--samples', type=int, default=16)
    p.add_argument('--slots', type=int, nargs='+', default=[15,16,17,18,19,20,21,84,85,86,87,88,89,90])
    p.add_argument('--blender', action='store_true')
    p.add_argument('--reuse-exports', action='store_true')
    p.add_argument('--before', dest='revision2', action='store_true', help='Render archived revision 1 meshes')
    p.add_argument('--comparison', action='store_true', help='Fit the same camera to both old and new bounds')
    return p.parse_args(args)


def prepare_textures(out):
    from PIL import Image
    # GPU slices follow manifest order, independently of the public texture ID.
    textures = [line.split('|')[3] for line in (ROOT / 'assets_source/textures/buildings/textures.manifest').read_text(encoding='utf-8').splitlines() if line.startswith('texture|')]
    used = set()
    for path in out.glob('factory-*.mesh'):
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
    (out / 'texture-evidence.json').write_text(json.dumps({str(i): textures[i - 1] for i in sorted(used - {0})}, indent=2), encoding='utf-8')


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
    scene.cycles.seed = 44
    scene.cycles.use_denoising = True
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
    for slot in args.slots:
        with (out / f'factory-{slot}-near.mesh').open() as probe:
            count, _ = map(int, probe.readline().split())
            points = [list(map(float, probe.readline().split()[:3])) for _ in range(count)]
        if args.comparison:
            with (out / f'factory-{slot}-before.mesh').open() as probe:
                count, _ = map(int, probe.readline().split())
                points += [list(map(float, probe.readline().split()[:3])) for _ in range(count)]
        maximum = max(p[1] for p in points)
        width = max(p[0] for p in points) - min(p[0] for p in points)
        depth = max(p[2] for p in points) - min(p[2] for p in points)
        height = maximum * .5
        span = max(width, depth, maximum) * 1.45
        for view in args.views:
            night = view == 'night'
            layer = 'before' if args.revision2 else view if view in ('compact', 'far') else 'near'
            with (out / f'factory-{slot}-{layer}.mesh').open() as stream:
                n, k = map(int, stream.readline().split())
                rows = [stream.readline().split() for _ in range(n)]
                indices = list(map(int, stream.read().split()))
            assert len(indices) == k
            mesh = bpy.data.meshes.new(f'factory-{slot}-{layer}')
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
            cam.location = cameras.get(view, (span * .9, span * 1.35, height + span * .65))
            target = Vector((0, 0, 0 if view == 'roof' else height))
            cam.rotation_euler = (target - cam.location).to_track_quat('-Z', 'Y').to_euler()
            cam_data.type = 'PERSP' if view == 'street' else 'ORTHO'
            cam_data.lens = 45
            cam_data.ortho_scale = span if view in ('three-quarter', 'compact', 'far', 'night') else max(width, depth) * 1.2 if view == 'roof' else max(maximum, width, depth) * 1.16
            bg.inputs['Strength'].default_value = .15 if night else .65
            sun_data.energy = .04 if night else 2.2
            fill_data.energy = 180 if night else 1600
            suffix = '-before' if args.revision2 else '-comparison' if args.comparison else ''
            scene.render.filepath = str(out / f'factory-{slot}-{view}{suffix}-cpu.png')
            bpy.ops.render.render(write_still=True)
            bpy.data.objects.remove(obj, do_unlink=True)
            bpy.data.meshes.remove(mesh)


def main():
    args = options()
    args.output = args.output.resolve()
    args.output.mkdir(parents=True, exist_ok=True)
    if args.blender:
        render(args)
        return
    if not args.reuse_exports:
        subprocess.run([str(ROOT / 'build/web-ui-release/bin/metroplex_industrial_rebuild_review.exe'), str(ROOT / 'assets_source'), str(args.output)], check=True)
    prepare_textures(args.output)
    blender = shutil.which('blender')
    if not blender:
        raise RuntimeError('Blender is required')
    command = [blender, '-b', '-t', '8', '--python', str(Path(__file__).resolve()), '--', '--blender', '--output', str(args.output), '--samples', str(args.samples), '--views', *args.views, '--slots', *map(str,args.slots)]
    if args.revision2:
        command += ['--before']
    if args.comparison:
        command += ['--comparison']
    with (args.output / ('cycles-before.log' if args.revision2 else 'cycles-comparison.log' if args.comparison else 'cycles.log')).open('w', encoding='utf-8') as log:
        subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, check=True)
    print(f'Rendered {len(args.slots) * len(args.views)} images in {args.output}', flush=True)


if __name__ == '__main__':
    main()

"""Uncropped grocery production mesh under an explicit native game camera.
Reuses the operational CPU material adapter unchanged; does not validate DX12.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import shutil
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import review_grocery_operations as review


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    argv = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else sys.argv[1:]
    parser = argparse.ArgumentParser()
    parser.add_argument('--camera', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--mesh-source', type=Path, default=review.ROOT/'out/visual-reviews/grocery-operations')
    parser.add_argument('--samples', type=int, default=32)
    parser.add_argument('--threads', type=int, default=2)
    parser.add_argument('--blender', action='store_true')
    args = parser.parse_args(argv)
    args.camera = args.camera.resolve()
    args.output = args.output.resolve()
    args.mesh_source = args.mesh_source.resolve()
    config = json.loads(args.camera.read_text())
    for key in ('eye_native', 'target_native'):
        if len(config[key]) != 3 or not all(math.isfinite(float(v)) for v in config[key]):
            raise ValueError('Camera requires three finite native coordinates')
    if config['resolution'] != [1280, 720] or config['vertical_fov_degrees'] != 42:
        raise ValueError('Expected normal game projection: 1280x720, vertical FOV42')
    if not 0 < config['near_clip'] < config.get('far_clip', 10000):
        raise ValueError('Invalid clip planes')
    args.output.mkdir(parents=True, exist_ok=True)
    if not args.blender:
        for name in ('grocery-8-near.mesh', 'grocery-8-metrics.txt'):
            shutil.copy2(args.mesh_source/name, args.output/name)
        review.prepare_textures(args.output)
        command = [shutil.which('blender') or 'blender', '-b', '-t', str(args.threads),
                   '--python-exit-code', '1', '--python', str(Path(__file__).resolve()), '--',
                   '--blender', '--camera', str(args.camera), '--output', str(args.output),
                   '--samples', str(args.samples), '--threads', str(args.threads)]
        with (args.output/'cycles-game-camera.log').open('w') as log:
            subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, check=True)
        return
    import bpy
    from mathutils import Vector
    original_render = bpy.ops.render.render
    original_identity = review.source_identity
    def source_identity():
        result = original_identity()
        result['scripts/review_grocery_game_camera.py'] = digest(Path(__file__))
        return result
    review.source_identity = source_identity
    captured = {}
    def render_with_game_camera(*positional, **keywords):
        scene = bpy.context.scene
        cam = scene.camera
        eye = config['eye_native']
        target = config['target_native']
        cam.location = (eye[0], eye[2], eye[1])
        destination = Vector((target[0], target[2], target[1]))
        cam.rotation_euler = (destination-cam.location).to_track_quat('-Z', 'Y').to_euler()
        cam.data.type = 'PERSP'
        cam.data.sensor_fit = 'VERTICAL'
        cam.data.sensor_height = 24.0
        cam.data.lens = 12.0/math.tan(math.radians(config['vertical_fov_degrees'])/2)
        cam.data.clip_start = config['near_clip']
        cam.data.clip_end = config.get('far_clip', 10000)
        scene.render.resolution_x, scene.render.resolution_y = config['resolution']
        scene.render.resolution_percentage = 100
        scene.render.pixel_aspect_x = scene.render.pixel_aspect_y = 1
        scene.render.use_border = False
        scene.render.use_crop_to_border = False
        captured.update(camera_target=list(destination), native_camera_target=target,
                        vertical_fov_degrees=config['vertical_fov_degrees'],
                        near_clip=cam.data.clip_start, far_clip=cam.data.clip_end,
                        lens_mm=cam.data.lens, sensor_fit=cam.data.sensor_fit,
                        camera_contract=config, camera_json_sha256=digest(args.camera),
                        uncropped=True)
        return original_render(*positional, **keywords)
    # bpy.ops creates a fresh submodule wrapper on each access, so assigning
    # bpy.ops.render.render alone does not intercept the next invocation.
    original_ops = bpy.ops
    class RenderProxy:
        def __getattr__(self, name):
            return render_with_game_camera if name == 'render' else getattr(original_ops.render, name)
    class OpsProxy:
        render = RenderProxy()
        def __getattr__(self, name):
            return getattr(original_ops, name)
    bpy.ops = OpsProxy()
    args.slots = [8]
    args.palettes = args.comparison = args.legacy = False
    args.views = ['day-open:entry']
    review.render(args)
    evidence = args.output/'render-evidence.json'
    records = json.loads(evidence.read_text())
    for record in records:
        record.update(captured)
        record['camera_target_note'] = 'Explicit game target overrides review helper target; same actual camera used for projection bounds.'
        record['limitation'] += '; camera matches supplied game projection contract, not an in-game screenshot'
    evidence.write_text(json.dumps(records, indent=2))
    if records[0]['source_sha256'] != source_identity():
        raise RuntimeError('Source changed during capture')


if __name__ == '__main__':
    main()

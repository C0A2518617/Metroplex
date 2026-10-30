"""Capture fixed material-review scenes and measure separate camera-motion runs.

Uses the existing native performance capture, CSV summarizer and process memory
observer. Never builds, changes installed settings, or loads a player save.
"""
from __future__ import annotations

import argparse
import csv
from datetime import datetime, timezone
import hashlib
import html
import json
import math
import os
from pathlib import Path
import statistics
import struct
import subprocess
import threading
import time

from benchmark_memory import observe_process_memory, summarize_performance, wait_for_process

ROOT = Path(__file__).resolve().parents[1]


def digest(path):
    with Path(path).open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def write_json(path, data):
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')


def identity(exe):
    shaders = {p.name: digest(p) for p in sorted((exe.parent / 'shaders').glob('*.cso'))}
    if not shaders:
        raise RuntimeError('No staged shaders beside executable')
    return {'exe': str(exe), 'exe_sha256': digest(exe), 'shader_sha256': shaders,
            'source_revision_verified': False,
            'source_note': 'Executable-reported commit/dirty fields are retained per run; an exe hash does not verify its source tree.'}


def material_files(exe):
    return sorted(p for name in ('materials', 'textures') for p in (exe.parent / 'assets' / name).rglob('*') if p.is_file())


def material_stamp(exe):
    return {p.relative_to(exe.parent).as_posix(): (p.stat().st_size, p.stat().st_mtime_ns) for p in material_files(exe)}


def hardware():
    command = ("[ordered]@{cpu=@(Get-CimInstance Win32_Processor | Select-Object Name,NumberOfCores,NumberOfLogicalProcessors);"
               "gpu=@(Get-CimInstance Win32_VideoController | Select-Object Name,DriverVersion);"
               "ram_bytes=(Get-CimInstance Win32_ComputerSystem).TotalPhysicalMemory} | ConvertTo-Json -Depth 5")
    result = subprocess.run(['powershell', '-NoProfile', '-Command', command], capture_output=True, text=True, timeout=30)
    return json.loads(result.stdout) if result.returncode == 0 else {'query_error': result.stderr}


def validate_recipe(recipe):
    if recipe.get('schema_version') != 1 or not recipe.get('scenes'):
        raise ValueError('Unsupported or empty recipe')
    ids = set()
    for scene in recipe['scenes']:
        if scene['id'] in ids or not scene['id'].replace('-', '').isalnum():
            raise ValueError('Scene IDs must be unique path-safe names')
        ids.add(scene['id'])
        if set(scene['bands']) != {'near', 'normal', 'far'}:
            raise ValueError('Each scene requires near/normal/far')
        heights = [scene['bands'][key] for key in ('near', 'normal', 'far')]
        if not all(math.isfinite(x) and x >= 2 for x in heights) or heights != sorted(heights):
            raise ValueError('Invalid view spans')
        if any('source' in value or 'profile' in value or 'capture' in value for value in scene['fixture']):
            raise ValueError('Fixtures cannot override source/profile/capture paths')


def command_for(exe, recipe, scene, mode, band, folder, legacy_zoom=False, simulation='paused'):
    profile = folder / 'profile'
    camera = scene['camera']
    args = [str(exe), *scene['fixture'], '--perf-ui-soak', '--perf-fixed-ui', '--perf-no-ui-preview',
            '--perf-require-ready-scene', f'--perf-profile={profile}',
            f'--perf-capture={folder / "perf.txt"}', f'--perf-width={recipe["width"]}',
            f'--perf-height={recipe["height"]}', f'--perf-warmup={recipe["warmup_frames"]}',
            f'--time-of-day={recipe["hour"]}', f'--month={recipe["month"]}', f'--weather={recipe["weather"]}',
            f'--perf-camera-height={scene["bands"][band]}']
    for key, value in camera.items():
        args.append(f'--perf-camera-{key.replace("_", "-")}={value}')
    args.append('--perf-paused' if mode == 'capture' or simulation == 'paused' else '--perf-fixed-speed=1')
    if mode != 'capture' and simulation == 'live':
        args.append('--perf-warmup-paused')
    if mode == 'capture':
        args += ['--perf-scenario=static', '--perf-still-camera', '--perf-cap-60',
                 '--perf-frozen-animation', '--perf-scene-capture', '--perf-scene-png',
                 f'--perf-seconds={recipe["capture_seconds"]}']
    elif mode == 'pan':
        args += ['--perf-scenario=pan', '--perf-time-based-camera', f'--perf-seconds={recipe["motion_seconds"]}']
    else:
        args += ['--perf-scenario=static', '--perf-still-camera',
                 '--perf-zoom-sweep' if legacy_zoom else '--perf-time-based-zoom',
                 f'--perf-seconds={recipe["motion_seconds"]}']
    return args


def read_fields(path):
    return dict(line.split('=', 1) for line in path.read_text(encoding='utf-8').splitlines() if '=' in line)


def check_run(folder, recipe, scene, mode, band, legacy_zoom, simulation='paused'):
    values = read_fields(folder / 'perf.txt')
    errors = []
    for key, expected in [('width', recipe['width']), ('height', recipe['height']), ('graphics', recipe['graphics']),
                          ('vsync', 0), ('perf_cap_60', int(mode == 'capture'))]:
        if values.get(key) != str(expected):
            errors.append(f'{key}: expected {expected}, got {values.get(key)}')
    if float(values.get('dynamic_resolution_target_ms', '-1')) != 0:
        errors.append('Dynamic resolution must be explicitly disabled and reported')
    expected_speed = '1' if mode != 'capture' and simulation == 'live' else '0'
    if values.get('requested_speed_at_end') != expected_speed:
        errors.append('Actual simulation speed differs from the requested mode')
    if expected_speed == '0' and values.get('simulation_ticks') != '0':
        errors.append('Paused run advanced simulation ticks')
    for key in ('pitch', 'yaw', 'fov'):
        if not math.isclose(float(values.get(f'camera_{key}', 'nan')), scene['camera'][key], abs_tol=1e-6):
            errors.append(f'Camera {key} differs from recipe')
    if not scene.get('anchor'):
        for key in (('x', 'z') if mode != 'pan' else ('z',)):
            if not math.isclose(float(values.get(f'camera_{key}', 'nan')), scene['camera'][key], abs_tol=1e-5):
                errors.append(f'Camera {key} differs from fixed target')
        if mode == 'pan' and not math.isclose(float(values.get('perf_time_based_pan_origin_x', 'nan')), scene['camera']['x'], abs_tol=1e-5):
            errors.append('Pan origin differs from fixed target')
    if mode == 'pan' and values.get('perf_time_based_camera') != '1':
        errors.append('Executable did not activate synchronized pan')
    if mode == 'zoom' and not legacy_zoom and values.get('perf_time_based_zoom') != '1':
        errors.append('Executable lacks synchronized zoom; use explicit --legacy-zoom only for historical evidence')
    with (folder / 'perf.txt.frames.csv').open(newline='') as stream:
        rows = list(csv.DictReader(stream))
    if not rows or any(not math.isfinite(float(row['frame_ms'])) or float(row['frame_ms']) <= 0 for row in rows):
        errors.append('Invalid or empty raw frame timings')
    heights = [float(row['camera_world_height']) for row in rows]
    if mode in ('capture', 'pan') and any(abs(h - scene['bands'][band]) > .01 for h in heights):
        errors.append('Camera view span changed during fixed-span case')
    if mode == 'zoom' and heights and max(heights) - min(heights) < scene['bands']['normal'] * .5:
        errors.append('Zoom did not span a meaningful range')
    if mode == 'zoom' and heights and not legacy_zoom:
        if not math.isclose(min(heights), scene['bands']['near'], rel_tol=.05) or not math.isclose(max(heights), scene['bands']['far'], rel_tol=.05):
            errors.append('Synchronized zoom did not reach the recipe near/far spans')
    image = folder / 'perf.txt.scene.png'
    if mode == 'capture':
        with image.open('rb') as stream:
            header = stream.read(24)
        if header[:8] != b'\x89PNG\r\n\x1a\n' or struct.unpack('>II', header[16:24]) != (recipe['width'], recipe['height']):
            errors.append('Missing or invalid full-resolution PNG')
    return values, errors, {'frames': len(rows), 'height_min': min(heights) if heights else None,
                            'height_max': max(heights) if heights else None}


def motion_summary(runs):
    result = {}
    for run in runs:
        if run['mode'] == 'capture':
            continue
        key = f'{run["scene"]}/{run["mode"]}'
        result.setdefault(key, []).append(run)
    return {key: {'repetitions': len(group), 'simulation': group[0]['simulation'],
                  'paired_camera': not any(r['legacy_zoom'] for r in group),
                  'median_of_runs': {metric: statistics.median(r['performance'][metric] for r in group)
                                     for metric in ('fps', 'gpu_ms', 'frame_time_p95_ms', 'frame_time_p99_ms', 'frame_time_max_ms')
                                     if all(metric in r['performance'] for r in group)}}
            for key, group in result.items()}


def summarize_material_metrics(values):
    keys = ('material_pool_', 'resident_building_textures_', 'building_texture_bytes_')
    result = {key: int(value) for key, value in values.items() if key.startswith(keys)}
    if not result:
        return {'available': False, 'note': 'Executable has no material-pool telemetry; missing values are not zero.'}
    for counter in ('material_pool_evictions', 'material_pool_fallbacks'):
        if counter + '_first' in result and counter + '_last' in result:
            result[counter + '_delta_since_first_sample'] = result[counter + '_last'] - result[counter + '_first']
    return {'available': True, **result}


def run_case(exe, recipe, scene, mode, band, folder, timeout, legacy_zoom, simulation):
    folder.mkdir(parents=True)
    profile = folder / 'profile'
    settings = profile / 'Metroplex'
    settings.mkdir(parents=True)
    (settings / 'settings.ini').write_text(
        f'version=2\nwidth={recipe["width"]}\nheight={recipe["height"]}\nfullscreen=0\nvsync=0\n'
        f'frame_rate_limit=60\ngraphics={recipe["graphics"]}\nmuted=1\nautosave_interval_seconds=0\n', encoding='utf-8')
    tuning = '\n'.join(f'{k}={v}' for k, v in recipe['tuning'].items()) + '\n'
    (settings / 'visual_inspector.ini').write_text(tuning, encoding='utf-8')
    command = command_for(exe, recipe, scene, mode, band, folder, legacy_zoom, simulation)
    env = {k: v for k, v in os.environ.items() if not k.startswith('METROPLEX_')}
    env['LOCALAPPDATA'] = str(profile)
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = 0
    run = {'scene': scene['id'], 'mode': mode, 'band': band, 'command': command,
           'profile': str(profile), 'status': 'running', 'simulation': 'paused' if mode == 'capture' else simulation,
           'purpose': 'visual only; FPS not play performance' if mode == 'capture' else f'camera motion microbenchmark; simulation {simulation}',
           'legacy_zoom': mode == 'zoom' and legacy_zoom,
           'removed_environment_overrides': {k: v for k, v in os.environ.items() if k.startswith('METROPLEX_')}}
    write_json(folder / 'run.json', run)
    started = time.perf_counter()
    memory = {}
    try:
        with (folder / 'stdout.log').open('w', encoding='utf-8') as log:
            with subprocess.Popen(command, cwd=exe.parent, env=env, startupinfo=startup, stdout=log, stderr=subprocess.STDOUT) as process:
                stop = threading.Event()
                observer = threading.Thread(target=observe_process_memory, args=(process, stop, memory), daemon=True)
                observer.start()
                try:
                    wait_for_process(process, timeout, command)
                finally:
                    stop.set(); observer.join()
        values, errors, motion = check_run(folder, recipe, scene, mode, band, legacy_zoom, simulation)
        run.update(actual=values, validation_errors=errors, motion=motion, memory=memory,
                   performance=summarize_performance(folder), wall_seconds=time.perf_counter() - started,
                   materials=summarize_material_metrics(values),
                   status='failed' if errors else 'passed')
        if mode == 'capture':
            run.update(image=str(folder / 'perf.txt.scene.png'), image_sha256=digest(folder / 'perf.txt.scene.png'))
        if errors:
            raise RuntimeError('; '.join(errors))
        return run
    except BaseException as error:
        run.update(status='failed', error=str(error), memory=memory, wall_seconds=time.perf_counter() - started)
        raise
    finally:
        write_json(folder / 'run.json', run)


def gallery(output, result):
    cards = []
    for run in result['runs']:
        if run['mode'] == 'capture':
            relative = Path(run['image']).relative_to(output).as_posix()
            label = html.escape(f'{run["scene"]} / {run["band"]}')
            cards.append(f'<figure><a href="{relative}"><img src="{relative}"></a><figcaption>{label}</figcaption></figure>')
    (output / 'index.html').write_text('<!doctype html><meta charset="utf-8"><title>Material scale baseline</title>'
        '<style>body{background:#17202b;color:#e7edf4;font:16px sans-serif;margin:32px}main{display:grid;grid-template-columns:repeat(3,1fr);gap:16px}figure{margin:0}img{width:100%}</style>'
        '<h1>Material scale baseline</h1><p>固定生成シーン。撮影FPSはプレイ性能ではありません。計測の条件・raw CSVは各run.json / perf.txt.frames.csv。</p><main>'
        + ''.join(cards) + '</main>', encoding='utf-8')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--exe', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--recipe', type=Path, default=Path(__file__).with_name('material_scale_scenes.json'))
    parser.add_argument('--phase', choices=['all', 'capture', 'motion'], default='all')
    parser.add_argument('--scenes', nargs='+')
    parser.add_argument('--bands', nargs='+', choices=['near', 'normal', 'far'], default=['near', 'normal', 'far'])
    parser.add_argument('--repetitions', type=int, default=3)
    parser.add_argument('--simulation', choices=['paused', 'live'], default='paused',
                        help='Motion runs only; live uses speed 1. Visual captures remain paused.')
    parser.add_argument('--timeout', type=float, default=600)
    parser.add_argument('--legacy-zoom', action='store_true', help='Record old wall-clock zoom as non-paired historical evidence')
    parser.add_argument('--plan-only', action='store_true')
    args = parser.parse_args()
    recipe = json.loads(args.recipe.read_text(encoding='utf-8'))
    validate_recipe(recipe)
    if args.repetitions < 1 or args.timeout <= 0:
        parser.error('Positive repetitions and timeout required')
    if args.scenes and set(args.scenes) - {s['id'] for s in recipe['scenes']}:
        parser.error('Unknown scene')
    scenes = [s for s in recipe['scenes'] if not args.scenes or s['id'] in args.scenes]
    cases = []
    for scene in scenes:
        if args.phase != 'motion':
            cases += [(scene, 'capture', band, 1) for band in args.bands]
        if args.phase != 'capture':
            cases += [(scene, mode, 'normal', repetition) for mode in ('pan', 'zoom') for repetition in range(1, args.repetitions + 1)]
    if args.plan_only:
        print(json.dumps([{'scene': s['id'], 'mode': m, 'band': b, 'repeat': r} for s, m, b, r in cases], indent=2))
        return
    exe = args.exe.resolve(strict=True)
    output = args.output.resolve()
    if not output.is_relative_to(ROOT / 'out'):
        parser.error('Output must be a fresh directory inside this worktree/out')
    output.mkdir(parents=True, exist_ok=False)
    original = identity(exe)
    assets_before = material_stamp(exe)
    material_hashes = {p.relative_to(exe.parent).as_posix(): digest(p) for p in material_files(exe)}
    result = {'created_utc': datetime.now(timezone.utc).isoformat(), 'identity': original, 'recipe': recipe,
              'recipe_sha256': digest(args.recipe), 'runner_sha256': digest(__file__), 'hardware': hardware(),
              'repetitions': args.repetitions, 'motion_simulation': args.simulation, 'runs': [], 'status': 'running',
              'staged_material_sha256': material_hashes,
              'memory_note': 'Native process peak counters; UMA memory overlaps RAM. Do not add RAM and GPU counts.',
              'legacy_zoom_note': 'Old zoom phase depends on startup/warmup; not a synchronized A/B comparison.' if args.legacy_zoom else None}
    write_json(output / 'manifest.json', result)
    try:
        for scene, mode, band, repeat in cases:
            if identity(exe) != original or material_stamp(exe) != assets_before:
                raise RuntimeError('Executable, shaders or staged materials changed during baseline')
            name = f'{scene["id"]}-{mode}-{band}-{repeat}'
            print(f'Start {name}', flush=True)
            run = run_case(exe, recipe, scene, mode, band, output / name, args.timeout, args.legacy_zoom, args.simulation)
            if identity(exe) != original or material_stamp(exe) != assets_before:
                raise RuntimeError('Executable, shaders or staged materials changed during case')
            result['runs'].append(run)
            write_json(output / 'manifest.json', result)
            gallery(output, result)
            print(f'Complete {name}: {run["status"]}', flush=True)
        result['status'] = 'passed'
    except BaseException as error:
        result.update(status='failed', error=str(error))
        raise
    finally:
        result['motion_summary'] = motion_summary(result['runs'])
        write_json(output / 'manifest.json', result)
        gallery(output, result)


if __name__ == '__main__':
    main()

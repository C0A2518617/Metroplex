from __future__ import annotations

import argparse
import copy
import hashlib
import json
import math
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

from contact_sheet import ROOT, build_sheet
from capture_look import capture_look_values, write_capture_look

EXE = ROOT / 'build/web-ui-release/bin/metroplex.exe'


def set_path(scene, assignment):
    path, sep, value = assignment.partition('=')
    if not sep or not path or not value:
        raise ValueError('expected key=value')
    parts = path.split('.')
    node = scene
    try:
        for part in parts[:-1]:
            node = node[int(part)] if isinstance(node, list) else node[part]
        key = int(parts[-1]) if isinstance(node, list) else parts[-1]
        if isinstance(node, dict) and key not in node and parts != ['camera', 'distance_scale']:
            raise KeyError(key)
        try:
            value = json.loads(value)
        except json.JSONDecodeError:
            pass
        node[key] = value
    except (KeyError, IndexError, ValueError, TypeError) as exc:
        raise ValueError(f'unknown path: {path}') from exc


def expand_sweep(scene, assignments, sweep=None):
    base = copy.deepcopy(scene)
    for assignment in assignments:
        set_path(base, assignment)
    if sweep is None:
        return [('', base)]
    key, sep, values = sweep.partition('=')
    if not sep or not key or not values or any(not v for v in values.split(',')):
        raise ValueError('expected sweep key=value,value')
    result = []
    for value in values.split(','):
        variant = copy.deepcopy(base)
        set_path(variant, f'{key}={value}')
        result.append((f'{key}={value}', variant))
    return result


def number(value, name):
    if isinstance(value, bool) or not isinstance(value, (int, float)) or not math.isfinite(value):
        raise ValueError(f'{name} must be a finite number')
    return float(value)


def vector(value, size, name):
    if not isinstance(value, list) or len(value) != size:
        raise ValueError(f'{name} must have {size} numbers')
    return [number(v, name) for v in value]


def track_points(track):
    if ('points' in track) == ('arc' in track):
        raise ValueError('track requires exactly one of points or arc')
    if 'points' in track:
        points = [vector(p, 2, 'point') for p in track['points']]
    else:
        arc = track['arc']
        radius = number(arc['radius'], 'radius')
        angle = number(arc['angle'], 'angle')
        start = vector(arc.get('start', [0, 0]), 2, 'start')
        heading = math.radians(number(arc.get('heading', 0), 'heading'))
        approach = number(arc.get('approach', 60), 'approach')
        if radius < 20 or not 0 < abs(angle) <= 160 or approach < 0:
            raise ValueError('arc requires radius >= 20, |angle| in (0,160], approach >= 0')
        turn = math.radians(angle)
        sign = 1 if turn > 0 else -1
        def point(t):
            a = heading + t
            return [start[0] + radius * sign * (math.sin(a) - math.sin(heading)),
                    start[1] + radius * sign * (math.cos(heading) - math.cos(a))]
        points = [point(turn * i / 16) for i in range(17)]
        if approach:
            points.insert(0, [start[0] - approach * math.cos(heading), start[1] - approach * math.sin(heading)])
            end = points[-1]
            points.append([end[0] + approach * math.cos(heading + turn), end[1] + approach * math.sin(heading + turn)])
    if len(points) < 2 or any(math.dist(a, b) < 0.01 for a, b in zip(points, points[1:])):
        raise ValueError('track needs at least two distinct consecutive points')
    return points


def expand_scene(scene):
    capture_look_values(scene)
    if scene.get('terrain', 'flat') != 'flat':
        raise ValueError('only flat terrain is supported')
    tracks = scene.get('tracks')
    if not isinstance(tracks, list) or not tracks:
        raise ValueError('tracks must be a nonempty list')
    lines = ['scene 1']
    for track in tracks:
        lanes = track.get('lanes', 1)
        structure = track.get('structure', 'ground')
        if isinstance(lanes, bool) or not isinstance(lanes, int) or not 1 <= lanes <= 4 or structure not in ('ground', 'elevated', 'bridge'):
            raise ValueError('invalid lanes or structure')
        points = track_points(track)
        lines.append(f'track {lanes} {structure} {len(points)} ' + ' '.join(f'{x:.17g} {z:.17g}' for x, z in points))
    trains = scene.get('trains', [])
    if not isinstance(trains, list):
        raise ValueError('trains must be a list')
    for train in trains:
        track = train.get('track', 0)
        cars = train.get('cars', 4)
        position = number(train.get('position', .5), 'position')
        if isinstance(track, bool) or not isinstance(track, int) or not 0 <= track < len(tracks) or isinstance(cars, bool) or not isinstance(cars, int) or not 1 <= cars <= 12 or not 0 <= position <= 1:
            raise ValueError('invalid train track, cars or position')
        lines.append(f'train {track} {cars} {position:.17g}')
    camera = scene.get('camera', {'preset': 'oblique'})
    scale = number(camera.get('distance_scale', 1.0), 'distance_scale')
    if not 0.3 <= scale <= 3.0:
        raise ValueError('distance_scale must be between 0.3 and 3.0')
    if 'preset' in camera:
        if set(camera) - {'preset', 'distance_scale'} or camera['preset'] not in ('head', 'top', 'side', 'oblique', 'low'):
            raise ValueError('invalid camera preset')
        lines.append(f"camera {camera['preset']} {scale:.17g}")
    else:
        if set(camera) - {'eye', 'target', 'fov', 'distance_scale'}:
            raise ValueError('invalid direct camera')
        eye, target = vector(camera['eye'], 3, 'eye'), vector(camera['target'], 3, 'target')
        fov = number(camera['fov'], 'fov')
        if math.dist(eye, target) < .01 or not 1 <= fov < 179:
            raise ValueError('invalid camera eye, target or fov')
        lines.append('camera direct ' + ' '.join(f'{v:.17g}' for v in eye + target + [fov]))
    hour = number(scene.get('hour', 12), 'hour')
    if not 0 <= hour < 24:
        raise ValueError('hour must be in [0,24)')
    for name in ('lit', 'fence', 'catenary', 'signals'):
        if not isinstance(scene.get(name, name == 'fence'), bool):
            raise ValueError(f'{name} must be boolean')
    if scene.get('debug', {}).get('bundles', False) is not False:
        raise ValueError('debug.bundles is reserved and must be false')
    if 'cant' in scene and not 0 <= number(scene['cant'], 'cant') <= 20:
        raise ValueError('cant must be between 0 and 20')
    for name in ('fence', 'catenary', 'signals'):
        lines.append(f"{name} {int(scene.get(name, name == 'fence'))}")
    return '\n'.join(lines) + '\n'


def cache_key(scene):
    return hashlib.sha256(('auto-framing-v1:' + json.dumps(scene, sort_keys=True, separators=(',', ':'), allow_nan=False)).encode()).hexdigest()[:16]


def main():
    parser = argparse.ArgumentParser(description='Capture JSON scenes and build a contact sheet')
    parser.add_argument('scene')
    parser.add_argument('--set', action='append', default=[])
    parser.add_argument('--sweep')
    parser.add_argument('--fresh', action='store_true')
    parser.add_argument('--output', type=Path)
    args = parser.parse_args()
    path = Path(args.scene)
    if not path.exists():
        path = ROOT / 'scenes' / (args.scene if args.scene.endswith('.json') else args.scene + '.json')
    try:
        scene = json.loads(path.read_text(encoding='utf-8'))
        variants = expand_sweep(scene, args.set, args.sweep)
        expanded = [(label, variant, expand_scene(variant)) for label, variant in variants]
        if not EXE.exists():
            raise ValueError(f'{EXE} is missing; run build.bat build first')
        name = path.stem
        sweep_name = '-' + re.sub(r'[^A-Za-z0-9_.-]', '_', args.sweep.partition('=')[0]) if args.sweep else ''
        folder = ROOT / 'out/sheets/scenes' / (name + sweep_name)
        items = []
        for index, (label, variant, text) in enumerate(expanded):
            directory = folder / f'{index:03d}-{cache_key(variant)}'
            images = sorted(directory.glob('*.png'))
            if args.fresh or not images or not (directory / 'bundles.txt').exists():
                shutil.rmtree(directory, ignore_errors=True)
                (directory / 'profile').mkdir(parents=True)
                write_capture_look(directory / 'profile', variant)
                scene_file = ROOT / 'out' / f'scene_{name}_{cache_key(variant)}.txt'
                scene_file.parent.mkdir(parents=True, exist_ok=True)
                scene_file.write_text(text, encoding='utf-8')
                command = [str(EXE), f'--asset-utility-capture={directory}', f'--quality-scene={scene_file}', '--quality-kind=track', '--quality-index=0', '--flat-terrain', f"--time-of-day={variant.get('hour', 12)}"]
                if variant.get('lit', False): command.append('--quality-lit')
                if 'cant' in variant: command.append(f"--quality-cant-deg={variant['cant']}")
                completed = subprocess.run(command, cwd=ROOT, env=dict(os.environ, LOCALAPPDATA=str(directory / 'profile')), timeout=120, capture_output=True)
                images = sorted(directory.glob('*.png'))
                if completed.returncode or not images or not (directory / 'bundles.txt').exists():
                    raise RuntimeError(f'capture failed ({completed.returncode}): {directory}\n{completed.stderr.decode(errors="replace")}')
            bundle_text = (directory / 'bundles.txt').read_text(encoding='utf-8')
            (folder / ('bundles.txt' if not args.sweep else f'bundles-{index:03d}.txt')).write_text(bundle_text, encoding='utf-8')
            print(f'{label or name}: {bundle_text.splitlines()[0]}', flush=True)
            items.append((images[0], label or name))
        print(build_sheet(items, args.output or ROOT / 'out/sheets/scenes' / (name + '.jpg')))
        return 0
    except (OSError, ValueError, KeyError, TypeError, RuntimeError, subprocess.TimeoutExpired) as exc:
        print(f'scene: {exc}', file=sys.stderr)
        return 1


if __name__ == '__main__':
    raise SystemExit(main())

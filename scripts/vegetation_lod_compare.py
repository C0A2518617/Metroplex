"""Validate recorded capture pairs and compose a vegetation LOD review (Pillow).

No game launch or build. RGB metrics use original full-resolution bytes; image
differences describe a change, never constitute an automatic art-quality gate.
"""
from __future__ import annotations

import argparse
import csv
from datetime import datetime, timezone
import hashlib
import html
import json
import math
from pathlib import Path
import re
import shutil
import statistics

from PIL import Image, ImageChops, ImageDraw, ImageFont


def digest(path):
    with Path(path).open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def read_json(path):
    return json.loads(Path(path).read_text(encoding='utf-8-sig'))


def save_json(path, value):
    Path(path).write_text(json.dumps(value, ensure_ascii=False, indent=2, allow_nan=False) + '\n', encoding='utf-8')


def finite(value):
    result = float(value)
    if not math.isfinite(result):
        raise ValueError(f'Non-finite measurement: {value}')
    return result


def statistics_for(values):
    ordered = sorted(finite(value) for value in values)
    if not ordered:
        return None
    return {'samples': len(ordered), 'mean': statistics.fmean(ordered),
            'p95': ordered[math.ceil(.95 * len(ordered)) - 1], 'max': ordered[-1]}


def indexed_runs(manifest):
    result, occurrences = {}, {}
    for run in manifest['runs']:
        key = (run['scene'], run['mode'], run['band'])
        if not all(re.fullmatch(r'[A-Za-z0-9_-]+', token) for token in key):
            raise ValueError('Unsafe run identifier')
        occurrences[key] = occurrences.get(key, 0) + 1
        result[(*key, occurrences[key])] = run
    return result


def command_conditions(run):
    # Paths and executable identities are checked separately. All other flags,
    # including requested time/month, animation freeze and timing, must match.
    return sorted(arg for arg in run['command'][1:]
                  if not arg.startswith(('--perf-profile=', '--perf-capture=')))


def validate_identity(manifest, runtime=None):
    identity = manifest['identity']
    hashes = {'metroplex.exe': identity['exe_sha256'],
              **{f'shaders/{key}': value for key, value in identity['shader_sha256'].items()},
              **manifest['staged_material_sha256']}
    if not identity['shader_sha256'] or not manifest['staged_material_sha256']:
        raise ValueError('Missing shader/material identity evidence')
    if any(not re.fullmatch(r'[0-9a-f]{64}', value) for value in hashes.values()):
        raise ValueError('Malformed recorded SHA256')
    result = {'recorded_exe_sha256': identity['exe_sha256'], 'shader_count': len(identity['shader_sha256']),
              'material_file_count': len(manifest['staged_material_sha256']),
              'shader_set_sha256': hashlib.sha256(json.dumps(identity['shader_sha256'], sort_keys=True).encode()).hexdigest(),
              'material_set_sha256': hashlib.sha256(json.dumps(manifest['staged_material_sha256'], sort_keys=True).encode()).hexdigest(),
              'retained_runtime_verified': False, 'source_revision_verified': False}
    if runtime:
        exe = Path(runtime).resolve(strict=True)
        for name, expected in hashes.items():
            path = exe if name == 'metroplex.exe' else exe.parent / name
            if not path.is_file() or digest(path) != expected:
                raise ValueError(f'Retained runtime does not match recorded capture: {path}')
        result['retained_runtime_verified'] = True
    else:
        result['note'] = 'Capture-time recorded hashes; retained binaries were not independently rehashed.'
    return result


def validate_pair(before, after, old_run, new_run):
    for run in (old_run, new_run):
        if run.get('status') != 'passed' or run.get('validation_errors'):
            raise ValueError('An input run did not pass its capture validation')
        if run.get('legacy_zoom'):
            raise ValueError('Wall-clock legacy zoom is not a synchronized comparison')
    if command_conditions(old_run) != command_conditions(new_run):
        raise ValueError(f'Capture command conditions differ: {old_run["scene"]}/{old_run["mode"]}/{old_run["band"]}')
    if old_run.get('simulation') != new_run.get('simulation'):
        raise ValueError('Simulation mode differs')
    for manifest, run in ((before, old_run), (after, new_run)):
        for flag, key in (('time-of-day', 'hour'), ('month', 'month'), ('weather', 'weather')):
            if f'--{flag}={manifest["recipe"][key]}' not in run['command']:
                raise ValueError(f'Recorded command does not match recipe: {flag}')
        if run['mode'] == 'capture' and not all(flag in run['command'] for flag in
                ('--perf-paused', '--perf-frozen-animation', '--perf-still-camera')):
            raise ValueError('Visual comparison needs frozen animation, simulation and camera')
    recipe_keys = ('width', 'height', 'hour', 'month', 'weather', 'graphics', 'tuning', 'warmup_frames',
                   'capture_seconds', 'motion_seconds')
    for key in recipe_keys:
        if before['recipe'].get(key) != after['recipe'].get(key):
            raise ValueError(f'Recipe condition differs: {key}')
    scene_id = old_run['scene']
    scenes = [next(scene for scene in data['recipe']['scenes'] if scene['id'] == scene_id)
              for data in (before, after)]
    for key in ('fixture', 'camera', 'bands', 'anchor'):
        if scenes[0].get(key) != scenes[1].get(key):
            raise ValueError(f'Scene recipe differs: {scene_id}/{key}')
    a, b = old_run['actual'], new_run['actual']
    fields = ['width', 'height', 'graphics', 'vsync', 'weather', 'terrain_generator', 'terrain_fixture',
              'terrain_seed', 'actual_population', 'actual_city_active', 'requested_speed_at_end',
              'dynamic_resolution_target_ms', 'render_scale_mean', 'render_scale_minimum']
    fields += ['camera_pitch', 'camera_yaw', 'camera_fov']
    if old_run['mode'] == 'capture':
        fields += ['camera_x', 'camera_z', 'camera_height', 'camera_target_height',
                   'camera_eye_x', 'camera_eye_y', 'camera_eye_z']
    elif old_run['mode'] == 'pan':
        fields += ['camera_z', 'camera_height', 'perf_time_based_pan_origin_x', 'perf_time_based_camera']
    else:
        fields += ['camera_x', 'camera_z', 'perf_time_based_zoom']
    for key in fields:
        if key not in a or key not in b:
            raise ValueError(f'Missing actual capture condition: {key}')
        equal = a[key] == b[key] if key == 'weather' else math.isclose(
            finite(a[key]), finite(b[key]), rel_tol=1e-9, abs_tol=1e-5)
        if not equal:
            raise ValueError(f'Actual capture condition differs: {key}: {a[key]} / {b[key]}')
    for actual in (a, b):
        if finite(actual['dynamic_resolution_target_ms']) != 0 or finite(actual['render_scale_minimum']) != 1:
            raise ValueError('Comparison requires fixed full-resolution rendering with DRS disabled')
    result = {'matched_actual_fields': fields, 'time_and_season_evidence':
              'Matching recipe and command flags; this capture format does not report actual hour/month.'}
    if old_run['mode'] != 'capture':
        # A time-based path ends on different sample times at different FPS.
        # Terrain following can therefore change its terminal target height;
        # retain it as evidence, while matching the requested path and origin.
        if 'camera_target_height' not in a or 'camera_target_height' not in b:
            raise ValueError('Missing actual capture condition: camera_target_height')
        result['terminal_target_height'] = {'before': finite(a['camera_target_height']),
            'after': finite(b['camera_target_height']), 'comparison': 'recorded, not a fixed motion endpoint'}
    return result


CPU_COLUMNS = ('frame_ms', 'gpu_ms', 'pre_sim_ms', 'render_call_ms', 'input_frame_wait_ms', 'prepare_draw_ms',
               'resource_creation_ms', 'renderer_setup_ms', 'overview_snapshot_ms', 'overview_install_ms',
               'building_detail_stage_ms')


def run_metrics(folder, run):
    with (folder / 'perf.txt.frames.csv').open(newline='', encoding='utf-8-sig') as stream:
        rows = list(csv.DictReader(stream))
    if not rows:
        raise ValueError(f'No raw frame samples: {folder}')
    if run.get('motion', {}).get('frames', len(rows)) != len(rows):
        raise ValueError(f'Raw CSV frame count differs from recorded run: {folder}')
    if any(finite(row['frame_ms']) <= 0 or finite(row['render_scale']) != 1 for row in rows):
        raise ValueError(f'Invalid frame duration or non-unit render scale: {folder}')
    columns = [key for key in rows[0] if key in CPU_COLUMNS or key.startswith('vegetation_') and key.endswith('_ms')]
    actual = run['actual']
    counter_keys = [key for key in actual if key.startswith(('vegetation_', 'foliage_'))
                    or key in ('gpu_vegetation_ms', 'api_draw_vegetation', 'api_draw_calls', 'draw_calls', 'cpu_ms')]
    counters = {}
    for key in counter_keys:
        try:
            counters[key] = finite(actual[key])
        except ValueError:
            counters[key] = actual[key]
    maximum = max(rows, key=lambda row: finite(row['frame_ms']))
    return {'raw_csv_sha256': digest(folder / 'perf.txt.frames.csv'), 'frames': len(rows),
            'timings_ms': {key: statistics_for(row[key] for row in rows) for key in columns},
            'maximum_frame': {key: finite(maximum[key]) for key in columns}, 'reported_counters': counters,
            'scope': 'Capture timings are diagnostic only.' if run['mode'] == 'capture' else
                     'Synchronized camera microbenchmark; no screenshot readback; simulation ' + run['simulation']}


def compare_metrics(before, after):
    timings = {key: {stat: after['timings_ms'][key][stat] - before['timings_ms'][key][stat]
                     for stat in ('mean', 'p95', 'max')}
               for key in before['timings_ms'].keys() & after['timings_ms'].keys()}
    a, b = before['reported_counters'], after['reported_counters']
    counters = {key: {'before': a.get(key), 'after': b.get(key),
                      'delta': b[key] - a[key] if isinstance(a.get(key), (float, int)) and
                      isinstance(b.get(key), (float, int)) else None}
                for key in sorted(a.keys() | b.keys())}
    return {'before': before, 'after': after, 'timing_delta_ms': timings, 'counters': counters,
            'note': 'Missing counters are null, never zero. Runtime-including-warmup counters are not per-frame costs.'}


def color_coverage(image):
    hue, saturation, value = image.convert('HSV').split()
    chromatic = ImageChops.multiply(saturation.point(lambda x: 255 if x >= 46 else 0),
                                   value.point(lambda x: 255 if x >= 20 else 0))
    ranges = {'green': ((43, 121),), 'yellow_brown': ((11, 43),),
              'blue_cyan': ((121, 192),), 'red_magenta': ((0, 11), (213, 256))}
    result = {}
    for name, intervals in ranges.items():
        mask = hue.point(lambda x: 255 if any(lo <= x < hi for lo, hi in intervals) else 0)
        result[name] = ImageChops.multiply(mask, chromatic).histogram()[255] / (image.width * image.height)
    result['neutral'] = saturation.point(lambda x: 255 if x < 46 else 0).histogram()[255] / (image.width * image.height)
    return result


def pixel_metrics(before, after):
    a, b = before.convert('RGB'), after.convert('RGB')
    if a.size != b.size:
        raise ValueError('Images must have identical pixel dimensions')
    difference = ImageChops.difference(a, b)
    channels = difference.split()
    histogram = difference.histogram()
    absolute = sum((i % 256) * count for i, count in enumerate(histogram))
    squared = sum((i % 256) ** 2 * count for i, count in enumerate(histogram))
    maximum_histogram = ImageChops.lighter(ImageChops.lighter(channels[0], channels[1]), channels[2]).histogram()
    count = a.width * a.height
    coverage_a, coverage_b = color_coverage(a), color_coverage(b)
    def coarse_colors(image):
        # Fixed RGB cube, not an adaptive palette that could hide color loss.
        return {rgb: n / count for n, rgb in image.point(lambda x: x & 224).getcolors(512)}
    ca, cb = coarse_colors(a), coarse_colors(b)
    return {'size': list(a.size), 'exact_rgb_bytes_equal': a.tobytes() == b.tobytes(),
            'absolute_rgb_error_sum': absolute, 'rgb_sample_count': 3 * count,
            'mae_rgb_0_255': absolute / (3 * count), 'rmse_rgb_0_255': math.sqrt(squared / (3 * count)),
            'changed_pixel_count': count - maximum_histogram[0],
            'changed_pixel_fraction': (count - maximum_histogram[0]) / count,
            'pixels_max_channel_difference_gt8_fraction': sum(maximum_histogram[9:]) / count,
            'max_channel_difference': max(i for i, n in enumerate(maximum_histogram) if n),
            'coarse_rgb_histogram_total_variation': .5 * sum(abs(ca.get(k, 0) - cb.get(k, 0)) for k in ca.keys() | cb.keys()),
            'color_coverage': {key: {'before_fraction': coverage_a[key], 'after_fraction': coverage_b[key],
                                    'delta_percentage_points': 100 * (coverage_b[key] - coverage_a[key])}
                               for key in coverage_a},
            'color_note': 'Whole-frame HSV color area, not semantic plant segmentation. Sky/water/buildings can contribute.'}


def font(size=18):
    for path in ('C:/Windows/Fonts/arial.ttf', '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf'):
        if Path(path).is_file():
            return ImageFont.truetype(path, size)
    return ImageFont.load_default()


def side_by_side(before, after, label):
    result = Image.new('RGB', (before.width * 2, before.height + 36), '#15202d')
    result.paste(before, (0, 36)); result.paste(after, (before.width, 36))
    draw = ImageDraw.Draw(result)
    draw.text((12, 8), 'BEFORE | ' + label, fill='white', font=font())
    draw.text((before.width + 12, 8), 'AFTER | ' + label, fill='white', font=font())
    return result


# Identical normalized areas in every before/after pair. These are diagnostic
# crops, not a semantic mask or regions selected after seeing a favorable diff.
DEFAULT_CROPS = {'center': (.25, .25, .75, .75), 'right': (.5, .25, 1, .75),
                 'foreground': (.25, .5, .75, 1)}
SHORE_CROPS = {'canopy': (.52, .12, 1, .58), 'distant-shore': (0, .08, .46, .42),
               'foreground': (.25, .5, .75, 1)}


def crop_box(size, normalized):
    if len(normalized) != 4 or not (0 <= normalized[0] < normalized[2] <= 1 and
                                    0 <= normalized[1] < normalized[3] <= 1):
        raise ValueError('Crop must be a nonempty normalized x0,y0,x1,y1 rectangle')
    box = tuple(round(value * size[i % 2]) for i, value in enumerate(normalized))
    if box[0] == box[2] or box[1] == box[3]:
        raise ValueError('Crop is empty at this image resolution')
    return box


def html_report(output, report):
    cards = []
    for pair in report['pairs']:
        if 'images' not in pair:
            continue
        image, pixels = pair['images'], pair['pixels']
        label = html.escape('/'.join(map(str, pair['key'])))
        cards.append(f'''<section><h2>{label}</h2><div class="viewer" style="aspect-ratio:{pixels['size'][0]}/{pixels['size'][1]}">
<img src="{image['after']}" alt="After"><img class="before" src="{image['before']}" alt="Before"></div>
<div class="controls"><span>BEFORE ←</span><input type="range" min="0" max="100" value="50" aria-label="Before after split"><span>→ AFTER</span>
<button data-mode="before">Before</button><button data-mode="after">After</button><button data-mode="split">Split</button></div>
<p><a href="{image['side_by_side']}">Full-resolution side by side</a> · <a href="{image['before']}">Before original</a> · <a href="{image['after']}">After original</a> · RGB bytes equal: {str(pixels['exact_rgb_bytes_equal']).lower()}
 · MAE (RGB 0–255): {pixels['mae_rgb_0_255']!r} · changed pixels: {pixels['changed_pixel_count']}</p>
<details><summary>Same-position original-pixel crops</summary>''' + ''.join(
            f'<figure><a href="{crop["image"]}"><img class="crop" src="{crop["image"]}"></a>'
            f'<figcaption>{html.escape(crop["name"])} · pixel rectangle {crop["pixel_box"]}</figcaption></figure>'
            for crop in pair.get('crops', [])) + '</details></section>')
    rows = []
    for pair in report['pairs']:
        if pair['key'][1] == 'capture':
            continue
        metrics = pair['metrics']
        def timing(side, column, stat):
            value = metrics[side]['timings_ms'].get(column)
            return f'{value[stat]:.3f}' if value else 'unavailable'
        def counter(side, key):
            value = metrics[side]['reported_counters'].get(key)
            return f'{value:.3f}' if isinstance(value, (int, float)) else 'unavailable'
        values = ['/'.join(map(str, pair['key']))]
        for column, stat in (('pre_sim_ms', 'p95'), ('pre_sim_ms', 'max'), ('render_call_ms', 'max'), ('frame_ms', 'p95')):
            values.append(timing('before', column, stat) + ' → ' + timing('after', column, stat))
        values += [counter('before', key) + ' → ' + counter('after', key)
                   for key in ('gpu_vegetation_ms', 'api_draw_vegetation')]
        rows.append('<tr>' + ''.join('<td>' + html.escape(value) + '</td>' for value in values) + '</tr>')
    summary = html.escape(json.dumps(report['identity'], ensure_ascii=False, indent=2))
    page = '''<!doctype html><html lang="ja"><meta charset="utf-8"><meta name="viewport" content="width=device-width">
<title>Vegetation screen LOD comparison</title><style>
body{margin:24px auto;padding:0 18px;max-width:1600px;background:#101722;color:#e2eaf4;font:16px/1.6 system-ui}a{color:#8fc8ff}
.viewer{position:relative;background:#000;overflow:hidden}.viewer img{position:absolute;width:100%;height:100%;object-fit:contain}.before{clip-path:inset(0 50% 0 0)}
.controls{display:flex;gap:12px;align-items:center;flex-wrap:wrap}input{flex:1}button{padding:7px 12px}section{margin:36px 0}table{border-collapse:collapse;width:100%;font-size:13px}td,th{border:1px solid #456;padding:8px;text-align:left}pre{white-space:pre-wrap;font-size:12px}.crop{max-width:100%}figure{margin:16px 0}
</style><h1>植生LOD Before / After</h1><p>同じ撮影条件の原画像です。スライダーと切替で色の面積・まとまり・輪郭を確認してください。数値差分は画質の合否判定ではありません。色面積は画面全体のHSV分類で、植物だけの識別ではありません。</p>
<p>静止画のFPSは性能比較に使いません。移動計測は記録されたsimulation状態を伴うcamera microbenchmarkです。CPU/GPU時間は重なるため合算しません。p95はnearest-rank、欠けたcounterはunavailableです。</p>
<p><a href="contact-sheet.png">Contact sheet</a> · <a href="comparison.json">Full precision metrics / validation JSON</a></p>
<details><summary>Executable / shader / material identity evidence</summary><pre>''' + summary + '''</pre></details>
<h2>移動中の計測（before → after、ms）</h2><table><tr><th>Case</th><th>pre-sim p95</th><th>pre-sim max</th><th>render-call max</th><th>frame p95</th><th>vegetation GPU mean</th><th>vegetation draw calls</th></tr>''' + ''.join(rows) + '</table>' + ''.join(cards) + '''
<script>for(const section of document.querySelectorAll('section')){const before=section.querySelector('.before'),slider=section.querySelector('input');const show=v=>before.style.clipPath=`inset(0 ${100-v}% 0 0)`;slider.oninput=()=>show(Number(slider.value));for(const button of section.querySelectorAll('button'))button.onclick=()=>{slider.value=button.dataset.mode==='before'?100:button.dataset.mode==='after'?0:50;show(Number(slider.value));};}</script></html>'''
    (output / 'index.html').write_text(page, encoding='utf-8')


def compare(before_path, after_path, output, scenes=None, allow_partial=False, before_runtime=None, after_runtime=None,
            crops=None):
    before_path, after_path, output = map(Path, (before_path, after_path, output))
    before_path = before_path / 'manifest.json' if before_path.is_dir() else before_path
    after_path = after_path / 'manifest.json' if after_path.is_dir() else after_path
    before, after = read_json(before_path), read_json(after_path)
    if not allow_partial and any(data.get('status') != 'passed' for data in (before, after)):
        raise ValueError('Both capture batches must have passed; partial review requires --allow-partial')
    identities = {'before': validate_identity(before, before_runtime), 'after': validate_identity(after, after_runtime)}
    if before['staged_material_sha256'] != after['staged_material_sha256']:
        raise ValueError('Staged material hashes differ; isolate material changes before attributing differences to LOD')
    if before.get('hardware') != after.get('hardware'):
        raise ValueError('Recorded hardware/driver identity differs')
    identities['exe_changed'] = before['identity']['exe_sha256'] != after['identity']['exe_sha256']
    a, b = before['identity']['shader_sha256'], after['identity']['shader_sha256']
    identities['changed_shaders'] = sorted(k for k in a.keys() | b.keys() if a.get(k) != b.get(k))
    identities['materials_identical'] = True
    old, new = indexed_runs(before), indexed_runs(after)
    if scenes:
        old = {k: v for k, v in old.items() if k[0] in scenes}
        new = {k: v for k, v in new.items() if k[0] in scenes}
    missing = sorted(old.keys() ^ new.keys())
    if missing and not allow_partial:
        raise ValueError(f'Unpaired runs: {missing}')
    scene_order = {scene['id']: index for index, scene in enumerate(before['recipe']['scenes'])}
    keys = sorted(old.keys() & new.keys(), key=lambda key: (scene_order[key[0]],
        {'capture': 0, 'pan': 1, 'zoom': 2}.get(key[1], 3), {'near': 0, 'normal': 1, 'far': 2}[key[2]], key[3]))
    if not keys:
        raise ValueError('No paired runs')
    report = {'schema_version': 1, 'created_utc': datetime.now(timezone.utc).isoformat(),
              'purpose': 'Recorded before/after evidence; final visual judgment belongs to the user.',
              'before_manifest': str(before_path.resolve()), 'after_manifest': str(after_path.resolve()),
              'before_manifest_sha256': digest(before_path), 'after_manifest_sha256': digest(after_path),
              'identity': identities, 'partial': bool(missing) or after.get('status') != 'passed',
              'selected_scenes': scenes,
              'unpaired_runs': missing, 'percentile_method': 'nearest-rank ceil(0.95*N)', 'pairs': []}
    images = []
    if crops is not None and any(not re.fullmatch(r'[A-Za-z0-9_-]+', name) for name in crops):
        raise ValueError('Unsafe crop identifier')
    for key in keys:
        old_run, new_run = old[key], new[key]
        name = '-'.join(map(str, key))
        folders = [path.parent / name for path in (before_path, after_path)]
        pair = {'key': key, 'validation': validate_pair(before, after, old_run, new_run),
                'metrics': compare_metrics(run_metrics(folders[0], old_run), run_metrics(folders[1], new_run))}
        if key[1] == 'capture':
            paths = [folder / 'perf.txt.scene.png' for folder in folders]
            for path, run in zip(paths, (old_run, new_run)):
                if digest(path) != run['image_sha256']:
                    raise ValueError(f'Image differs from its recorded SHA256: {path}')
            with Image.open(paths[0]) as source_a, Image.open(paths[1]) as source_b:
                a, b = source_a.convert('RGB'), source_b.convert('RGB')
            if a.size != (before['recipe']['width'], before['recipe']['height']):
                raise ValueError('PNG dimensions differ from recipe')
            pair['pixels'] = pixel_metrics(a, b)
            pair['images'] = {'before': name + '-before.png', 'after': name + '-after.png',
                              'side_by_side': name + '-pair.png',
                              'before_source_sha256': digest(paths[0]), 'after_source_sha256': digest(paths[1])}
            pair['crops'] = []
            selected_crops = crops if crops is not None else SHORE_CROPS if key[0] == 'shore' else DEFAULT_CROPS
            for crop_name, rectangle in selected_crops.items():
                box = crop_box(a.size, rectangle)
                pair['crops'].append({'name': crop_name, 'normalized_box': rectangle, 'pixel_box': box,
                                      'image': name + '-' + crop_name + '.png',
                                      'pixels': pixel_metrics(a.crop(box), b.crop(box))})
            images.append((pair, paths, a, b))
        report['pairs'].append(pair)
    # Validate all evidence before publishing review images. Never overwrite a
    # prior review or recalculate metrics from the resized contact sheet.
    output.mkdir(parents=True, exist_ok=False)
    thumbnails = []
    for pair, paths, a, b in images:
        for label, path in zip(('before', 'after'), paths):
            shutil.copy2(path, output / pair['images'][label])
        combined = side_by_side(a, b, '/'.join(map(str, pair['key'])))
        combined.save(output / pair['images']['side_by_side'])
        for crop in pair['crops']:
            box = crop['pixel_box']
            side_by_side(a.crop(box), b.crop(box), crop['name']).save(output / crop['image'])
        thumb_a, thumb_b = a.copy(), b.copy()
        thumb_a.thumbnail((480, 300), Image.Resampling.LANCZOS)
        thumb_b.thumbnail((480, 300), Image.Resampling.LANCZOS)
        thumbnails.append(side_by_side(thumb_a, thumb_b, '/'.join(map(str, pair['key']))))
    if thumbnails:
        columns = min(3, len(thumbnails)); width = max(image.width for image in thumbnails)
        height = max(image.height for image in thumbnails)
        sheet = Image.new('RGB', (columns * width, math.ceil(len(thumbnails) / columns) * height), '#15202d')
        for i, image in enumerate(thumbnails):
            sheet.paste(image, ((i % columns) * width, (i // columns) * height))
        sheet.save(output / 'contact-sheet.png')
    save_json(output / 'comparison.json', report)
    html_report(output, report)
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--before', type=Path, required=True)
    parser.add_argument('--after', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True, help='Fresh output directory')
    parser.add_argument('--scenes', nargs='+')
    parser.add_argument('--allow-partial', action='store_true')
    parser.add_argument('--before-runtime', type=Path, help='Retained before exe to independently verify recorded hashes')
    parser.add_argument('--after-runtime', type=Path, help='Retained after exe to independently verify recorded hashes')
    parser.add_argument('--crop-config', type=Path, help='JSON object of named normalized [x0,y0,x1,y1] crops')
    args = parser.parse_args()
    result = compare(args.before, args.after, args.output, args.scenes, args.allow_partial,
                     args.before_runtime, args.after_runtime,
                     read_json(args.crop_config) if args.crop_config else None)
    print(json.dumps({'pairs': len(result['pairs']), 'partial': result['partial'], 'output': str(args.output)}, indent=2))


if __name__ == '__main__':
    main()

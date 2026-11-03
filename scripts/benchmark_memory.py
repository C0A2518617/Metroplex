"""Run an isolated city and retain reproducible performance and memory data."""
import argparse
import csv
import hashlib
import json
import os
import math
from pathlib import Path
import statistics
import shutil
import subprocess
import time
import ctypes
from ctypes import wintypes
import threading


def observe_process_memory(process, stop, result):
    class Counters(ctypes.Structure):
        _fields_ = [('cb', wintypes.DWORD), ('faults', wintypes.DWORD)] + [
            (name, ctypes.c_size_t) for name in ('peak_ws', 'ws', 'peak_paged', 'paged',
            'peak_nonpaged', 'nonpaged', 'commit', 'peak_commit', 'private')]
    query = ctypes.WinDLL('psapi', use_last_error=True).GetProcessMemoryInfo
    query.argtypes = [wintypes.HANDLE, ctypes.POINTER(Counters), wintypes.DWORD]
    query.restype = wintypes.BOOL
    while True:
        counters = Counters(); counters.cb = ctypes.sizeof(counters)
        if query(wintypes.HANDLE(int(process._handle)), ctypes.byref(counters), counters.cb):
            result['peak_working_set_bytes'] = max(result.get('peak_working_set_bytes', 0), counters.peak_ws)
            result['peak_commit_bytes'] = max(result.get('peak_commit_bytes', 0), counters.peak_commit)
        if stop.wait(.5):
            return


def wait_for_process(process, timeout, command):
    """Reap a live game on timeout or interruption before leaving the context."""
    try:
        process.wait(timeout=timeout)
        if process.returncode:
            raise subprocess.CalledProcessError(process.returncode, command)
    except BaseException:
        if process.poll() is None:
            process.kill()
            process.wait()
        raise


def summarize(directory):
    rows = list(csv.DictReader((directory / 'perf.txt.telemetry.csv').open()))
    settled = [row for row in rows if float(row['seconds']) >= 10]
    if len(settled) < 3:
        raise RuntimeError('fewer than three settled telemetry samples')
    return {key: {'median_bytes': statistics.median(int(row[key]) for row in settled),
                  'max_sampled_bytes': max(int(row[key]) for row in rows)}
            for key in ('private_bytes', 'working_set', 'local_vram')}


def summarize_performance(directory):
    values = {}
    for line in (directory / 'perf.txt').read_text(encoding='utf-8').splitlines():
        if '=' in line:
            key, value = line.split('=', 1)
            values[key] = value
    keys = ('fps', 'fps_1p_low', 'frame_time_p95_ms', 'frame_time_p99_ms',
            'gpu_ms', 'gpu_shadow_ms', 'gpu_shadow_static_ms',
            'gpu_shadow_copy_ms', 'gpu_shadow_dynamic_ms',
            'gpu_shadow_near_ground_ms', 'gpu_shadow_near_roads_ms',
            'gpu_shadow_near_foliage_ms', 'gpu_shadow_near_authored_ms',
            'gpu_shadow_near_detail_ms',
            'shadow_static_redraw_cascades_per_frame',
            'shadow_live_refresh_cascades_per_frame',
            'static_shadow_bind_enabled', 'visible_water_gate_enabled',
            'static_shadow_bind_enabled_frames', 'visible_water_gate_enabled_frames',
            'specialized_terrain_enabled_frames', 'specialized_terrain_selected_frames',
            'perspective_temporal_enabled_frames', 'perspective_temporal_selected_frames',
            'normal_composite_selected_frames', 'ground_air_lut_selected_frames',
            'cloud_volume_lut_selected_frames',
            'virtual_material_selected_frames', 'virtual_material_fill_count',
            'virtual_material_invalidations', 'virtual_material_cached_triangles',
            'virtual_material_fallback_triangles', 'virtual_material_bytes_peak',
            'water_predication_enabled_frames', 'water_predication_issued_frames',
            'water_predication_result_valid_frames', 'water_predication_result_visible_frames',
            'water_occlusion_query_draws',
            'shadow_dynamic_caster_cascades', 'shadow_static_bind_cascades',
            'water_visible_page_candidates', 'water_scene_copy_passes',
            'terrain_material_cache_enabled_frames', 'terrain_material_cache_hit_frames',
            'terrain_material_cache_fill_frames', 'terrain_material_cache_invalidated_frames',
            'terrain_material_cache_bytes_peak',
            'continuous_water_cull_enabled_frames', 'continuous_water_source_indices',
            'continuous_water_visible_indices',
            'water_empty_passes_skipped', 'gpu_terrain_roads_ms',
            'gpu_buildings_ms', 'gpu_water_ms', 'gpu_post_ms',
            'gpu_early_buildings_ms', 'gpu_early_building_color_ms',
            'gpu_early_fallback_depth_ms', 'gpu_terrain_detail_ms',
            'gpu_early_building_mesh_ms', 'gpu_early_building_tiles_ms',
            'gpu_early_building_wind_ms',
            'gpu_roads_transport_ms', 'gpu_vegetation_ms',
            'gpu_late_buildings_ms', 'gpu_glass_ms',
            'gpu_glass_transport_ms', 'gpu_glass_parked_ms', 'gpu_glass_authored_ms',
            'gpu_post_ao_ms', 'gpu_post_temporal_ms',
            'gpu_post_bloom_ms', 'gpu_post_composite_ms',
            'gpu_post_cloud_lut_ms', 'gpu_post_ground_air_lut_ms', 'gpu_post_tonemap_ms',
            'sim_ms', 'simulation_to_wall_ratio',
            'simulation_completion_ratio', 'gpu_budget_final_tier',
            'gpu_budget_tier_0_frames', 'gpu_budget_tier_1_frames',
            'gpu_budget_tier_2_frames', 'gpu_budget_tier_3_frames')
    result = {key: float(values[key]) for key in keys if key in values}
    with (directory / 'perf.txt.frames.csv').open(newline='') as frame_file:
        frames = [float(row['frame_ms']) for row in csv.DictReader(frame_file)]
    if frames:
        ordered = sorted(frames)
        result['frame_time_p50_ms'] = statistics.median(ordered)
        result['frame_time_p95_ms'] = ordered[math.ceil(.95 * len(ordered)) - 1]
        result['frame_time_p99_ms'] = ordered[math.ceil(.99 * len(ordered)) - 1]
        result['frame_time_max_ms'] = max(frames)
        result['frames_over_60fps_budget_percent'] = 100 * sum(ms > 1000 / 60 for ms in frames) / len(frames)
        result['frames_over_30fps_budget_percent'] = 100 * sum(ms > 1000 / 30 for ms in frames) / len(frames)
    return result


def runtime_controls(environment, disable_loading_prefetch):
    # Default-on options are disabled only by the exact override "0". Save
    # raw values as well as expected state; runtime output proves selection.
    default_on = {
        'coarse_shadow_snap': 'METROPLEX_EXPERIMENTAL_COARSE_SHADOW_SNAP',
        'ground_air_lut': 'METROPLEX_EXPERIMENTAL_GROUND_AIR_LUT',
        'normal_composite': 'METROPLEX_EXPERIMENTAL_NORMAL_COMPOSITE',
        'perspective_temporal': 'METROPLEX_EXPERIMENTAL_PERSPECTIVE_TEMPORAL',
        'specialized_terrain': 'METROPLEX_EXPERIMENTAL_SPECIALIZED_TERRAIN',
        'terrain_material_cache': 'METROPLEX_EXPERIMENTAL_TERRAIN_MATERIAL_CACHE',
        'water_range_cull': 'METROPLEX_EXPERIMENTAL_WATER_RANGE_CULL',
        'water_predication': 'METROPLEX_EXPERIMENTAL_WATER_PREDICATION',
        'static_shadow_bind': 'METROPLEX_EXPERIMENTAL_STATIC_SHADOW_BIND',
        'visible_water': 'METROPLEX_EXPERIMENTAL_VISIBLE_WATER',
    }
    controls = {name + '_requested': environment.get(variable) != '0'
                for name, variable in default_on.items()}
    controls['default_on_overrides'] = {variable: environment.get(variable)
                                        for variable in default_on.values()}
    controls.update({
        # Effective environment settings, not proof that a GPU path ran;
        # frame metrics remain the authority for actual selection.
        'virtual_material_packed_normal_effective': environment.get('METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL_PACKED_NORMAL') != '0',
        'virtual_material_compact_effective': environment.get('METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL_COMPACT') != '0',
        'virtual_material_compact_override': environment.get('METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL_COMPACT'),
        'virtual_material_bytes_per_texel_effective': 8 if environment.get('METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL_COMPACT') != '0' else (12 if environment.get('METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL_PACKED_NORMAL') != '0' else 16),
        'small_noise_prefix_effective': environment.get('METROPLEX_EXPERIMENTAL_SMALL_NOISE_PREFIX') != '0',
        'cloud_volume_lut_requested': environment.get('METROPLEX_EXPERIMENTAL_CLOUD_VOLUME_LUT') != '0',
        'cloud_volume_lut_override': environment.get('METROPLEX_EXPERIMENTAL_CLOUD_VOLUME_LUT'),
        'cloud_volume_scale_effective': 2 if environment.get('METROPLEX_CLOUD_VOLUME_SCALE') == '2' else 4,
        'virtual_material_fill_budget_effective': 2 if environment.get('METROPLEX_VIRTUAL_MATERIAL_FILL_BUDGET') == '2' else 1,
        'shadow_snap_step_effective': 16 if environment.get('METROPLEX_EXPERIMENTAL_SHADOW_SNAP_STEP') == '16' else 32,
        'virtual_material_requested': environment.get('METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL') != '0',
        'virtual_material_override': environment.get('METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL'),
        'ground_air_lut_override': environment.get('METROPLEX_EXPERIMENTAL_GROUND_AIR_LUT'),
        'coarse_shadow_snap_override': environment.get('METROPLEX_EXPERIMENTAL_COARSE_SHADOW_SNAP'),
        'water_query_every_frame_requested': environment.get('METROPLEX_WATER_QUERY_EVERY_FRAME') == '1',
        'water_query_every_frame_override': environment.get('METROPLEX_WATER_QUERY_EVERY_FRAME'),
        'raster_shadow_copy_requested': environment.get('METROPLEX_EXPERIMENTAL_RASTER_SHADOW_COPY') == '1',
        'pipeline_cache_requested': environment.get('METROPLEX_ENABLE_PIPELINE_CACHE') == '1' and
                                    environment.get('METROPLEX_DISABLE_PIPELINE_CACHE') != '1',
        'pipeline_cache_disable_override': environment.get('METROPLEX_DISABLE_PIPELINE_CACHE') == '1',
        'loading_prefetch_requested': not disable_loading_prefetch,
    })
    return controls


def build_command(args, output, profile):
    scenario = args.scenario or ('static' if args.city_source else 'city200k')
    command = [str(args.exe.resolve())]
    if args.city_source:
        command += [f'--perf-city-source={args.city_source.resolve()}']
    else:
        command += [f'--play-city={args.city or "200000"}']
        if args.terrain != 'natural':
            command += ['--flat-terrain']
        if args.seed is not None:
            command += [f'--seed={args.seed}']
    command += [f'--perf-scenario={scenario}', '--perf-ui-soak',
               f'--perf-profile={profile}', f'--perf-capture={output / "perf.txt"}',
               f'--perf-seconds={args.seconds}', f'--perf-warmup={args.warmup}', '--perf-require-ready-scene',
               '--perf-width=1920', '--perf-height=1080',
               f'--perf-camera-height={args.height}']
    if not getattr(args, 'no_scene_capture', False):
        command += ['--perf-scene-capture', '--perf-scene-png']
    if args.live:
        command += [f'--perf-fixed-speed={args.speed}']
    else:
        command += ['--perf-paused']
    if args.cpu_serial:
        command += ['--perf-cpu-serial']
    if args.disable_loading_prefetch:
        command += ['--perf-disable-loading-prefetch']
    if not getattr(args, 'ui_preview', False):
        command += ['--perf-no-ui-preview']
    if args.time_based_camera:
        command += ['--perf-time-based-camera']
    if args.freeze_animation:
        command += ['--perf-frozen-animation']
    if args.still:
        command += ['--perf-still-camera']
    if args.still or args.fixed_ui:
        command += ['--perf-fixed-ui']
    if args.hour:
        command += [f'--time-of-day={args.hour}']
    if args.weather:
        command += [f'--weather={args.weather}']
    return command, scenario


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--exe', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    city = parser.add_mutually_exclusive_group()
    city.add_argument('--city', help='population or named city fixture (default: 200000)')
    city.add_argument('--city-source', type=Path, help='load this isolated city save, including its terrain and seed')
    parser.add_argument('--terrain', choices=('flat', 'natural'), help='fixture terrain; defaults to flat')
    parser.add_argument('--seed', type=int, help='fixture and terrain seed; not valid with --city-source')
    parser.add_argument('--weather', choices=('clear', 'rain'), help='explicit fixed weather')
    parser.add_argument('--height', default='145')
    parser.add_argument('--scenario', help='camera scenario (default: static for a save, city200k for a fixture)')
    parser.add_argument('--compare', type=Path)
    parser.add_argument('--tuning', type=Path)
    parser.add_argument('--still', action='store_true')
    parser.add_argument('--no-scene-capture', action='store_true', help='omit the scene screenshot and GPU readback')
    parser.add_argument('--ui-preview', action='store_true', help='include the 15-second WebView preview capture in the soak')
    parser.add_argument('--freeze-animation', action='store_true', help='freeze renderer animation for reproducible image comparisons')
    parser.add_argument('--time-based-camera', action='store_true', help='move pan camera by elapsed time for paired comparisons')
    parser.add_argument('--fixed-ui', action='store_true', help='disable automated UI activity while keeping camera motion')
    parser.add_argument('--hour')
    parser.add_argument('--warmup', default='60', help='warmup frames after the scene is ready')
    parser.add_argument('--seconds', default='30', help='capture duration in seconds')
    parser.add_argument('--live', action='store_true', help='run the simulation at the selected speed')
    parser.add_argument('--speed', choices=('1', '2', '10', '100'), default='1')
    parser.add_argument('--cpu-serial', action='store_true', help='serialize background construction for UMA contention diagnosis')
    parser.add_argument('--disable-loading-prefetch', action='store_true',
                        help='compare demand-only tile preparation using the same executable')
    parser.add_argument('--timeout', type=float, help='optional native process timeout in seconds')
    parser.add_argument('--performance-only', action='store_true',
                        help='allow short captures without settled memory samples')
    args = parser.parse_args()
    if args.time_based_camera and (args.scenario != 'pan' or args.still):
        parser.error('--time-based-camera requires --scenario pan without --still')
    if args.city == '0':
        parser.error('--city 0 is unsupported; use --city-source with an empty-city save')
    if args.city_source and (args.terrain is not None or args.seed is not None):
        parser.error('--city-source retains saved terrain and seed; omit --terrain and --seed')
    if args.city_source and not args.city_source.is_file():
        parser.error('--city-source must name an existing save file')
    if args.seed is not None and not 0 <= args.seed <= (1 << 64) - 1:
        parser.error('--seed must be an unsigned 64-bit integer')
    if args.timeout is not None and not (math.isfinite(args.timeout) and args.timeout > 0):
        parser.error('--timeout must be positive')
    if args.performance_only and args.compare:
        parser.error('--compare requires memory samples')
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    profile = output / 'profile'
    if args.tuning:
        (profile / 'Metroplex').mkdir(parents=True)
        shutil.copyfile(args.tuning, profile / 'Metroplex' / 'visual_inspector.ini')
    command, scenario = build_command(args, output, profile)
    controls = runtime_controls(os.environ, args.disable_loading_prefetch)
    metadata = {'runtime_controls': controls, 'scene_capture_requested': not args.no_scene_capture, 'timeout_seconds': args.timeout,
                'requested': {'city': args.city or (None if args.city_source else '200000'),
                              'city_source': str(args.city_source.resolve()) if args.city_source else None,
                              'city_source_sha256': hashlib.sha256(args.city_source.read_bytes()).hexdigest() if args.city_source else None,
                              'terrain': ('saved' if args.city_source else args.terrain or 'flat'),
                              'seed': args.seed, 'scenario': scenario, 'weather': args.weather,
                              'hour': args.hour, 'camera_height': args.height,
                              'camera': 'still' if args.still else 'scenario',
                              'time_based_camera': args.time_based_camera,
                              'freeze_animation': args.freeze_animation,
                              'fixed_ui': args.still or args.fixed_ui,
                              'ui_preview_capture': args.ui_preview,
                              'simulation': 'live' if args.live else 'paused',
                              'speed': args.speed if args.live else None,
                              'quality': 'isolated profile default or tuning; see actual graphics field',
                              'profile': str(profile)},
                'runner_sha256': hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
                'command': command, 'exe_sha256': hashlib.sha256(args.exe.read_bytes()).hexdigest(),
                'shader_sha256': {path.name: hashlib.sha256(path.read_bytes()).hexdigest()
                                  for path in sorted((args.exe.parent / 'shaders').glob('*.cso'))},
                'tuning_sha256': hashlib.sha256(args.tuning.read_bytes()).hexdigest() if args.tuning else None,
                'settled_sample_start_seconds': 10, 'units': 'bytes',
                'water_predication_note': 'Queries may be sampled on a cadence; results are delayed fence-completed readbacks. water_scene_copy_passes counts CPU-submitted passes, including GPU-predicated skips.',
                'note': 'UMA GPU memory overlaps system memory; do not add the RAM and GPU savings.'}
    (output / 'run.json').write_text(json.dumps(metadata, indent=2), encoding='utf-8')
    env = dict(os.environ, LOCALAPPDATA=str(profile))
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = 0
    started = time.perf_counter()
    process_memory = {}
    with (output / 'stdout.log').open('w', encoding='utf-8') as log:
        with subprocess.Popen(command, env=env, startupinfo=startup, stdout=log,
                              stderr=subprocess.STDOUT) as process:
            stop = threading.Event()
            observer = threading.Thread(target=observe_process_memory,
                                        args=(process, stop, process_memory), daemon=True)
            observer.start()
            try:
                wait_for_process(process, args.timeout, command)
            finally:
                stop.set(); observer.join()
    # Record values emitted by the game, not guessed settings from arguments.
    actual_fields = ('actual_population', 'actual_city_active', 'weather', 'terrain_fixture',
                     'terrain_generator', 'terrain_seed', 'graphics', 'vsync', 'perf_cap_60')
    report_values = dict(line.split('=', 1) for line in
                         (output / 'perf.txt').read_text(encoding='utf-8').splitlines() if '=' in line)
    metadata['actual'] = {key: report_values.get(key) for key in actual_fields}
    (output / 'run.json').write_text(json.dumps(metadata, indent=2), encoding='utf-8')
    result = {'process_wall_seconds': time.perf_counter() - started,
              'process_memory': process_memory,
              'process_memory_scope': 'Native game process only; Windows peak counters; UMA GPU memory overlaps RAM.',
              'performance': summarize_performance(output)}
    if not args.performance_only:
        result['after'] = summarize(output)
    if args.compare and not args.performance_only:
        result['before'] = summarize(args.compare)
        result['saved_GB'] = {key: (result['before'][key]['median_bytes'] - result['after'][key]['median_bytes']) / 1e9
                              for key in result['after']}
    (output / 'memory.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    print(json.dumps(result, indent=2))

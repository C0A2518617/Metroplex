#!/usr/bin/env python3
"""Metroplex Benchmark: isolated, visible, fixed-condition performance tour."""
from __future__ import annotations

import argparse
import csv
import ctypes
from datetime import datetime
import hashlib
import html
import json
import math
import os
from pathlib import Path
import platform
import queue
import statistics
import subprocess
import threading
import time
import webbrowser

ROOT = Path(__file__).resolve().parents[1]
EXE = ROOT / 'build/web-ui-release/bin/metroplex.exe'
CONSTRUCTION = ROOT / 'scripts/build_scripts/metroplex_benchmark.txt'
VERSION = 'prototype-1'
PURPOSE = {'Low': 1, 'Mid': 0, 'High': 2, 'XHigh': 4, 'Max': 5}
# Scores use explicit provisional targets, not measurements from a reference PC.
TARGET_FPS, TARGET_LOW = 60.0, 45.0
CHAPTERS = (
    dict(id='01_overview', title='街の全景 (50k)', city='50000', x=0, z=0, height=700, pitch=1.05, yaw=0.4),
    dict(id='02_district', title='街の中へ (50k)', city='50000', x=0, z=0, height=120, pitch=1.05, yaw=0.4),
    dict(id='03_construction', title='街をつくる (1k)', city='1000', x=-300, z=300, height=300, pitch=1.0, yaw=0.0, construction=True),
    dict(id='04_1m', title='百万都市 (1M)', city='1000000', x=0, z=0, height=320, pitch=1.0, yaw=0.3),
    dict(id='05_shinkyo', title='新京 (11.8M)', city='shinkyo', x=0, z=0, height=380, pitch=1.0, yaw=0.4),
    dict(id='06_hachiyo', title='Hachiyo (80M)', city='hachiyo', x=3800, z=3072, height=450, pitch=0.96, yaw=0.5),
)


def read_pairs(path):
    return dict(line.split('=', 1) for line in path.read_text(encoding='utf-8').splitlines() if '=' in line)


def parse_results(directory, chapter, quality, width, height):
    report = read_pairs(directory / 'perf.txt')
    with (directory / 'perf.txt.frames.csv').open(encoding='utf-8-sig', newline='') as f:
        rows = list(csv.DictReader(f))
    frames = sorted(float(row['frame_ms']) for row in rows)
    if not frames or len(frames) != int(report['frames']) or any(not math.isfinite(t) or t <= 0 for t in frames):
        raise ValueError('フレーム記録が不完全です')
    if int(report['width']) != width or int(report['height']) != height:
        raise ValueError('実際の解像度が指定と一致しません')
    if int(float(report['visual_render_purpose'])) != PURPOSE[quality]:
        raise ValueError('実際の画質が指定と一致しません')
    render_scale_minimum = float(report['render_scale_minimum'])
    if not math.isfinite(render_scale_minimum) or render_scale_minimum < .999:
        raise ValueError('内部解像度100%を維持できませんでした')
    if chapter.get('construction'):
        for i in range(1, 4):
            if report.get(f'build_script_step_{i}_result') != 'success':
                raise ValueError(f'建設操作{i}が失敗: {report.get(f"build_script_step_{i}_reason", "記録なし")}')
    if chapter['id'] == '06_hachiyo':
        buildings = int(report['fixture_buildings'])
        instance_counts = (float(report['resident_instances']), float(report.get(
            'authored_building_instances_sample_mean', report['authored_building_instances'])))
        represented = sum(instance_counts)
        if (buildings <= 0 or any(not math.isfinite(value) or value < 0 for value in instance_counts) or
                abs(represented - buildings) > .01 or int(report['authored_building_skipped_limits']) != 0 or
                int(report.get('fixture_representation_mismatch_frames', '0')) != 0):
            raise ValueError('Hachiyoの建物が揃っていないため計測を無効にしました')
    def percentile(p):
        return frames[math.ceil(len(frames) * p) - 1]
    def low(p):
        return 1000 / statistics.mean(frames[-math.ceil(len(frames) * p):])
    fps = len(frames) * 1000 / sum(frames)
    one_low = low(.01)
    ratio = float(report['simulation_to_wall_ratio'])
    if not math.isfinite(ratio) or ratio < 0:
        raise ValueError('シミュレーション速度が不正です')
    # 250 points at 60 FPS, 45 FPS 1% low and real-time simulation. Faster
    # simulation is capped at 1: the scenario requests 1x, not 10x or 100x.
    score = 250 * (fps / TARGET_FPS) ** .4 * (one_low / TARGET_LOW) ** .4 * min(ratio, 1) ** .2
    with (directory / 'perf.txt.telemetry.csv').open(encoding='utf-8-sig', newline='') as f:
        telemetry = list(csv.DictReader(f))
    memory = {}
    for key in ('working_set', 'private_bytes', 'local_vram'):
        values = [int(row[key]) for row in telemetry if row.get(key) and int(row[key]) > 0]
        memory[key] = {'mean_bytes': statistics.mean(values), 'max_sampled_bytes': max(values)} if values else None
    result = dict(id=chapter['id'], title=chapter['title'], status='completed', score=round(score),
                  fps=fps, fps_1_low=one_low, fps_0_1_low=low(.001), p99_ms=percentile(.99),
                  p999_ms=percentile(.999), max_frame_ms=frames[-1], frames=len(frames),
                  wall_seconds=float(report['wall_seconds']), cpu_draw_ms=float(report['cpu_ms']),
                  gpu_ms=float(report['gpu_ms']), simulation_ms=float(report.get('sim_ms', 0)),
                  simulation_to_wall_ratio=ratio, memory=memory, gpu=report.get('gpu'),
                  build_commit=report.get('build_commit'), build_dirty=report.get('build_dirty'),
                  scene_ready_required=report.get('perf_require_ready_scene') == '1',
                  fixture_buildings=int(report.get('fixture_buildings', '0')),
                  resident_instances=float(report.get('resident_instances', '0')),
                  authored_building_instances=float(report.get('authored_building_instances_sample_mean',
                                                               report.get('authored_building_instances', '0'))),
                  graphics=report['graphics'], render_purpose=report['visual_render_purpose'],
                  render_scale_minimum=render_scale_minimum,
                  gpu_budget_tier_frames={str(i): int(report.get(f'gpu_budget_tier_{i}_frames', 0)) for i in range(4)},
                  stalls={str(t):sum(value >= t for value in frames) for t in (50, 100, 250, 1000)})
    (directory / 'summary.json').write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding='utf-8')
    return result


def primary_display_size():
    if os.name != 'nt':
        return None
    try:
        user32 = ctypes.WinDLL('user32', use_last_error=True)
        set_context = user32.SetThreadDpiAwarenessContext
        set_context.argtypes = [ctypes.c_void_p]
        set_context.restype = ctypes.c_void_p
        previous = set_context(ctypes.c_void_p(-4))  # per-monitor aware v2, this thread only
        if not previous:
            return None
        try:
            return user32.GetSystemMetrics(0), user32.GetSystemMetrics(1)
        finally:
            if previous:
                set_context(previous)
    except (AttributeError, OSError):
        return None


def command_for(exe, chapter, directory, quality, width, height, seconds, warmup):
    profile = directory / 'profile'
    args = [str(exe), f"--play-city={chapter['city']}", '--perf-ui-soak',
            f'--perf-profile={profile}', f'--perf-capture={directory / "perf.txt"}',
            f'--metroplex-benchmark-quality={quality.lower()}', f'--perf-width={width}',
            f'--perf-height={height}', f'--perf-warmup={warmup}', f'--perf-seconds={seconds}',
            '--perf-fixed-speed=1', '--perf-fixed-ui',
            '--perf-no-ui-preview', '--perf-scenario=pan', '--perf-time-based-camera',
            f"--perf-camera-x={chapter['x']}", f"--perf-camera-z={chapter['z']}",
            f"--perf-camera-height={chapter['height']}", f"--perf-camera-pitch={chapter['pitch']}",
             f"--perf-camera-yaw={chapter['yaw']}", '--time-of-day=14.5', '--weather=clear']
    # A decorated window cannot retain a native-size client area above the
    # taskbar. Use the existing borderless mode only for the exact native size;
    # smaller requested viewports retain the ordinary windowed protocol.
    if primary_display_size() == (width, height):
        args.append('--borderless')
    if chapter['city'] != 'hachiyo':
        args.extend(['--flat-terrain', '--perf-require-ready-scene'])
    else:
        # Let the huge fixture settle before starting the measured 1x run.
        args.append('--perf-warmup-paused')
    if chapter.get('construction'):
        args.append(f'--perf-build-script={CONSTRUCTION}')
    return args


def write_report(output, state):
    cards = []
    for result in state['chapters']:
        title = html.escape(result['title'])
        if result['status'] != 'completed':
            status_label = {'failed': '失敗', 'timeout': 'タイムアウト', 'skipped': 'スキップ'}.get(result['status'], result['status'])
            cards.append(f"<section><h2>{title}</h2><p class='warning'><strong>{html.escape(status_label)}</strong>: {html.escape(result.get('reason', '不明なエラー'))}</p></section>")
            continue
        with (output / result['id'] / 'perf.txt.frames.csv').open(encoding='utf-8-sig', newline='') as f:
            frames = [float(row['frame_ms']) for row in csv.DictReader(f)]
        # Maximum per bucket preserves short stalls when reducing graph width.
        size = max(1, math.ceil(len(frames) / 500))
        points = [max(frames[i:i + size]) for i in range(0, len(frames), size)]
        top = max(33.33, max(points))
        polyline = ' '.join(f'{i * 700 / max(1, len(points)-1):.1f},{100 - min(p / top, 1) * 95:.1f}' for i, p in enumerate(points))
        detail_text = format_result(result)
        warning = forced_termination_warning(result)
        if warning:
            detail_text = detail_text[:-len(warning)].rstrip()
        details = html.escape(detail_text).replace('\n', '<br>')
        warning_html = f'<p class="warning" role="alert">{html.escape(warning)}</p>' if warning else ''
        cards.append(f'<section><h2>{title}</h2><p>{details}</p>{warning_html}<svg viewBox="0 0 700 105" preserveAspectRatio="none" role="img" aria-label="フレーム時間のグラフ"><polyline fill="none" stroke="#46d5be" stroke-width="1.5" points="{polyline}"/></svg><small>各区間の最大フレーム時間（縦軸 0〜{top:.1f} ms、横軸 フレーム順）</small></section>')
    total = f"{state['total_score']}点" if state['total_score'] is not None else f"未完了（完了章合計: {state.get('completed_chapter_points', 0)}点）"
    page = f'''<!doctype html><html lang="ja"><meta charset="utf-8"><meta name="viewport" content="width=device-width"><title>Metroplex Benchmark</title>
<style>body{{background:#101a22;color:#e7f0f2;font:16px "Yu Gothic UI",sans-serif;max-width:900px;margin:40px auto;padding:0 20px}}h1{{font-size:32px}}h2{{font-size:19px}}section{{background:#1b2a33;border:1px solid #30464e;border-radius:12px;padding:16px;margin:16px 0}}svg{{background:#101a22;width:100%;height:120px}}small{{color:#afc5ca}}.score{{font-size:28px;color:#63e2c9}}.warning{{background:#4a2c12;color:#fff1d6;border-left:4px solid #ffb347;padding:12px;font-weight:bold}}p{{line-height:1.7}}</style>
<h1>Metroplex Benchmark</h1><p class="score">総合スコア：{total}</p><p>{html.escape(state['quality'])} / {state['width']}×{state['height']} / 内部解像度100%固定<br>試作版スコア・{html.escape(state['version'])} / 1章 {state['seconds_per_chapter']}秒</p>{''.join(cards)}
<p><small>RAMはゲーム本体のワーキングセット、VRAMはアダプターのローカル使用量。5秒間隔のサンプル最大。共有GPUでは重複します。CPU描画はコマンド提出時間。0.1% Lowはサンプル数が少ないと不安定です。CSV・詳細は同じフォルダーに保存されています。</small></p></html>'''
    (output / 'result.html').write_text(page, encoding='utf-8')


def run_chapter(exe, chapter, directory, quality, width, height, seconds, warmup, timeout, cancel, skip,
                completion_grace_seconds=12, *, require_hachiyo_ready=False):
    if not math.isfinite(completion_grace_seconds) or completion_grace_seconds < 0:
        raise ValueError('completion_grace_seconds must be finite and nonnegative')
    directory.mkdir(parents=True, exist_ok=False)
    profile = directory / 'profile'
    profile.mkdir()
    command = command_for(exe, chapter, directory, quality, width, height, seconds, warmup)
    if require_hachiyo_ready and chapter['id'] == '06_hachiyo':
        command.extend(('--perf-require-ready-scene', '--perf-require-ready-building-details'))
    (directory / 'command.json').write_text(json.dumps(command, ensure_ascii=False, indent=2), encoding='utf-8')
    env = dict(os.environ, LOCALAPPDATA=str(profile))
    started = time.monotonic()
    completed_at = None
    progress_version = None
    progress_changed = None
    post_capture_forced_termination = False
    completion_grace_expired = False
    with (directory / 'stdout.log').open('w', encoding='utf-8') as log:
        process = subprocess.Popen(command, cwd=ROOT, env=env, stdout=log, stderr=subprocess.STDOUT)
        try:
            while process.poll() is None:
                if cancel.is_set() or (chapter['id'] == '06_hachiyo' and skip.is_set()):
                    return {'id':chapter['id'], 'title':chapter['title'], 'status':'skipped', 'reason':'ユーザーが中断'}
                if time.monotonic() - started > timeout:
                    return {'id':chapter['id'], 'title':chapter['title'], 'status':'timeout', 'reason':'制限時間を超過'}
                if chapter['id'] == '06_hachiyo' and not (directory / 'perf.txt').is_file():
                    # Telemetry uses measured elapsed time, which remains zero
                    # until readiness. Main-loop readiness logs are also real
                    # preparation progress; do not mislabel that wait as a hang.
                    versions = []
                    for progress_path in (directory / 'perf.txt.telemetry.csv', profile / 'Metroplex/logs/metroplex.log'):
                        try:
                            stat = progress_path.stat()
                            versions.append((stat.st_mtime_ns, stat.st_size))
                        except OSError:
                            versions.append((0, 0))
                    if any(size for _, size in versions):
                        current_version = tuple(versions)
                        if current_version != progress_version:
                            progress_version, progress_changed = current_version, time.monotonic()
                        elif progress_changed is not None and time.monotonic() - progress_changed > 90:
                            return {'id':chapter['id'], 'title':chapter['title'], 'status':'skipped',
                                    'reason':'シーン準備または計測が90秒間進まなかったため中断'}
                if completed_at is None and all((directory / name).is_file() for name in ('perf.txt', 'perf.txt.frames.csv', 'perf.txt.telemetry.csv')):
                    # Files can exist before they are fully written. Only trust
                    # them after the process exits or the explicit completion log.
                    try:
                        log_path = profile / 'Metroplex/logs/metroplex.log'
                        if 'Perf capture wrote' in log_path.read_text(encoding='utf-8', errors='replace'):
                            completed_at = time.monotonic()
                    except OSError:
                        pass
                if completed_at is not None and time.monotonic() - completed_at > completion_grace_seconds:
                    completion_grace_expired = True
                    break
                cancel.wait(.25)
            if process.poll() is not None and process.returncode != 0:
                raise RuntimeError(f'ゲームの終了コード {process.returncode}')
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()
                post_capture_forced_termination = completion_grace_expired
    elapsed = time.monotonic() - started
    if not post_capture_forced_termination and process.returncode != 0:
        raise RuntimeError(f'Process exit code {process.returncode}')
    result = parse_results(directory, chapter, quality, width, height)
    if require_hachiyo_ready and chapter['id'] == '06_hachiyo':
        report = read_pairs(directory / 'perf.txt')
        try:
            ready = int(report['perf_ready_building_detail_ready'])
            wanted = int(report['perf_ready_building_detail_wanted'])
        except (KeyError, ValueError) as exc:
            raise ValueError('Hachiyoの詳細準備記録がありません') from exc
        if (report.get('perf_require_ready_scene') != '1' or
                int(report.get('perf_ready_scene_frame', '0')) <= 0 or
                report.get('perf_require_ready_building_details') != '1' or
                ready < 0 or wanted < 0 or
                (ready != wanted and report.get('perf_detail_streaming_skipped') != '1') or
                report.get('perf_ready_building_detail_worker_idle') != '1'):
            raise ValueError('Hachiyoの詳細準備完了を確認できませんでした')
        result.update(detail_ready_at_start=ready, detail_wanted_at_start=wanted)
    result.update(process_exit_code=process.returncode,
                  post_capture_forced_termination=post_capture_forced_termination,
                  owned_process_elapsed_seconds=elapsed)
    return result


def run_benchmark(quality, width, height, output, seconds=30, warmup=120, timeout=300,
                  skip_hachiyo=None, cancel=None, notify=lambda *a: None, exe=EXE, hachiyo_ready=False):
    if not exe.is_file():
        raise FileNotFoundError(f'実行ファイルがありません: {exe}。build.bat build を実行してください。')
    output.mkdir(parents=True, exist_ok=False)
    cancel = cancel or threading.Event()
    skip_hachiyo = skip_hachiyo or threading.Event()
    results = []
    state = {'version':VERSION, 'quality':quality, 'width':width, 'height':height,
             'seconds_per_chapter':seconds, 'warmup_frames':warmup,
             'standard_protocol':seconds == 30 and warmup == 120,
             'internal_resolution':'100% fixed', 'scoring':'provisional: 250 * (fps/60)^0.4 * (1% low/45)^0.4 * min(simulation ratio,1)^0.2',
             'executable_sha256':hashlib.sha256(exe.read_bytes()).hexdigest(),
             'shader_sha256': {p.name:hashlib.sha256(p.read_bytes()).hexdigest()
                               for p in sorted((exe.parent / 'shaders').glob('*.cso'))},
             'platform':platform.platform(), 'processor':platform.processor(), 'chapters':results,
             'status':'running', 'total_score':None}
    def save():
        (output / 'result.json').write_text(json.dumps(state, ensure_ascii=False, indent=2), encoding='utf-8')
        write_report(output, state)
    save()
    for chapter in CHAPTERS:
        if cancel.is_set():
            break
        slow_previous_chapter = bool(results and min(r.get('fps', math.inf) for r in results) < 5)
        if chapter['id'] == '06_hachiyo' and (skip_hachiyo.is_set() or slow_previous_chapter):
            result = {'id':chapter['id'], 'title':chapter['title'], 'status':'skipped',
                      'reason':'手動スキップ' if skip_hachiyo.is_set() else '前の章の平均が5 FPS未満'}
        else:
            notify('chapter', chapter['title'])
            try:
                result = run_chapter(exe, chapter, output / chapter['id'], quality, width, height,
                                     seconds, warmup, timeout, cancel, skip_hachiyo,
                                     **({'require_hachiyo_ready': True} if hachiyo_ready else {}))
            except (OSError, ValueError, KeyError, RuntimeError) as exc:
                result = {'id':chapter['id'], 'title':chapter['title'], 'status':'failed', 'reason':str(exc)}
        results.append(result)
        save()
        notify('result', result)
    complete = len(results) == len(CHAPTERS) and all(r['status'] == 'completed' for r in results)
    state['status'] = 'completed' if complete else 'incomplete'
    state['total_score'] = sum(r['score'] for r in results) if complete else None
    state['completed_chapter_points'] = sum(r.get('score', 0) for r in results)
    save()
    notify('done', state)
    return state


def forced_termination_warning(result):
    if not result.get('post_capture_forced_termination'):
        return ''
    exit_code = result.get('process_exit_code')
    if exit_code is None:
        exit_code = '不明'
    return (f'警告：性能計測は完了しましたが、プロセスの強制終了が必要でした（終了コード {exit_code}）。'
            '正常な自然終了や安定性の確認結果ではありません。')


def format_result(result):
    if result['status'] != 'completed':
        return f"{result['title']}：{result['status']}（{result.get('reason', '')}）"
    memory = result['memory']
    def gb(key):
        return f"{memory[key]['max_sampled_bytes'] / 1e9:.2f} GB" if memory[key] else '取得不可'
    note = '\n  Hachiyo：建物数を検証。詳細の読み込みが計測中も続く場合があります。' if result['id'] == '06_hachiyo' else ''
    warning = forced_termination_warning(result)
    if warning:
        note += f'\n  {warning}'
    tiers = '/'.join(str(result['gpu_budget_tier_frames'][str(i)]) for i in range(4))
    return (f"{result['title']}　{result['score']}点\n"
            f"  平均 {result['fps']:.1f} FPS / 1% Low {result['fps_1_low']:.1f} / 0.1% Low {result['fps_0_1_low']:.1f} FPS\n"
            f"  P99.9 {result['p999_ms']:.1f} ms / CPU描画 {result['cpu_draw_ms']:.1f} ms / GPU {result['gpu_ms']:.1f} ms\n"
            f"  実効速度 {result['simulation_to_wall_ratio']:.2f}倍 / RAM {gb('working_set')} / VRAM {gb('local_vram')}\n"
            f"  計測 {result['wall_seconds']:.1f}秒 / {result['frames']}フレーム / 描画予算ティア0〜3 {tiers}{note}")


def gui():
    import tkinter as tk
    from tkinter import ttk, messagebox
    root = tk.Tk()
    root.title('Metroplex Benchmark')
    root.geometry('790x690')
    root.minsize(680, 560)
    panel = ttk.Frame(root, padding=18)
    panel.pack(fill='both', expand=True)
    ttk.Label(panel, text='Metroplex Benchmark', font=('Yu Gothic UI', 20, 'bold')).pack(anchor='w')
    ttk.Label(panel, text='6つの章（50k〜80M）で街を巡り、描画・建設・都市の進行を測定します。').pack(anchor='w', pady=(2, 12))
    settings = ttk.Frame(panel); settings.pack(fill='x')
    ttk.Label(settings, text='画質').pack(side='left')
    quality = tk.StringVar(value='Mid')
    quality_box = ttk.Combobox(settings, textvariable=quality, values=list(PURPOSE), state='readonly', width=10)
    quality_box.pack(side='left', padx=(8, 24))
    ttk.Label(settings, text='解像度').pack(side='left')
    resolution = tk.StringVar(value='1920x1080')
    resolution_box = ttk.Combobox(settings, textvariable=resolution, values=('1280x720','1920x1080','2560x1440','3840x2160'), state='readonly', width=14)
    resolution_box.pack(side='left', padx=8)
    ttk.Label(panel, text='内部解像度100%固定・VSyncなし。スコアは試作版の暫定基準です。\nHachiyoは大都市のため高負荷です。計測中でもスキップできます。').pack(anchor='w', pady=8)
    status = tk.StringVar(value='準備完了')
    ttk.Label(panel, textvariable=status).pack(anchor='w', pady=(0, 6))
    text = tk.Text(panel, height=18, wrap='word', font=('Yu Gothic UI', 10))
    text.pack(fill='both', expand=True)
    buttons = ttk.Frame(panel); buttons.pack(fill='x', pady=(10, 0))
    events = queue.Queue(); cancel = threading.Event(); skip = threading.Event()
    running = False
    latest_output = None
    def append(value):
        text.insert('end', value + '\n\n'); text.see('end')
    def start():
        nonlocal running, latest_output
        if running: return
        width, height = map(int, resolution.get().split('x'))
        output = ROOT / 'out/metroplex-benchmark' / datetime.now().strftime('%Y%m%d-%H%M%S-%f')
        latest_output = output
        text.delete('1.0', 'end'); cancel.clear(); skip.clear(); running = True
        start_button.config(state='disabled'); skip_button.config(state='normal'); stop_button.config(state='normal')
        report_button.config(state='disabled')
        quality_box.config(state='disabled'); resolution_box.config(state='disabled')
        # Tk variables must be read on the UI thread.
        selected_quality = quality.get()
        def safe_worker():
            try:
                run_benchmark(selected_quality, width, height, output, cancel=cancel, skip_hachiyo=skip,
                              notify=lambda kind, value: events.put((kind, value)))
            except Exception as exc:
                events.put(('error', str(exc)))
        threading.Thread(target=safe_worker, daemon=True).start()
        append(f'結果保存先：{output}')
    def poll():
        nonlocal running
        try:
            while True:
                kind, value = events.get_nowait()
                if kind == 'chapter': status.set(f'計測中：{value}　ゲーム画面を前面にしてください')
                elif kind == 'result': append(format_result(value))
                else:
                    running = False
                    start_button.config(state='normal'); skip_button.config(state='disabled'); stop_button.config(state='disabled')
                    quality_box.config(state='readonly'); resolution_box.config(state='readonly')
                    report_button.config(state='normal' if latest_output and (latest_output / 'result.html').is_file() else 'disabled')
                    if kind == 'error': status.set('エラー'); append(value)
                    else:
                        status.set('完了' if value['status'] == 'completed' else '未完了')
                        append(f"総合スコア：{value['total_score']}点" if value['total_score'] is not None else f"総合スコア：未完了（完了した章の合計 {value['completed_chapter_points']}点）")
        except queue.Empty:
            pass
        root.after(200, poll)
    def close():
        if running and not messagebox.askyesno('Metroplex Benchmark', '計測を中断して終了しますか？'): return
        cancel.set()
        if running:
            status.set('終了処理中…')
            def wait_close():
                if running: root.after(200, wait_close)
                else: root.destroy()
            wait_close()
        else: root.destroy()
    start_button = ttk.Button(buttons, text='ベンチマーク開始', command=start); start_button.pack(side='left')
    skip_button = ttk.Button(buttons, text='Hachiyoをスキップ', command=skip.set, state='disabled'); skip_button.pack(side='left', padx=8)
    stop_button = ttk.Button(buttons, text='中断', command=cancel.set, state='disabled'); stop_button.pack(side='left')
    def open_report():
        if latest_output and (latest_output / 'result.html').is_file():
            webbrowser.open((latest_output / 'result.html').as_uri())
    report_button = ttk.Button(buttons, text='詳細レポート', command=open_report, state='disabled')
    report_button.pack(side='right')
    root.protocol('WM_DELETE_WINDOW', close)
    root.after(200, poll)
    root.mainloop()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--headless', action='store_true', help='Use command line instead of launcher UI')
    parser.add_argument('--quality', choices=PURPOSE, default='Mid')
    parser.add_argument('--resolution', default='1920x1080')
    parser.add_argument('--output', type=Path)
    parser.add_argument('--skip-hachiyo', action='store_true')
    parser.add_argument('--hachiyo-ready', action='store_true', help='Measure Hachiyo only after the scene is ready (not comparable with the default protocol)')
    parser.add_argument('--seconds', type=int, default=30, help='Seconds per chapter; diagnostic overrides are not comparable')
    parser.add_argument('--warmup', type=int, default=120)
    parser.add_argument('--timeout', type=int, default=300)
    args = parser.parse_args()
    if not args.headless:
        gui(); return 0
    try:
        width, height = (int(x) for x in args.resolution.lower().split('x'))
        if not (960 <= width <= 3840 and 540 <= height <= 2160 and args.seconds >= 20 and args.warmup >= 1 and args.timeout >= 1):
            raise ValueError('resolution or duration out of range')
    except ValueError:
        parser.error('解像度は960x540〜3840x2160、計測は20秒以上を指定')
    skip = threading.Event()
    if args.skip_hachiyo: skip.set()
    output = args.output or ROOT / 'out/metroplex-benchmark' / datetime.now().strftime('%Y%m%d-%H%M%S-%f')
    def notify(kind, value):
        if kind == 'chapter': print(f'計測中：{value}', flush=True)
        if kind == 'result': print(format_result(value), flush=True)
    result = run_benchmark(args.quality, width, height, output.resolve(), args.seconds, args.warmup, args.timeout, skip_hachiyo=skip, notify=notify, hachiyo_ready=args.hachiyo_ready)
    print(f"総合：{result['total_score'] if result['total_score'] is not None else '未完了'} / {output}")
    return 0 if result['status'] == 'completed' else 1


if __name__ == '__main__':
    raise SystemExit(main())

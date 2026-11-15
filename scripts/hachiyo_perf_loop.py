#!/usr/bin/env python3
"""Run one Hachiyo performance sample for a sequential optimization loop.

Build first: build.bat build (mandatory web-ui-release preset).
Example: python3 scripts/hachiyo_perf_loop.py --output out/hachiyo-loop/baseline
Then rebuild and run with --output out/hachiyo-loop/round1 --baseline
out/hachiyo-loop/baseline/loop-result.json. Repeat for each round; never run
the game, builds, or other benchmarks concurrently. This uses the existing
benchmark's temporary profile, scenario, validation and completion handling.
By default detail can continue loading. Use --require-ready for a settled scene.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
from pathlib import Path
import threading
import time

import metroplex_benchmark as benchmark


def positive(value):
    number = float(value)
    if not math.isfinite(number) or number <= 0:
        raise argparse.ArgumentTypeError('must be a positive finite number')
    return number


def nonnegative(value):
    number = float(value)
    if not math.isfinite(number) or number < 0:
        raise argparse.ArgumentTypeError('must be a nonnegative finite number')
    return number


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--output', type=Path, required=True, help='new run directory; never overwrites an existing run')
    parser.add_argument('--baseline', type=Path, help='previous loop-result.json to compare')
    parser.add_argument('--minimum-improvement-percent', type=nonnegative, default=0.0,
                        help='minimum FPS improvement to flag as meeting target (default 0; not a statistical test)')
    parser.add_argument('--seconds', type=positive, default=30.0)
    parser.add_argument('--warmup', type=int, default=120, help='paused warmup frames')
    parser.add_argument('--timeout', type=positive, default=300.0)
    parser.add_argument('--quality', choices=benchmark.PURPOSE, default='Mid')
    parser.add_argument('--require-ready', action='store_true',
                        help='require scene and requested building detail readiness before timing')
    args = parser.parse_args()
    if args.warmup < 0:
        parser.error('--warmup must be nonnegative')
    output = args.output.resolve()
    if output.exists():
        parser.error('output already exists')
    if not benchmark.EXE.is_file():
        parser.error('web-ui-release executable not found; run build.bat build first')
    config = {'quality': args.quality, 'width': 1920, 'height': 1080,
              'seconds': args.seconds, 'warmup_frames': args.warmup}
    if args.require_ready:
        config['require_ready'] = True
    baseline = None
    if args.baseline:
        baseline = json.loads(args.baseline.read_text(encoding='utf-8'))
        if baseline.get('config') != config or baseline.get('result', {}).get('status') != 'completed':
            parser.error('baseline must be completed with identical benchmark settings')
    output.parent.mkdir(parents=True, exist_ok=True)
    chapter = next(c for c in benchmark.CHAPTERS if c['id'] == '04_hachiyo')
    digest = hashlib.sha256(benchmark.EXE.read_bytes()).hexdigest()
    started = time.time()
    try:
        result = benchmark.run_chapter(benchmark.EXE, chapter, output, args.quality, 1920, 1080,
                                       args.seconds, args.warmup, args.timeout,
                                       threading.Event(), threading.Event(),
                                       require_hachiyo_ready=args.require_ready)
    except Exception as exc:
        # run_chapter creates the directory before launching. Retain all evidence.
        result = {'status': 'error', 'reason': str(exc)}
        output.mkdir(parents=True, exist_ok=True)
    record = {'config': config, 'executable_sha256': digest, 'started_unix': started,
              'scene_note': ('Scene and requested building details must be ready before timing.'
                             if args.require_ready else
                             'Hachiyo detail can still be loading; matching reported counts and tier cannot prove identical scene readiness.'),
              'decision_note': 'Threshold is descriptive, not adoption: review frame lows, simulation, quality and repeated runs.',
              'result': result}
    if baseline and result.get('status') == 'completed':
        old = baseline['result']
        improvement = (result['fps'] / old['fps'] - 1.0) * 100.0
        natural = all(r.get('process_exit_code') == 0 and not r.get('post_capture_forced_termination')
                      for r in (old, result))
        composition = (old['fixture_buildings'] == result['fixture_buildings'] and
                       abs(old['resident_instances'] - result['resident_instances']) <= .01 and
                       old['authored_building_instances'] == result['authored_building_instances'] and
                       old['scene_ready_required'] == result['scene_ready_required'] and
                       (not args.require_ready or
                        (old.get('detail_wanted_at_start') is not None and
                         old.get('detail_wanted_at_start') == result.get('detail_wanted_at_start'))))
        tier_difference = max(abs(old['gpu_budget_tier_frames'][str(i)] / old['frames'] -
                                  result['gpu_budget_tier_frames'][str(i)] / result['frames'])
                              for i in range(4))
        comparable = natural and composition and tier_difference <= .05
        record['comparison'] = {'baseline': str(args.baseline.resolve()),
                                'fps_improvement_percent': improvement,
                                'minimum_improvement_percent': args.minimum_improvement_percent,
                                'natural_exit_both': natural,
                                'scene_composition_matches': composition,
                                'max_tier_fraction_difference': tier_difference,
                                'comparable': comparable,
                                'meets_threshold': comparable and improvement >= args.minimum_improvement_percent,
                                'baseline_fps': old['fps'], 'candidate_fps': result['fps'],
                                'baseline_fps_1_low': old['fps_1_low'], 'candidate_fps_1_low': result['fps_1_low'],
                                'baseline_cpu_draw_ms': old['cpu_draw_ms'], 'candidate_cpu_draw_ms': result['cpu_draw_ms'],
                                'baseline_gpu_ms': old['gpu_ms'], 'candidate_gpu_ms': result['gpu_ms'],
                                'baseline_simulation_to_wall_ratio': old['simulation_to_wall_ratio'],
                                'candidate_simulation_to_wall_ratio': result['simulation_to_wall_ratio'],
                                'baseline_post_capture_forced_termination': old.get('post_capture_forced_termination'),
                                'candidate_post_capture_forced_termination': result.get('post_capture_forced_termination'),
                                'baseline_resident_instances': old['resident_instances'],
                                'baseline_authored_instances': old['authored_building_instances'],
                                'baseline_gpu_budget_tier_frames': old['gpu_budget_tier_frames']}
    (output / 'loop-result.json').write_text(json.dumps(record, ensure_ascii=False, indent=2), encoding='utf-8')
    print(json.dumps(record, ensure_ascii=False, indent=2))
    return 0 if result.get('status') == 'completed' else 1


if __name__ == '__main__':
    raise SystemExit(main())

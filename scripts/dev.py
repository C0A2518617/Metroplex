"""Stable development commands; delegate work to the existing entry points."""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]


def parser():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--dry-run', action='store_true', help='Show the delegated command without running it')
    commands = p.add_subparsers(dest='command', required=True)
    commands.add_parser('build', help='build.bat build (web-ui-release)')
    commands.add_parser('test', help='build.bat test (deterministic acceptance suite)')
    commands.add_parser('test-fast', help='build.bat test-fast (edit loop: CPU tests under 30 s)')
    related = commands.add_parser('test-related', help='build.bat test-related <pattern>')
    related.add_argument('pattern')
    sheet = commands.add_parser('sheet', help='Join existing images into one labelled grid')
    sheet.add_argument('options', nargs=argparse.REMAINDER, help='Images and options for contact_sheet.py')
    props = commands.add_parser('props', help='Render catalog specimens and join them into one image')
    props.add_argument('options', nargs=argparse.REMAINDER, help='Kind, indices and options for prop_sheet.py')
    spec = commands.add_parser('spec-shot', help='Capture building specification JSON with the game renderer')
    spec.add_argument('options', nargs=argparse.REMAINDER)
    scene = commands.add_parser('scene', help='Capture a JSON scene')
    scene.add_argument('options', nargs=argparse.REMAINDER)
    commands.add_parser('certify-lod', help='Build and certify LOD with the complete GPU matrix')
    commands.add_parser('verify-release', help='Full regression, LOD and BC7 release gates')
    verify = commands.add_parser('verify', help='verify_head.bat; default quick')
    verify.add_argument('mode', choices=('quick', 'full', 'visual'), nargs='?', default='quick')
    perf = commands.add_parser('perf', help='Existing performance benchmarks')
    perf.add_argument('mode', choices=('quick', 'render'), nargs='?', default='quick')
    capture = commands.add_parser('capture', help='Capture recipes; no Gemini calls')
    capture.add_argument('recipe', choices=('visual24',))
    capture.add_argument('options', nargs=argparse.REMAINDER, help='Options for capture_visual24.ps1')
    visual = commands.add_parser('visual', help='Advisory Visual Review; options pass through')
    visual.add_argument('preset', nargs='?', default='general')
    visual.add_argument('options', nargs=argparse.REMAINDER, help='Options for tools/visual_review/check.py')
    return p


def delegated_command(args):
    cmd = os.environ.get('COMSPEC', 'cmd.exe')
    shell = ['powershell.exe', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File']
    options = getattr(args, 'options', [])
    if options and options[0] == '--':
        options = options[1:]
    if args.command == 'test-related':
        return [cmd, '/d', '/c', 'build.bat', 'test-related', args.pattern], ROOT
    if args.command in ('sheet', 'props', 'scene', 'spec-shot'):
        script = {'sheet': 'contact_sheet.py', 'props': 'prop_sheet.py', 'scene': 'capture_scene.py', 'spec-shot': 'spec_shot.py'}[args.command]
        return ['python3', '-X', 'utf8', '-B', str(ROOT / 'scripts' / script), *options], Path.cwd()
    if args.command in ('build', 'test', 'test-fast', 'certify-lod', 'verify-release'):
        return [cmd, '/d', '/c', 'build.bat', args.command], ROOT
    if args.command == 'verify':
        return [cmd, '/d', '/c', 'verify_head.bat', args.mode], ROOT
    if args.command == 'perf':
        if args.mode == 'quick':
            return [cmd, '/d', '/c', 'scripts\\benchmark_city_50000.bat', '--no-pause'], ROOT
        return shell + ['scripts/run_render_benchmark.ps1', '-Output', str(ROOT / 'out/benchmarks/render')], ROOT
    if args.command == 'capture':
        return shell + ['scripts/capture_visual24.ps1', *options], ROOT
    return ['python3', '-B', str(ROOT / 'tools/visual_review/check.py'), '--preset', args.preset, *options], Path.cwd()


def main(argv=None):
    args = parser().parse_args(argv)
    command, cwd = delegated_command(args)
    if args.dry_run:
        print(json.dumps({'command': command, 'cwd': str(cwd)}, ensure_ascii=False, indent=2))
        return 0
    try:
        # Native build/verification/capture commands always run from the repo.
        # Review input paths keep the caller's working-directory semantics.
        return subprocess.run(command, cwd=cwd, check=False).returncode
    except OSError as exc:
        print(f'Cannot start development command: {exc}', file=sys.stderr)
        return 2


if __name__ == '__main__':
    raise SystemExit(main())

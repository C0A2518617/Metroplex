#!/usr/bin/env python3
"""Run the native natural New Game presentation probe in an isolated profile."""
import argparse
import json
import os
from pathlib import Path
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument('--exe', required=True, type=Path)
parser.add_argument('--output', required=True, type=Path)
args = parser.parse_args()
exe = args.exe.resolve(strict=True)
output = args.output.resolve()
if output.exists():
    parser.error('output must not already exist')
output.mkdir(parents=True)
env = os.environ.copy()
env['LOCALAPPDATA'] = str(output / 'profile')
result_dir = output / 'result'
command = [str(exe), f'--new-world-create-test-output={result_dir}',
           '--new-world-create-test-terrain=natural']
completed = subprocess.run(command, cwd=exe.parent, env=env, timeout=720, check=False)
if completed.returncode:
    raise SystemExit(f'native process failed: {completed.returncode}')
result = json.loads((result_dir / 'RESULTS.json').read_text(encoding='utf-8'))
assert result['status'] == 'NATURAL_CREATE_PRESENTATION_PASS'
assert result['seed'] == 0x4D4554524F504C58
assert result['population'] == 0 and result['terrainGenerator'] == 17
assert result['saveRoundtrip'] is True and result['save'] == 'named-city.mplxsave'
assert (result_dir / result['save']).is_file()
assert all(result[key] is True for key in ('sceneReady', 'interfaceReady', 'inputEnabled'))
for key in ('recipe_ms', 'application_setup_ms', 'first_complete_ms', 'gpu_wait_ms', 'interface_input_ms'):
    assert isinstance(result[key], (int, float)) and result[key] >= 0, key
print(json.dumps(result, ensure_ascii=False, indent=2))

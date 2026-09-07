"""Regression: normal terrain edits must invalidate the cached landscape."""
import json
import os
from pathlib import Path
import re
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
out = root / (sys.argv[1] if len(sys.argv) > 1 else 'out/p109_landscape_edit_check')
out.mkdir(parents=True, exist_ok=True)
assert not any(out.iterdir()), 'Use a fresh output directory; preserve previous evidence elsewhere'
exe = root / 'build/web-ui-release/bin/metroplex.exe'
profile = out / 'profile'
startup = subprocess.STARTUPINFO()
startup.dwFlags = subprocess.STARTF_USESHOWWINDOW
startup.wShowWindow = 0
result = out / 'result.txt'
# Native finite-frame workload; the production terrain-edit dependency path is used.
run = subprocess.run([str(exe), '--play-city=50000', '--perf-scenario=terrain-edit',
    '--perf-warmup=2', '--perf-seconds=3', '--perf-terrain-edit-limit=12', '--flat-terrain',
    '--perf-width=960', '--perf-height=540', '--perf-verify-authored-uploads', '--perf-capture=' + str(result)],
    cwd=root, env=dict(os.environ, LOCALAPPDATA=str(profile)), startupinfo=startup,
    timeout=120, capture_output=True)
assert run.returncode == 0, run.stderr
fields = dict(line.split('=', 1) for line in result.read_text().splitlines() if '=' in line)
assert int(fields['terrain_edits']) > 0, 'No actual terrain edits'
assert fields['authored_upload_readback_verified'] == '1', 'Edited GPU mesh differs from CPU data'
log = (profile / 'Metroplex/logs/metroplex.log').read_text(encoding='utf-8')
misses = [int(n) for n in re.findall(r'landscape_misses=(\d+)', log)]
assert 'Terrain edit batch:' in log, 'Terrain edit dependency batch did not finish'
assert misses and max(misses) > 1, 'Edited terrain reused the stale landscape'
report = {'terrain_edits': int(fields['terrain_edits']), 'landscape_rebuilds': max(misses),
          'result': 'PASS'}
(out / 'verified.json').write_text(json.dumps(report, indent=2))
print(report)

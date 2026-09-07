"""Compare native backbuffers with authored visibility rejection on/off."""
from pathlib import Path
import hashlib
import json
import os
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
output = root / (sys.argv[1] if len(sys.argv) > 1 else 'out/p109_culling_visual')
output.mkdir(parents=True, exist_ok=True)
if any(output.iterdir()):
    raise RuntimeError('Use a fresh evidence directory')
exe = root / 'build/web-ui-release/bin/metroplex.exe'
environment = dict(os.environ, LOCALAPPDATA=str(output / 'profile'))
results = []
for view, hour in [('residential', 12), ('station', 8), ('edge', 17), ('night', 21)]:
    images = []
    for cull in [False, True]:
        target = output / f'{view}_{"culled" if cull else "full"}.bmp'
        arguments = [str(exe), '--play-city=50000', '--flat-terrain',
                     f'--play-city-capture={target}', f'--play-city-capture-view={view}',
                     f'--time-of-day={hour}']
        if not cull:
            arguments.extend(['--perf-no-authored-culling', '--perf-no-shadow-cache'])
        with (output / f'{target.stem}.log').open('w', encoding='utf-8') as log:
            subprocess.run(arguments, cwd=root, env=environment, check=True,
                           stdout=log, stderr=subprocess.STDOUT, timeout=120)
        images.append(target.read_bytes())
    if images[0] != images[1]:
        raise RuntimeError(f'Backbuffer mismatch: {view}')
    results.append({'view': view, 'hour': hour, 'identical': True,
                    'sha256': hashlib.sha256(images[0]).hexdigest()})
    print(f'{view}: exact native backbuffer match', flush=True)
(output / 'verified.json').write_text(json.dumps({
    'exe_sha256': hashlib.sha256(exe.read_bytes()).hexdigest(), 'captures': results
}, indent=2), encoding='utf-8')

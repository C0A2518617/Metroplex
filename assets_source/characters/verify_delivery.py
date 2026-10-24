"""Audit the delivered adviser images and their staged release copies.

Run with python3 from the Metroplex root after the web-ui-release build.
Requires Pillow; individual model checks are generated in Blender separately.
"""
import hashlib
import json
from pathlib import Path
from PIL import Image

ROOT = Path(__file__).resolve().parent
PROJECT = ROOT.parents[1]
CHARACTERS = {
    'civic_planner': 'ren-mori',
    'medical_adviser': 'aoi-tachibana',
    'fire_adviser': 'daichi-kuroda',
    'police_adviser': 'reina-saeki',
    'utilities_adviser': 'takumi-arai',
    'transport_adviser': 'naoto-hayakawa',
    'education_adviser': 'yui-fujimoto',
    'finance_adviser': 'masato-kiryu',
}
STATES = ('calm', 'concern', 'urgent', 'pleased')
report = {}
for folder, character in CHARACTERS.items():
    source = ROOT / folder
    assert (source / (character + '.blend')).stat().st_size > 1_000_000, character
    assert (source / 'SOURCE-LICENSES.txt').is_file(), character
    assert (source / 'preview.html').is_file(), character
    runtime = PROJECT / 'workplace' / 'portraits' / character
    staged = PROJECT / 'build/web-ui-release/bin/web_ui/portraits' / character
    states = {}
    for state in STATES:
        png = source / 'renders' / (state + '-avatar.png')
        webp = source / 'renders' / (state + '.webp')
        with Image.open(png) as image:
            image.load()
            assert image.size == (384, 384) and image.mode == 'RGBA', str(png)
            alpha = image.getchannel('A').getextrema()
            assert alpha[0] == 0 and alpha[1] == 255, str(png)
        with Image.open(webp) as image:
            assert image.size == (384, 384) and image.n_frames == 96, str(webp)
            duration = 0
            for frame in range(image.n_frames):
                image.seek(frame)
                image.load()
                assert image.mode == 'RGBA', str(webp)
                duration += image.info.get('duration', 0)
            assert duration == 4000, (str(webp), duration)
        for path, filename in [(png, state + '.png'), (webp, state + '.webp')]:
            assert path.read_bytes() == (runtime / filename).read_bytes(), str(path)
            assert path.read_bytes() == (staged / filename).read_bytes(), str(staged / filename)
        states[state] = {'frames': 96, 'duration_ms': duration,
                         'webp_bytes': webp.stat().st_size,
                         'sha256': hashlib.sha256(webp.read_bytes()).hexdigest()}
    report[character] = {'folder': folder, 'states': states}
assert len({entry['states']['calm']['sha256'] for entry in report.values()}) == 8
output = PROJECT / 'out/adviser-roster-verification'
output.mkdir(parents=True, exist_ok=True)
(output / 'assets.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
print('PASS: 8 editable models, 32 transparent animations / 3072 frames, runtime and release copies.')

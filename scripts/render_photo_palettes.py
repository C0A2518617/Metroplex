"""Render exported production palette variants with the existing CPU review rig.

blender -b -t 4 --python scripts/render_photo_palettes.py -- out/photo-palettes
The exporter owns palette resolution, household seeds and street placement.
This script loads their finished meshes; it never recolors geometry for review.
"""
import argparse
import json
from pathlib import Path
import runpy
import sys


parser = argparse.ArgumentParser()
parser.add_argument('output', type=Path)
parser.add_argument('--samples', type=int, default=40)
parser.add_argument('--ids', default='', help='Optional comma-separated house slots')
parser.add_argument('--skip-streets', action='store_true')
args = parser.parse_args(sys.argv[sys.argv.index('--') + 1:])
root = args.output.resolve()
manifest = json.loads((root / 'palettes.json').read_text())
selected = {int(slot) for slot in args.ids.split(',') if slot}
houses = [house for house in manifest['houses'] if not selected or house['slot'] in selected]
if not houses:
    raise RuntimeError('No requested houses occur in palettes.json')

# Initialize the exact existing camera, light, material/UV decoder and render
# settings, with its own render loop disabled. Do not mutate the shared helper.
saved_argv = sys.argv
try:
    sys.argv = [__file__, '--', str(root), '--ids', '37', '--views', 'none',
                '--samples', str(args.samples)]
    rig = runpy.run_path(str(Path(__file__).with_name('render_photo_detached.py')))
finally:
    sys.argv = saved_argv
load_mesh = rig['load_mesh']
render = rig['render']

for house in houses:
    for variant in house['variants']:
        slot = variant['mesh_slot']
        obj = load_mesh(slot, 'near')
        # Identical metre framing for every variant of every house.
        render(f'house-{slot}-three-quarter', [obj], (16, 24, 15), (0, 0, 4.5), 16)

if not args.skip_streets:
    for selection in ('charcoal', 'mixed'):
        obj = load_mesh(f'{selection}-street', 'near')
        render(f'palette-{selection}-street', [obj], (12, 60, 26), (0, 0, 4), 64,
               wide=True)

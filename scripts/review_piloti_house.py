"""Reproduce the piloti review from actual production meshes; python3 only.

Requires a built metroplex_piloti_house_review, Blender and Pillow, plus the
three referenced production LFS textures already checked out. No external
image generation, reference download or visual-review API is involved.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
from PIL import Image, ImageDraw, ImageFont

parser = argparse.ArgumentParser()
parser.add_argument('--output', type=Path, default=Path('out/piloti-house'))
parser.add_argument('--reuse-renders', action='store_true')
parser.add_argument('--binary', type=Path, default=Path('build/web-ui-release/bin/metroplex_piloti_house_review'))
args = parser.parse_args()
repo = Path(__file__).resolve().parents[1]
out = args.output.resolve()
out.mkdir(parents=True, exist_ok=True)
if not args.reuse_renders:
    subprocess.run([str(args.binary.resolve()), str(repo/'assets_source'), str(out)], check=True)
    manifest = {}
    for line in (repo/'assets_source/textures/buildings/textures.manifest').read_text().splitlines():
        fields = line.split('|')
        if fields[0] == 'texture':
            manifest[int(fields[1])] = fields[3]
    used = set()
    for path in out.glob('piloti-*.mesh'):
        with path.open() as stream:
            count, _ = map(int, stream.readline().split())
            for _ in range(count):
                used.add((int(stream.readline().split()[8]) >> 24) & 127)
    (out/'textures').mkdir(exist_ok=True)
    for index in sorted(used - {0}):
        path = repo/'assets_source/textures/buildings'/manifest[index]
        if path.read_bytes().startswith(b'version https://git-lfs'):
            raise RuntimeError(f'Production texture needs LFS checkout: {path}')
        Image.open(path).save(out/'textures'/f'{index}.png')
    subprocess.run(['blender', '-b', '-t', '4', '--python', str(repo/'scripts/render_piloti_house.py'), '--', str(out)], check=True)

font_path = '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf'
font = ImageFont.truetype(font_path, 25)
small = ImageFont.truetype(font_path, 17)
sheet = Image.new('RGB', (1600, 2020), '#e9edee')
draw = ImageDraw.Draw(sheet)
draw.text((24, 17), 'Charcoal Piloti House | built-in 81 | 6.2 x 10.4 m lot', font=font, fill='#142f36')
draw.text((24, 52), 'Actual production mesh | Blender Cycles CPU | native Windows / DX12 unrun', font=small, fill='#344a50')
for i, (name, label) in enumerate([
    ('front', 'Front | production tall van for scale, review-only'),
    ('three-quarter', 'Three-quarter | pale timber screen / upper loggia'),
    ('rear', 'Rear | assumed service and stair arrangement'),
    ('garage', 'Garage empty | separate left pedestrian route'),
]):
    source = Image.open(out/f'piloti-{name}-cpu.png').convert('RGB')
    source.thumbnail((780, 885))
    x, y = (i % 2)*800 + (800-source.width)//2, (i//2)*940+88
    sheet.paste(source, (x, y))
    draw.text(((i % 2)*800+20, y+893), label, font=small, fill='#142f36')
draw.text((24, 1970), 'Dimensions and concealed layout are design assumptions. No structural certification or functional driveway claim.', font=small, fill='#344a50')
sheet.save(out/'piloti-house-review.jpg', quality=93)
boundary = Image.new('RGB', (1600, 1440), '#e9edee')
bd = ImageDraw.Draw(boundary)
bd.text((24, 17), 'Charcoal Piloti House | stepped boundary and rear services', font=font, fill='#142f36')
bd.text((24, 52), 'Actual production mesh | Blender Cycles CPU | dimensions above the 0.08 m site slab', font=small, fill='#344a50')
for name,y,label in [
    ('wall-profile',110,'Side boundary: road end 0.55 m / transition 0.725 m / rear 0.90 m'),
    ('rear-services',775,'Rear boundary 0.90 m | raised condenser grille starts 0.155 m above the wall'),
]:
    bd.text((24,y-27),label,font=small,fill='#142f36')
    boundary.paste(Image.open(out/f'piloti-{name}-cpu.png').convert('RGB'),(0,y))
bd.text((24, 1400), 'Existing entrance widths and lot limits retained. Geometry review; not equipment-installation or building-code certification.', font=small, fill='#344a50')
boundary.save(out/'piloti-boundary-review.jpg', quality=93)
evidence = {
    'renderer': 'Blender Cycles CPU', 'native_dx12': False,
    'source_base_commit': 'fd0fd6c068d27df3767b13ed2225c869790b3ac3',
    'asset_id': '41424c96-47524f57-87563e66-820e0504',
    'reference': 'Parent inspected original IMG_3403.webp; this workspace used verified parent direction.',
    'reference_measurements': False,
    'stair_cutaway': 'Actual stair and landing components; outer walls, roof and front residential floors intentionally omitted.',
    'swept_stair_regions': 51, 'minimum_stair_headroom_m': 2.78,
    'upper_loggia_depth_m': 1.7175,
    'boundary_update_base_commit': '9fa79ef091982a8a79e4023bc3bd4b3e4b8a2cf6',
    'boundary_heights_above_slab_m': {'road_end': .55, 'transition': .725, 'rear': .90},
    'condenser_grille_clearance_above_rear_wall_m': .155,
    'condenser_shift_left_m': .40,
    'vehicle': 'Existing production style 4 tall van, review only; not part of the saved building or parking simulation.',
    'textures': 'Existing production charcoal siding, oak and mortar albedo; no substituted generated textures.',
    'limitations': ['CPU material approximation; DX12 reflections/emission/postprocess not emulated',
                    'Rear elevation and concealed U-stairs are authored assumptions',
                    'No curb opening or vehicle route is registered by this asset'],
    'meshes': {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(out.glob('piloti-*.mesh'))},
    'images': {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(out.glob('piloti-*-cpu.png'))},
}
(out/'preview-evidence.json').write_text(json.dumps(evidence, indent=2)+'\n')
print(out/'piloti-house-review.jpg')

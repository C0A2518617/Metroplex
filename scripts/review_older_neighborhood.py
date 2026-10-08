"""Export, render and label actual older-building production meshes on CPU.

Requires the C++ review target, Blender, Pillow and existing LFS textures.
Source photographs are never uploaded, reproduced, or inferred as viewed here.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
from PIL import Image, ImageDraw
from review_photo_palettes import prepare_textures, font

p = argparse.ArgumentParser()
p.add_argument('--output', type=Path, default=Path('out/older-neighborhood'))
p.add_argument('--reuse-renders', action='store_true')
p.add_argument('--binary', type=Path, default=Path('build/web-ui-release/bin/metroplex_older_neighborhood_review'))
args = p.parse_args()
repo = Path(__file__).resolve().parents[1]
out = args.output.resolve()
out.mkdir(parents=True, exist_ok=True)
if not args.reuse_renders:
    subprocess.run([str(args.binary.resolve()), str(repo/'assets_source'), str(out)], check=True)
    subprocess.run([str(args.binary.resolve()), str(repo/'assets_source'), str(out), '--export-only'], check=True)
    prepare_textures(repo, out)
    subprocess.run(['blender', '-b', '-t', '5', '--python', str(repo/'scripts/render_photo_detached.py'), '--',
                    str(out), '--ids', '82,83', '--views', 'front,three-quarter,rear,compact,far,lineup',
                    '--lineup-ids', '37,82,83,43', '--lineup-offsets', '14.5,4.2,-6.4,-15.6',
                    '--lineup-name', 'older-modern-street', '--lineup-scale', '41', '--samples', '40'], check=True)

names = ('82  Teal Tile Shutter House', '83  Ochre Workshop House')
def sheet(views, name, title):
    image = Image.new('RGB', (2020, 140 + 1030*len(views)), '#e9edef')
    draw = ImageDraw.Draw(image)
    draw.text((22, 15), title, font=font(30), fill='#182e35')
    draw.text((22, 58), 'Actual production meshes | Blender Cycles CPU | Windows / DX12 unrun', font=font(21), fill='#344a50')
    for col, slot in enumerate((82, 83)):
        draw.text((col*1010+22, 99), names[col], font=font(25), fill='#182e35')
        for row, view in enumerate(views):
            with Image.open(out/f'house-{slot}-{view}-cpu.png') as source:
                tile = source.convert('RGB')
            tile.thumbnail((990, 990), Image.Resampling.LANCZOS)
            image.paste(tile, (col*1010+(1010-tile.width)//2, 140+row*1030))
            draw.text((col*1010+22, 140+row*1030+988), view, font=font(20), fill='#344a50')
    image.save(out/name, quality=94, subsampling=0)

sheet(('front', 'three-quarter', 'rear'), 'older-buildings-review.jpg', 'Two appended older neighborhood buildings | revision 1')
sheet(('front', 'three-quarter'), 'older-buildings-parent-qa.jpg', 'Older buildings | front and three-quarter | revision 1')
sheet(('compact', 'far'), 'older-buildings-lod.jpg', 'Ordinary and distant production geometry')
street = Image.new('RGB', (2100, 955), '#e9edef')
draw = ImageDraw.Draw(street)
draw.text((22, 15), 'Older and modern buildings together | matched metre scale', font=font(30), fill='#182e35')
draw.text((22, 59), '37 Broad Charcoal Deck / 82 Teal Tile / 83 Ochre Workshop / 43 Lantern Gable', font=font(22), fill='#344a50')
with Image.open(out/'older-modern-street-cpu.png') as source:
    street.paste(source.convert('RGB'), (0, 103))
draw.text((22, 925), 'Blender Cycles CPU | illustration, not a district or age simulation', font=font(19), fill='#344a50')
street.save(out/'older-modern-street.jpg', quality=94, subsampling=0)
evidence = {
    'base_commit': '6b07324a2301afc9d8e2c90f3526b3180f45e4e5',
    'renderer': 'Blender Cycles CPU', 'native_dx12': False,
    'reference_access': 'Two transfer attempts failed per original. Parent-verified visual descriptions used; executor did not view original pixels. Parent owns source-photo acceptance.',
    'parent_photo_qa': 'Applied front-to-back ridge and front triangular gable to83; darkened82 default tile and continued grout around side returns. Final parent acceptance pending.',
    'reference_palette_seeds': {'82': 2, '83': 83},
    'catalog_count': 84, 'preserved_documents': 82, 'new_slots': [82, 83],
    'use': {'82': 'Commercial / Low; residential-looking upper floors are decorative',
            '83': 'Residential / Low; workshop-looking bay is decorative'},
    'assumptions': 'Dimensions, hidden plans and secondary elevations. No exact era, building-code or real-world use claim. No vehicle or simulated driveway.',
    'sha256': {path.name: hashlib.sha256(path.read_bytes()).hexdigest()
               for pattern in ('*.mesh', '*.png', '*.jpg', '*.massetproj') for path in sorted(out.glob(pattern))},
}
(out/'preview-evidence.json').write_text(json.dumps(evidence, indent=2)+'\n')
print(out/'older-buildings-review.jpg')

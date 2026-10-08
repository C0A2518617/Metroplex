"""Prepare production textures, render palettes, and assemble labeled CPU sheets.

python3 scripts/review_photo_palettes.py --output out/photo-palettes
Requires palettes.json and exported meshes already produced by the review tool.
No reference photos, remote review services, or recoloring of mesh exports.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

from PIL import Image, ImageDraw, ImageFont


def font(size):
    for path in ('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf', 'DejaVuSans.ttf',
                 'C:/Windows/Fonts/arial.ttf'):
        try:
            return ImageFont.truetype(path, size)
        except OSError:
            pass
    raise RuntimeError('A DejaVu Sans or Arial font is required for readable review labels')


def hash_file(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def prepare_textures(repo, output):
    """Use the production manifest and every mesh, including texture slot 122."""
    catalog = {}
    manifest_path = repo / 'assets_source/textures/buildings/textures.manifest'
    for line in manifest_path.read_text().splitlines():
        fields = line.split('|')
        if fields[0] == 'texture':
            catalog[int(fields[1])] = fields[3]
    used = set()
    paths = sorted(output.glob('house-*.mesh'))
    if not paths:
        raise RuntimeError(f'No exported production meshes found in {output}')
    for path in paths:
        with path.open() as stream:
            count, _ = map(int, stream.readline().split())
            for _ in range(count):
                used.add((int(stream.readline().split()[8]) >> 24) & 127)
    (output / 'textures').mkdir(exist_ok=True)
    prepared = {}
    for index in sorted(used - {0}):
        if index not in catalog:
            raise RuntimeError(f'Production texture index {index} is absent from {manifest_path}')
        source = repo / 'assets_source/textures/buildings' / catalog[index]
        if source.read_bytes().startswith(b'version https://git-lfs'):
            raise RuntimeError(f'Production texture needs LFS checkout: {source}')
        destination = output / 'textures' / f'{index}.png'
        with Image.open(source) as image:
            image.save(destination)
        prepared[str(index)] = {'source': catalog[index], 'sha256': hash_file(destination)}
    return prepared


def fit_label(draw, xy, text, width, size=20):
    """Shrink a single line only when needed; retain exact names and seeds."""
    selected = font(size)
    while size > 12 and draw.textbbox((0, 0), text, font=selected)[2] > width:
        size -= 1
        selected = font(size)
    draw.text(xy, text, font=selected, fill='#263f48')


def palette_sheet(output, house):
    variants = house['variants']
    weights = [float(variant['weight']) for variant in variants]
    if not weights or min(weights) < 0 or sum(weights) <= 0:
        raise RuntimeError(f'Invalid palette weights for house {house["slot"]}')
    width, height = 40 + 520 * len(variants), 802
    sheet = Image.new('RGB', (width, height), '#e9edef')
    draw = ImageDraw.Draw(sheet)
    fit_label(draw, (20, 18), f'{house["slot"]}  {house["name"]} | production palettes', width - 40, 28)
    draw.text((20, 59), 'Matched three-quarter camera, metre framing and light | actual near production meshes',
              font=font(18), fill='#40555d')
    for index, (variant, weight) in enumerate(zip(variants, weights)):
        x = 20 + index * 520
        source_path = output / f'house-{variant["mesh_slot"]}-three-quarter-cpu.png'
        with Image.open(source_path) as source:
            image = source.convert('RGB')
        # Every full 1000 x 1100 render receives the same resampling; no crop,
        # individual object centering, camera change, or color adjustment.
        image.thumbnail((500, 550), Image.Resampling.LANCZOS)
        sheet.paste(image, (x + (500 - image.width) // 2, 99))
        fit_label(draw, (x, 663), str(variant['name']), 500, 23)
        share = 100 * weight / sum(weights)
        fit_label(draw, (x, 697), f'Weight {weight:g} ({share:g}%)  |  seed {variant["seed"]}', 500, 18)
        fit_label(draw, (x, 725), str(variant['id']), 500, 17)
    draw.text((20, 770), 'Blender Cycles CPU | Windows / DX12 unrun | colors resolved by production appearance selection',
              font=font(17), fill='#40555d')
    destination = output / f'house-{house["slot"]}-palettes-cpu.jpg'
    sheet.save(destination, quality=94, subsampling=0)
    return destination


def street_sheet(output):
    sheet = Image.new('RGB', (2140, 1930), '#e9edef')
    draw = ImageDraw.Draw(sheet)
    draw.text((20, 18), 'Street palette comparison | actual production meshes', font=font(29), fill='#263f48')
    draw.text((20, 62), 'Matched camera and lighting | camera (12, 60, 26), target (0, 0, 4), orthographic width 64 m',
              font=font(19), fill='#40555d')
    for selection, label, label_y, image_y in (
        ('charcoal', 'Authored charcoal', 111, 151),
        ('mixed', 'Deterministic weighted palette selection', 997, 1037),
    ):
        draw.text((20, label_y), label, font=font(25), fill='#263f48')
        with Image.open(output / f'palette-{selection}-street-cpu.png') as source:
            image = source.convert('RGB')
        if image.size != (2100, 820):
            raise RuntimeError(f'Unexpected street framing: {selection} {image.size}')
        sheet.paste(image, (20, image_y))
    draw.text((20, 1886), 'Blender Cycles CPU | Windows / DX12 unrun | geometry, per-site seeds and appearances supplied by the exporter',
              font=font(19), fill='#40555d')
    destination = output / 'palette-street-comparison-cpu.jpg'
    sheet.save(destination, quality=94, subsampling=0)
    return destination


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--output', type=Path, default=Path('out/photo-palettes'))
    parser.add_argument('--reuse-renders', action='store_true')
    parser.add_argument('--prepare-only', action='store_true')
    parser.add_argument('--samples', type=int, default=40)
    parser.add_argument('--threads', type=int, default=4)
    parser.add_argument('--ids', default='', help='Optional comma-separated house slots')
    parser.add_argument('--skip-streets', action='store_true')
    args = parser.parse_args()
    repo = Path(__file__).resolve().parents[1]
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    prepared = prepare_textures(repo, output)
    if args.prepare_only:
        print(f'Prepared {len(prepared)} production textures in {output / "textures"}')
        return
    manifest_path = output / 'palettes.json'
    manifest = json.loads(manifest_path.read_text())
    selected = {int(slot) for slot in args.ids.split(',') if slot}
    houses = [house for house in manifest['houses'] if not selected or house['slot'] in selected]
    if not houses:
        raise RuntimeError('No requested houses occur in palettes.json')
    if not args.reuse_renders:
        command = ['blender', '-b', '-t', str(args.threads), '--python',
                   str(repo / 'scripts/render_photo_palettes.py'), '--', str(output),
                   '--samples', str(args.samples)]
        if args.ids:
            command.extend(['--ids', args.ids])
        if args.skip_streets:
            command.append('--skip-streets')
        subprocess.run(command, check=True)
    deliverables = [palette_sheet(output, house) for house in houses]
    if not args.skip_streets:
        deliverables.append(street_sheet(output))
    rendered = [output / f'house-{v["mesh_slot"]}-three-quarter-cpu.png'
                for house in houses for v in house['variants']]
    if not args.skip_streets:
        rendered.extend(output / f'palette-{name}-street-cpu.png' for name in ('charcoal', 'mixed'))
    evidence = {
        'renderer': 'Blender Cycles CPU', 'native_dx12': False,
        'geometry': 'Exact exported production meshes; no renderer-side palette recoloring.',
        'palette_manifest_sha256': hash_file(manifest_path),
        'palette_manifest': manifest,
        'variant_camera': {'eye': [16, 24, 15], 'target': [0, 0, 4.5], 'orthographic_scale': 16},
        'street_camera': {'eye': [12, 60, 26], 'target': [0, 0, 4], 'orthographic_scale': 64},
        'textures': prepared,
        'meshes': {path.name: hash_file(path) for path in sorted(output.glob('house-*.mesh'))},
        'images': {path.name: hash_file(path) for path in rendered + deliverables},
        'limitations': ['CPU illustration of production geometry and material flags; Windows / DX12 unrun.',
                        'The existing CPU rig does not reproduce DX12 reflections or postprocessing.'],
    }
    (output / 'palette-preview-evidence.json').write_text(json.dumps(evidence, indent=2) + '\n')
    for path in deliverables:
        print(path)


if __name__ == '__main__':
    main()

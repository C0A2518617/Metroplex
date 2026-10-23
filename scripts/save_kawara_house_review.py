"""Preserve completed production-mesh and DX12 review images without photos.

python3 scripts/save_kawara_house_review.py
Run the exporter, render_photo_detached.py and capture_kawara_house.ps1 first.
"""
from pathlib import Path
import hashlib
import json
import shutil
from PIL import Image, ImageDraw, ImageFont

repo = Path(__file__).resolve().parents[1]
source = repo / 'out/kawara-house'
destination = repo / 'out/visual_review/legacy/kawara-house-2026-10-09'
destination.mkdir(parents=True, exist_ok=True)
images = []
for view in ('front', 'three-quarter', 'rear', 'compact', 'far'):
    path = source / f'house-0-{view}-cpu.png'
    with Image.open(path) as image:
        image.convert('RGB').save(destination / f'{view}-cpu.jpg', quality=92)
    images.append((f'Cycles CPU / {view}', path))
for view in ('three-quarter', 'rear', 'eye', 'night'):
    path = source / 'dx12' / f'{view}.png'
    with Image.open(path) as image:
        image.convert('RGB').save(destination / f'{view}-dx12.jpg', quality=92)
    images.append((f'DX12 / {view}', path))

font = ImageFont.truetype('C:/Windows/Fonts/arial.ttf', 23)
sheet = Image.new('RGB', (1800, 1650), '#e7ecee')
draw = ImageDraw.Draw(sheet)
for index, (label, path) in enumerate(images):
    x, y = (index % 3) * 600, (index // 3) * 550
    draw.text((x + 15, y + 12), label, font=font, fill='#24323a')
    with Image.open(path) as original:
        thumbnail = original.convert('RGB')
        thumbnail.thumbnail((580, 495))
        sheet.paste(thumbnail, (x + (600 - thumbnail.width) // 2, y + 48))
sheet.save(destination / 'kawara-house-review.jpg', quality=92)
for log in ('kawara-build.log', 'kawara-regression.log', 'kawara-mesh-review.log'):
    shutil.copyfile(repo / 'out' / log, destination / log)
for view in ('three-quarter', 'rear', 'eye', 'night'):
    shutil.copyfile(source / 'dx12' / view / 'asset_utility_capture.txt', destination / f'{view}-dx12.txt')
project = repo / 'assets_source/projects/buildings/shirakabe-kawara-house.massetproj'
project.write_text((source / project.name).read_text(encoding='utf-8').rstrip() + '\n',
                   encoding='utf-8', newline='\n')
sources = ('engine/assets/photo_house_0.cpp', 'engine/assets/photo_house_0.h',
           'assets_source/projects/buildings/shirakabe-kawara-house.massetproj')
evidence = {
    'baseline_commit': '31a01c9f029f06d39b208281b7a2f1c79fb88a3f',
    'validation_date_jst': '2026-10-09',
    'published_revision': 2,
    'sha256': {name: hashlib.sha256((repo / name).read_bytes().replace(b'\r\n', b'\n')).hexdigest()
               for name in sources},
}
(destination / 'evidence.json').write_text(json.dumps(evidence, indent=2) + '\n',
                                        encoding='utf-8', newline='\n')
print(destination)

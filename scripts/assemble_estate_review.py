"""Package inspected estate renders as compact, reproducible review sheets."""
from pathlib import Path
import hashlib
import json
import shutil
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'out/visual-reviews/estate-refinement'
DEST = ROOT / 'out/visual_review/legacy/estate-refinement-2026-10-09'
CPU_VIEWS = ['front', 'three-quarter', 'rear', 'left', 'right', 'roof', 'street', 'night', 'compact', 'far']
NATIVE_VIEWS = ['front', 'three-quarter', 'rear', 'left', 'right', 'roof', 'street', 'night']


def sheet(items, columns, width, height, target):
    font = ImageFont.truetype('C:/Windows/Fonts/segoeui.ttf', 20)
    canvas = Image.new('RGB', (columns * width, ((len(items) + columns - 1) // columns) * (height + 35)), '#eceeeb')
    draw = ImageDraw.Draw(canvas)
    for i, (path, label) in enumerate(items):
        with Image.open(path) as image:
            image = image.convert('RGB')
            image.thumbnail((width, height), Image.Resampling.LANCZOS)
            x, y = (i % columns) * width, (i // columns) * (height + 35)
            canvas.paste(image, (x + (width - image.width) // 2, y + (height - image.height) // 2))
        draw.text((x + 12, y + height + 4), label, fill='#222a28', font=font)
    canvas.save(target, quality=93, subsampling=0)


def main():
    DEST.mkdir(parents=True, exist_ok=True)
    for slot in (3, 4):
        sheet([(SOURCE / f'house-{slot}-{view}-cpu.png', f'CPU / {view}') for view in CPU_VIEWS],
              5, 400, 400, DEST / f'house-{slot}-cpu.jpg')
        sheet([(SOURCE / f'dx12/house-{slot}-{view}.png', f'DX12 / {view}') for view in NATIVE_VIEWS],
              4, 500, 282, DEST / f'house-{slot}-dx12.jpg')
    sheet([(SOURCE / f'house-{slot}-three-quarter-cpu.png', label) for slot, label in
           [(3, 'Modern Eaves Court Villa / revision 3'), (4, 'Yamate Tile Gate Estate / revision 3')]],
          2, 850, 850, DEST / 'after.jpg')
    sheet([(SOURCE / f'house-{slot}-three-quarter{suffix}-cpu.png', f'{label} / {revision}')
           for slot, label in [(3, 'Modern'), (4, 'Yamate')]
           for suffix, revision in [('-before', 'revision 2'), ('', 'revision 3')]],
          2, 700, 700, DEST / 'before-after.jpg')
    # Full screenshot evidence stays in out; these sheets preserve framing.
    for slot in (3, 4):
        with Image.open(SOURCE / f'dx12/house-{slot}-street.png') as image:
            image.convert('RGB').save(DEST / f'house-{slot}-native-street.jpg', quality=93, subsampling=0)
    shutil.copyfile(SOURCE / 'texture-evidence.json', DEST / 'texture-evidence.json')
    shutil.copyfile(SOURCE / 'dx12/manifest.json', DEST / 'native-manifest.json')
    sources = sorted(SOURCE.glob('house-*-cpu.png')) + sorted((SOURCE / 'dx12').glob('house-*.png'))
    evidence = {str(p.relative_to(ROOT)).replace('\\', '/'): hashlib.sha256(p.read_bytes()).hexdigest() for p in sources}
    (DEST / 'image-hashes.json').write_text(json.dumps(evidence, indent=2), encoding='utf-8')
    print(f'Packaged {len(sources)} source images in {DEST}')


if __name__ == '__main__':
    main()

"""Assemble scaled review evidence; original render pixels remain in out/."""
import argparse
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont, ImageOps

ROOT = Path(__file__).resolve().parents[1]
SLOTS = [15, 16, 17, 18, 19, 20, 21, 84, 85, 86, 87, 88, 89, 90]
NATIVE = ['front', 'three-quarter', 'rear', 'left', 'right', 'roof', 'street', 'night']
CPU = ['front', 'three-quarter', 'rear', 'left', 'right', 'roof', 'street', 'night', 'compact', 'far']


def sheet(items, destination, columns, size):
    width, height = size
    result = Image.new('RGB', (width * columns, (height + 28) * ((len(items) + columns - 1) // columns)), 'white')
    draw = ImageDraw.Draw(result)
    font = ImageFont.truetype('C:/Windows/Fonts/arial.ttf', 18)
    for i, (path, label) in enumerate(items):
        with Image.open(path) as source:
            thumb = ImageOps.contain(source.convert('RGB'), size, Image.Resampling.LANCZOS)
        x, y = i % columns * width, i // columns * (height + 28)
        result.paste(thumb, (x + (width - thumb.width) // 2, y + (height - thumb.height) // 2))
        draw.text((x + 8, y + height + 3), label, fill='black', font=font)
    destination.parent.mkdir(parents=True, exist_ok=True)
    result.save(destination, quality=91, subsampling=0)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--slots', type=int, nargs='+', default=SLOTS)
    parser.add_argument('--native-only', action='store_true')
    args = parser.parse_args()
    source = ROOT / 'out/visual-reviews/industrial-rebuilds'
    destination = ROOT / 'out/visual_review/legacy/industrial-rebuilds-2026-10-09'
    names = {}
    for slot in args.slots:
        fields = dict(line.split('=', 1) for line in (source / f'factory-{slot}-metrics.txt').read_text().splitlines())
        names[slot] = fields['name']
        sheet([(source / 'dx12' / f'factory-{slot}-{view}.png', f'{slot} / DX12 {view}') for view in NATIVE],
              destination / f'factory-{slot}-native.jpg', 4, (480, 270))
        if not args.native_only:
            sheet([(source / f'factory-{slot}-{view}-cpu.png', f'{slot} / Cycles {view}') for view in CPU],
                  destination / f'factory-{slot}-cpu.jpg', 5, (320, 320))
            if slot < 84:
                sheet([(source / f'factory-{slot}-three-quarter{suffix}-cpu.png', label) for suffix, label in
                       [('-before', f'{slot} / revision 1'), ('-comparison', f'{slot} / revision 2')]],
                      destination / f'factory-{slot}-comparison.jpg', 2, (600, 600))
    if not args.native_only:
        sheet([(source / f'factory-{slot}-three-quarter-cpu.png', f'{slot} / {names[slot]}') for slot in args.slots],
              destination / 'industrial-overview.jpg', 5, (400, 400))
    sheet([(source / 'dx12' / f'factory-{slot}-three-quarter.png', f'{slot} / {names[slot]}') for slot in args.slots],
          destination / 'native-overview.jpg', 4, (480, 270))
    print(f'Wrote contact evidence for {len(args.slots)} factories to {destination}', flush=True)


if __name__ == '__main__':
    main()

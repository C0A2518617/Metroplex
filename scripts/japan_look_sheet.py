"""Build the Japan-look comparison sheet with Pillow."""
import argparse
import math
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont, ImageOps

parser = argparse.ArgumentParser()
parser.add_argument('directory', type=Path)
parser.add_argument('images', nargs='+')
parser.add_argument('--output', default='sheet.jpg')
args = parser.parse_args()
out = args.directory
paths = [out / name for name in args.images]
rows = math.ceil(len(paths) / 3)
# Keep labels legible and both dimensions within the requested limit.
width = min(640, 1920 // 3, max(1, 1920 // rows * 16 // 9))
height = max(1, min(width * 9 // 16, 1920 // rows - 28))
sheet = Image.new('RGB', (width * 3, (height + 28) * rows), (24, 24, 24))
draw = ImageDraw.Draw(sheet)
try:
    font = ImageFont.truetype('C:/Windows/Fonts/meiryo.ttc', 16)
except OSError:
    font = ImageFont.load_default()
for index, path in enumerate(paths):
    x, y = (index % 3) * width, (index // 3) * (height + 28)
    with Image.open(path) as source:
        thumb = ImageOps.contain(source.convert('RGB'), (width, height), Image.Resampling.LANCZOS)
    sheet.paste(thumb, (x + (width - thumb.width) // 2, y + (height - thumb.height) // 2))
    draw.text((x + 8, y + height + 4), path.name, fill=(235, 235, 235), font=font)
sheet.save(out / args.output, quality=85)

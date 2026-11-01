"""Join images into one labelled grid, so several can be reviewed in a single view.

  dev.bat sheet out\\a.png out\\b.png out\\c.png
  dev.bat sheet "out\\shots\\*.png" --columns 4 --output out\\sheets\\shots.jpg
"""
from __future__ import annotations

import argparse
import glob
import math
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont, ImageOps

ROOT = Path(__file__).resolve().parents[1]
LABEL_HEIGHT = 28


def font():
    try:
        return ImageFont.truetype("C:/Windows/Fonts/meiryo.ttc", 16)
    except OSError:
        return ImageFont.load_default()


def build_sheet(items: list[tuple[Path, str]], destination: Path, columns: int = 0,
                tile: tuple[int, int] = (480, 270)) -> Path:
    if not items:
        raise ValueError("no images to join")
    columns = columns or min(4, math.ceil(math.sqrt(len(items))))
    rows = math.ceil(len(items) / columns)
    width, height = tile
    sheet = Image.new("RGB", (width * columns, (height + LABEL_HEIGHT) * rows), (24, 24, 24))
    draw = ImageDraw.Draw(sheet)
    label_font = font()
    for index, (path, label) in enumerate(items):
        x, y = index % columns * width, index // columns * (height + LABEL_HEIGHT)
        with Image.open(path) as source:
            thumb = ImageOps.contain(source.convert("RGB"), tile, Image.Resampling.LANCZOS)
        sheet.paste(thumb, (x + (width - thumb.width) // 2, y + (height - thumb.height) // 2))
        draw.text((x + 8, y + height + 4), label, fill=(235, 235, 235), font=label_font)
    destination.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(destination, quality=90)
    return destination


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("images", nargs="+", help="image paths or glob patterns")
    parser.add_argument("--output", type=Path, default=ROOT / "out/sheets/sheet.jpg")
    parser.add_argument("--columns", type=int, default=0, help="default: up to 4, close to square")
    parser.add_argument("--tile", type=int, nargs=2, default=(480, 270), metavar=("W", "H"))
    args = parser.parse_args()
    paths = [Path(p) for pattern in args.images for p in (sorted(glob.glob(pattern)) or [pattern])]
    print(build_sheet([(p, p.stem) for p in paths], args.output, args.columns, tuple(args.tile)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

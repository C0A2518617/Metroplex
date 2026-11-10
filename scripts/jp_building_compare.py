"""Make an A3 landscape reference and gameplay-view comparison sheet."""
from __future__ import annotations

import argparse
import os
from pathlib import Path
import re

from PIL import Image, ImageDraw, ImageFont, ImageOps

ROOT = Path(__file__).resolve().parents[1]
REFERENCES = {
    "res-medium-jp-kyoto-condo-01": 1,
    "res-high-jp-danchi-slab-01": 2,
    "res-medium-jp-danchi-white-01": 3,
    "res-medium-jp-oldapt-01": 4,
    "res-medium-jp-mansion-beige-01": 5,
    "res-low-jp-wood-apt-01": 6,
}
VIEWS = ("game40-front", "game40-corner", "facade", "game80-front")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("id", help="building spec ID")
    parser.add_argument("--ref", type=int, choices=range(1, 7), help="reference number (1-6)")
    parser.add_argument("--ref-dir", type=Path, default=Path(os.environ.get(
        "METROPLEX_REFERENCE_DIR", ROOT.parent / "Metroplex/out/ref")))
    args = parser.parse_args()
    if not re.fullmatch(r"[a-z0-9-]{1,64}", args.id):
        parser.error("invalid spec ID")
    number = args.ref if args.ref is not None else REFERENCES.get(args.id)
    if number is None:
        parser.error("unknown spec ID; specify --ref 1-6")
    sources = [(args.ref_dir / f"jp_apt_{number:02d}.png", f"Reference {number:02d}")]
    sources += [(ROOT / "out/spec_shots" / args.id / f"{view}.png", view) for view in VIEWS]
    for path, _ in sources:
        if not path.is_file():
            parser.error(f"missing image: {path}")
    sheet = Image.new("RGB", (3508, 2480), "#181818")
    draw = ImageDraw.Draw(sheet)
    try:
        font = ImageFont.truetype("arial.ttf", 32)
        title_font = ImageFont.truetype("arial.ttf", 40)
    except OSError:
        font = title_font = ImageFont.load_default()
    draw.text((24, 18), args.id, fill="white", font=title_font)
    # Reference occupies the left half; four uncropped captures fill the right.
    boxes = [(16, 90, 1740, 2464), (1750, 90, 2621, 1268),
             (2629, 90, 3492, 1268), (1750, 1278, 2621, 2464),
             (2629, 1278, 3492, 2464)]
    for (path, label), (left, top, right, bottom) in zip(sources, boxes):
        draw.text((left + 8, top + 4), label, fill="white", font=font)
        with Image.open(path) as source:
            source = ImageOps.exif_transpose(source).convert("RGB")
            image = ImageOps.contain(source, (right - left - 16, bottom - top - 54), Image.Resampling.LANCZOS)
            sheet.paste(image, (left + (right - left - image.width) // 2,
                                top + 48 + (bottom - top - 54 - image.height) // 2))
    destination = ROOT / "out/jp_building_compare" / f"{args.id}.png"
    destination.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(destination, dpi=(300, 300))
    print(destination)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

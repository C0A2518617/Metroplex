"""Make A3 landscape sheets comparing a captured view with selected photographs.

Grid cells are numbered 1-12 left to right, then top to bottom.
"""
from pathlib import Path
import argparse
import os
import re
from PIL import Image, ImageDraw, ImageFont, ImageOps

ROOT = Path(__file__).resolve().parents[1]
IDS = ("res-high-jp-tower-ref-01", "res-high-jp-tower-ref-02", "off-high-jp-tower-ref-01")


def grid_cells(value):
    try:
        cells = [int(part) for part in value.split(",")]
    except ValueError as exc:
        raise argparse.ArgumentTypeError("cells must be comma-separated numbers from 1 to 12") from exc
    if not cells or any(n < 1 or n > 12 for n in cells) or len(set(cells)) != len(cells):
        raise argparse.ArgumentTypeError("use distinct cell numbers from 1 to 12")
    return cells


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ids", nargs="*", default=IDS)
    parser.add_argument("--ref-dir", type=Path, default=Path(os.environ.get("METROPLEX_REFERENCE_DIR", ROOT.parent / "Metroplex/out/ref")))
    parser.add_argument("--ref", choices=("auto", "towers_grid", "office_tower_aerial", "tokyo_aerial"), default="auto")
    parser.add_argument("--cells", type=grid_cells, help="towers_grid cells (1-12), comma-separated; row-major")
    parser.add_argument("--view", default="lowangle", choices=("lowangle", "lowangle2", "facade", "podium", "crown", "aerial", "eye", "corner", "front", "rear", "top", "street", "fence", "entrance"))
    args = parser.parse_args()
    out = ROOT / "out/tower_compare"
    out.mkdir(parents=True, exist_ok=True)
    for ident in args.ids:
        if not re.fullmatch(r"[a-z0-9-]{1,64}", ident):
            parser.error(f"invalid tower ID: {ident}")
        ref = args.ref if args.ref != "auto" else (
            ("office_tower_aerial" if ident.startswith("off-") else "tokyo_aerial")
            if args.view == "aerial" else "towers_grid")
        reference = args.ref_dir / (ref + ".png")
        capture = ROOT / "out/spec_shots" / ident / (args.view + ".png")
        for path in (reference, capture):
            if not path.is_file():
                parser.error(f"missing reference or capture: {path}")
        with Image.open(reference) as source:
            source = ImageOps.exif_transpose(source).convert("RGB")
            if ref == "towers_grid":
                images = []
                for n in (args.cells or ([12] if ident.startswith("off-") else [1])):
                    col, row = (n - 1) % 4, (n - 1) // 4
                    box = (col * source.width // 4, row * source.height // 3,
                           (col + 1) * source.width // 4, (row + 1) * source.height // 3)
                    images.append((source.crop(box), f"towers_grid / {n}"))
            else:
                images = [(source.copy(), ref)]
        with Image.open(capture) as source:
            images.append((ImageOps.exif_transpose(source).convert("RGB"), f"{ident} / {args.view}"))
        # A3 at 300 dpi, with equal-width panels and uncropped images.
        sheet = Image.new("RGB", (3508, 2480), "#181818")
        draw = ImageDraw.Draw(sheet)
        try:
            font = ImageFont.truetype("arial.ttf", 28)
        except OSError:
            font = ImageFont.load_default()
        for i, (source, label) in enumerate(images):
            left, right = i * sheet.width // len(images), (i + 1) * sheet.width // len(images)
            width = right - left
            image = ImageOps.contain(source, (width - 24, 2390), Image.Resampling.LANCZOS)
            sheet.paste(image, (left + (width - image.width) // 2, 12 + (2390 - image.height) // 2))
            draw.text((left + 12, 2420), label, fill="white", font=font)
        destination = out / (ident + "-" + args.view + ".png")
        sheet.save(destination)
        print(destination)


if __name__ == "__main__":
    main()

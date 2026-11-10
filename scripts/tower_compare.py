"""Place captured tower views alongside the supplied reference photographs."""
from pathlib import Path
import argparse
from PIL import Image, ImageDraw, ImageOps

ROOT = Path(__file__).resolve().parents[1]
IDS = ("res-high-jp-tower-ref-01", "res-high-jp-tower-ref-02", "off-high-jp-tower-ref-01")

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ids", nargs="*", default=IDS)
    parser.add_argument("--ref-dir", type=Path, default=ROOT.parent / "Metroplex/out/ref")
    args = parser.parse_args()
    out = ROOT / "out/tower_compare"
    out.mkdir(parents=True, exist_ok=True)
    for ident in args.ids:
        if ident not in IDS:
            parser.error(f"unknown tower: {ident}")
        reference = args.ref_dir / ("office_tower_aerial.png" if ident.startswith("off-") else "towers_grid.png")
        capture_dir = ROOT / "out/spec_shots" / ident
        items = ((reference, "Reference tower"), (capture_dir / "lowangle.png", ident + " / lowangle"),
                 (args.ref_dir / "tokyo_aerial.png", "Tokyo aerial reference"),
                 (capture_dir / "aerial.png", ident + " / aerial"))
        for path, _ in items:
            if not path.is_file():
                parser.error(f"missing reference or capture: {path}")
        sheet = Image.new("RGB", (1600, 1856), "#181818")
        draw = ImageDraw.Draw(sheet)
        for i, (path, label) in enumerate(items):
            x, y = (i % 2) * 800, (i // 2) * 928
            with Image.open(path) as source:
                image = ImageOps.contain(source.convert("RGB"), (800, 900), Image.Resampling.LANCZOS)
            sheet.paste(image, (x + (800-image.width)//2, y + (900-image.height)//2))
            draw.text((x + 8, y + 904), label, fill="white")
        destination = out / (ident + ".png")
        sheet.save(destination)
        print(destination)

if __name__ == "__main__":
    main()

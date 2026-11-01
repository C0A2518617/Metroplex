"""Package the supplied road artwork without redrawing its glyphs or signs.

Run with python3 scripts/import_japanese_road_art.py; --check verifies the
checked-in outputs against the supplied PNGs, including their alpha channels.
"""
from __future__ import annotations

import argparse
import hashlib
import io
import json
from pathlib import Path

from PIL import Image


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "assets_source/road_art_sources"
DESTINATION = ROOT / "assets_source/textures/roads"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    signs = SOURCE / "signs"
    selected = [
        ("stop", next(signs.glob("01_*.png"))),
        ("crosswalk", next(signs.glob("29_*.png"))),
        ("rail_crossing", next(signs.glob("49_*.png"))),
        ("parking", next(signs.glob("73_*.png"))),
    ]
    marking = SOURCE / "markings/止まれ_路面標示.png"
    atlas = Image.new("RGBA", (1024, 1024), (0, 0, 0, 0))
    provenance = {"atlas_grid": [2, 2], "tile_size": 512, "sources": []}
    for index, (name, path) in enumerate(selected):
        with Image.open(path) as image:
            assert image.mode == "RGBA" and image.size == (512, 512), path
            assert image.getchannel("A").getextrema() == (0, 255), path
            # No mask argument: preserve straight alpha exactly instead of
            # compositing it twice and darkening antialiased sign edges.
            atlas.paste(image, (index % 2 * 512, index // 2 * 512))
        provenance["sources"].append({
            "name": name, "tile": index,
            "source": path.relative_to(ROOT).as_posix(),
            "sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
        })
    with Image.open(marking) as image:
        assert image.mode == "RGBA" and image.size == (512, 4096)
        assert image.getchannel("A").getextrema() == (0, 255)
    provenance["stop_marking"] = {
        "source": marking.relative_to(ROOT).as_posix(),
        "sha256": hashlib.sha256(marking.read_bytes()).hexdigest(),
        "physical_size_metres": [1.2, 9.6],
        "uv_origin": "top-left; top is the junction, bottom is the arriving vehicle",
    }
    buffer = io.BytesIO()
    atlas.save(buffer, format="PNG", optimize=True)
    outputs = {
        "japanese_road_signs_01.png": buffer.getvalue(),
        "marking_tomare_01.png": marking.read_bytes(),
        "japanese_road_art.provenance.json":
            (json.dumps(provenance, ensure_ascii=False, indent=2) + "\n").encode("utf-8"),
    }
    DESTINATION.mkdir(parents=True, exist_ok=True)
    for name, expected in outputs.items():
        path = DESTINATION / name
        if args.check:
            assert path.read_bytes() == expected, f"stale packaged artwork: {path}"
        else:
            path.write_bytes(expected)
    print(f"{'Verified' if args.check else 'Imported'} 4 supplied signs and the transparent stop marking.")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Convert a Metroplex renderer BMP capture into a store-ready RGB PNG."""

from __future__ import annotations

import argparse
import pathlib

from PIL import Image


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=pathlib.Path)
    parser.add_argument("destination", type=pathlib.Path)
    args = parser.parse_args()
    if not args.source.is_file():
        raise SystemExit(f"capture not found: {args.source}")
    args.destination.parent.mkdir(parents=True, exist_ok=True)
    with Image.open(args.source) as source:
        image = source.convert("RGB")
        image.save(args.destination, format="PNG", compress_level=6, optimize=False)
    print(f"wrote {args.destination} ({image.width}x{image.height})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

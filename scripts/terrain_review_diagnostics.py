#!/usr/bin/env python3
"""Select reversible shader diagnostics; rebuild and restart after changing."""
from __future__ import annotations
import argparse
from pathlib import Path
import re

MODES = {"full": 0, "flat": 1, "depth": 2, "no-reflections": 3, "flat-normal": 4,
         "flat-no-clouds": 5, "flat-no-sun": 6, "no-foam": 7}

def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--water", choices=MODES)
    parser.add_argument("--forest-shelter", choices=("on", "off"))
    parser.add_argument("--reset", action="store_true")
    args = parser.parse_args()
    path = Path(__file__).resolve().parents[1] / "shaders/terrain_review_options.hlsli"
    text = path.read_text(encoding="utf-8")
    updates = {}
    if args.reset:
        updates.update(METROPLEX_WATER_DIAGNOSTIC=0, METROPLEX_FOREST_SHELTER=1)
    if args.water is not None:
        updates["METROPLEX_WATER_DIAGNOSTIC"] = MODES[args.water]
    if args.forest_shelter is not None:
        updates["METROPLEX_FOREST_SHELTER"] = int(args.forest_shelter == "on")
    for name, value in updates.items():
        text, count = re.subn(rf"(?m)^#define {name} [0-7]$", f"#define {name} {value}", text)
        if count != 1:
            raise SystemExit(f"Expected one {name} definition; found {count}. No file written.")
    if updates:
        path.write_text(text, encoding="utf-8", newline="\n")
    for name in ("METROPLEX_WATER_DIAGNOSTIC", "METROPLEX_FOREST_SHELTER"):
        match = re.search(rf"(?m)^#define {name} \d+$", text)
        if match is None:
            raise SystemExit(f"Missing definition: {name}")
        print(match.group(0))
    if updates:
        print("Rebuild with ./build.bat build, restart, and use the same camera/seed/time.")
        print("Restore: python3 scripts/terrain_review_diagnostics.py --reset")

if __name__ == "__main__":
    main()

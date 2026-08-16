#!/usr/bin/env python3
"""Inspect the build machine's installed font candidates for Metroplex."""
from __future__ import annotations

import argparse
import json
import os
import sys
from pathlib import Path

REQUIRED = "Metroplex 蘇我線 快速 2030/10/21 18:43 ¥228,884 +3,341/月 21°C"
PRIMARY = ("Segoe UI Variable", "Segoe UI", "Arial")
JAPANESE = ("Yu Gothic UI", "Yu Gothic", "Meiryo UI", "Meiryo", "Noto Sans JP")


def installed_font_files() -> list[str]:
    root = Path(os.environ.get("WINDIR", r"C:\\Windows")) / "Fonts"
    if not root.exists():
        return []
    return sorted(p.name for p in root.iterdir() if p.is_file())


def recommend(files: list[str], candidates: tuple[str, ...]) -> list[dict[str, object]]:
    folded = [(name, name.casefold()) for name in files]
    result = []
    for family in candidates:
        key = family.casefold().replace(" ", "")
        matches = [name for name, folded_name in folded if key in folded_name.replace(" ", "")]
        result.append({"family": family, "file_matches": matches, "usable": bool(matches),
                       "coverage": "DirectWrite runtime"})
    return result


def main() -> int:
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser()
    parser.add_argument("--json", action="store_true", help="emit machine-readable JSON")
    args = parser.parse_args()
    files = installed_font_files()
    report = {"font_directory_files": files, "latin": recommend(files, PRIMARY),
              "japanese": recommend(files, JAPANESE), "required_sample": REQUIRED,
              "missing_glyphs": "verified by DirectWrite at runtime",
              "redistribution": "system fonts are not copied or redistributed"}
    if args.json:
        print(json.dumps(report, ensure_ascii=False, indent=2))
    else:
        print(f"Installed font files: {len(files)}")
        for group in ("latin", "japanese"):
            print(f"{group.title()} recommendations:")
            for item in report[group]:
                print(f"  {item['family']}: {'usable' if item['usable'] else 'not found'}")
        print(f"Required mixed sample: {REQUIRED}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

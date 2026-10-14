#!/usr/bin/env python3
"""Build the dependency-free native Metal building viewer with Apple Clang."""
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "build/mac-building-viewer"
OUT.mkdir(parents=True, exist_ok=True)
command = [
    "/usr/bin/clang++", "-std=c++20", "-O2", "-fobjc-arc",
    str(Path(__file__).with_name("BuildingViewer.mm")),
    "-framework", "AppKit", "-framework", "Metal", "-framework", "MetalKit",
    "-framework", "ImageIO", "-framework", "CoreGraphics",
    "-o", str(OUT / "metroplex_building_viewer"),
]
print("+", " ".join(command))
raise SystemExit(subprocess.run(command, cwd=ROOT).returncode)

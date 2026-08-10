from __future__ import annotations

import argparse
import shutil
import subprocess
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument("--dxc", default="dxc")
parser.add_argument("--output", type=Path, default=Path("build/shaders"))
args = parser.parse_args()

dxc = shutil.which(args.dxc) or args.dxc
args.output.mkdir(parents=True, exist_ok=True)
shader = Path("shaders/basic.hlsl")
subprocess.run([dxc, "-T", "vs_6_0", "-E", "main", str(shader), "-Fo", str(args.output / "basic_vs.cso")], check=True)
subprocess.run([dxc, "-T", "ps_6_0", "-E", "mainPS", str(shader), "-Fo", str(args.output / "basic_ps.cso")], check=True)

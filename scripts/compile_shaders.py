from __future__ import annotations

import argparse
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description="Build the complete CMake runtime shader set.")
parser.add_argument("--dxc", help="Override the compiler when configuring CMake")
parser.add_argument("--output", type=Path, help="Optionally export the complete shader set")
args = parser.parse_args()
command = ["cmake", "--preset", "web-ui-release"]
if args.dxc:
    command.append("-DMETROPLEX_DXC_EXECUTABLE=" + str(Path(shutil.which(args.dxc) or args.dxc).resolve()))
subprocess.run(command, cwd=ROOT, check=True)
subprocess.run(["cmake", "--build", "--preset", "web-ui-release", "--target", "metroplex_runtime_shaders"], cwd=ROOT, check=True)
if args.output:
    args.output.mkdir(parents=True, exist_ok=True)
    for shader in (ROOT / "build/web-ui-release/generated/shaders").glob("*.cso"):
        destination = args.output / shader.name
        if shader.resolve() != destination.resolve():
            shutil.copy2(shader, destination)

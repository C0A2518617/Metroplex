"""Render several catalog specimens with the real renderer and join them into one image.

  dev.bat props growable 5 6 7 30 31 40 55 61
  dev.bat props growable 0-7 --view rear --hour 21
  dev.bat props pedestrian 0-5 --close

Each specimen takes one short metroplex.exe run in an isolated profile. Runs that
already produced a PNG in the output folder are reused unless --fresh is given.
"""
from __future__ import annotations

import argparse
import math
import os
from pathlib import Path
import shutil
import subprocess
import sys

from contact_sheet import ROOT, build_sheet

EXE = ROOT / "build/web-ui-release/bin/metroplex.exe"
# Actor rigs and track specimens use flat terrain.
FLAT_KINDS = {"road-vehicle", "vehicle-style", "pedestrian", "track", "regional-transport"}
KINDS = ("growable", "civic", "utility", "industrial", "industrial-live", "station", "train-car",
         "road-vehicle", "vehicle-style", "pedestrian", "tree", "streetscape", "track", "rail-extra",
         "regional-transport")


def parse_indices(values: list[str]) -> list[int]:
    indices: list[int] = []
    for value in values:
        first, _, last = value.partition("-")
        indices.extend(range(int(first), int(last or first) + 1))
    return indices


def capture(kind: str, index: int, args: argparse.Namespace, folder: Path) -> Path:
    suffix = (f'-cant{args.cant:g}' if args.cant is not None else '') + (f'-r{args.radius:g}' if args.radius is not None else '')
    directory = folder / f"{kind}-{index}{suffix}"
    existing = sorted(directory.glob("*.png"))
    if existing and not args.fresh:
        return existing[0]
    shutil.rmtree(directory, ignore_errors=True)
    profile = directory / "profile"
    profile.mkdir(parents=True)
    command = [str(EXE), f"--asset-utility-capture={directory}", f"--quality-kind={kind}",
               f"--quality-index={index}", f"--time-of-day={args.hour:g}"]
    if args.cant is not None:
        command.append(f"--quality-cant-deg={args.cant:g}")
    if args.radius is not None:
        command.append(f"--quality-curve-radius={args.radius:g}")
    if args.lit:
        command.append("--quality-lit")
    if kind == "growable":
        command.append("--quality-audit-fit")
    if kind in FLAT_KINDS or (kind == "rail-extra" and 7 <= index <= 9):
        command.append("--flat-terrain")
    if args.view == "rear":
        command.append("--quality-rear")
    if args.view in ("head", "top"):
        command.append(f"--quality-track-view={args.view}")
    if args.close:
        command.append("--quality-close")
    environment = dict(os.environ, LOCALAPPDATA=str(profile))
    completed = subprocess.run(command, cwd=ROOT, env=environment, timeout=args.timeout,
                               capture_output=True, check=False)
    images = sorted(directory.glob("*.png"))
    if completed.returncode != 0 or not images:
        raise RuntimeError(f"{kind} {index}: exit {completed.returncode}, {len(images)} images; see {directory}")
    return images[0]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("kind", choices=KINDS)
    parser.add_argument("indices", nargs="+", help="catalog indices or ranges such as 0-7")
    parser.add_argument("--view", choices=("front", "rear", "head", "top"), default="front")
    parser.add_argument("--cant", type=float, help="capture cross-level angle in degrees (0 to 20)")
    parser.add_argument("--radius", type=float, help="track 5 curve radius in metres (20 to 400; default 150)")
    parser.add_argument("--hour", type=float, default=None)
    parser.add_argument("--lit", action="store_true", help="night lighting for track captures (default hour: 21)")
    parser.add_argument("--close", action="store_true")
    parser.add_argument("--fresh", action="store_true", help="ignore PNGs from an earlier run")
    parser.add_argument("--columns", type=int, default=0)
    parser.add_argument("--timeout", type=int, default=120, help="seconds per specimen")
    parser.add_argument("--output", type=Path, help="default: out/sheets/props/<kind>-<view>-<hour>.jpg")
    args = parser.parse_args()
    if args.view in ("head", "top") and (args.kind != "track" or parse_indices(args.indices) != [5]):
        parser.error("head and top views require track 5")
    if args.cant is not None and (args.kind != "track" or not math.isfinite(args.cant) or not 0 <= args.cant <= 20):
        parser.error("--cant requires kind track and an angle from 0 to 20 degrees")
    if args.radius is not None and (args.kind != "track" or parse_indices(args.indices) != [5] or
                                    not math.isfinite(args.radius) or not 20 <= args.radius <= 400):
        parser.error("--radius requires track 5 and a radius from 20 to 400 metres")
    if args.lit and args.kind != "track":
        parser.error("--lit requires kind track")
    if args.hour is None:
        args.hour = 21 if args.lit else 12
    if args.lit and not (18 <= args.hour < 24 or 0 <= args.hour < 6):
        parser.error("--lit requires a night hour (18 to 6)")
    if not EXE.exists():
        print(f"{EXE} is missing; run build.bat build first", file=sys.stderr)
        return 2
    run = f"{args.kind}-{args.view}-{args.hour:g}{'-close' if args.close else ''}{'-lit' if args.lit else ''}"
    if args.cant is not None:
        run += f"-cant{args.cant:g}"
    if args.radius is not None:
        run += f"-r{args.radius:g}"
    folder = ROOT / "out/sheets/props" / run
    items = []
    failures = []
    for index in parse_indices(args.indices):
        try:
            items.append((capture(args.kind, index, args, folder), f"{args.kind} {index}"))
            print(f"{args.kind} {index} OK", flush=True)
        except (RuntimeError, subprocess.TimeoutExpired) as error:
            failures.append(str(error))
            print(f"FAILED {error}", file=sys.stderr, flush=True)
    if items:
        print(build_sheet(items, args.output or (folder.parent / (folder.name + ".jpg") if args.cant is not None else folder.with_suffix(".jpg")), args.columns))
    return 1 if failures or not items else 0


if __name__ == "__main__":
    raise SystemExit(main())

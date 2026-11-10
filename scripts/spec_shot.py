"""Capture edited building specs in one renderer session and make contact sheets."""
from __future__ import annotations

import argparse
import json
import math
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

from contact_sheet import ROOT, build_sheet

EXE = ROOT / "build/web-ui-release/bin/metroplex.exe"


VIEWS = ("front", "rear", "top", "street", "fence", "entrance", "lowangle", "lowangle2", "facade", "podium", "crown", "aerial", "eye", "corner") + tuple(
    f"{view}-{direction}" for view in ("game40", "game40hi", "game80", "game40n")
    for direction in ("front", "corner")
)


def parse_views(value: str) -> list[str]:
    views = value.split(",")
    if not all(view in VIEWS for view in views) or len(set(views)) != len(views):
        raise argparse.ArgumentTypeError("use distinct views from: " + ", ".join(VIEWS))
    return views


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("specs", nargs="+", type=Path, help="one or more spec JSON files")
    parser.add_argument("--band", type=int, choices=range(4), default=0)
    parser.add_argument("--hour", type=float, default=12)
    parser.add_argument("--view", type=parse_views, help="comma-separated views: " + ", ".join(VIEWS))
    parser.add_argument("--shape", type=int, help="zero-based shape variant index")
    parser.add_argument("--variants", action="store_true", help="also capture each generated appearance")
    parser.add_argument("--timeout", type=int, default=600, help="maximum seconds for the renderer session")
    args = parser.parse_args()
    if not math.isfinite(args.hour) or not 0 <= args.hour < 24:
        parser.error("--hour must be in [0, 24)")
    if args.shape is not None and not 0 <= args.shape < 64:
        parser.error("--shape must be in [0, 64)")
    if args.timeout <= 0:
        parser.error("--timeout must be positive")
    specs = []
    try:
        for path in args.specs:
            data = json.loads(path.read_text(encoding="utf-8-sig"))
            ident = data["id"]
            if not isinstance(ident, str) or not re.fullmatch(r"[a-z0-9-]{1,64}", ident):
                raise ValueError(f"{path}: invalid id")
            if ident in [item[0] for item in specs]:
                raise ValueError(f"duplicate id: {ident}")
            count = data.get("variants_count", None if "extends" in data else 1)
            if args.shape is not None and count is not None and (type(count) is not int or not 1 <= count <= 64 or not 0 <= args.shape < count):
                raise ValueError(f"{path}: --shape must be in [0, variants_count) (variants_count={count})")
            specs.append((ident, path))
    except (OSError, ValueError, KeyError, TypeError) as exc:
        print(f"spec-shot: {exc}", file=sys.stderr)
        return 2
    if not EXE.is_file():
        print(f"{EXE} is missing; run build.bat build (web-ui-release) first", file=sys.stderr)
        return 2
    output = ROOT / "out/spec_shots"
    output.mkdir(parents=True, exist_ok=True)
    views = args.view if args.view else ["front", "rear", "top", "street"]
    try:
        with tempfile.TemporaryDirectory(prefix="spec-shot-", dir=output) as temp:
            temporary = Path(temp)
            spec_dir = temporary / "specs"
            spec_dir.mkdir()
            for ident, path in specs:
                shutil.copyfile(path, spec_dir / (ident + ".json"))
            # The game resolves archetypes next to the temporary specs directory.
            archetypes = temporary / "archetypes"
            override = os.environ.get("METROPLEX_BUILDING_SPECS_DIR")
            source = Path(override).parent / "archetypes" if override else ROOT / "assets_source/buildings/archetypes"
            if source.is_dir():
                shutil.copytree(source, archetypes)
            # Capture to a fresh staging directory, so failed runs cannot reuse old images.
            capture = temporary / "capture"
            profile = temporary / "profile"
            profile.mkdir()
            env = dict(os.environ, LOCALAPPDATA=str(profile), METROPLEX_BUILDING_SPECS_DIR=str(spec_dir),
                       METROPLEX_GENERATED_BUILDINGS="only", METROPLEX_DEBUG_CONDITION_BAND=str(args.band))
            command = [str(EXE), f"--asset-utility-capture={capture}", "--quality-kind=growable",
                       "--quality-index=0", "--flat-terrain", "--weather=clear", f"--spec-shot-band={args.band}", f"--spec-shot-ids={','.join(ident for ident, _ in specs)}",
                       f"--time-of-day={args.hour:g}"]
            if args.view:
                command.append(f"--spec-shot-view={','.join(args.view)}")
            if args.shape is not None:
                command.append(f"--spec-shot-shape={args.shape}")
            if args.variants:
                command.append("--spec-shot-variants")
            result = subprocess.run(command, cwd=ROOT, env=env, timeout=args.timeout, capture_output=True)
            if result.returncode:
                log = output / "last-error.log"
                parts = [result.stdout.decode(errors="replace"), result.stderr.decode(errors="replace")]
                for path in profile.rglob("*.log"):
                    parts.append(f"\n--- {path.name} ---\n" + path.read_text(encoding="utf-8", errors="replace"))
                log.write_text("\n".join(parts), encoding="utf-8")
                raise RuntimeError(f"renderer exited {result.returncode}; see {log}")
            for ident, _ in specs:
                folder = capture / ident
                images = sorted(folder.glob("*.png"))
                for view in views:
                    if not (folder / f"{view}.png").is_file():
                        raise RuntimeError(f"missing capture: {ident}/{view}.png")
                build_sheet([(image, image.stem) for image in images], folder / "sheet.png", 2)
                destination = output / ident
                destination.mkdir(exist_ok=True)
                # Remove only files owned by this command, including stale variants/views.
                for name in views:
                    for old in destination.glob(name + "*.png"):
                        old.unlink()
                for image in folder.glob("*.png"):
                    shutil.copy2(image, destination / image.name)
                print(destination / "sheet.png")
    except (OSError, RuntimeError, subprocess.TimeoutExpired) as exc:
        print(f"spec-shot: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

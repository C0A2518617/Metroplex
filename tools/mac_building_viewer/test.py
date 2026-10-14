#!/usr/bin/env python3
"""End-to-end loader and Metal capture checks for the native viewer."""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile


def run(command: list[str], expected: int = 0) -> subprocess.CompletedProcess[str]:
    result = subprocess.run(command, text=True, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, check=False)
    if result.returncode != expected:
        raise RuntimeError(
            f"expected exit {expected}, got {result.returncode}: {' '.join(command)}\n{result.stdout}"
        )
    return result


def expect_failure(command: list[str], message: str) -> None:
    result = subprocess.run(command, text=True, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, check=False)
    if result.returncode == 0 or message not in result.stdout:
        raise RuntimeError(
            f"expected failure containing {message!r}: {' '.join(command)}\n{result.stdout}"
        )


def png_size(path: Path) -> tuple[int, int]:
    data = path.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n" or data[12:16] != b"IHDR":
        raise RuntimeError(f"capture is not a PNG: {path}")
    return struct.unpack(">II", data[16:24])


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--viewer", type=Path, required=True)
    parser.add_argument("--assets-root", type=Path, required=True)
    parser.add_argument("--skip-capture", action="store_true",
                        help="run loader tests without requiring a Metal device")
    args = parser.parse_args()
    viewer = str(args.viewer.resolve())
    assets = args.assets_root.resolve()

    expect_failure([viewer, "--assets-root", str(assets), "--quality", "ultra", "--validate"],
                   "quality must be draft, standard, or high")
    expect_failure([viewer, "--assets-root", str(assets), "--exposure", "8", "--validate"],
                   "exposure must be between 0.25 and 4")
    expect_failure([viewer, "--assets-root", str(assets), "--camera-scale", "0.5", "--validate"],
                   "camera scale must be between 0.65 and 2")

    for building in ("minamo", "gojo", "shirakabe"):
        for lod in ("near", "compact", "far"):
            result = run([viewer, "--assets-root", str(assets), "--building", building,
                          "--lod", lod, "--validate"])
            if f"valid building={building} lod={lod}" not in result.stdout:
                raise RuntimeError(f"unexpected validation output: {result.stdout}")
            if "handedness=production-left-to-metal-right uv_u=production" not in result.stdout:
                raise RuntimeError(f"coordinate/UV contract regression: {result.stdout}")
            transparent = re.search(r"transparent_triangles=(\d+)", result.stdout)
            if (building in ("minamo", "gojo") and lod == "near"
                    and (not transparent or int(transparent.group(1)) == 0)):
                raise RuntimeError(f"clear glazing was not routed to its own pass: {result.stdout}")

    with tempfile.TemporaryDirectory(prefix="metroplex-viewer-test-") as temporary:
        root = Path(temporary)
        shutil.copytree(assets / "minamo", root / "minamo")
        base = [viewer, "--assets-root", str(root), "--building", "minamo",
                "--lod", "near", "--validate"]

        contract_path = root / "minamo/viewer-contract.json"
        contract = json.loads(contract_path.read_text(encoding="utf-8"))
        texture_root = root / "minamo" / contract["texture_source_root"]
        texture = next(path for path in texture_root.iterdir()
                       if path.is_file() and path.name != "textures.manifest")
        texture.unlink()
        expect_failure(base, "missing texture:")

        shutil.rmtree(root / "minamo")
        shutil.copytree(assets / "minamo", root / "minamo")
        (root / "minamo/shop-near.mesh").write_text(
            "3 3\n0 0 0 1 1 1 1 0 0 0 0 0\n", encoding="utf-8"
        )
        expect_failure(base, "truncated mesh vertices")

        shutil.rmtree(root / "minamo")
        shutil.copytree(assets / "minamo", root / "minamo")
        (root / "minamo/cameras.json").write_text("[]\n", encoding="utf-8")
        expect_failure(base, "must contain front and near cameras")

        if not args.skip_capture:
            for building in ("minamo", "gojo", "shirakabe"):
                output = root / f"{building}.png"
                result = run([
                    viewer, "--assets-root", str(assets), "--building", building,
                    "--lod", "near", "--view", "oblique", "--capture", str(output),
                    "--width", "960", "--height", "540",
                ])
                if ("backend=Metal" not in result.stdout or "msaa_samples=4" not in result.stdout
                        or "alpha_source=premultiplied-bgra" not in result.stdout
                        or "alpha_mask_filter=unpremultiply-lod-bias-smoothstep" not in result.stdout
                        or "transparent_order=back-to-front" not in result.stdout
                        or "shadow_map=2048" not in result.stdout
                        or "quality=standard" not in result.stdout
                        or "texture_size=1024" not in result.stdout
                        or "hdr=RGBA16Float" not in result.stdout
                        or "tone_map=ACES-fitted" not in result.stdout
                        or "camera_scale=1" not in result.stdout
                        or not re.search(r"gpu_ms=\d", result.stdout)
                        or "transparent_vertices=" not in result.stdout
                        or png_size(output) != (960, 540)):
                    raise RuntimeError(f"invalid Metal capture: {result.stdout}")
                print(result.stdout, end="")

            draft = root / "minamo-draft.png"
            result = run([
                viewer, "--assets-root", str(assets), "--building", "minamo",
                "--lod", "far", "--view", "front", "--quality", "draft",
                "--capture", str(draft), "--width", "320", "--height", "180",
            ])
            if ("quality=draft" not in result.stdout or "msaa_samples=1" not in result.stdout
                    or "shadow_map=1024" not in result.stdout or "texture_size=512" not in result.stdout
                    or png_size(draft) != (320, 180)):
                raise RuntimeError(f"invalid draft capture: {result.stdout}")

    print("native viewer tests passed")


if __name__ == "__main__":
    main()

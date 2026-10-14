#!/usr/bin/env python3
"""Regression test for base-appearance production building exports."""

from __future__ import annotations

import argparse
from pathlib import Path
import subprocess
import tempfile


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--exporter", type=Path, required=True)
    parser.add_argument("--assets-root", type=Path, required=True)
    args = parser.parse_args()

    with tempfile.TemporaryDirectory(prefix="metroplex-export-test-") as temporary:
        output = Path(temporary)
        result = subprocess.run(
            [str(args.exporter.resolve()), str(args.assets_root.resolve()),
             str(output), "0", "near,compact,far"],
            text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            check=False,
        )
        if result.returncode != 0:
            raise RuntimeError(
                f"slot 0 export crashed or failed with exit {result.returncode}:\n{result.stdout}"
            )
        required = [output / f"shop-{lod}.mesh" for lod in ("near", "compact", "far")]
        required.append(output / "shop-document.massetproj")
        missing = [path.name for path in required if not path.is_file() or path.stat().st_size == 0]
        if missing:
            raise RuntimeError(f"slot 0 export omitted files: {', '.join(missing)}")
        if "name=Shirakabe Kawara House" not in result.stdout or "appearance=base" not in result.stdout:
            raise RuntimeError(f"slot 0 base appearance metadata is invalid:\n{result.stdout}")
        print(result.stdout, end="")
        print("building capture exporter regression passed")


if __name__ == "__main__":
    main()

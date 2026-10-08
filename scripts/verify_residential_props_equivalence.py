"""Compare current household geometry with its pre-extraction Git revision.

Requires local history and a C++20 GCC/Clang-compatible compiler. No network,
working-tree substitutions, or retained copies of the old implementation.
"""
from pathlib import Path
import argparse
import subprocess
import tempfile

BASELINE = "4c4c3d046c8b042663f4326b56f3e659204ad396"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cxx", default="c++", help="GCC/Clang-compatible C++ compiler")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    source = subprocess.check_output(
        ["git", "show", f"{BASELINE}:engine/graphics/townhouse_household.h"],
        cwd=root, text=True, encoding="utf-8",
    )
    head = subprocess.check_output(
        ["git", "rev-parse", "HEAD"], cwd=root, text=True, encoding="utf-8",
    ).strip()
    with tempfile.TemporaryDirectory(prefix="metroplex-residential-props-") as directory:
        temporary = Path(directory)
        (temporary / "baseline_household.h").write_text(
            source.replace("townhouse_household", "baseline_household"), encoding="utf-8",
        )
        executable = temporary / "compare_household"
        subprocess.run(
            [args.cxx, "-std=c++20", "-O2", "-I", str(root), "-I", str(temporary),
             str(root / "tests/residential_props_equivalence.cpp"), "-o", str(executable)],
            cwd=root, check=True,
        )
        print(f"Baseline: {BASELINE}", flush=True)
        print(f"Current source: working-tree headers at {root} (HEAD {head})", flush=True)
        subprocess.run([args.cxx, "--version"], check=True)
        subprocess.run([str(executable)], cwd=root, check=True)


if __name__ == "__main__":
    main()

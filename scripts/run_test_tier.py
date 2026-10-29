"""Build and run one test_plan.py tier through CTest. Selection stays in test_plan.py.

Typical edit loop:  build.bat test-fast
Related tests:      build.bat test-related terrain
Only the executables the selected tests launch (plus their fixture setups)
are built, so a header edit no longer relinks all ~250 test binaries.
`build.bat test` (every target, Web UI checks, full CTest) remains the gate.
"""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import subprocess
import sys

from test_plan import make_plan


def build_outputs(inventory: dict, selected: list[str], build_dir: Path) -> list[str]:
    """Build-tree executables launched by the selected tests and their fixture setups."""
    tests = {test["name"]: test for test in inventory["tests"]}
    props = {name: {p["name"]: p["value"] for p in test.get("properties", [])}
             for name, test in tests.items()}
    required = {fixture for name in selected for fixture in props[name].get("FIXTURES_REQUIRED", [])}
    names = set(selected) | {name for name, p in props.items()
                             if required.intersection(p.get("FIXTURES_SETUP", []))}
    root = build_dir.resolve()
    outputs = set()
    for name in names:
        for argument in tests[name].get("command") or []:
            path = Path(argument)
            if path.suffix.lower() == ".exe" and path.is_absolute():
                try:
                    outputs.add(path.resolve().relative_to(root).as_posix())
                except ValueError:
                    pass  # python3/node interpreters live outside the build tree
    return sorted(outputs)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tier", choices=("fast", "related"))
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--ctest", default="ctest")
    parser.add_argument("--cmake", default="cmake")
    parser.add_argument("--match", help="regex over test names and labels (required for related)")
    parser.add_argument("--jobs", type=int, default=int(os.environ.get("CTEST_PARALLEL_LEVEL", "6")))
    parser.add_argument("--build-jobs", type=int,
                        default=int(os.environ.get("CMAKE_BUILD_PARALLEL_LEVEL", "3")))
    args = parser.parse_args()

    inventory = json.loads(subprocess.run(
        [args.ctest, "--test-dir", str(args.build_dir), "-C", "Release", "--show-only=json-v1"],
        check=True, capture_output=True, text=True, encoding="utf-8").stdout)
    try:
        plan = make_plan(inventory, args.tier, args.match)
    except ValueError as error:
        print(f"run_test_tier: {error}", file=sys.stderr)
        return 2
    if not plan["selected"]:
        print(f"run_test_tier: no {args.tier} tests selected", file=sys.stderr)
        return 2
    outputs = build_outputs(inventory, plan["selected"], args.build_dir)
    print(f"[Metroplex] {args.tier}: {len(plan['selected'])} of {plan['inventory_count']} tests, "
          f"building {len(outputs)} executables"
          + (f", {len(plan['deferred_slow'])} slow deferred" if plan["deferred_slow"] else ""))
    if outputs:
        built = subprocess.run([args.cmake, "--build", str(args.build_dir), "--config", "Release",
                                "--parallel", str(args.build_jobs), "--target", *outputs])
        if built.returncode != 0:
            return built.returncode
    # Absolute: --test-dir changes CTest's working directory first.
    selection = (args.build_dir / f"test-tier-{args.tier}.txt").resolve()
    selection.write_text("\n".join(plan["selected"]) + "\n", encoding="utf-8")
    return subprocess.run([args.ctest, "--test-dir", str(args.build_dir), "-C", "Release",
                           "--tests-from-file", str(selection), "-j", str(args.jobs),
                           "--output-on-failure"]).returncode


if __name__ == "__main__":
    sys.exit(main())

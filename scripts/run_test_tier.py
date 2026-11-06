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
import re
import subprocess
import sys

from test_plan import make_plan


def generated_commands(build_dir: Path, missing: set[str]) -> dict[str, list[str]]:
    """Recover commands CTest omits from JSON when their executable is missing.

    CMake's generated single-config CTest files retain those absolute output
    paths even before the first build. The project uses the Ninja release preset.
    """
    commands: dict[str, list[str]] = {}
    test_line = re.compile(r'^add_test\(\[(=*)\[(.*?)\]\1\]\s+(.*)\)\s*$')
    quoted = re.compile(r'"((?:[^"\\]|\\.)*)"')
    for test_file in build_dir.rglob("CTestTestfile.cmake"):
        for line in test_file.read_text(encoding="utf-8").splitlines():
            match = test_line.match(line)
            if not match or match.group(2) not in missing:
                continue
            name = match.group(2)
            arguments = [value.replace(r'\"', '"').replace(r'\\', '\\')
                         for value in quoted.findall(match.group(3))]
            if not arguments:
                raise ValueError(f"cannot parse generated command for {name}")
            if name in commands and commands[name] != arguments:
                raise ValueError(f"ambiguous generated commands for {name}")
            commands[name] = arguments
    unresolved = missing - commands.keys()
    if unresolved:
        raise ValueError("cannot recover generated commands for " + ", ".join(sorted(unresolved)))
    return commands


def build_outputs(inventory: dict, selected: list[str], build_dir: Path) -> list[str]:
    """Build-tree executables launched by the selected tests and their fixture setups."""
    tests = {test["name"]: test for test in inventory["tests"]}
    props = {name: {p["name"]: p["value"] for p in test.get("properties", [])}
             for name, test in tests.items()}
    required = {fixture for name in selected for fixture in props[name].get("FIXTURES_REQUIRED", [])}
    names = set(selected) | {name for name, p in props.items()
                             if required.intersection(p.get("FIXTURES_SETUP", []))}
    missing = {name for name in names if not tests[name].get("command")}
    fallback = generated_commands(build_dir, missing) if missing else {}
    root = build_dir.resolve()
    outputs = set()
    for name in names:
        for argument in tests[name].get("command") or fallback[name]:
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
        outputs = build_outputs(inventory, plan["selected"], args.build_dir)
    except ValueError as error:
        print(f"run_test_tier: {error}", file=sys.stderr)
        return 2
    if not plan["selected"]:
        print(f"run_test_tier: no {args.tier} tests selected", file=sys.stderr)
        return 2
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

"""Run one test_plan.py tier through CTest. Selection stays in test_plan.py.

Typical edit loop:  build.bat test-fast
Related tests:      build.bat test-related terrain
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


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tier", choices=("fast", "related"))
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--ctest", default="ctest")
    parser.add_argument("--match", help="regex over test names and labels (required for related)")
    parser.add_argument("--jobs", type=int, default=int(os.environ.get("CTEST_PARALLEL_LEVEL", "6")))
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
    # Absolute: --test-dir changes CTest's working directory first.
    selection = (args.build_dir / f"test-tier-{args.tier}.txt").resolve()
    selection.write_text("\n".join(plan["selected"]) + "\n", encoding="utf-8")
    print(f"[Metroplex] {args.tier}: {len(plan['selected'])} of {plan['inventory_count']} tests"
          + (f", {len(plan['deferred_slow'])} slow deferred" if plan["deferred_slow"] else ""))
    return subprocess.run([args.ctest, "--test-dir", str(args.build_dir), "-C", "Release",
                           "--tests-from-file", str(selection), "-j", str(args.jobs),
                           "--output-on-failure"]).returncode


if __name__ == "__main__":
    sys.exit(main())

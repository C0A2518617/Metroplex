#!/usr/bin/env python3
import argparse
import json
import os
import pathlib
import subprocess
import sys


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--executable", required=True)
    parser.add_argument("--profile", required=True)
    args = parser.parse_args()

    profile = pathlib.Path(args.profile).resolve()
    save = profile / "Metroplex" / "saves" / "manual.mplxsave"
    save.parent.mkdir(parents=True, exist_ok=True)
    sentinel = b"last-known-good-save"
    save.write_bytes(sentinel)
    env = os.environ.copy()
    env["LOCALAPPDATA"] = str(profile)
    result = subprocess.run(
        [args.executable, "--simulate-gpu-failure", "--flat-terrain"],
        cwd=os.environ.get("TEMP", str(profile)), env=env, timeout=30,
        check=False,
    )
    if result.returncode != 1:
        print(f"expected fatal exit 1, got {result.returncode}", file=sys.stderr)
        return 1
    if save.read_bytes() != sentinel:
        print("fatal path overwrote the last validated save", file=sys.stderr)
        return 1
    diagnostic_path = profile / "Metroplex" / "logs" / "fatal_diagnostic.json"
    try:
        diagnostic = json.loads(diagnostic_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        print(f"fatal diagnostic unavailable: {error}", file=sys.stderr)
        return 1
    required = ("schema", "timeUnixMs", "version", "commit", "dirty", "error", "saveAction")
    if any(key not in diagnostic for key in required):
        print("fatal diagnostic is incomplete", file=sys.stderr)
        return 1
    if "Simulated GPU operation" not in diagnostic["error"] or \
            "adapter" not in diagnostic["error"] or \
            "preserved" not in diagnostic["saveAction"]:
        print("fatal diagnostic lacks GPU or save-preservation context", file=sys.stderr)
        return 1
    print(f"fatal diagnostic passed: {diagnostic_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

"""Run isolated baseline and reproducible growth-policy trials sequentially on Windows."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import time


def run(exe, root, name, extra, wall):
    dest = root / name
    dest.mkdir(parents=True, exist_ok=False)
    profile, temp = dest / "profile", dest / "temp"
    profile.mkdir(); temp.mkdir()
    env = os.environ.copy()
    env.update(LOCALAPPDATA=str(profile), TEMP=str(temp), TMP=str(temp))
    args = [str(exe), f"--roads-zones-gate-output={dest}", "--roads-zones-gate-expand",
            "--roads-zones-gate-local-grant", "--roads-zones-gate-capital-subsidy",
            "--roads-zones-gate-municipal-bonds", f"--roads-zones-gate-max-wall-seconds={wall}", *extra]
    print(f"Starting {name}: {dest}", flush=True)
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    proc = subprocess.Popen(args, env=env, startupinfo=startup)
    deadline = time.monotonic() + wall + 300
    result_path = dest / "result.json"
    result_at = None
    while proc.poll() is None:
        if result_path.exists():
            result_at = result_at or time.monotonic()
            # Some diagnostic builds hang on shutdown after writing the result.
            if time.monotonic() - result_at > 60:
                proc.terminate(); proc.wait(timeout=15)
                print(f"{name}: terminated child after result shutdown timeout", flush=True)
                break
        if time.monotonic() > deadline:
            proc.terminate(); proc.wait(timeout=15)
            raise RuntimeError(f"{name}: process exceeded wall budget without exiting")
        time.sleep(2)
    if not result_path.exists():
        raise RuntimeError(f"{name}: exited {proc.returncode} without result.json")
    result = json.loads(result_path.read_text(encoding="utf-8"))
    print(f"{name}: {result['status']} month={result['month']} reason={result['reason']}", flush=True)
    return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("exe", type=lambda x: Path(x).resolve())
    p.add_argument("output", type=lambda x: Path(x).resolve())
    p.add_argument("--seeds", type=int, nargs="+", default=[1, 2, 4])
    p.add_argument("--wall-seconds", type=int, default=3600)
    args = p.parse_args()
    if os.name != "nt" or not args.exe.is_file() or not 1 <= args.wall_seconds <= 86400:
        p.error("requires Windows, an existing EXE, and wall budget 1..86400")
    args.output.mkdir(parents=True, exist_ok=False)
    run(args.exe, args.output, "baseline", ["--roads-zones-gate-zone-mix=both"], args.wall_seconds)
    for seed in args.seeds:
        if seed < 0: p.error("seeds must be nonnegative")
        run(args.exe, args.output, f"seed-{seed}", ["--roads-zones-gate-regional-layout",
            "--roads-zones-gate-public-services", f"--roads-zones-gate-policy-seed={seed}"], args.wall_seconds)

if __name__ == "__main__":
    main()

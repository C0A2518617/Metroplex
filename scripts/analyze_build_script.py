#!/usr/bin/env python3
"""Correlate build-script markers with the perf frame CSV and Metroplex log."""
import csv
import math
import re
import sys
from pathlib import Path

if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8")

STEP_KEY = re.compile(r"^build_script_step_(\d+)_(frame|seconds|command)=(.*)$")
MARKER = re.compile(r"BuildScript: step (\d+) (begin|exec) frame=(\d+) t=([\d.]+) cmd=")
TIMESTAMP = re.compile(r"^\[(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d)(?:\.\d+)?\]")
HITCH = re.compile(r"Hitch: (\S+) ([\d.]+) ms")


def main():
    if len(sys.argv) != 4:
        raise ValueError("usage: analyze_build_script.py <perf.txt> <frames.csv> <metroplex.log>")
    steps = {}
    for line in Path(sys.argv[1]).read_text(encoding="utf-8-sig").splitlines():
        match = STEP_KEY.match(line)
        if match:
            steps.setdefault(int(match[1]), {})[match[2]] = match[3]
    if not steps:
        raise ValueError("no build script steps in perf file")
    with open(sys.argv[2], encoding="utf-8-sig", newline="") as f:
        reader = csv.DictReader(f)
        if not {"frame_ms", "sample_rendered_frame"}.issubset(reader.fieldnames or []):
            raise ValueError("frames CSV must contain frame_ms and sample_rendered_frame")
        rows = list(reader)
    by_frame = {int(row["sample_rendered_frame"]): i for i, row in enumerate(rows)}
    hitches = {n: [] for n in steps}
    current = None
    log_lines = Path(sys.argv[3]).read_text(encoding="utf-8-sig", errors="replace").splitlines()
    has_begin = any("BuildScript: step " in line and " begin frame=" in line for line in log_lines)
    for line in log_lines:
        if not TIMESTAMP.match(line):
            continue
        marker = MARKER.search(line)
        if marker:
            if marker[2] != ("begin" if has_begin else "exec"):
                continue
            n = int(marker[1])
            step = steps.get(n, {})
            # A log can contain earlier runs; match the recorded frame and command too.
            expected = "cmd=" + step.get("command", "")
            matches = line.endswith(expected) if has_begin else expected + " result=" in line
            current = n if step.get("frame") == marker[3] and matches else None
            continue
        hitch = HITCH.search(line)
        if current is not None and hitch:
            hitches[current].append(f"{hitch[1]} {hitch[2]} ms")
    print("step | command | worst ms | frame | mean ms | worst frame breakdown (ms)")
    for n, step in sorted(steps.items()):
        if not {"frame", "seconds", "command"}.issubset(step):
            raise ValueError(f"incomplete step {n} in perf file")
        start = by_frame.get(int(step["frame"]))
        if start is None:
            print(f"{n} | {step['command']} | no matching frame | - | - | -")
        else:
            window = []
            elapsed = 0.0
            for row in rows[start:]:
                ms = float(row["frame_ms"])
                if not math.isfinite(ms) or ms < 0:
                    raise ValueError("invalid frame_ms")
                window.append(row)
                elapsed += ms
                if elapsed >= 3000.0:
                    break
            worst = max(window, key=lambda row: float(row["frame_ms"]))
            components = []
            for key, value in worst.items():
                if key.endswith("_ms") and key != "frame_ms" and value:
                    try:
                        number = float(value)
                        if math.isfinite(number):
                            components.append((number, key))
                    except ValueError:
                        pass
            detail = ", ".join(f"{key}={value:.2f}" for value, key in sorted(components, reverse=True)[:3])
            note = " (incomplete window)" if elapsed < 3000 else ""
            mean = sum(float(row["frame_ms"]) for row in window) / len(window)
            print(f"{n} | {step['command']} | {float(worst['frame_ms']):.2f} | {worst['sample_rendered_frame']} | {mean:.2f} | {detail}{note}")
        print(f"  hitches until next step: {'; '.join(hitches[n]) or '(none)'}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, csv.Error) as exc:
        print(f"error: {exc}", file=sys.stderr)
        sys.exit(1)
